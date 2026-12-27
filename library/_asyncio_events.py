"""Explicit event loops. Readiness comes from the same selectors as Python I/O.

Keep a batch of ready handles separate from those queued by a running callback.
Timer deadlines are absolute monotonic times. The selector owns the wait and
returns the registrations whose files have become readable or writable.
"""
from asyncio import AbstractEventLoop, AbstractEventLoopPolicy, Handle, TimerHandle
from asyncio import Future, get_running_loop as _task_loop
from heapq import heappop, heappush
from selectors import DefaultSelector, EVENT_READ, EVENT_WRITE
from time import monotonic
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

    def call_soon(self, callback, *args, context=None):
        self._check_callback(callback, 'call_soon')
        handle = Handle(callback, args, self, context)
        self._ready.append(handle)
        return handle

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

    def run_forever(self):
        global _running
        self._check_closed()
        if self.is_running():
            raise RuntimeError('This event loop is already running')
        try:
            get_running_loop()
        except RuntimeError:
            pass
        else:
            raise RuntimeError('Cannot run the event loop while another loop is running')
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

    def close(self):
        if not self.is_closed():
            super().close()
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
