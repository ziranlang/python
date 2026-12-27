"""Map readiness events back to the registered Python objects and user data."""

from abc import ABC, abstractmethod
from collections import namedtuple
import math
import select

EVENT_READ = 1
EVENT_WRITE = 2
SelectorKey = namedtuple('SelectorKey', 'fileobj fd events data')


def _number(obj):
    if isinstance(obj, int):
        fd = obj
    else:
        try:
            fd = int(obj.fileno())
        except (AttributeError, TypeError, ValueError):
            raise ValueError('Invalid file object: ' + repr(obj))
    if fd < 0:
        raise ValueError('Invalid file descriptor: ' + str(fd))
    return fd


class _KeyMap:
    def __init__(self, selector):
        self._selector = selector

    def __len__(self):
        return len(self._selector._keys)

    def __iter__(self):
        return iter(self._selector._keys)

    def __getitem__(self, obj):
        return self._selector.get_key(obj)

    def get(self, obj, default=None):
        try:
            return self[obj]
        except KeyError:
            return default

    def keys(self):
        return self._selector._keys.keys()

    def items(self):
        return self._selector._keys.items()

    def values(self):
        return self._selector._keys.values()


class BaseSelector(ABC):
    @abstractmethod
    def register(self, fileobj, events, data=None):
        raise NotImplementedError

    @abstractmethod
    def unregister(self, fileobj):
        raise NotImplementedError

    @abstractmethod
    def select(self, timeout=None):
        raise NotImplementedError

    @abstractmethod
    def get_map(self):
        raise NotImplementedError

    def close(self):
        pass

    def modify(self, fileobj, events, data=None):
        self.unregister(fileobj)
        return self.register(fileobj, events, data)

    def get_key(self, fileobj):
        mapping = self.get_map()
        if mapping is None:
            raise RuntimeError('Selector is closed')
        return mapping[fileobj]

    def __enter__(self):
        return self

    def __exit__(self, *args):
        self.close()


class _BaseSelector(BaseSelector):
    def __init__(self):
        self._keys = {}
        self._mapping = _KeyMap(self)

    def get_map(self):
        return self._mapping

    def _lookup(self, obj):
        try:
            return _number(obj)
        except ValueError:
            # A closed stream may still need to be unregistered.
            for key in self._keys.values():
                if key.fileobj is obj:
                    return key.fd
            raise

    def get_key(self, fileobj):
        if self._mapping is None:
            raise RuntimeError('Selector is closed')
        fd = self._lookup(fileobj)
        if fd not in self._keys:
            raise KeyError(str(fileobj) + ' is not registered')
        return self._keys[fd]

    def register(self, fileobj, events, data=None):
        if not events or events & ~(EVENT_READ | EVENT_WRITE):
            raise ValueError('Invalid events: ' + str(events))
        fd = _number(fileobj)
        if fd in self._keys:
            raise KeyError(str(fileobj) + ' (FD ' + str(fd) + ') is already registered')
        key = SelectorKey(fileobj, fd, events, data)
        self._register(key)
        self._keys[fd] = key
        return key

    def unregister(self, fileobj):
        key = self.get_key(fileobj)
        del self._keys[key.fd]
        try:
            self._unregister(key)
        except OSError:
            # A descriptor closed by its owner has already left the kernel set.
            pass
        return key

    def modify(self, fileobj, events, data=None):
        key = self.get_key(fileobj)
        if key.events != events:
            self.unregister(fileobj)
            return self.register(fileobj, events, data)
        if key.data != data:
            key = SelectorKey(key.fileobj, key.fd, events, data)
            self._keys[key.fd] = key
        return key

    def close(self):
        self._keys.clear()
        self._mapping = None


class SelectSelector(_BaseSelector):
    def __init__(self):
        super().__init__()
        self._readers = set()
        self._writers = set()

    def _register(self, key):
        if key.events & EVENT_READ:
            self._readers.add(key.fd)
        if key.events & EVENT_WRITE:
            self._writers.add(key.fd)

    def _unregister(self, key):
        self._readers.discard(key.fd)
        self._writers.discard(key.fd)

    def select(self, timeout=None):
        if timeout is not None and timeout < 0:
            timeout = 0
        r, w, x = select.select(self._readers, self._writers, [], timeout)
        ready = []
        for fd in set(r + w):
            events = (EVENT_READ if fd in r else 0) | (EVENT_WRITE if fd in w else 0)
            ready.append((self._keys[fd], events))
        return ready

    def close(self):
        self._readers.clear()
        self._writers.clear()
        super().close()


class _PollSelector(_BaseSelector):
    def _mask(self, events):
        mask = 0
        if events & EVENT_READ:
            mask |= self._read
        if events & EVENT_WRITE:
            mask |= self._write
        return mask

    def _register(self, key):
        self._queue.register(key.fd, self._mask(key.events))

    def modify(self, fileobj, events, data=None):
        key = self.get_key(fileobj)
        if key.events != events:
            try:
                self._queue.modify(key.fd, self._mask(events))
            except Exception:
                del self._keys[key.fd]
                raise
        if key.events != events or key.data != data:
            key = SelectorKey(key.fileobj, key.fd, events, data)
            self._keys[key.fd] = key
        return key

    def _unregister(self, key):
        self._queue.unregister(key.fd)

    def select(self, timeout=None):
        ready = []
        for fd, mask in self._wait(timeout):
            if fd in self._keys:
                key = self._keys[fd]
                # Error and hangup events wake either kind of waiter.
                events = 0
                if mask & ~self._write:
                    events |= EVENT_READ
                if mask & ~self._read:
                    events |= EVENT_WRITE
                ready.append((key, key.events & events))
        return ready


class PollSelector(_PollSelector):
    def __init__(self):
        super().__init__()
        self._queue = select.poll()
        self._read = select.POLLIN
        self._write = select.POLLOUT

    def _wait(self, timeout):
        ms = None if timeout is None else math.ceil(max(0, timeout) * 1000)
        return self._queue.poll(ms)


class EpollSelector(_PollSelector):
    def __init__(self):
        super().__init__()
        self._queue = select.epoll()
        self._read = select.EPOLLIN
        self._write = select.EPOLLOUT

    def fileno(self):
        return self._queue.fileno()

    def _wait(self, timeout):
        seconds = None if timeout is None else max(0, timeout)
        return self._queue.poll(seconds, max(len(self._keys), 1))

    def close(self):
        self._queue.close()
        super().close()


DefaultSelector = EpollSelector
