"""Terminal modes adapted from CPython 3.13.5 Lib/tty.py by Steen Lumholt.

See LICENSE-CPython.txt. The control list is copied before mutation so the
snapshot returned by setraw or setcbreak can restore the original mode.
"""
from termios import *

__all__ = ['cfmakeraw', 'cfmakecbreak', 'setraw', 'setcbreak']
IFLAG, OFLAG, CFLAG, LFLAG, ISPEED, OSPEED, CC = range(7)


def _single_byte(mode):
    mode[CC] = list(mode[CC])
    mode[CC][VMIN] = 1
    mode[CC][VTIME] = 0


def cfmakeraw(mode):
    mode[IFLAG] &= ~(IGNBRK | BRKINT | IGNPAR | PARMRK | INPCK | ISTRIP |
                     INLCR | IGNCR | ICRNL | IXON | IXANY | IXOFF)
    mode[OFLAG] &= ~OPOST
    mode[CFLAG] = (mode[CFLAG] & ~(PARENB | CSIZE)) | CS8
    mode[LFLAG] &= ~(ECHO | ECHOE | ECHOK | ECHONL | ICANON |
                     IEXTEN | ISIG | NOFLSH | TOSTOP)
    _single_byte(mode)


def cfmakecbreak(mode):
    mode[LFLAG] &= ~(ECHO | ICANON)
    _single_byte(mode)


def setraw(fd, when=TCSAFLUSH):
    original = tcgetattr(fd)
    mode = list(original)
    cfmakeraw(mode)
    tcsetattr(fd, when, mode)
    return original


def setcbreak(fd, when=TCSAFLUSH):
    original = tcgetattr(fd)
    mode = list(original)
    cfmakecbreak(mode)
    tcsetattr(fd, when, mode)
    return original
