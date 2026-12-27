"""Readiness queries for descriptors in the image's shared Linux file table."""

import math as _math
import os as _os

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
