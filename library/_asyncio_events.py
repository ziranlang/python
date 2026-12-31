"""Explicit event loops. Readiness comes from the same selectors as Python I/O.

Keep a batch of ready handles separate from those queued by a running callback.
Timer deadlines are absolute monotonic times. The selector owns the wait and
returns the registrations whose files have become readable or writable.
"""
from asyncio import AbstractChildWatcher, AbstractEventLoop, AbstractEventLoopPolicy, Handle, TimerHandle
from asyncio import Future, SendfileNotAvailableError, get_running_loop as _task_loop
from asyncio import current_task as _current, all_tasks as _all, create_task as _create
from asyncio import ensure_future as _ensure, iscoroutine, isfuture
from contextvars import copy_context
from asyncio import AbstractServer, BaseTransport, BufferedProtocol, CancelledError, sleep
from asyncio import InvalidStateError, gather, StreamReader, StreamReaderProtocol, StreamWriter
from asyncio import DatagramTransport, ReadTransport, Transport, WriteTransport
from collections import deque
from heapq import heappop, heappush
from selectors import DefaultSelector, EVENT_READ, EVENT_WRITE
from socket import (AF_UNIX, SHUT_WR, SOCK_DGRAM, SOCK_STREAM, SOL_SOCKET, SO_BROADCAST,
                    SO_REUSEPORT, socket, socketpair)
from time import monotonic
from errno import EADDRINUSE
import os
import stat
import sys
import warnings


_policy = None


def get_running_loop():
    if Future._running_loop is not None:
        return Future._running_loop
    return _task_loop()


async def run(main, *, debug=None, loop_factory=None):
    with Runner(debug=debug, loop_factory=loop_factory) as runner:
        return runner.run(main)


async def open_connection(host=None, port=None, *, limit=65536, **kwargs):
    loop = get_running_loop()
    reader = StreamReader(limit=limit, loop=loop)
    protocol = StreamReaderProtocol(reader, loop=loop)
    transport, _ = await loop.create_connection(lambda: protocol, host, port, **kwargs)
    return reader, StreamWriter(transport, protocol, reader, loop)


async def open_unix_connection(path=None, *, limit=65536, **kwargs):
    loop = get_running_loop()
    reader = StreamReader(limit=limit, loop=loop)
    protocol = StreamReaderProtocol(reader, loop=loop)
    transport, _ = await loop.create_unix_connection(lambda: protocol, path, **kwargs)
    return reader, StreamWriter(transport, protocol, reader, loop)


def _stream_factory(loop, callback, limit):
    def protocol():
        reader = StreamReader(limit=limit, loop=loop)
        return StreamReaderProtocol(reader, callback, loop=loop)
    return protocol


async def start_server(client_connected_cb, host=None, port=None, *, limit=65536, **kwargs):
    loop = get_running_loop()
    factory = _stream_factory(loop, client_connected_cb, limit)
    return await loop.create_server(factory, host, port, **kwargs)


async def start_unix_server(client_connected_cb, path=None, *, limit=65536, **kwargs):
    loop = get_running_loop()
    factory = _stream_factory(loop, client_connected_cb, limit)
    return await loop.create_unix_server(factory, path, **kwargs)


_next_task = 0


def current_task(loop=None):
    if loop is None:
        loop = get_running_loop()
    if isinstance(loop, BaseEventLoop):
        return loop._current
    return _current(loop)


def all_tasks(loop=None):
    if loop is None:
        loop = get_running_loop()
    if isinstance(loop, BaseEventLoop):
        return set(loop._tasks)
    return _all(loop)


def create_task(coro, *, name=None, context=None):
    if Future._running_loop is None:
        return _create(coro, name=name, context=context)
    return Future._running_loop.create_task(coro, name=name, context=context)


def ensure_future(coro_or_future, *, loop=None):
    if loop is None:
        if isfuture(coro_or_future):
            return coro_or_future
        if not iscoroutine(coro_or_future) and not hasattr(coro_or_future, '__await__'):
            raise TypeError('An asyncio.Future, a coroutine or an awaitable is required')
        loop = get_event_loop()
    if isinstance(loop, BaseEventLoop):
        return Future._ensure_on_loop(loop, coro_or_future)
    return _ensure(coro_or_future, loop=loop)


def wrap_future(future, *, loop=None):
    if isfuture(future):
        return future
    # A submitted Future has already loaded its package. Keep selectors
    # independent of executor and logging code when no executor is used.
    import concurrent
    futures = getattr(concurrent, 'futures', None)
    if futures is None or not isinstance(future, futures.Future):
        raise AssertionError(f'concurrent.futures.Future is expected, got {future!r}')
    if loop is None:
        loop = get_event_loop()
    target = loop.create_future()

    def check_cancel(done):
        if done.cancelled():
            future.cancel()

    def transfer(source):
        if target.cancelled():
            return
        if source.cancelled():
            target.cancel()
            return
        error = source.exception()
        if error is None:
            target.set_result(source.result())
        else:
            if type(error) is futures.CancelledError:
                error = CancelledError(*error.args).with_traceback(error.__traceback__)
            elif type(error) is futures.InvalidStateError:
                error = InvalidStateError(*error.args).with_traceback(error.__traceback__)
            target.set_exception(error)

    def completed(source):
        # Even an already finished submission must cross the loop's ready queue.
        if not loop.is_closed():
            loop.call_soon_threadsafe(transfer, source)

    target.add_done_callback(check_cancel)
    future.add_done_callback(completed)
    return target


class Task(Future):
    def __init__(self, coro, *, loop=None, name=None, context=None, eager_start=False):
        global _next_task
        if not iscoroutine(coro):
            raise TypeError('a coroutine was expected, got ' + repr(coro))
        if loop is None:
            loop = get_event_loop()
        if not isinstance(loop, BaseEventLoop):
            if loop is not _task_loop():
                raise TypeError('invalid event loop')
            if eager_start:
                raise NotImplementedError('eager start requires an explicit loop')
            self._start_task(loop, coro, name, context)
            return
        self._init_loop(loop, coro)
        self._coro = coro
        self._context = copy_context() if context is None else context
        if name is None:
            _next_task += 1
            name = 'Task-' + str(_next_task)
        self.set_name(name)
        self._requests = 0
        self._cancel_error = None
        self._waiting = None
        # Future installs bound operations on each instance. Only the driver
        # can resolve a Task, and cancellation must first enter the coroutine.
        self._resolve = self.set_result
        self._reject = self.set_exception
        self._cancel = self.cancel
        self.set_result = self._no_result
        self.set_exception = self._no_exception
        self.cancel = self._request_cancel
        if eager_start and loop.is_running():
            # The first step can start more tasks before returning to its
            # caller. Keep each parent visible again after its child yields.
            loop._tasks.add(self)
            try:
                self._context.run(self._step)
            except BaseException:
                loop._tasks.discard(self)
                raise
            finally:
                if self.done():
                    self._coro = None
        else:
            loop.call_soon(self._step, context=self._context)
            loop._tasks.add(self)

    def _no_result(self, value):
        raise RuntimeError('Task does not support set_result operation')

    def _no_exception(self, error):
        raise RuntimeError('Task does not support set_exception operation')

    def get_coro(self):
        return self._coro

    def get_context(self):
        return self._context

    def get_name(self):
        return self._name

    def set_name(self, name):
        self._name = str(name)

    def cancelling(self):
        return self._requests

    def uncancel(self):
        if self._requests:
            self._requests -= 1
            if not self._requests:
                self._cancel_error = None
        return self._requests

    def _request_cancel(self, msg=None):
        if self.done():
            return False
        self._requests += 1
        if self._waiting is None or not self._waiting.cancel(msg):
            self._cancel_error = CancelledError() if msg is None else CancelledError(msg)
        return True

    def _wake(self, future):
        self._waiting = None
        try:
            future.result()
        except BaseException as error:
            self._step(error)
        else:
            self._step()

    def _step(self, error=None):
        loop = self.get_loop()
        if self._cancel_error is not None:
            error = self._cancel_error
            self._cancel_error = None
        previous = loop._current
        loop._current = self
        try:
            if error is None:
                waiting = self._coro.send(None)
            else:
                waiting = self._coro.throw(error)
        except StopIteration as stop:
            if self._cancel_error is None:
                self._resolve(stop.value)
            else:
                self._cancel(*self._cancel_error.args)
        except CancelledError as cancelled:
            self._cancel(*cancelled.args)
        except BaseException as failure:
            self._reject(failure)
            if isinstance(failure, (KeyboardInterrupt, SystemExit)):
                raise
        else:
            if waiting is None:
                loop.call_soon(self._step, context=self._context)
            elif isfuture(waiting) and waiting.get_loop() is loop and waiting is not self:
                self._waiting = waiting
                waiting.add_done_callback(self._wake, context=self._context)
                if self._cancel_error is not None and waiting.cancel(*self._cancel_error.args):
                    self._cancel_error = None
            else:
                failure = RuntimeError('Task got bad yield: ' + repr(waiting))
                loop.call_soon(self._step, failure, context=self._context)
        finally:
            loop._current = previous
            if self.done():
                loop._tasks.discard(self)


def create_eager_task_factory(custom_task_constructor):
    def factory(loop, coro, *, name=None, context=None):
        return custom_task_constructor(coro, loop=loop, name=name,
                                       context=context, eager_start=True)
    return factory


eager_task_factory = create_eager_task_factory(Task)


class BaseEventLoop(AbstractEventLoop):
    def __init__(self):
        self._closed = False
        self._stopping = False
        self._ready = deque()
        self._scheduled = []
        self._sequence = 0
        self._debug = False
        self._tasks = set()
        self._asyncgens = set()
        self._asyncgens_shutdown_called = False
        self._executor_shutdown_called = False
        self._current = None
        self._task_factory = None
        self._exception_handler = None

    def create_task(self, coro, *, name=None, context=None, **kwargs):
        self._check_closed()
        if self._task_factory is None:
            return Task(coro, loop=self, name=name, context=context, **kwargs)
        if context is not None:
            kwargs['context'] = context
        task = self._task_factory(self, coro, **kwargs)
        task.set_name(name)
        return task

    def create_future(self):
        return Future(loop=self)

    def _track_asyncgen(self, generator):
        if self._asyncgens_shutdown_called:
            warnings.warn(f'asynchronous generator {generator!r} was scheduled after '
                          'loop.shutdown_asyncgens() call', ResourceWarning)
        self._asyncgens.add(generator)

    def _forget_asyncgen(self, generator):
        self._asyncgens.discard(generator)

    async def shutdown_asyncgens(self):
        self._asyncgens_shutdown_called = True
        if not self._asyncgens:
            return None
        closing = list(self._asyncgens)
        self._asyncgens.clear()
        results = await gather(*[gen.aclose() for gen in closing], return_exceptions=True)
        for result, gen in zip(results, closing):
            if isinstance(result, Exception):
                self.call_exception_handler({
                    'message': f'an error occurred during closing of asynchronous generator {gen!r}',
                    'exception': result, 'asyncgen': gen})
        return None

    async def shutdown_default_executor(self, timeout=None):
        # Only application-owned executors can be submitted to this loop.
        self._executor_shutdown_called = True
        return None

    def run_in_executor(self, executor, func, *args):
        self._check_closed()
        if self._debug:
            self._check_callback(func, 'run_in_executor')
        if executor is None:
            if self._executor_shutdown_called:
                raise RuntimeError('Executor shutdown has been called')
            raise NotImplementedError('the default executor requires worker threads')
        return wrap_future(executor.submit(func, *args), loop=self)

    async def create_server(self, protocol_factory, host=None, port=None, *, family=0,
                            flags=1, sock=None, backlog=100, ssl=None, reuse_address=None,
                            reuse_port=None, keep_alive=None, ssl_handshake_timeout=None,
                            ssl_shutdown_timeout=None, start_serving=True):
        _check_server_options(ssl, ssl_handshake_timeout, ssl_shutdown_timeout)
        if host is not None or port is not None:
            if sock is not None:
                raise ValueError('host/port and sock can not be specified at the same time')
            raise NotImplementedError('Internet sockets are unavailable')
        if sock is None:
            raise ValueError('Neither host/port nor sock were specified')
        if sock.type != SOCK_STREAM:
            raise ValueError('A Stream Socket was expected, got ' + repr(sock))
        return await self._server(sock, protocol_factory, backlog, start_serving)

    async def _server(self, sock, factory, backlog, start):
        sock.setblocking(False)
        server = Server(self, [sock], factory, None, backlog, None)
        if start:
            await server.start_serving()
        return server

    async def create_connection(self, protocol_factory, host=None, port=None, *, ssl=None,
                                family=0, proto=0, flags=0, sock=None, local_addr=None,
                                server_hostname=None, ssl_handshake_timeout=None,
                                ssl_shutdown_timeout=None, happy_eyeballs_delay=None,
                                interleave=None, all_errors=False):
        if ssl and server_hostname is None and not host:
            raise ValueError('You must set server_hostname when using ssl without a host')
        _check_stream_options(ssl, server_hostname, ssl_handshake_timeout, ssl_shutdown_timeout)
        if host is not None or port is not None:
            if sock is not None:
                raise ValueError('host/port and sock can not be specified at the same time')
            raise NotImplementedError('Internet sockets are unavailable')
        if sock is None:
            raise ValueError('host and port was not specified and no sock specified')
        return await self._connect_stream(protocol_factory, sock)

    async def connect_accepted_socket(self, protocol_factory, sock, *, ssl=None,
                                      ssl_handshake_timeout=None, ssl_shutdown_timeout=None):
        if sock.type != SOCK_STREAM:
            raise ValueError('A Stream Socket was expected, got ' + repr(sock))
        _check_stream_options(ssl, None, ssl_handshake_timeout, ssl_shutdown_timeout)
        return await self._connect_stream(protocol_factory, sock)

    def _connect_stream(self, factory, sock):
        # The public coroutine owns setup. Only the connection waiter needs
        # a suspended frame, including its close-on-failure handler.
        if sock.type != SOCK_STREAM:
            raise ValueError('A Stream Socket was expected, got ' + repr(sock))
        sock.setblocking(False)
        protocol = factory()
        waiter = self.create_future()
        transport = self._make_socket_transport(sock, protocol, waiter)
        return self._connected_transport(transport, protocol, waiter)

    def _make_socket_transport(self, sock, protocol, waiter=None, *, extra=None, server=None):
        raise NotImplementedError()

    async def create_datagram_endpoint(self, protocol_factory, local_addr=None, remote_addr=None, *,
                                       family=0, proto=0, flags=0, reuse_port=None,
                                       allow_broadcast=None, sock=None):
        supplied = sock is not None
        if supplied:
            if sock.type == SOCK_STREAM:
                raise ValueError('A datagram socket was expected, got ' + repr(sock))
            options = (('local_addr', local_addr), ('remote_addr', remote_addr),
                       ('family', family), ('proto', proto), ('flags', flags),
                       ('reuse_port', reuse_port), ('allow_broadcast', allow_broadcast))
            problems = [key + '=' + str(value) for key, value in options if value]
            if problems:
                raise ValueError('socket modifier keyword arguments can not be used '
                                 'when sock is specified. (' + ', '.join(problems) + ')')
            sock.setblocking(False)
            remote_addr = None
        else:
            if not (local_addr or remote_addr or family):
                raise ValueError('unexpected address family')
            for address in (local_addr, remote_addr):
                if address is None:
                    continue
                if family == AF_UNIX:
                    if not isinstance(address, str):
                        raise TypeError('string is expected')
                elif not isinstance(address, tuple) or len(address) != 2:
                    raise TypeError('2-tuple is expected')
            sock = socket(family, SOCK_DGRAM, proto)
            try:
                if reuse_port:
                    # Linux exposes SO_REUSEPORT but Unix datagram sockets reject it.
                    try:
                        sock.setsockopt(SOL_SOCKET, SO_REUSEPORT, 1)
                    except OSError:
                        raise ValueError('reuse_port not supported by socket module, '
                                         'SO_REUSEPORT defined but not implemented.')
                if allow_broadcast:
                    sock.setsockopt(SOL_SOCKET, SO_BROADCAST, 1)
                sock.setblocking(False)
                if local_addr:
                    sock.bind(local_addr)
                if remote_addr and not allow_broadcast:
                    await self.sock_connect(sock, remote_addr)
            except BaseException:
                sock.close()
                raise
        try:
            protocol = protocol_factory()
            waiter = self.create_future()
            transport = self._make_datagram_transport(sock, protocol, remote_addr, waiter)
        except BaseException:
            if not supplied:
                sock.close()
            raise
        return await self._connected_transport(transport, protocol, waiter)

    def _make_datagram_transport(self, sock, protocol, address=None, waiter=None, extra=None):
        raise NotImplementedError()

    async def connect_read_pipe(self, protocol_factory, pipe):
        return await self._connect_pipe(protocol_factory, pipe, self._make_read_pipe_transport)

    async def connect_write_pipe(self, protocol_factory, pipe):
        return await self._connect_pipe(protocol_factory, pipe, self._make_write_pipe_transport)

    def _make_read_pipe_transport(self, pipe, protocol, waiter=None, extra=None):
        raise NotImplementedError()

    def _make_write_pipe_transport(self, pipe, protocol, waiter=None, extra=None):
        raise NotImplementedError()

    async def _connect_pipe(self, factory, pipe, make_transport):
        protocol = factory()
        waiter = self.create_future()
        transport = make_transport(pipe, protocol, waiter)
        return await self._connected_transport(transport, protocol, waiter)

    async def _connected_transport(self, transport, protocol, waiter):
        try:
            await waiter
        except BaseException:
            transport.close()
            raise
        return transport, protocol

    async def sendfile(self, transport, file, offset=0, count=None, *, fallback=True):
        if transport.is_closing():
            raise RuntimeError('Transport is closing')
        if not isinstance(transport, _Stream):
            raise RuntimeError('sendfile is not supported for transport ' + repr(transport))
        return await transport._sendfile(self, file, offset, count)

    async def sock_sendfile(self, sock, file, offset=0, count=None, *, fallback=True):
        if self._debug and sock.gettimeout() != 0:
            raise ValueError('the socket must be non-blocking')
        if 'b' not in getattr(file, 'mode', 'b'):
            raise ValueError('file should be opened in binary mode')
        if sock.type != SOCK_STREAM:
            raise ValueError('only SOCK_STREAM type sockets are supported')
        if count is not None:
            if not isinstance(count, int):
                raise TypeError('count must be a positive integer (got ' + repr(count) + ')')
            if count <= 0:
                raise ValueError('count must be a positive integer (got ' + repr(count) + ')')
        if not isinstance(offset, int):
            raise TypeError('offset must be a non-negative integer (got ' + repr(offset) + ')')
        if offset < 0:
            raise ValueError('offset must be a non-negative integer (got ' + repr(offset) + ')')
        return await self._send_file(sock, file, offset, count)

    async def _send_file(self, sock, file, offset, count):
        raise SendfileNotAvailableError('syscall sendfile is not available for socket '
                                        + repr(sock) + ' and file ' + repr(file) + ' combination')

    def is_running(self):
        return Future._running_loop is self

    def is_closed(self):
        return self._closed

    def _check_closed(self):
        if self._closed:
            raise RuntimeError('Event loop is closed')

    def close(self):
        if self.is_running():
            raise RuntimeError('Cannot close a running event loop')
        self._closed = True
        self._asyncgens.clear()
        self._ready.clear()
        self._scheduled.clear()

    def time(self):
        return monotonic()

    def stop(self):
        self._stopping = True

    def get_debug(self):
        return self._debug

    def set_debug(self, enabled):
        self._debug = enabled

    def get_task_factory(self):
        return self._task_factory

    def set_task_factory(self, factory):
        if factory is not None and not callable(factory):
            raise TypeError('task factory must be a callable or None')
        self._task_factory = factory

    def get_exception_handler(self):
        return self._exception_handler

    def set_exception_handler(self, handler):
        if handler is not None and not callable(handler):
            raise TypeError('A callable object or None is expected, got ' + repr(handler))
        self._exception_handler = handler

    def default_exception_handler(self, context):
        print(context.get('message') or 'Unhandled exception in event loop', file=sys.stderr)
        for name in sorted(context):
            if name not in ('message', 'exception'):
                print(name + ': ' + repr(context[name]), file=sys.stderr)
        error = context.get('exception')
        if error is not None:
            print(type(error).__name__ + ': ' + str(error), file=sys.stderr)

    def call_exception_handler(self, context):
        if self._exception_handler is None:
            self.default_exception_handler(context)
        else:
            self._exception_handler(self, context)

    def _check_callback(self, callback, method):
        self._check_closed()
        if self._debug and not callable(callback):
            raise TypeError('a callable object was expected by ' + method + '(), got ' + repr(callback))

    def _enqueue(self, method, callback, args, context):
        self._check_callback(callback, method)
        handle = Handle(callback, args, self, context)
        self._ready.append(handle)
        return handle

    def call_soon(self, callback, *args, context=None):
        return self._enqueue('call_soon', callback, args, context)

    def call_soon_threadsafe(self, callback, *args, context=None):
        handle = self._enqueue('call_soon_threadsafe', callback, args, context)
        self._write_to_self()
        return handle

    def _write_to_self(self):
        raise NotImplementedError()

    def call_later(self, delay, callback, *args, context=None):
        if delay is None:
            raise TypeError('delay must not be None')
        return self.call_at(self.time() + delay, callback, *args, context=context)

    def call_at(self, when, callback, *args, context=None):
        if when is None:
            raise TypeError('when cannot be None')
        self._check_callback(callback, 'call_at')
        handle = TimerHandle(when, callback, args, self, context)
        self._sequence += 1
        heappush(self._scheduled, (when, self._sequence, handle))
        return handle

    def _timer_handle_cancelled(self, handle):
        # Discard a cancelled head before computing the next wait. Interior
        # timers stay in the heap until earlier deadlines are processed.
        while self._scheduled and (self._scheduled[0][2] is handle or self._scheduled[0][2].cancelled()):
            heappop(self._scheduled)

    def _run_once(self):
        while self._scheduled and self._scheduled[0][2].cancelled():
            heappop(self._scheduled)
        timeout = None
        if self._stopping or self._ready:
            timeout = 0
        elif self._scheduled:
            timeout = max(0, self._scheduled[0][0] - self.time())
        self._process_events(self._selector.select(timeout))
        if self._scheduled:
            now = self.time()
            while self._scheduled and self._scheduled[0][0] <= now:
                self._ready.append(heappop(self._scheduled)[2])
        # Freeze the batch size, leaving pending handles ahead of new work
        # if a callback interrupts the loop and the caller restarts it.
        for _ in range(len(self._ready)):
            handle = self._ready.popleft()
            if not handle.cancelled():
                try:
                    handle._run()
                except (SystemExit, KeyboardInterrupt):
                    raise
                except BaseException as error:
                    self.call_exception_handler({'message': 'Exception in callback ' + repr(handle._callback),
                                                 'exception': error, 'handle': handle})

    def _check_running(self):
        self._check_closed()
        if self.is_running():
            raise RuntimeError('This event loop is already running')
        try:
            get_running_loop()
        except RuntimeError:
            pass
        else:
            raise RuntimeError('Cannot run the event loop while another loop is running')

    def run_until_complete(self, future):
        self._check_running()
        future = ensure_future(future, loop=self)

        def stop_on_completion(done):
            # The task already interrupted run_forever. Its queued completion
            # must not stop the next invocation of the loop.
            if not done.cancelled() and isinstance(done.exception(), (KeyboardInterrupt, SystemExit)):
                return
            self.stop()

        # Even a completed Future schedules its callback for the next batch.
        # Remove the registration if another callback stops the loop early.
        future.add_done_callback(stop_on_completion)
        try:
            self.run_forever()
        finally:
            future.remove_done_callback(stop_on_completion)
        if not future.done():
            raise RuntimeError('Event loop stopped before Future completed.')
        return future.result()

    def run_forever(self):
        self._check_running()
        Future._running_loop = self
        try:
            while True:
                self._run_once()
                if self._stopping:
                    break
        finally:
            Future._running_loop = None
            self._stopping = False


class SelectorEventLoop(BaseEventLoop):
    def __init__(self, selector=None):
        super().__init__()
        self._selector = DefaultSelector() if selector is None else selector
        # Register before the first select, even if no user files are ready.
        # The byte signals readiness. The Handle in _ready owns the work.
        self._ssock = self._csock = None
        try:
            self._ssock, self._csock = socketpair()
            self._ssock.setblocking(False)
            self._csock.setblocking(False)
            self._watch(self._ssock.fileno(), EVENT_READ, self._read_from_self, ())
        except BaseException:
            if self._ssock is not None:
                self._ssock.close()
                self._csock.close()
            self._selector.close()
            raise

    async def create_unix_server(self, protocol_factory, path=None, *, sock=None, backlog=100,
                                 ssl=None, ssl_handshake_timeout=None, ssl_shutdown_timeout=None,
                                 start_serving=True, cleanup_socket=True):
        _check_server_options(ssl, ssl_handshake_timeout, ssl_shutdown_timeout)
        if path is None:
            if sock is None:
                raise ValueError('path was not specified, and no sock specified')
            if sock.family != AF_UNIX or sock.type != SOCK_STREAM:
                raise ValueError('A UNIX Domain Stream Socket was expected, got ' + repr(sock))
            return await self._server(sock, protocol_factory, backlog, start_serving)
        if sock is not None:
            raise ValueError('path and sock can not be specified at the same time')
        # Abstract names disappear with the listener and have no filesystem entry.
        path = os.fspath(path)
        sock = socket(AF_UNIX, SOCK_STREAM)
        try:
            try:
                sock.bind(path)
            except OSError as error:
                if error.errno == EADDRINUSE:
                    raise OSError(EADDRINUSE, 'Address ' + repr(path) + ' is already in use') from None
                raise
            return await self._server(sock, protocol_factory, backlog, start_serving)
        except BaseException:
            sock.close()
            raise

    def _start_serving(self, server, sock):
        self.add_reader(sock.fileno(), server._accept, sock)

    def _stop_serving(self, sock):
        self.remove_reader(sock.fileno())
        sock.close()

    async def create_unix_connection(self, protocol_factory, path=None, *, ssl=None,
                                     sock=None, server_hostname=None, ssl_handshake_timeout=None,
                                     ssl_shutdown_timeout=None):
        if ssl and server_hostname is None:
            raise ValueError('you have to pass server_hostname when using ssl')
        _check_stream_options(ssl, server_hostname, ssl_handshake_timeout, ssl_shutdown_timeout)
        if path is None:
            if sock is None:
                raise ValueError('no path and sock were specified')
            if sock.family != AF_UNIX or sock.type != SOCK_STREAM:
                raise ValueError('A UNIX Domain Stream Socket was expected, got ' + repr(sock))
            return await self._connect_stream(protocol_factory, sock)
        if sock is not None:
            raise ValueError('path and sock can not be specified at the same time')
        address = os.fspath(path)
        sock = socket(AF_UNIX, SOCK_STREAM)
        try:
            sock.setblocking(False)
            await self.sock_connect(sock, address)
            return await self._connect_stream(protocol_factory, sock)
        except BaseException:
            sock.close()
            raise

    def _make_socket_transport(self, sock, protocol, waiter=None, *, extra=None, server=None):
        return _Stream(self, sock, protocol, waiter, extra, server)

    def _make_datagram_transport(self, sock, protocol, address=None, waiter=None, extra=None):
        return _Datagrams(self, sock, protocol, address, waiter, extra)

    def _make_read_pipe_transport(self, pipe, protocol, waiter=None, extra=None):
        return _ReadPipe(self, pipe, protocol, waiter, extra)

    def _make_write_pipe_transport(self, pipe, protocol, waiter=None, extra=None):
        return _WritePipe(self, pipe, protocol, waiter, extra)

    def _write_to_self(self):
        writer = self._csock
        if writer is not None:
            try:
                writer.send(b'\x00')
            except BlockingIOError:
                # A full socket is already readable by the selector.
                pass
            except OSError:
                if not self.is_closed():
                    raise

    def _read_from_self(self):
        while True:
            try:
                if not self._ssock.recv(4096):
                    break
            except InterruptedError:
                continue
            except BlockingIOError:
                break

    def close(self):
        if not self.is_closed():
            super().close()
            try:
                self._selector.unregister(self._ssock.fileno())
            finally:
                self._ssock.close()
                self._csock.close()
                self._ssock = self._csock = None
                self._selector.close()
                self._selector = None

    def _watch_key(self, fd):
        # New registrations are common. Avoid constructing a KeyError for
        # each one, retaining selector validation for other file objects.
        selector = self._selector
        if type(selector) is DefaultSelector and type(fd) is int and fd >= 0 and selector._mapping is not None:
            return selector._keys.get(fd)
        try:
            return selector.get_key(fd)
        except KeyError:
            return None

    def _watch(self, fd, event, callback, args):
        self._check_closed()
        handle = Handle(callback, args, self)
        key = self._watch_key(fd)
        if key is None:
            self._selector.register(fd, event, {event: handle})
        else:
            handles = key.data.copy()
            prior = handles.get(event)
            handles[event] = handle
            self._selector.modify(fd, key.events | event, handles)
            if prior is not None:
                prior.cancel()
        return handle

    def _check_socket(self, sock):
        if self._debug and sock.gettimeout() != 0:
            raise ValueError('the socket must be non-blocking')

    async def _wait_socket(self, sock, event, attempt):
        fd = sock.fileno()
        future = self.create_future()

        def ready():
            if future.done():
                return
            try:
                attempt(future)
            except (BlockingIOError, InterruptedError):
                return
            except (SystemExit, KeyboardInterrupt):
                raise
            except BaseException as error:
                future.set_exception(error)

        handle = self._watch(fd, event, ready, ())
        try:
            return await future
        finally:
            # A replacement registration cancels its predecessor. Its waiter
            # must not unregister the new owner of this file descriptor.
            if not handle.cancelled():
                self._remove(fd, event)

    async def _socket_io(self, sock, event, operation, *args):
        self._check_socket(sock)
        try:
            return operation(*args)
        except (BlockingIOError, InterruptedError):
            pass

        def retry(future):
            future.set_result(operation(*args))

        return await self._wait_socket(sock, event, retry)

    async def sock_recv(self, sock, n):
        return await self._socket_io(sock, EVENT_READ, sock.recv, n)

    async def sock_recv_into(self, sock, buf):
        return await self._socket_io(sock, EVENT_READ, sock.recv_into, buf)

    async def sock_recvfrom(self, sock, bufsize):
        return await self._socket_io(sock, EVENT_READ, sock.recvfrom, bufsize)

    async def sock_recvfrom_into(self, sock, buf, nbytes=0):
        self._check_socket(sock)
        return await self._socket_io(sock, EVENT_READ, sock.recvfrom_into, buf, nbytes or len(buf))

    async def sock_sendto(self, sock, data, address):
        return await self._socket_io(sock, EVENT_WRITE, sock.sendto, data, address)

    async def sock_accept(self, sock):
        child, peer = await self._socket_io(sock, EVENT_READ, sock.accept)
        try:
            child.setblocking(False)
        except BaseException:
            child.close()
            raise
        return child, peer

    async def sock_connect(self, sock, address):
        # The image's Unix connect is synchronous. A full accept queue
        # requires retrying the connection once the listener has room.
        return await self._socket_io(sock, EVENT_WRITE, sock.connect, address)

    async def sock_sendall(self, sock, data):
        self._check_socket(sock)
        try:
            sent = sock.send(data)
        except (BlockingIOError, InterruptedError):
            sent = 0
        with memoryview(data) as source, source.cast('B') as view:
            if sent == len(view):
                return

            def send(future):
                nonlocal sent
                with view[sent:] as remaining:
                    sent += sock.send(remaining)
                if sent == len(view):
                    future.set_result(None)

            await self._wait_socket(sock, EVENT_WRITE, send)

    async def _send_file(self, sock, file, offset, count):
        try:
            source = file.fileno()
            size = os.fstat(source).st_size
        except (AttributeError, OSError):
            raise SendfileNotAvailableError('not a regular file')
        block = size if count is None else count
        if not block:
            return 0
        target = sock.fileno()
        sent = 0

        def transfer():
            nonlocal sent
            remaining = block if count is None else count - sent
            if not remaining:
                return True
            try:
                written = os.sendfile(target, source, offset + sent, min(remaining, 0x7ffff000))
            except (BlockingIOError, InterruptedError):
                return False
            except OSError:
                if sent:
                    raise
                raise SendfileNotAvailableError('os.sendfile call failed')
            sent += written
            return written == 0

        def writable(future):
            if transfer():
                future.set_result(sent)

        try:
            if transfer():
                return sent
            return await self._wait_socket(sock, EVENT_WRITE, writable)
        finally:
            # Explicit offsets leave the shared file position unchanged. Publish
            # only the bytes that reached the socket, even on cancellation.
            if sent:
                os.lseek(source, offset + sent, os.SEEK_SET)

    def _remove(self, fd, event):
        if self.is_closed():
            return False
        key = self._watch_key(fd)
        if key is None or not key.events & event:
            return False
        handle = key.data[event]
        if key.events != event:
            handles = key.data.copy()
            del handles[event]
            self._selector.modify(fd, key.events & ~event, handles)
        else:
            self._selector.unregister(fd)
        handle.cancel()
        return True

    def add_reader(self, fd, callback, *args):
        self._watch(fd, EVENT_READ, callback, args)

    def add_writer(self, fd, callback, *args):
        self._watch(fd, EVENT_WRITE, callback, args)

    def remove_reader(self, fd):
        return self._remove(fd, EVENT_READ)

    def remove_writer(self, fd):
        return self._remove(fd, EVENT_WRITE)

    def _process_events(self, events):
        for key, mask in events:
            handles = key.data
            if mask & EVENT_READ and EVENT_READ in handles:
                self._ready.append(handles[EVENT_READ])
            if mask & EVENT_WRITE and EVENT_WRITE in handles:
                self._ready.append(handles[EVENT_WRITE])


EventLoop = SelectorEventLoop


class PidfdChildWatcher(AbstractChildWatcher):
    """Each child belongs to the running loop that registered its descriptor."""

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc_value, exc_traceback):
        pass

    def is_active(self):
        return True

    def attach_loop(self, loop):
        pass

    def close(self):
        pass

    def remove_child_handler(self, pid):
        # The pidfd watcher keeps registrations until the child exits.
        return True

    def add_child_handler(self, pid, callback, *args):
        loop = get_running_loop()
        fd = os.pidfd_open(pid)
        try:
            loop.add_reader(fd, self._exited, loop, fd, pid, callback, args)
        except BaseException:
            os.close(fd)
            raise

    def _exited(self, loop, fd, pid, callback, args):
        try:
            loop.remove_reader(fd)
            try:
                _, status = os.waitpid(pid, 0)
            except ChildProcessError:
                # A different waiter consumed the status before this callback.
                code = 255
            else:
                code = os.waitstatus_to_exitcode(status)
        finally:
            os.close(fd)
        callback(pid, code, *args)


class DefaultEventLoopPolicy(AbstractEventLoopPolicy):
    def __init__(self):
        self._loop = None
        self._assigned = False
        self._watcher = None

    def new_event_loop(self):
        return SelectorEventLoop()

    def get_event_loop(self):
        if not self._assigned:
            # SDK library frames have no user position. The first visible
            # frame is the caller outside asyncio, even via get_event_loop.
            warnings.warn('There is no current event loop', DeprecationWarning)
            self.set_event_loop(self.new_event_loop())
        if self._loop is None:
            raise RuntimeError("There is no current event loop in thread 'MainThread'.")
        return self._loop

    def set_event_loop(self, loop):
        self._assigned = True
        if loop is not None and not isinstance(loop, AbstractEventLoop):
            raise TypeError("loop must be an instance of AbstractEventLoop or None, not '" + type(loop).__name__ + "'")
        self._loop = loop
        if self._watcher is not None:
            self._watcher.attach_loop(loop)

    def get_child_watcher(self):
        if self._watcher is None:
            self._watcher = PidfdChildWatcher()
        warnings.warn("'get_child_watcher' is deprecated as of Python 3.12 and will be "
                      "removed in Python 3.14.", DeprecationWarning)
        return self._watcher

    def set_child_watcher(self, watcher):
        assert watcher is None or isinstance(watcher, AbstractChildWatcher)
        if self._watcher is not None:
            self._watcher.close()
        self._watcher = watcher
        warnings.warn("'set_child_watcher' is deprecated as of Python 3.12 and will be "
                      "removed in Python 3.14.", DeprecationWarning)


def get_child_watcher():
    return get_event_loop_policy().get_child_watcher()


def set_child_watcher(watcher):
    return get_event_loop_policy().set_child_watcher(watcher)


def get_event_loop_policy():
    global _policy
    if _policy is None:
        _policy = DefaultEventLoopPolicy()
    return _policy


def set_event_loop_policy(policy):
    global _policy
    if policy is not None and not isinstance(policy, AbstractEventLoopPolicy):
        raise TypeError("policy must be an instance of AbstractEventLoopPolicy or None, not '" + type(policy).__name__ + "'")
    _policy = policy


def new_event_loop():
    return get_event_loop_policy().new_event_loop()


def get_event_loop():
    try:
        return get_running_loop()
    except RuntimeError:
        pass
    return get_event_loop_policy().get_event_loop()


def set_event_loop(loop):
    get_event_loop_policy().set_event_loop(loop)


class Runner:
    """Run several coroutines on one loop with a shared default context."""

    def __init__(self, *, debug=None, loop_factory=None):
        self._debug = debug
        self._factory = loop_factory
        self._loop = None
        self._closed = False

    def __enter__(self):
        self.get_loop()
        return self

    def __exit__(self, exc_type, exc, tb):
        self.close()

    def get_loop(self):
        if self._closed:
            raise RuntimeError('Runner is closed')
        if self._loop is None:
            if self._factory is None:
                loop = new_event_loop()
                set_event_loop(loop)
            else:
                loop = self._factory()
            if self._debug is not None:
                loop.set_debug(self._debug)
            self._context = copy_context()
            self._loop = loop
        return self._loop

    def run(self, coro, *, context=None):
        if not iscoroutine(coro):
            raise ValueError('a coroutine was expected, got ' + repr(coro))
        try:
            get_running_loop()
        except RuntimeError:
            pass
        else:
            raise RuntimeError('Runner.run() cannot be called from a running event loop')
        loop = self.get_loop()
        if context is None:
            context = self._context
        return loop.run_until_complete(loop.create_task(coro, context=context))

    def close(self):
        loop = self._loop
        if loop is None:
            return
        try:
            _cancel_tasks(loop)
            loop.run_until_complete(loop.shutdown_asyncgens())
            loop.run_until_complete(loop.shutdown_default_executor(300))
        finally:
            if self._factory is None:
                set_event_loop(None)
            loop.close()
            self._loop = None
            self._closed = True


def _cancel_tasks(loop):
    tasks = all_tasks(loop)
    if not tasks:
        return
    # Request every cancellation before resuming any task. Cleanup can await
    # another task in the same group, including one that suppresses cancellation.
    for task in tasks:
        task.cancel()
    loop.run_until_complete(gather(*tasks, return_exceptions=True))
    for task in tasks:
        if not task.cancelled():
            error = task.exception()
            if error is not None:
                loop.call_exception_handler({
                    'message': 'unhandled exception during asyncio.run() shutdown',
                    'exception': error, 'task': task})


Future._get_loop = get_event_loop
Future._task_type = Task


class _SelectorTransport(BaseTransport):
    def _start(self, loop, resource, protocol, waiter, watch=True):
        self._loop = loop
        self.set_protocol(protocol)
        self._io = resource
        self._fd = resource.fileno()
        self._closing = False
        self._finished = False
        self._paused = False
        loop.call_soon(protocol.connection_made, self)
        if watch:
            loop.call_soon(self._watch_read)
        if waiter is not None:
            loop.call_soon(self._connected, waiter)

    def _connected(self, waiter):
        if not waiter.cancelled():
            waiter.set_result(None)

    def _watch_read(self):
        if not self._closing and not self._paused:
            self._loop.add_reader(self._fd, self._read_ready)

    def get_protocol(self):
        return self._protocol

    def set_protocol(self, protocol):
        self._protocol = protocol

    def is_closing(self):
        return self._closing

    def _finish(self, error=None):
        if not self._finished:
            self._finished = self._closing = True
            self._loop.remove_reader(self._fd)
            self._loop.call_soon(self._lost, error)

    def _lost(self, error):
        try:
            self._protocol.connection_lost(error)
        finally:
            self._io.close()
            self._protocol = self._loop = None


class _Pipe(_SelectorTransport):
    def __init__(self, loop, pipe, protocol, waiter, extra):
        fd = pipe.fileno()
        mode = os.fstat(fd).st_mode
        if not (stat.S_ISFIFO(mode) or stat.S_ISSOCK(mode) or stat.S_ISCHR(mode)):
            raise ValueError(self._invalid)
        os.set_blocking(fd, False)
        self._extra = {} if extra is None else extra
        self._extra['pipe'] = pipe
        watch = not stat.S_ISCHR(mode) or isinstance(self, ReadTransport)
        self._start(loop, pipe, protocol, waiter, watch)


class _ReadControl:
    def is_reading(self):
        return not self._closing and not self._paused

    def pause_reading(self):
        if self.is_reading():
            self._paused = True
            self._loop.remove_reader(self._fd)

    def resume_reading(self):
        if self._paused and not self._closing:
            self._paused = False
            self._watch_read()


class _ReadPipe(_ReadControl, _Pipe, ReadTransport):
    _invalid = 'Pipe transport is for pipes/sockets only.'

    def _read_ready(self):
        try:
            data = os.read(self._fd, 256 * 1024)
        except (BlockingIOError, InterruptedError):
            return
        except OSError as error:
            self._finish(error)
            return
        if data:
            self._protocol.data_received(data)
        else:
            self._loop.call_soon(self._protocol.eof_received)
            self._finish()

    def close(self):
        self._finish()


_DEFAULT_HIGH_WATER = 65536


class _FlowControl:
    def _init_limits(self):
        self._blocked = False
        # A newly constructed transport has no buffered data.
        self._low = _DEFAULT_HIGH_WATER // 4
        self._high = _DEFAULT_HIGH_WATER

    def get_write_buffer_limits(self):
        return self._low, self._high

    def set_write_buffer_limits(self, high=None, low=None):
        if high is None:
            high = _DEFAULT_HIGH_WATER if low is None else 4 * low
        if low is None:
            low = high // 4
        if not high >= low >= 0:
            raise ValueError('high (' + repr(high) + ') must be >= low (' + repr(low) + ') must be >= 0')
        self._low, self._high = low, high
        self._check_pressure()

    def _check_pressure(self):
        if not self._blocked and self.get_write_buffer_size() > self._high:
            self._blocked = True
            method = 'pause_writing'
        elif self._blocked and self.get_write_buffer_size() <= self._low:
            self._blocked = False
            method = 'resume_writing'
        else:
            return
        try:
            getattr(self._protocol, method)()
        except (SystemExit, KeyboardInterrupt):
            raise
        except BaseException as error:
            self._loop.call_exception_handler({'message': 'protocol.' + method + '() failed',
                                               'exception': error, 'protocol': self._protocol, 'transport': self})


class _WritePipe(_FlowControl, _Pipe, WriteTransport):
    _invalid = 'Pipe transport is only for pipes, sockets and character devices'

    def __init__(self, loop, pipe, protocol, waiter, extra):
        super().__init__(loop, pipe, protocol, waiter, extra)
        self._pending = bytearray()
        self._init_limits()

    def get_write_buffer_size(self):
        return len(self._pending)

    def _read_ready(self):
        # A readable write end signals a closed peer.
        self._discard(BrokenPipeError() if self._pending else None)

    def _discard(self, error):
        if self._pending:
            self._loop.remove_writer(self._fd)
            self._pending.clear()
        self._finish(error)

    def write(self, data):
        assert isinstance(data, (bytes, bytearray, memoryview)), repr(data)
        if self._closing or not data:
            return
        if not self._pending:
            try:
                sent = os.write(self._fd, data)
            except (BlockingIOError, InterruptedError):
                sent = 0
            except OSError as error:
                self._finish(error)
                return
            with memoryview(data) as source, source.cast('B') as view:
                if sent == len(view):
                    return
                self._pending.extend(view[sent:])
            self._loop.add_writer(self._fd, self._flush)
        else:
            self._pending.extend(bytes(data))
        self._check_pressure()

    def _flush(self):
        try:
            n = os.write(self._fd, self._pending)
        except (BlockingIOError, InterruptedError):
            return
        except OSError as error:
            self._discard(error)
            return
        del self._pending[:n]
        if not self._pending:
            self._loop.remove_writer(self._fd)
        self._check_pressure()
        if self._closing and not self._pending:
            self._finish()

    def can_write_eof(self):
        return True

    def write_eof(self):
        self._closing = True
        if not self._pending:
            self._finish()

    def close(self):
        self.write_eof()

    def abort(self):
        self._discard(None)


class _TransportSocket:
    """Keep socket ownership and nonblocking mode with the transport."""
    def __init__(self, sock):
        self.family, self.type, self.proto = sock.family, sock.type, sock.proto
        self.fileno = sock.fileno
        self.dup = sock.dup
        self.get_inheritable = sock.get_inheritable
        self.getsockname = sock.getsockname
        self.getpeername = sock.getpeername
        self.getsockopt = sock.getsockopt
        self.setsockopt = sock.setsockopt
        self.shutdown = sock.shutdown

    def gettimeout(self):
        return 0

    def setblocking(self, flag):
        if flag:
            raise ValueError('setblocking(): transport sockets cannot be blocking')

    def settimeout(self, value):
        if value != 0:
            raise ValueError('settimeout(): only 0 timeout is allowed on transport sockets')


def _check_server_options(ssl, handshake, shutdown):
    if isinstance(ssl, bool):
        raise TypeError('ssl argument must be an SSLContext or None')
    _check_stream_options(ssl, None, handshake, shutdown)


class Server(AbstractServer):
    def __init__(self, loop, sockets, protocol_factory, ssl_context, backlog,
                 ssl_handshake_timeout, ssl_shutdown_timeout=None):
        _check_server_options(ssl_context, ssl_handshake_timeout, ssl_shutdown_timeout)
        self._loop = loop
        self._sockets = sockets
        self._factory = protocol_factory
        self._backlog = backlog
        self._serving = False
        self._forever = None
        self._clients = set()
        self._waiters = []

    def get_loop(self):
        return self._loop

    def is_serving(self):
        return self._serving

    @property
    def sockets(self):
        if self._sockets is None:
            return ()
        return tuple(_TransportSocket(sock) for sock in self._sockets)

    def _start(self):
        if self._sockets is None:
            raise RuntimeError('server is closed')
        if not self._serving:
            self._serving = True
            for sock in self._sockets:
                sock.listen(self._backlog)
                self._loop._start_serving(self, sock)

    async def start_serving(self):
        self._start()
        await sleep(0)

    async def serve_forever(self):
        if self._forever is not None:
            raise RuntimeError('server is already being awaited on serve_forever()')
        self._start()
        self._forever = self._loop.create_future()
        try:
            await self._forever
        except CancelledError:
            self.close()
            await self.wait_closed()
            raise
        finally:
            self._forever = None

    def _accept(self, sock):
        # Bound one readiness callback so other ready descriptors get a turn.
        for _ in range(self._backlog):
            if not self._serving:
                return
            try:
                client, address = sock.accept()
            except (BlockingIOError, InterruptedError, ConnectionAbortedError):
                return
            try:
                client.setblocking(False)
                protocol = self._factory()
                transport = self._loop._make_socket_transport(client, protocol, server=self,
                                                              extra={'peername': address})
                self._clients.add(transport)
            except BaseException:
                client.close()
                raise

    def close(self):
        if self._sockets is None:
            return
        sockets = self._sockets
        self._sockets = None
        for sock in sockets:
            self._loop._stop_serving(sock)
        self._serving = False
        if self._forever is not None and not self._forever.done():
            self._forever.cancel()
        self._wake_closed()

    def close_clients(self):
        for client in self._clients.copy():
            client.close()

    def abort_clients(self):
        for client in self._clients.copy():
            client.abort()

    def _detach(self, client):
        self._clients.discard(client)
        self._wake_closed()

    def _wake_closed(self):
        if self._sockets is None and not self._clients:
            for waiter in self._waiters:
                if not waiter.done():
                    waiter.set_result(None)
            self._waiters.clear()

    async def wait_closed(self):
        if self._sockets is not None or self._clients:
            waiter = self._loop.create_future()
            self._waiters.append(waiter)
            try:
                await waiter
            finally:
                if waiter in self._waiters:
                    self._waiters.remove(waiter)


def _check_stream_options(ssl, hostname, handshake, shutdown):
    if ssl:
        raise NotImplementedError('TLS transports are unavailable')
    if hostname is not None:
        raise ValueError('server_hostname is only meaningful with ssl')
    if handshake is not None:
        raise ValueError('ssl_handshake_timeout is only meaningful with ssl')
    if shutdown is not None:
        raise ValueError('ssl_shutdown_timeout is only meaningful with ssl')


class _SocketTransport(_FlowControl, _SelectorTransport):
    def _socket_info(self, sock, extra):
        self._extra = {} if extra is None else extra
        self._extra['socket'] = _TransportSocket(sock)
        self._extra['sockname'] = sock.getsockname()
        if 'peername' not in self._extra:
            try:
                self._extra['peername'] = sock.getpeername()
            except OSError:
                self._extra['peername'] = None


class _Stream(_ReadControl, _SocketTransport, Transport):
    def __init__(self, loop, sock, protocol, waiter, extra, server):
        self._server = server
        self._socket_info(sock, extra)
        self._empty_waiter = None
        self._eof = False
        self._queue = None
        self._size = 0
        self._init_limits()
        self._start(loop, sock, protocol, waiter)

    def set_protocol(self, protocol):
        self._buffered = isinstance(protocol, BufferedProtocol)
        self._protocol = protocol

    def _lost(self, error):
        try:
            super()._lost(error)
        finally:
            if self._server is not None:
                self._server._detach(self)
                self._server = None
            if self._empty_waiter is not None:
                self._empty_waiter.set_exception(ConnectionError('Connection is closed by peer'))

    def _read_ready(self):
        if not self.is_reading():
            return
        protocol = self._protocol
        buffered = self._buffered
        try:
            if buffered:
                buffer = protocol.get_buffer(-1)
                if not len(buffer):
                    raise RuntimeError('get_buffer() returned an empty buffer')
            try:
                data = self._io.recv_into(buffer) if buffered else self._io.recv(256 * 1024)
            except (BlockingIOError, InterruptedError):
                return
            if not data:
                if protocol.eof_received():
                    self._loop.remove_reader(self._fd)
                else:
                    self.close()
            elif buffered:
                protocol.buffer_updated(data)
            else:
                protocol.data_received(data)
        except (SystemExit, KeyboardInterrupt):
            raise
        except BaseException as error:
            self._discard(error)

    def get_write_buffer_size(self):
        return self._size

    async def _sendfile(self, loop, file, offset, count):
        if self._empty_waiter is not None:
            raise RuntimeError('Empty waiter is already set')
        reading = self.is_reading()
        if reading:
            self.pause_reading()
        self._empty_waiter = loop.create_future()
        # CPython enters the transfer's cleanup scope only after the queue
        # drains. Cancellation during the drain leaves the transport paused.
        if self._queue:
            await self._empty_waiter
        else:
            self._empty_waiter.set_result(None)
        try:
            return await loop.sock_sendfile(self._io, file, offset, count, fallback=False)
        finally:
            self._empty_waiter = None
            if reading:
                self.resume_reading()

    def write(self, data):
        immutable = type(data) is bytes
        if not immutable and not isinstance(data, (bytes, bytearray, memoryview)):
            raise TypeError('data argument must be a bytes-like object, not ' + repr(type(data).__name__))
        if self._eof:
            raise RuntimeError('Cannot call write() after write_eof()')
        if self._empty_waiter is not None:
            raise RuntimeError('unable to write; sendfile is in progress')
        if self._closing or not data:
            return
        # Immutable bytes can go straight to the socket. Queue only what the
        # socket could not accept, preserving earlier writes and byte offsets.
        view = data if immutable else memoryview(data).cast('B')
        if not self._queue:
            try:
                sent = self._io.send(view)
            except (BlockingIOError, InterruptedError):
                sent = 0
            except OSError as error:
                self._discard(error)
                return
            if sent == len(view):
                return
            if sent:
                view = view[sent:]
            if self._queue is None:
                self._queue = deque()
            self._loop.add_writer(self._fd, self._flush)
        self._queue.append(view)
        self._size += len(view)
        self._check_pressure()

    def writelines(self, list_of_data):
        if self._eof:
            raise RuntimeError('Cannot call writelines() after write_eof()')
        if self._empty_waiter is not None:
            raise RuntimeError('unable to writelines; sendfile is in progress')
        self.write(b''.join(list_of_data))

    def _flush(self):
        while self._queue:
            view = self._queue[0]
            try:
                sent = self._io.send(view)
            except (BlockingIOError, InterruptedError):
                break
            except OSError as error:
                self._discard(error)
                if self._empty_waiter is not None:
                    self._empty_waiter.set_exception(error)
                return
            self._size -= sent
            self._queue.popleft()
            if sent < len(view):
                self._queue.appendleft(view[sent:])
                break
        self._check_pressure()
        if not self._queue and not self._finished:
            self._loop.remove_writer(self._fd)
            if self._empty_waiter is not None:
                self._empty_waiter.set_result(None)
            if self._closing:
                self._finish()
            elif self._eof:
                self._io.shutdown(SHUT_WR)

    def can_write_eof(self):
        return True

    def write_eof(self):
        if not self._closing and not self._eof:
            self._eof = True
            if not self._queue:
                self._io.shutdown(SHUT_WR)

    def close(self):
        if not self._closing:
            self._closing = True
            self._loop.remove_reader(self._fd)
            if not self._queue:
                self._finish()

    def _discard(self, error):
        if self._queue:
            self._loop.remove_writer(self._fd)
            self._queue.clear()
            self._size = 0
        self._finish(error)

    def abort(self):
        self._discard(None)


class _Datagrams(_SocketTransport, DatagramTransport):
    def __init__(self, loop, sock, protocol, address, waiter, extra):
        self._socket_info(sock, extra)
        self._address = address
        self._packets = deque()
        self._size = 0
        self._init_limits()
        self._start(loop, sock, protocol, waiter)

    def get_write_buffer_size(self):
        return self._size

    def _read_ready(self):
        try:
            data, peer = self._io.recvfrom(256 * 1024)
        except (BlockingIOError, InterruptedError):
            return
        except OSError as error:
            self._protocol.error_received(error)
        else:
            self._protocol.datagram_received(data, peer)

    def _send(self, data, addr):
        try:
            if self._extra['peername']:
                self._io.send(data)
            else:
                self._io.sendto(data, addr)
        except (BlockingIOError, InterruptedError):
            return False
        except OSError as error:
            self._protocol.error_received(error)
        return True

    def sendto(self, data, addr=None):
        if not isinstance(data, (bytes, bytearray, memoryview)):
            raise TypeError('data argument must be a bytes-like object, not ' + repr(type(data).__name__))
        if self._address:
            if addr is not None and addr != self._address:
                raise ValueError('Invalid address: must be None or ' + str(self._address))
            addr = self._address
        if self._closing:
            return
        if not self._packets:
            if self._send(data, addr):
                return
            self._loop.add_writer(self._fd, self._flush)
        packet = bytes(data)
        self._packets.append((packet, addr))
        self._size += len(packet) + 8
        self._check_pressure()

    def _flush(self):
        while self._packets:
            data, addr = self._packets[0]
            if not self._send(data, addr):
                break
            if self._finished:
                return
            self._packets.popleft()
            self._size -= len(data) + 8
        self._check_pressure()
        if not self._packets:
            self._loop.remove_writer(self._fd)
            if self._closing:
                self._finish()

    def close(self):
        if not self._closing:
            self._closing = True
            self._loop.remove_reader(self._fd)
            if not self._packets:
                self._finish()

    def abort(self):
        if self._packets:
            self._loop.remove_writer(self._fd)
            self._packets.clear()
            self._size = 0
        self._finish()
