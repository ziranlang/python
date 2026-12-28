"""POSIX terminal control using the image's descriptor table."""
import os as _os
from _termios_constants import *


class error(Exception):
    pass


def _call(operation, *args):
    try:
        return operation(*args)
    except OSError as exc:
        raise error(exc.errno, exc.strerror) from None


def tcgetattr(fd, /):
    return _call(_os._tcgetattr, fd)


def tcsetattr(fd, when, attributes, /):
    if not isinstance(attributes, list) or len(attributes) != 7:
        raise TypeError('tcsetattr, arg 3: must be 7 element list')
    if not isinstance(attributes[6], list) or len(attributes[6]) != NCCS:
        raise TypeError('tcsetattr: attributes[6] must be 32 element list')
    return _call(_os._tcsetattr, fd, when, attributes)


def tcgetwinsize(fd, /):
    return _call(_os._tcgetwinsize, fd)


def tcsetwinsize(fd, winsize, /):
    if not hasattr(winsize, '__getitem__') or len(winsize) != 2:
        raise TypeError('tcsetwinsize, arg 2: must be a two-item sequence')
    return _call(_os._tcsetwinsize, fd, [winsize[0], winsize[1]])


def tcdrain(fd, /):
    return _call(_os._tcdrain, fd)


def tcflush(fd, queue, /):
    return _call(_os._tcflush, fd, queue)


def tcflow(fd, action, /):
    return _call(_os._tcflow, fd, action)


def tcsendbreak(fd, duration, /):
    return _call(_os._tcsendbreak, fd, duration)
