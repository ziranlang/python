"""Private pseudo-terminal pairs."""
import os
import warnings

__all__ = ['openpty']


def openpty():
    return os.openpty()


def master_open():
    warnings.warn('Use pty.openpty() instead.', DeprecationWarning, stacklevel=2)
    master, slave = os.openpty()
    try:
        name = os.ttyname(slave)
    except BaseException:
        os.close(master)
        raise
    finally:
        os.close(slave)
    return master, name


def slave_open(tty_name):
    warnings.warn('Use pty.openpty() instead.', DeprecationWarning, stacklevel=2)
    return os.open(tty_name, os.O_RDWR)
