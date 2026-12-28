"""Python socket lifetime and descriptor ownership."""

import _socket
import io as _io
import os as _os
from _socket import (AF_INET, AF_UNIX, SOCK_STREAM, SOCK_DGRAM, SOCK_SEQPACKET,
                     SOCK_NONBLOCK, SOCK_CLOEXEC, SOL_SOCKET, SO_REUSEADDR, SO_TYPE, SO_REUSEPORT,
                     SO_ERROR, SO_BROADCAST, SO_KEEPALIVE, SO_ACCEPTCONN, SO_PROTOCOL,
                     SO_DOMAIN, SHUT_RD, SHUT_WR, SHUT_RDWR, MSG_PEEK, MSG_DONTWAIT,
                     MSG_WAITALL, MSG_NOSIGNAL, SocketType, close, dup, error, timeout)


# Socket files share the descriptor until both the socket and the last
# file are closed. Adapted from CPython 3.13.5 Lib/socket.py (PSF).
class SocketIO(_io.RawIOBase):
    def __init__(self, sock, mode):
        if mode not in ('r', 'w', 'rw', 'rb', 'wb', 'rwb'):
            raise ValueError('invalid mode: %r' % mode)
        super().__init__()
        self._sock = sock
        self._mode = mode if 'b' in mode else mode + 'b'
        self._timeout_occurred = False

    def _ensure_open(self):
        if self.closed:
            raise ValueError('I/O operation on closed socket.')

    def readable(self):
        self._ensure_open()
        return 'r' in self._mode

    def writable(self):
        self._ensure_open()
        return 'w' in self._mode

    def seekable(self):
        self._ensure_open()
        return False

    def readinto(self, b):
        if not self.readable():
            raise _io.UnsupportedOperation('File or stream is not readable.')
        if self._timeout_occurred:
            raise OSError('cannot read from timed out object')
        try:
            return self._sock.recv_into(b)
        except TimeoutError:
            self._timeout_occurred = True
            raise
        except BlockingIOError:
            return None

    def write(self, b):
        if not self.writable():
            raise _io.UnsupportedOperation('File or stream is not writable.')
        try:
            return self._sock.send(b)
        except BlockingIOError:
            return None

    def fileno(self):
        self._ensure_open()
        return self._sock.fileno()

    @property
    def name(self):
        return -1 if self.closed else self.fileno()

    @property
    def mode(self):
        return self._mode

    def close(self):
        if not self.closed:
            super().close()
            self._sock._decref_socketios()
            self._sock = None


class socket(_socket.socket):
    def __init__(self, family=-1, type=-1, proto=-1, fileno=None):
        super().__init__(family, type, proto, fileno)
        self._io_refs = 0
        self._closed = False

    def close(self):
        self._closed = True
        if not self._io_refs:
            super().close()

    def detach(self):
        self._closed = True
        return super().detach()

    def _decref_socketios(self):
        if self._io_refs:
            self._io_refs -= 1
        if self._closed:
            self.close()

    def makefile(self, mode='r', buffering=None, *, encoding=None, errors=None, newline=None):
        if not set(mode) <= {'r', 'w', 'b'}:
            raise ValueError('invalid mode %r (only r, w, b allowed)' % (mode,))
        writing = 'w' in mode
        reading = 'r' in mode or not writing
        if buffering is None or buffering < 0:
            buffering = _io.DEFAULT_BUFFER_SIZE
        if buffering == 0 and 'b' not in mode:
            raise ValueError('unbuffered streams must be binary')
        raw = SocketIO(self, ('r' if reading else '') + ('w' if writing else ''))
        self._io_refs += 1
        try:
            if buffering == 0:
                return raw
            if reading and writing:
                stream = _io.BufferedRWPair(raw, raw, buffering)
            elif reading:
                stream = _io.BufferedReader(raw, buffering)
            else:
                stream = _io.BufferedWriter(raw, buffering)
            if 'b' in mode:
                return stream
            text = _io.TextIOWrapper(stream, encoding, errors, newline)
            text.mode = mode
            return text
        except BaseException:
            raw.close()
            raise

    def __enter__(self):
        return self

    def __exit__(self, *args):
        self.close()

    def accept(self):
        fd, address = self._accept()
        try:
            child = socket(self.family, self.type, self.proto, fileno=fd)
        except BaseException:
            close(fd)
            raise
        return child, address

    def get_inheritable(self):
        return _os.get_inheritable(self.fileno())

    def set_inheritable(self, inheritable):
        return _os.set_inheritable(self.fileno(), inheritable)

    def dup(self):
        other = fromfd(self.fileno(), self.family, self.type, self.proto)
        other.setblocking(self.getblocking())
        return other


def fromfd(fd, family, type, proto=0):
    other = dup(fd)
    try:
        return socket(family, type, proto, other)
    except BaseException:
        close(other)
        raise


def socketpair(family=None, type=SOCK_STREAM, proto=0):
    if family is None:
        family = AF_UNIX
    return _socket._pair(socket, family, type, proto)
