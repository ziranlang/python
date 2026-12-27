"""Readiness queries for descriptors in the image's shared Linux file table."""

import math as _math
import os as _os
import operator as _operator

error = OSError
POLLIN = 1
POLLPRI = 2
POLLOUT = 4
POLLERR = 8
POLLHUP = 16
POLLNVAL = 32
POLLRDNORM = 64
POLLRDBAND = 128
POLLWRNORM = 256
POLLWRBAND = 512
POLLMSG = 1024
POLLRDHUP = 8192


def _descriptor(value):
    if not isinstance(value, int):
        if not hasattr(value, 'fileno'):
            raise TypeError('argument must be an int, or have a fileno() method.')
        value = value.fileno()
        if not isinstance(value, int):
            raise TypeError('fileno() returned a non-integer')
    if value < 0:
        raise ValueError('file descriptor cannot be a negative integer (' + str(value) + ')')
    return value


def select(rlist, wlist, xlist, timeout=None, /):
    if timeout is not None and not isinstance(timeout, (int, float)):
        raise TypeError('timeout must be a float or None')
    try:
        r, w, x = list(rlist), list(wlist), list(xlist)
    except TypeError:
        raise TypeError('arguments 1-3 must be sequences')
    ready = _os._select([_descriptor(f) for f in r], [_descriptor(f) for f in w],
                        [_descriptor(f) for f in x], timeout)
    return [r[i] for i in ready[0]], [w[i] for i in ready[1]], [x[i] for i in ready[2]]


def _mask(value):
    if not isinstance(value, int):
        raise TypeError('an integer is required')
    if value < 0:
        raise ValueError('value must be positive')
    if value > 65535:
        raise OverflowError('Python int too large for C unsigned short')
    return value


class poll:
    def __init__(self):
        self._events = {}

    def register(self, fd, eventmask=POLLIN | POLLPRI | POLLOUT, /):
        self._events[_descriptor(fd)] = _mask(eventmask)

    def modify(self, fd, eventmask, /):
        number = _descriptor(fd)
        mask = _mask(eventmask)
        if number not in self._events:
            raise FileNotFoundError(2, _os.strerror(2))
        self._events[number] = mask

    def unregister(self, fd, /):
        del self._events[_descriptor(fd)]

    def poll(self, timeout=None, /):
        if timeout is not None:
            if not isinstance(timeout, (int, float)):
                raise TypeError('timeout must be an integer or None')
            timeout = _math.ceil(timeout) if timeout >= 0 else -1
        return _os._poll(list(self._events.items()), timeout)


EPOLL_CLOEXEC = _os.O_CLOEXEC
EPOLLIN = POLLIN
EPOLLPRI = POLLPRI
EPOLLOUT = POLLOUT
EPOLLERR = POLLERR
EPOLLHUP = POLLHUP
EPOLLRDNORM = POLLRDNORM
EPOLLRDBAND = POLLRDBAND
EPOLLWRNORM = POLLWRNORM
EPOLLWRBAND = POLLWRBAND
EPOLLMSG = POLLMSG
EPOLLRDHUP = POLLRDHUP
EPOLLONESHOT = 1 << 30
EPOLLET = 1 << 31


class epoll:
    def __init__(self, sizehint=-1, flags=0):
        sizehint = _operator.index(sizehint)
        flags = _operator.index(flags)
        if sizehint != -1 and sizehint <= 0:
            raise ValueError('negative sizehint')
        if flags & ~EPOLL_CLOEXEC:
            raise OSError('invalid flags')
        self._fd = _os._epoll_create()

    @classmethod
    def fromfd(cls, fd, /):
        obj = object.__new__(cls)
        obj._fd = _operator.index(fd)
        return obj

    @property
    def closed(self):
        return self._fd < 0

    def close(self):
        if not self.closed:
            fd = self._fd
            self._fd = -1
            _os.close(fd)

    def fileno(self):
        if self.closed:
            raise ValueError('I/O operation on closed epoll object')
        return self._fd

    def __enter__(self):
        self.fileno()
        return self

    def __exit__(self, *args):
        self.close()

    def register(self, fd, eventmask=EPOLLIN | EPOLLPRI | EPOLLOUT):
        _os._epoll_ctl(self.fileno(), 1, _descriptor(fd), eventmask)

    def unregister(self, fd):
        _os._epoll_ctl(self.fileno(), 2, _descriptor(fd), 0)

    def modify(self, fd, eventmask):
        _os._epoll_ctl(self.fileno(), 3, _descriptor(fd), eventmask)

    def poll(self, timeout=None, maxevents=-1):
        fd = self.fileno()
        maxevents = _operator.index(maxevents)
        if maxevents == -1:
            maxevents = 1023
        elif maxevents <= 0:
            raise ValueError('maxevents must be greater than 0, got ' + str(maxevents))
        ms = -1 if timeout is None or timeout < 0 else _math.ceil(timeout * 1000)
        return _os._epoll_wait(fd, ms, maxevents)
