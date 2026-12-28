"""Python socket lifetime and descriptor ownership."""

import _socket
import os as _os
from _socket import (AF_INET, AF_UNIX, SOCK_STREAM, SOCK_DGRAM, SOCK_SEQPACKET,
                     SOCK_NONBLOCK, SOCK_CLOEXEC, SOL_SOCKET, SO_REUSEADDR, SO_TYPE, SO_REUSEPORT,
                     SO_ERROR, SO_BROADCAST, SO_KEEPALIVE, SO_ACCEPTCONN, SO_PROTOCOL,
                     SO_DOMAIN, SHUT_RD, SHUT_WR, SHUT_RDWR, MSG_PEEK, MSG_DONTWAIT,
                     MSG_WAITALL, MSG_NOSIGNAL, SocketType, close, dup, error, timeout)


class socket(_socket.socket):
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
