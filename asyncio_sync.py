# The parts of asyncio that are written with its futures and tasks. A program gets
# this file only when it uses one of them. asyncio.c has the loop itself.
from heapq import heappop, heappush
from contextvars import copy_context
from time import monotonic

from _asyncio import (
    CancelledError,
    InvalidStateError,
    TimeoutError,
    call_later,
    cancellable,
    create_future,
    create_task,
    current_task,
    ensure_future,
    gather as _gather,
    get_running_loop,
    init_future,
    iscoroutine,
    isfuture,
    pending_tasks,
    register_future,
    run,
    sleep,
)


def all_tasks(loop=None):
    if loop is not None and loop is not get_running_loop():
        return set()
    return set(pending_tasks())


def _queue_done(callback, registration):
    future, context = registration
    future.get_loop().call_soon(callback, future, context=context)


class Future:
    # The policy module installs its accessor when explicit loops are linked.
    _running_loop = None
    _get_loop = None
    _task_type = None

    @staticmethod
    def _ensure_on_loop(loop, value):
        if isfuture(value):
            if value.get_loop() is not loop:
                raise ValueError('The future belongs to a different loop than '
                                 'the one specified as the loop argument')
            return value
        if iscoroutine(value):
            try:
                return loop.create_task(value)
            except RuntimeError:
                value.close()
                raise
        if hasattr(value, '__await__'):
            return loop.create_task(_wrap_awaitable(value))
        raise TypeError('An asyncio.Future, a coroutine or an awaitable is required')

    def _start_task(self, loop, coro, name, context):
        init_future(self, loop, _queue_done, coro, name, context)

    def __init__(self, *, loop=None):
        if loop is None and Future._get_loop is not None:
            loop = Future._get_loop()
        self._init_loop(loop, None)

    def _init_loop(self, loop, coro):
        init_future(self, loop, _queue_done, coro)
        if loop is not None and Future._get_loop is not None:
            self.__await__ = self._wait_for_result

    def _wait_for_result(self):
        if not self.done():
            yield self
        if not self.done():
            raise RuntimeError("await wasn't used with future")
        return self.result()


def _active_task():
    loop = Future._running_loop
    if loop is not None:
        return loop._current
    return current_task()


def _spawn(coro, *, name=None, context=None):
    loop = Future._running_loop
    if loop is not None:
        return loop.create_task(coro, name=name, context=context)
    return create_task(coro, name=name, context=context)


def _ensure_task(awaitable):
    loop = Future._running_loop
    if loop is not None:
        return Future._ensure_on_loop(loop, awaitable)
    return ensure_future(awaitable)


def _new_waiter():
    loop = Future._running_loop
    if loop is not None:
        return loop.create_future()
    return create_future()


def _schedule_timer(delay, callback):
    loop = Future._running_loop
    if loop is not None:
        return loop.call_later(delay, callback)
    return call_later(delay, callback)


def _explicit_sleep(delay, result):
    loop = Future._running_loop
    if loop is None:
        return None
    waiting = loop.create_future()

    def wake():
        if not waiting.done():
            waiting.set_result(result)

    timer = loop.call_later(delay, wake)
    return [waiting, timer.cancel]


class Handle:
    def __init__(self, callback, args, loop, context=None):
        self._loop = loop
        self._callback = callback
        self._args = args
        self._context = copy_context() if context is None else context
        self._cancelled = False
        self._ticket = None

    def get_context(self):
        return self._context

    def cancelled(self):
        return self._cancelled

    def cancel(self):
        if not self._cancelled:
            self._cancelled = True
            self._callback = None
            self._args = None
            if self._ticket is not None:
                if not isinstance(self, TimerHandle):
                    _callbacks._discard(self)
                self._ticket.cancel()
                self._ticket = None

    def _run(self):
        self._ticket = None
        if not self._cancelled:
            self._context.run(self._callback, *self._args)


class TimerHandle(Handle):
    def __init__(self, when, callback, args, loop, context=None):
        super().__init__(callback, args, loop, context)
        self._when = when

    def when(self):
        return self._when

    def cancel(self):
        if not self._cancelled:
            self._loop._timer_handle_cancelled(self)
        super().cancel()

    def __hash__(self):
        return hash(self._when)

    def __eq__(self, other):
        if not isinstance(other, TimerHandle):
            return NotImplemented
        return (self._when == other._when and self._callback == other._callback
                and self._args == other._args and self._cancelled == other._cancelled)

    def __lt__(self, other):
        if not isinstance(other, TimerHandle):
            return NotImplemented
        return self._when < other._when

    def __gt__(self, other):
        if not isinstance(other, TimerHandle):
            return NotImplemented
        return self._when > other._when

    def __le__(self, other):
        if not isinstance(other, TimerHandle):
            return NotImplemented
        return self._when < other._when or self == other

    def __ge__(self, other):
        if not isinstance(other, TimerHandle):
            return NotImplemented
        return self._when > other._when or self == other


class _Callbacks:
    # The C loop owns the delays. Retain handles only until they fire or
    # are cancelled, and cancel outstanding delays when run() finishes.
    def __init__(self):
        self._pending = {}

    def _schedule(self, handle, delay):
        def invoke():
            self._discard(handle)
            handle._run()

        handle._ticket = call_later(delay, invoke)
        self._pending[id(handle)] = handle
        return handle

    def call_soon(self, callback, *args, context=None):
        return self._schedule(Handle(callback, args, get_running_loop(), context), 0)

    def call_later(self, delay, callback, *args, context=None):
        return self.call_at(monotonic() + delay, callback, *args, context=context)

    def call_at(self, when, callback, *args, context=None):
        handle = TimerHandle(when, callback, args, get_running_loop(), context)
        return self._schedule(handle, when - monotonic())

    def _discard(self, handle):
        # Equal timers may carry different Context objects.
        self._pending.pop(id(handle), None)

    def _timer_handle_cancelled(self, handle):
        if handle._ticket is not None:
            self._discard(handle)

    def _close(self):
        for handle in list(self._pending.values()):
            handle.cancel()
        self._pending.clear()


_callbacks = _Callbacks()
register_future(Future, monotonic, _callbacks.call_soon, _callbacks.call_later,
                _callbacks.call_at, _callbacks._timer_handle_cancelled, _callbacks._close,
                copy_context, _explicit_sleep)


def _wake_next(waiters):
    while waiters:
        waiter = waiters.pop(0)
        if not waiter.done():
            waiter.set_result(None)
            return


class Lock:
    def __init__(self):
        self._locked = False
        self._waiters = []

    def locked(self):
        return self._locked

    async def acquire(self):
        if self._locked or not all(waiter.cancelled() for waiter in self._waiters):
            waiter = _new_waiter()
            self._waiters.append(waiter)
            try:
                try:
                    await waiter
                finally:
                    self._waiters.remove(waiter)
            except CancelledError:
                if not self._locked:
                    self._wake_first()
                raise
        self._locked = True
        return True

    def release(self):
        if not self._locked:
            raise RuntimeError("Lock is not acquired.")
        self._locked = False
        self._wake_first()

    # The first waiter stays in the list until it runs, so nobody overtakes it.
    def _wake_first(self):
        if self._waiters and not self._waiters[0].done():
            self._waiters[0].set_result(True)

    async def __aenter__(self):
        await self.acquire()

    async def __aexit__(self, kind, error, trace):
        self.release()


class Event:
    def __init__(self):
        self._set = False
        self._waiters = []

    def is_set(self):
        return self._set

    def set(self):
        if not self._set:
            self._set = True
            for waiter in self._waiters:
                if not waiter.done():
                    waiter.set_result(True)

    def clear(self):
        self._set = False

    async def wait(self):
        if not self._set:
            waiter = _new_waiter()
            self._waiters.append(waiter)
            try:
                await waiter
            finally:
                self._waiters.remove(waiter)
        return True


class Semaphore:
    def __init__(self, value=1):
        if value < 0:
            raise ValueError("Semaphore initial value must be >= 0")
        self._value = value
        self._waiters = []

    def locked(self):
        return self._value == 0 or any(not w.cancelled() for w in self._waiters)

    async def acquire(self):
        if not self.locked():
            self._value -= 1
            return True
        waiter = _new_waiter()
        self._waiters.append(waiter)
        try:
            await waiter
        except CancelledError:
            # A permit already reserved for this task belongs to the next waiter.
            if waiter.done() and not waiter.cancelled():
                self._value += 1
            raise
        finally:
            self._waiters.remove(waiter)
            self._distribute()
        return True

    def _distribute(self):
        for waiter in self._waiters:
            if not self._value:
                break
            if not waiter.done():
                self._value -= 1
                waiter.set_result(True)

    def release(self):
        self._value += 1
        self._distribute()

    async def __aenter__(self):
        await self.acquire()

    async def __aexit__(self, kind, error, trace):
        self.release()


class BoundedSemaphore(Semaphore):
    def __init__(self, value=1):
        super().__init__(value)
        self._bound = value

    def release(self):
        if self._value >= self._bound:
            raise ValueError("BoundedSemaphore released too many times")
        super().release()


class Condition:
    def __init__(self, lock=None):
        if lock is None:
            lock = Lock()
        self._lock = lock
        self.locked = lock.locked
        self.acquire = lock.acquire
        self.release = lock.release
        self._waiters = []

    async def __aenter__(self):
        await self.acquire()

    async def __aexit__(self, kind, error, trace):
        self.release()

    async def wait(self):
        if not self.locked():
            raise RuntimeError("cannot wait on un-acquired lock")
        waiter = _new_waiter()
        self.release()
        self._waiters.append(waiter)
        try:
            try:
                await waiter
            finally:
                self._waiters.remove(waiter)
                # Propagate cancellation only once the caller owns the lock again.
                interrupted = None
                while True:
                    try:
                        await self.acquire()
                        break
                    except CancelledError as error:
                        interrupted = error
                if interrupted is not None:
                    raise interrupted
        except BaseException:
            self.notify(1)
            raise
        return True

    async def wait_for(self, predicate):
        result = predicate()
        while not result:
            await self.wait()
            result = predicate()
        return result

    def notify(self, n=1):
        if not self.locked():
            raise RuntimeError("cannot notify on un-acquired lock")
        for waiter in self._waiters:
            if n <= 0:
                break
            if not waiter.done():
                waiter.set_result(False)
                n -= 1

    def notify_all(self):
        self.notify(len(self._waiters))


class BrokenBarrierError(RuntimeError):
    pass


class Barrier:
    def __init__(self, parties):
        if parties < 1:
            raise ValueError("parties must be >= 1")
        self._parties = parties
        self._count = 0
        self._state = "filling"
        self._condition = Condition()

    @property
    def parties(self):
        return self._parties

    @property
    def n_waiting(self):
        return self._count if self._state == "filling" else 0

    @property
    def broken(self):
        return self._state == "broken"

    async def __aenter__(self):
        return await self.wait()

    async def __aexit__(self, kind, error, trace):
        pass

    async def wait(self):
        async with self._condition:
            # Keep successive groups separate until the last participant exits.
            while self._state in ("draining", "resetting"):
                await self._condition.wait()
            if self.broken:
                raise BrokenBarrierError("Barrier aborted")
            position = self._count
            self._count += 1
            try:
                if self._count == self._parties:
                    self._state = "draining"
                    self._condition.notify_all()
                else:
                    while self._state == "filling":
                        await self._condition.wait()
                    if self._state in ("broken", "resetting"):
                        raise BrokenBarrierError("Abort or reset of barrier")
                return position
            finally:
                self._count -= 1
                if self._count == 0:
                    if not self.broken:
                        self._state = "filling"
                    self._condition.notify_all()

    async def reset(self):
        async with self._condition:
            self._state = "resetting" if self._count else "filling"
            self._condition.notify_all()

    async def abort(self):
        async with self._condition:
            self._state = "broken"
            self._condition.notify_all()


class IncompleteReadError(EOFError):
    def __init__(self, partial, expected):
        self.partial = partial
        self.expected = expected
        size = "undefined" if expected is None else repr(expected)
        super().__init__(f"{len(partial)} bytes read on a total of {size} expected bytes")

    def __reduce__(self):
        return type(self), (self.partial, self.expected)


class LimitOverrunError(Exception):
    def __init__(self, message, consumed):
        self.consumed = consumed
        super().__init__(message)

    def __reduce__(self):
        return type(self), (self.args[0], self.consumed)


class SendfileNotAvailableError(RuntimeError):
    pass


class StreamReader:
    def __init__(self, limit=65536, loop=None):
        if limit <= 0:
            raise ValueError("Limit cannot be <= 0")
        self._limit = limit
        self._loop = loop
        self._buffer = bytearray()
        self._eof = False
        self._exception = None
        self._transport = None
        self._paused = False
        self._waiter = None

    def exception(self):
        return self._exception

    def set_exception(self, exc):
        self._exception = exc
        self._wake(exc)

    def set_transport(self, transport):
        assert self._transport is None, "Transport already set"
        self._transport = transport

    def _wake(self, error=None):
        waiter = self._waiter
        self._waiter = None
        if waiter is not None and not waiter.cancelled():
            if error is None:
                waiter.set_result(None)
            else:
                waiter.set_exception(error)

    def feed_eof(self):
        self._eof = True
        self._wake()

    def at_eof(self):
        return self._eof and not self._buffer

    def feed_data(self, data):
        assert not self._eof, "feed_data after feed_eof"
        if not data:
            return
        self._buffer.extend(data)
        self._wake()
        if self._transport is not None and not self._paused and len(self._buffer) > self._limit * 2:
            try:
                self._transport.pause_reading()
            except NotImplementedError:
                self._transport = None
            else:
                self._paused = True

    def _resume(self):
        if self._paused:
            self._paused = False
            self._transport.resume_reading()

    async def _more(self, method):
        if self._waiter is not None:
            raise RuntimeError(f"{method}() called while another coroutine is already waiting for incoming data")
        # A fixed-size read may need more bytes than the pause threshold.
        self._resume()
        self._waiter = _new_waiter() if self._loop is None else self._loop.create_future()
        try:
            await self._waiter
        finally:
            self._waiter = None

    def _take(self, count):
        chunk = bytes(self._buffer[:count])
        del self._buffer[:count]
        if len(self._buffer) <= self._limit:
            self._resume()
        return chunk

    async def read(self, n=-1):
        if self._exception is not None:
            raise self._exception
        if n == 0:
            return b''
        if n < 0:
            chunks = []
            while not self.at_eof():
                chunks.append(await self.read(self._limit))
            return b''.join(chunks)
        if not self._buffer and not self._eof:
            await self._more('read')
        return self._take(n)

    async def readexactly(self, n):
        if n < 0:
            raise ValueError("readexactly size can not be less than zero")
        if self._exception is not None:
            raise self._exception
        if n == 0:
            return b''
        while len(self._buffer) < n:
            if self._eof:
                partial = bytes(self._buffer)
                self._buffer.clear()
                raise IncompleteReadError(partial, n)
            await self._more('readexactly')
        return self._take(n)

    async def readuntil(self, separator=b'\n'):
        markers = sorted(separator, key=len) if isinstance(separator, tuple) else [separator]
        if not markers:
            raise ValueError("Separator should contain at least one element")
        if not markers[0]:
            raise ValueError("Separator should be at least one-byte string")
        if self._exception is not None:
            raise self._exception
        offset = 0
        while True:
            # Prefer the earliest end. Shorter markers win ties at that end.
            end = None
            for marker in markers:
                start = self._buffer.find(marker, offset)
                if start >= 0 and (end is None or start + len(marker) < end):
                    matched = start
                    end = start + len(marker)
            if end is not None:
                if matched > self._limit:
                    raise LimitOverrunError("Separator is found, but chunk is longer than limit", matched)
                return self._take(end)
            # Only a suffix shorter than the longest marker can span two feeds.
            offset = max(0, len(self._buffer) + 1 - len(markers[-1]))
            if offset > self._limit:
                raise LimitOverrunError("Separator is not found, and chunk exceed the limit", offset)
            if self._eof:
                partial = bytes(self._buffer)
                self._buffer.clear()
                raise IncompleteReadError(partial, None)
            await self._more('readuntil')

    async def readline(self):
        try:
            return await self.readuntil()
        except IncompleteReadError as error:
            return error.partial
        except LimitOverrunError as error:
            if self._buffer.startswith(b'\n', error.consumed):
                self._take(error.consumed + 1)
            else:
                self._take(len(self._buffer))
            raise ValueError(error.args[0])

    def __aiter__(self):
        return self

    async def __anext__(self):
        line = await self.readline()
        if not line:
            raise StopAsyncIteration
        return line


# Begin generated asyncio interfaces.
# Only abstract operations raise. See generate_asyncio_interfaces.py.


class BaseTransport:
    def __init__(self, extra=None):
        self._extra = {} if extra is None else extra

    def get_extra_info(self, name, default=None):
        return self._extra.get(name, default)

    def is_closing(self):
        raise NotImplementedError()

    def close(self):
        raise NotImplementedError()

    def set_protocol(self, protocol):
        raise NotImplementedError()

    def get_protocol(self):
        raise NotImplementedError()


class ReadTransport(BaseTransport):
    def is_reading(self):
        raise NotImplementedError()

    def pause_reading(self):
        raise NotImplementedError()

    def resume_reading(self):
        raise NotImplementedError()


class WriteTransport(BaseTransport):
    def set_write_buffer_limits(self, high=None, low=None):
        raise NotImplementedError()

    def get_write_buffer_size(self):
        raise NotImplementedError()

    def get_write_buffer_limits(self):
        raise NotImplementedError()

    def write(self, data):
        raise NotImplementedError()

    def writelines(self, list_of_data):
        self.write(b"".join(list_of_data))

    def write_eof(self):
        raise NotImplementedError()

    def can_write_eof(self):
        raise NotImplementedError()

    def abort(self):
        raise NotImplementedError()


class Transport(ReadTransport, WriteTransport):
    pass


class DatagramTransport(BaseTransport):
    def sendto(self, data, addr=None):
        raise NotImplementedError()

    def abort(self):
        raise NotImplementedError()


class SubprocessTransport(BaseTransport):
    def get_pid(self):
        raise NotImplementedError()

    def get_returncode(self):
        raise NotImplementedError()

    def get_pipe_transport(self, fd):
        raise NotImplementedError()

    def send_signal(self, signal):
        raise NotImplementedError()

    def terminate(self):
        raise NotImplementedError()

    def kill(self):
        raise NotImplementedError()


class AbstractServer:
    def close(self):
        raise NotImplementedError()

    def close_clients(self):
        raise NotImplementedError()

    def abort_clients(self):
        raise NotImplementedError()

    def get_loop(self):
        raise NotImplementedError()

    def is_serving(self):
        raise NotImplementedError()

    async def start_serving(self):
        raise NotImplementedError()

    async def serve_forever(self):
        raise NotImplementedError()

    async def wait_closed(self):
        raise NotImplementedError()

    async def __aenter__(self):
        return self

    async def __aexit__(self, *exc):
        self.close()
        await self.wait_closed()


class AbstractEventLoopPolicy:
    def get_event_loop(self):
        raise NotImplementedError()

    def set_event_loop(self, loop):
        raise NotImplementedError()

    def new_event_loop(self):
        raise NotImplementedError()

    def get_child_watcher(self):
        raise NotImplementedError()

    def set_child_watcher(self, watcher):
        raise NotImplementedError()


class AbstractChildWatcher:
    def add_child_handler(self, pid, callback, *args):
        raise NotImplementedError()

    def remove_child_handler(self, pid):
        raise NotImplementedError()

    def attach_loop(self, loop):
        raise NotImplementedError()

    def close(self):
        raise NotImplementedError()

    def is_active(self):
        raise NotImplementedError()

    def __enter__(self):
        raise NotImplementedError()

    def __exit__(self, a, b, c):
        raise NotImplementedError()


class AbstractEventLoop:
    def run_forever(self):
        raise NotImplementedError()

    def run_until_complete(self, future):
        raise NotImplementedError()

    def stop(self):
        raise NotImplementedError()

    def is_running(self):
        raise NotImplementedError()

    def is_closed(self):
        raise NotImplementedError()

    def close(self):
        raise NotImplementedError()

    async def _close_generators(self):
        self._asyncgens_shutdown_called = True
        if not self._asyncgens:
            return
        closing = list(self._asyncgens)
        self._asyncgens.clear()
        results = await gather(*[gen.aclose() for gen in closing], return_exceptions=True)
        for result, gen in zip(results, closing):
            if isinstance(result, Exception):
                self.call_exception_handler({
                    'message': f'an error occurred during closing of asynchronous generator {gen!r}',
                    'exception': result, 'asyncgen': gen})

    async def _close_executor(self, timeout=None):
        # Only application-owned executors can be submitted to this loop.
        self._executor_shutdown_called = True

    async def shutdown_asyncgens(self):
        raise NotImplementedError()

    async def shutdown_default_executor(self):
        raise NotImplementedError()

    def _timer_handle_cancelled(self, handle):
        raise NotImplementedError()

    def call_soon(self, callback, *args, context=None):
        return self.call_later(0, callback, *args, context=context)

    def call_later(self, delay, callback, *args, context=None):
        raise NotImplementedError()

    def call_at(self, when, callback, *args, context=None):
        raise NotImplementedError()

    def time(self):
        raise NotImplementedError()

    def create_future(self):
        raise NotImplementedError()

    def create_task(self, coro, **kwargs):
        raise NotImplementedError()

    def call_soon_threadsafe(self, callback, *args, context=None):
        raise NotImplementedError()

    def run_in_executor(self, executor, func, *args):
        raise NotImplementedError()

    def set_default_executor(self, executor):
        raise NotImplementedError()

    async def getaddrinfo(self, host, port, *, family=0, type=0, proto=0, flags=0):
        raise NotImplementedError()

    async def getnameinfo(self, sockaddr, flags=0):
        raise NotImplementedError()

    async def create_connection(self, protocol_factory, host=None, port=None, *, ssl=None, family=0, proto=0, flags=0, sock=None, local_addr=None, server_hostname=None, ssl_handshake_timeout=None, ssl_shutdown_timeout=None, happy_eyeballs_delay=None, interleave=None):
        raise NotImplementedError()

    async def create_server(self, protocol_factory, host=None, port=None, *, family=0, flags=1, sock=None, backlog=100, ssl=None, reuse_address=None, reuse_port=None, keep_alive=None, ssl_handshake_timeout=None, ssl_shutdown_timeout=None, start_serving=True):
        raise NotImplementedError()

    async def sendfile(self, transport, file, offset=0, count=None, *, fallback=True):
        raise NotImplementedError()

    async def start_tls(self, transport, protocol, sslcontext, *, server_side=False, server_hostname=None, ssl_handshake_timeout=None, ssl_shutdown_timeout=None):
        raise NotImplementedError()

    async def create_unix_connection(self, protocol_factory, path=None, *, ssl=None, sock=None, server_hostname=None, ssl_handshake_timeout=None, ssl_shutdown_timeout=None):
        raise NotImplementedError()

    async def create_unix_server(self, protocol_factory, path=None, *, sock=None, backlog=100, ssl=None, ssl_handshake_timeout=None, ssl_shutdown_timeout=None, start_serving=True):
        raise NotImplementedError()

    async def connect_accepted_socket(self, protocol_factory, sock, *, ssl=None, ssl_handshake_timeout=None, ssl_shutdown_timeout=None):
        raise NotImplementedError()

    async def create_datagram_endpoint(self, protocol_factory, local_addr=None, remote_addr=None, *, family=0, proto=0, flags=0, reuse_address=None, reuse_port=None, allow_broadcast=None, sock=None):
        raise NotImplementedError()

    async def connect_read_pipe(self, protocol_factory, pipe):
        raise NotImplementedError()

    async def connect_write_pipe(self, protocol_factory, pipe):
        raise NotImplementedError()

    async def subprocess_shell(self, protocol_factory, cmd, *, stdin=-1, stdout=-1, stderr=-1, **kwargs):
        raise NotImplementedError()

    async def subprocess_exec(self, protocol_factory, *args, stdin=-1, stdout=-1, stderr=-1, **kwargs):
        raise NotImplementedError()

    def add_reader(self, fd, callback, *args):
        raise NotImplementedError()

    def remove_reader(self, fd):
        raise NotImplementedError()

    def add_writer(self, fd, callback, *args):
        raise NotImplementedError()

    def remove_writer(self, fd):
        raise NotImplementedError()

    async def sock_recv(self, sock, nbytes):
        raise NotImplementedError()

    async def sock_recv_into(self, sock, buf):
        raise NotImplementedError()

    async def sock_recvfrom(self, sock, bufsize):
        raise NotImplementedError()

    async def sock_recvfrom_into(self, sock, buf, nbytes=0):
        raise NotImplementedError()

    async def sock_sendall(self, sock, data):
        raise NotImplementedError()

    async def sock_sendto(self, sock, data, address):
        raise NotImplementedError()

    async def sock_connect(self, sock, address):
        raise NotImplementedError()

    async def sock_accept(self, sock):
        raise NotImplementedError()

    async def sock_sendfile(self, sock, file, offset=0, count=None, *, fallback=None):
        raise NotImplementedError()

    def add_signal_handler(self, sig, callback, *args):
        raise NotImplementedError()

    def remove_signal_handler(self, sig):
        raise NotImplementedError()

    def set_task_factory(self, factory):
        raise NotImplementedError()

    def get_task_factory(self):
        raise NotImplementedError()

    def get_exception_handler(self):
        raise NotImplementedError()

    def set_exception_handler(self, handler):
        raise NotImplementedError()

    def default_exception_handler(self, context):
        raise NotImplementedError()

    def call_exception_handler(self, context):
        raise NotImplementedError()

    def get_debug(self):
        raise NotImplementedError()

    def set_debug(self, enabled):
        raise NotImplementedError()


# End generated asyncio interfaces.


# CPython's protocol hooks accept events and return None unless a subclass
# overrides them. The return value for eof_received controls half-closing.
class BaseProtocol:
    __slots__ = ()

    def connection_made(self, transport):
        pass

    def connection_lost(self, exc):
        pass

    def pause_writing(self):
        pass

    def resume_writing(self):
        pass


class Protocol(BaseProtocol):
    __slots__ = ()

    def data_received(self, data):
        pass

    def eof_received(self):
        pass


class BufferedProtocol(BaseProtocol):
    __slots__ = ()

    def get_buffer(self, sizehint):
        pass

    def buffer_updated(self, nbytes):
        pass

    def eof_received(self):
        pass


class DatagramProtocol(BaseProtocol):
    __slots__ = ()

    def datagram_received(self, data, addr):
        pass

    def error_received(self, exc):
        pass


class SubprocessProtocol(BaseProtocol):
    __slots__ = ()

    def pipe_data_received(self, fd, data):
        pass

    def pipe_connection_lost(self, fd, exc):
        pass

    def process_exited(self):
        pass


class StreamReaderProtocol(Protocol):
    def __init__(self, stream_reader, client_connected_cb=None, loop=None):
        self._reader = stream_reader
        self._client_connected_cb = client_connected_cb
        self._loop = loop
        self._transport = None
        self._over_ssl = False
        self._lost = False
        self._paused = False
        self._draining = []
        self._closed = _new_waiter() if loop is None else loop.create_future()
        self._task = None

    def _replace_transport(self, transport):
        self._transport = transport
        self._over_ssl = transport.get_extra_info('sslcontext') is not None

    def connection_made(self, transport):
        self._replace_transport(transport)
        if self._reader is not None:
            self._reader.set_transport(transport)
        if self._client_connected_cb is not None:
            writer = StreamWriter(transport, self, self._reader, self._loop)
            result = self._client_connected_cb(self._reader, writer)
            if result is not None and iscoroutine(result):
                self._task = _spawn(result)
                self._task.add_done_callback(self._client_done)

    def _client_done(self, task):
        if task.cancelled() or task.exception() is not None:
            if self._transport is not None:
                self._transport.close()
            if not task.cancelled():
                raise task.exception()

    def data_received(self, data):
        if self._reader is not None:
            self._reader.feed_data(data)

    def eof_received(self):
        if self._reader is not None:
            self._reader.feed_eof()
        return not self._over_ssl

    def pause_writing(self):
        assert not self._paused
        self._paused = True

    def resume_writing(self):
        assert self._paused
        self._paused = False
        self._finish_drains(None)

    def _finish_drains(self, exc):
        for waiter in self._draining:
            if not waiter.done():
                if exc is None:
                    waiter.set_result(None)
                else:
                    waiter.set_exception(exc)

    async def _drain_helper(self):
        if self._lost:
            raise ConnectionResetError('Connection lost')
        if self._paused:
            waiter = _new_waiter() if self._loop is None else self._loop.create_future()
            self._draining.append(waiter)
            try:
                await waiter
            finally:
                self._draining.remove(waiter)

    def connection_lost(self, exc):
        self._lost = True
        if self._reader is not None:
            if exc is None:
                self._reader.feed_eof()
            else:
                self._reader.set_exception(exc)
        if not self._closed.done():
            if exc is None:
                self._closed.set_result(None)
            else:
                self._closed.set_exception(exc)
        self._finish_drains(exc)
        self._transport = None
        self._reader = None
        self._task = None

    def _get_close_waiter(self, stream):
        return self._closed


class StreamWriter:
    def __init__(self, transport, protocol, reader, loop):
        assert reader is None or isinstance(reader, StreamReader)
        self._transport = transport
        self._protocol = protocol
        self._reader = reader
        self._loop = loop

    @property
    def transport(self):
        return self._transport

    def write(self, data):
        self._transport.write(data)

    def writelines(self, data):
        self._transport.writelines(data)

    def can_write_eof(self):
        return self._transport.can_write_eof()

    def write_eof(self):
        return self._transport.write_eof()

    def get_extra_info(self, name, default=None):
        return self._transport.get_extra_info(name, default)

    def is_closing(self):
        return self._transport.is_closing()

    def close(self):
        return self._transport.close()

    async def wait_closed(self):
        await self._protocol._get_close_waiter(self)

    async def drain(self):
        if self._reader is not None:
            problem = self._reader.exception()
            if problem is not None:
                raise problem
        if self.is_closing():
            await sleep(0)
        await self._protocol._drain_helper()


FIRST_COMPLETED = 'FIRST_COMPLETED'
FIRST_EXCEPTION = 'FIRST_EXCEPTION'
ALL_COMPLETED = 'ALL_COMPLETED'


async def wait(fs, *, timeout=None, return_when=ALL_COMPLETED):
    if isfuture(fs) or iscoroutine(fs):
        raise TypeError(f"expect a list of futures, not {type(fs).__name__}")
    if not fs:
        raise ValueError("Set of Tasks/Futures is empty.")
    if return_when not in (FIRST_COMPLETED, FIRST_EXCEPTION, ALL_COMPLETED):
        raise ValueError(f"Invalid return_when value: {return_when}")
    tasks = set(fs)
    if any(iscoroutine(task) for task in tasks):
        raise TypeError("Passing coroutines is forbidden, use tasks explicitly.")
    assert tasks, "Set of Futures is empty."
    ready = _new_waiter()
    pending = tasks.copy()

    def wake():
        if not ready.done():
            ready.set_result(None)

    def finished(task):
        pending.discard(task)
        if not pending or return_when == FIRST_COMPLETED:
            wake()
        elif return_when == FIRST_EXCEPTION and not task.cancelled() and task.exception() is not None:
            wake()

    timer = None if timeout is None else _schedule_timer(timeout, wake)
    try:
        for task in tasks:
            task.add_done_callback(finished)
        await ready
    finally:
        if timer is not None:
            timer.cancel()
        for task in tasks:
            task.remove_done_callback(finished)
    # Other tasks can finish after wake() but before this coroutine resumes.
    done = {task for task in tasks if task.done()}
    return done, tasks - done


class _GatheringFuture(Future):
    def __init__(self, loop, children, count, keep):
        super().__init__(loop=loop)
        self._children = children
        self._remaining = count
        self._keep = keep
        self._requested = False
        # Future binds cancel on the instance. Wait for the children to stop
        # before settling this future, even when exceptions are returned.
        self.cancel = self._cancel_children

    def _cancel_children(self, msg=None):
        if self.done():
            return False
        accepted = False
        for child in self._children:
            if child.cancel(msg=msg):
                accepted = True
        if accepted:
            self._requested = True
        return accepted

    def _finished(self, child):
        self._remaining -= 1
        if self.done():
            if not child.cancelled():
                child.exception()
            return
        if not self._keep:
            try:
                error = child.exception()
            except CancelledError as cancelled:
                self.set_exception(cancelled)
                return
            if error is not None:
                self.set_exception(error)
                return
        if self._remaining:
            return
        results = []
        for item in self._children:
            try:
                error = item.exception()
            except CancelledError as cancelled:
                # Tasks propagate the original cancellation when raised, but
                # unlike plain futures they have no stored cancellation message
                # for the fresh exception returned at each result position.
                message = ''
                if not isinstance(item, Future._task_type) and cancelled.args:
                    message = cancelled.args[0]
                results.append(CancelledError(message))
            else:
                results.append(item.result() if error is None else error)
        if self._requested:
            try:
                child.exception()
            except CancelledError as cancelled:
                self.set_exception(cancelled)
            else:
                self.set_exception(CancelledError())
        else:
            self.set_result(results)


async def _wrap_awaitable(value):
    return await value


def gather(*args, return_exceptions=False):
    if Future._get_loop is None:
        return _gather(*args, return_exceptions=return_exceptions)
    loop = args[0].get_loop() if args and isfuture(args[0]) else Future._get_loop()
    if not isinstance(loop, AbstractEventLoop):
        return _gather(*args, return_exceptions=return_exceptions)
    if not args:
        empty = loop.create_future()
        empty.set_result([])
        return empty
    # Register once per distinct input but retain every position in the result.
    unique = {}
    children = []
    for arg in args:
        if arg not in unique:
            unique[arg] = Future._ensure_on_loop(loop, arg)
        children.append(unique[arg])
    outer = _GatheringFuture(loop, children, len(unique), return_exceptions)
    for child in unique.values():
        if child.done():
            outer._finished(child)
        else:
            child.add_done_callback(outer._finished)
    return outer


def shield(arg):
    inner = _ensure_task(arg)
    if inner.done():
        return inner
    outer = Future()

    def finish(task):
        if outer.cancelled():
            if not task.cancelled():
                task.exception()
        elif task.cancelled():
            outer.cancel()
        elif task.exception() is not None:
            outer.set_exception(task.exception())
        else:
            outer.set_result(task.result())

    def detach(done):
        if not inner.done():
            inner.remove_done_callback(finish)

    inner.add_done_callback(finish)
    outer.add_done_callback(detach)
    return outer


class _Completions:
    def __init__(self, tasks, timeout):
        self._remaining = {_ensure_task(task) for task in set(tasks)}
        self._count = len(self._remaining)
        self._queue = Queue()
        self._timer = None
        self._callback = self._complete
        for task in self._remaining:
            task.add_done_callback(self._callback)
        if self._count and timeout is not None:
            self._timer = _schedule_timer(timeout, self._expire)

    def _complete(self, task):
        if task in self._remaining:
            self._remaining.remove(task)
            self._queue.put_nowait(task)
            if not self._remaining and self._timer is not None:
                self._timer.cancel()

    def _expire(self):
        for task in self._remaining:
            task.remove_done_callback(self._callback)
            self._queue.put_nowait(None)
        self._remaining.clear()

    async def _take(self, resolve):
        task = await self._queue.get()
        if task is None:
            raise TimeoutError
        return task.result() if resolve else task

    def __iter__(self):
        return self

    def __next__(self):
        if not self._count:
            raise StopIteration
        self._count -= 1
        return self._take(True)

    def __aiter__(self):
        return self

    async def __anext__(self):
        if not self._count:
            raise StopAsyncIteration
        self._count -= 1
        return await self._take(False)


def as_completed(fs, *, timeout=None):
    if isfuture(fs) or iscoroutine(fs):
        raise TypeError(f"expects an iterable of awaitables, not {type(fs).__name__}")
    return _Completions(fs, timeout)


class QueueEmpty(Exception):
    pass


class QueueFull(Exception):
    pass


class QueueShutDown(Exception):
    pass


class Queue:
    def __init__(self, maxsize=0):
        self._maxsize = maxsize
        self._shutdown = False
        self._items = []
        self._getters = []
        self._putters = []
        self._unfinished = 0
        self._finished = Event()
        self._finished.set()

    @property
    def maxsize(self):
        return self._maxsize

    def qsize(self):
        return len(self._items)

    def empty(self):
        return not self._items

    def full(self):
        return 0 < self._maxsize <= len(self._items)

    # Waits for a place or an item. Somebody who is cancelled after being woken
    # passes the turn on.
    async def _wait(self, waiters, blocked):
        waiter = _new_waiter()
        waiters.append(waiter)
        try:
            await waiter
        except BaseException:
            waiter.cancel()
            if waiter in waiters:
                waiters.remove(waiter)
            if not blocked() and not waiter.cancelled():
                _wake_next(waiters)
            raise

    def _put(self, item):
        self._items.append(item)

    def _get(self):
        return self._items.pop(0)

    def shutdown(self, immediate=False):
        self._shutdown = True
        if immediate:
            # Only queued work is discarded. Consumers still own anything
            # already returned by get(), and join must wait for them.
            while self._items:
                self._get()
                if self._unfinished:
                    self.task_done()
        for waiting in (self._getters, self._putters):
            while waiting:
                _wake_next(waiting)

    async def put(self, item):
        while self.full():
            if self._shutdown:
                raise QueueShutDown
            await self._wait(self._putters, self.full)
        self.put_nowait(item)

    def put_nowait(self, item):
        if self._shutdown:
            raise QueueShutDown
        if self.full():
            raise QueueFull
        self._put(item)
        self._unfinished += 1
        self._finished.clear()
        _wake_next(self._getters)

    async def get(self):
        while self.empty():
            if self._shutdown:
                raise QueueShutDown
            await self._wait(self._getters, self.empty)
        return self.get_nowait()

    def get_nowait(self):
        if self.empty():
            if self._shutdown:
                raise QueueShutDown
            raise QueueEmpty
        item = self._get()
        _wake_next(self._putters)
        return item

    def task_done(self):
        if self._unfinished <= 0:
            raise ValueError("task_done() called too many times")
        self._unfinished -= 1
        if self._unfinished == 0:
            self._finished.set()

    async def join(self):
        if self._unfinished > 0:
            await self._finished.wait()


class LifoQueue(Queue):
    def _get(self):
        return self._items.pop()


class PriorityQueue(Queue):
    def _put(self, item):
        heappush(self._items, item)

    def _get(self):
        return heappop(self._items)


class Timeout:
    def __init__(self, when):
        self._when = when
        self._state = "created"
        self._timer = None
        self._task = None
        self._requests = 0

    def when(self):
        return self._when

    def expired(self):
        return self._state in ("expiring", "expired")

    def reschedule(self, when):
        if self._state != "active":
            if self._state == "created":
                raise RuntimeError("Timeout has not been entered")
            raise RuntimeError(f"Cannot change state of {self._state} Timeout")
        self._when = when
        if self._timer is not None:
            self._timer.cancel()
        self._timer = (
            None if when is None else _schedule_timer(when - monotonic(), self._expire)
        )

    def _expire(self):
        self._task.cancel()
        self._state = "expiring"
        self._timer = None

    async def __aenter__(self):
        if self._state != "created":
            raise RuntimeError("Timeout has already been entered")
        task = _active_task()
        if task is None:
            raise RuntimeError("Timeout should be used inside a task")
        self._state = "active"
        self._task = task
        self._requests = task.cancelling()
        self.reschedule(self._when)
        return self

    async def __aexit__(self, kind, error, trace):
        if self._timer is not None:
            self._timer.cancel()
            self._timer = None
        if self._state == "expiring":
            self._state = "expired"
            # Another request to cancel the task has to go on.
            if self._task.uncancel() <= self._requests and isinstance(
                error, CancelledError
            ):
                raise TimeoutError from error
        elif self._state == "active":
            self._state = "finished"
        return None


def timeout_at(when):
    return Timeout(when)


def timeout(delay):
    loop = Future._running_loop
    if loop is None:
        loop = get_running_loop()
    return Timeout(None if delay is None else loop.time() + delay)


async def wait_for(fut, timeout):
    if timeout is None or timeout > 0:
        async with Timeout(None if timeout is None else monotonic() + timeout):
            return await cancellable(fut)
    if not hasattr(fut, "add_done_callback"):
        fut = _spawn(fut)
    if not fut.done():
        ended = _new_waiter()
        fut.add_done_callback(lambda _: ended.done() or ended.set_result(None))
        fut.cancel()
        await ended
    elif not fut.cancelled():
        return fut.result()
    try:
        return fut.result()
    except CancelledError as error:
        raise TimeoutError from error


class TaskGroup:
    def __init__(self):
        self._entered = False
        self._exiting = False
        self._aborting = False
        self._parent = None
        self._parent_cancelled = False
        self._tasks = []
        self._errors = []
        self._base_error = None
        self._ended = None

    def __repr__(self):
        info = "<TaskGroup"
        if self._tasks:
            info += f" tasks={len(self._tasks)}"
        if self._errors:
            info += f" errors={len(self._errors)}"
        if self._aborting:
            info += " cancelling"
        elif self._entered:
            info += " entered"
        return info + ">"

    async def __aenter__(self):
        if self._entered:
            raise RuntimeError(f"TaskGroup {self!r} has already been entered")
        self._parent = _active_task()
        if self._parent is None:
            raise RuntimeError(f"TaskGroup {self!r} cannot determine the parent task")
        self._entered = True
        return self

    def create_task(self, coro, *, name=None, context=None):
        if not self._entered:
            raise RuntimeError(f"TaskGroup {self!r} has not been entered")
        if self._exiting and not self._tasks:
            raise RuntimeError(f"TaskGroup {self!r} is finished")
        if self._aborting:
            raise RuntimeError(f"TaskGroup {self!r} is shutting down")
        task = _spawn(coro, name=name, context=context)
        self._tasks.append(task)
        task.add_done_callback(self._task_done)
        return task

    def _abort(self):
        self._aborting = True
        for task in list(self._tasks):
            if not task.done():
                task.cancel()

    def _task_done(self, task):
        self._tasks.remove(task)
        if self._ended is not None and not self._tasks and not self._ended.done():
            self._ended.set_result(True)
        if task.cancelled():
            return
        error = task.exception()
        if error is None:
            return
        self._errors.append(error)
        self._keep_base(error)
        # The first error cancels the other tasks, and the code inside the group.
        if (
            not self._parent.done()
            and not self._aborting
            and not self._parent_cancelled
        ):
            self._abort()
            self._parent_cancelled = True
            self._parent.cancel()

    # These end the program, so they leave the group as they are.
    def _keep_base(self, error):
        if self._base_error is None and isinstance(
            error, (SystemExit, KeyboardInterrupt)
        ):
            self._base_error = error

    async def __aexit__(self, kind, error, trace):
        self._exiting = True
        cancelled = error if isinstance(error, CancelledError) else None
        if error is not None:
            self._keep_base(error)
            if not self._aborting:
                self._abort()
        # The parent task can be cancelled several times while it waits.
        while self._tasks:
            if self._ended is None:
                self._ended = _new_waiter()
            try:
                await self._ended
            except CancelledError as request:
                if not self._aborting:
                    cancelled = request
                    self._abort()
            self._ended = None
        if self._base_error is not None:
            raise self._base_error
        if self._parent_cancelled and self._parent.uncancel() == 0:
            cancelled = None
        if cancelled is not None and not self._errors:
            raise cancelled
        if error is not None and not isinstance(error, CancelledError):
            self._errors.append(error)
        if self._errors:
            # Somebody else cancelled the parent too: that request must stay.
            if self._parent.cancelling():
                self._parent.uncancel()
                self._parent.cancel()
            errors, self._errors = self._errors, []
            raise BaseExceptionGroup("unhandled errors in a TaskGroup", errors)
