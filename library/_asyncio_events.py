"""Explicit event loops. Readiness comes from the same selectors as Python I/O.

Keep a batch of ready handles separate from those queued by a running callback.
Timer deadlines are absolute monotonic times. The selector owns the wait and
returns the registrations whose files have become readable or writable.
"""
from asyncio import AbstractEventLoop, AbstractEventLoopPolicy, Handle, TimerHandle
from asyncio import Future, SendfileNotAvailableError, ensure_future, get_running_loop as _task_loop
from heapq import heappop, heappush
from selectors import DefaultSelector, EVENT_READ, EVENT_WRITE
from socket import SOCK_STREAM, socketpair
from time import monotonic
import os
import sys
import warnings


_running = None
_policy = None


def get_running_loop():
    if _running is not None:
        return _running
    return _task_loop()


class BaseEventLoop(AbstractEventLoop):
    def __init__(self):
        self._closed = False
        self._stopping = False
        self._ready = []
        self._scheduled = []
        self._sequence = 0
        self._debug = False
        self._task_factory = None
        self._exception_handler = None

    def create_future(self):
        return Future(loop=self)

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
        return _running is self

    def is_closed(self):
        return self._closed

    def _check_closed(self):
        if self._closed:
            raise RuntimeError('Event loop is closed')

    def close(self):
        if self.is_running():
            raise RuntimeError('Cannot close a running event loop')
        self._closed = True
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
        now = self.time()
        while self._scheduled and self._scheduled[0][0] <= now:
            self._ready.append(heappop(self._scheduled)[2])
        batch = self._ready
        self._ready = []
        for handle in batch:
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
        global _running
        self._check_running()
        _running = self
        try:
            while True:
                self._run_once()
                if self._stopping:
                    break
        finally:
            _running = None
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

    def _watch(self, fd, event, callback, args):
        self._check_closed()
        handle = Handle(callback, args, self)
        try:
            key = self._selector.get_key(fd)
        except KeyError:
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
        try:
            key = self._selector.get_key(fd)
        except KeyError:
            return False
        if not key.events & event:
            return False
        handles = key.data.copy()
        handle = handles.pop(event)
        if handles:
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
            for event in (EVENT_READ, EVENT_WRITE):
                if mask & event and event in key.data:
                    self._ready.append(key.data[event])


EventLoop = SelectorEventLoop


class DefaultEventLoopPolicy(AbstractEventLoopPolicy):
    def __init__(self):
        self._loop = None
        self._assigned = False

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


Future._get_loop = get_event_loop
