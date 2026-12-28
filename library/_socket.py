"""Socket operations on the shared C99 descriptor table."""

import operator as _operator
import os as _os

error = OSError
timeout = TimeoutError
AF_UNIX = 1
AF_INET = 2
SOCK_STREAM = 1
SOCK_DGRAM = 2
SOCK_SEQPACKET = 5
SOCK_NONBLOCK = _os.O_NONBLOCK
SOCK_CLOEXEC = _os.O_CLOEXEC
SOL_SOCKET = 1
SO_REUSEADDR = 2
SO_TYPE = 3
SO_ERROR = 4
SO_BROADCAST = 6
SO_KEEPALIVE = 9
SO_REUSEPORT = 15
SO_ACCEPTCONN = 30
SO_PROTOCOL = 38
SO_DOMAIN = 39
SHUT_RD = 0
SHUT_WR = 1
SHUT_RDWR = 2
MSG_PEEK = 2
MSG_DONTWAIT = 64
MSG_WAITALL = 256
MSG_NOSIGNAL = 16384
close = _os.close
dup = _os.dup


def _unix_address(address):
    if isinstance(address, str):
        return _os.fsencode(address)
    if isinstance(address, bytes):
        return address
    with memoryview(address) as view:
        if not view.c_contiguous:
            raise BufferError('memoryview: underlying buffer is not C-contiguous')
        return view.tobytes()


class socket:
    def __init__(self, family=-1, type=-1, proto=-1, fileno=None):
        if fileno is None:
            if family == -1:
                family = AF_INET
            if type == -1:
                type = SOCK_STREAM
            if proto == -1:
                proto = 0
            fileno = _os._socket(family, type, proto)
        else:
            if fileno < 0:
                raise ValueError('negative file descriptor')
            domain = _os._getsockopt(fileno, SOL_SOCKET, SO_DOMAIN)
            if family == -1:
                family = domain
            if type == -1:
                type = _os._getsockopt(fileno, SOL_SOCKET, SO_TYPE)
            if proto == -1:
                proto = _os._getsockopt(fileno, SOL_SOCKET, SO_PROTOCOL)
        self._fd = fileno
        self.family = family
        self.type = type & ~(SOCK_NONBLOCK | SOCK_CLOEXEC)
        self.proto = proto
        self._timeout = 0.0 if type & SOCK_NONBLOCK else None

    def fileno(self):
        return self._fd

    def detach(self):
        fd = self._fd
        self._fd = -1
        return fd

    def close(self):
        if self._fd != -1:
            close(self.detach())

    def getblocking(self):
        return self._timeout != 0

    def setblocking(self, flag, /):
        _os.set_blocking(self._fd, flag)
        self._timeout = None if flag else 0.0

    def gettimeout(self):
        return self._timeout

    def bind(self, address, /):
        return _os._bind(self._fd, _unix_address(address))

    def connect(self, address, /):
        return _os._connect(self._fd, _unix_address(address))

    def listen(self, backlog=128, /):
        return _os._listen(self._fd, backlog)

    def _accept(self):
        return _os._accept(self._fd)

    def getsockname(self):
        return _os._getsockname(self._fd)

    def getpeername(self):
        return _os._getpeername(self._fd)

    def shutdown(self, how, /):
        return _os._shutdown(self._fd, how)

    def getsockopt(self, level, optname, /):
        return _os._getsockopt(self._fd, level, optname)

    def setsockopt(self, level, optname, value, /):
        return _os._setsockopt(self._fd, level, optname, value)

    def recv(self, bufsize, flags=0, /):
        if bufsize < 0:
            raise ValueError('negative buffersize in recv')
        if bufsize == 0:
            return b''
        return _os._recv(self._fd, bufsize, flags)

    def recvfrom(self, bufsize, flags=0, /):
        if bufsize < 0:
            raise ValueError('negative buffersize in recvfrom')
        return _os._recvfrom(self._fd, bufsize, flags)

    def recv_into(self, buffer, nbytes=0, flags=0):
        return self._read_into(buffer, nbytes, flags, False)

    def recvfrom_into(self, buffer, nbytes=0, flags=0):
        return self._read_into(buffer, nbytes, flags, True)

    def _read_into(self, buffer, nbytes, flags, addressed):
        method = 'recvfrom_into' if addressed else 'recv_into'
        # Validate the destination before removing data from the socket queue.
        try:
            view = memoryview(buffer)
        except TypeError:
            view = None
        if view is None or view.readonly or not view.c_contiguous:
            if view is not None:
                view.release()
            raise TypeError(method + '() argument 1 must be read-write bytes-like object, not '
                            + type(buffer).__name__)
        with view, view.cast('B') as dest:
            nbytes = _operator.index(nbytes)
            flags = _operator.index(flags)
            if nbytes < 0:
                raise ValueError('negative buffersize in ' + method)
            if nbytes > len(dest):
                if addressed:
                    raise ValueError('nbytes is greater than the length of the buffer')
                raise ValueError('buffer too small for requested bytes')
            if addressed:
                data, sender = self.recvfrom(nbytes or len(dest), flags)
                dest[:len(data)] = data
                return len(data), sender
            if not len(dest):
                return 0
            data = _os._recv(self._fd, nbytes or len(dest), flags)
            dest[:len(data)] = data
            return len(data)

    def send(self, data, flags=0, /):
        return _os._send(self._fd, data, flags)

    def sendto(self, data, /, *args):
        if len(args) == 1:
            flags, address = 0, args[0]
        elif len(args) == 2:
            flags, address = args
        else:
            raise TypeError('sendto() takes 2 or 3 arguments (' + str(len(args) + 1) + ' given)')
        return _os._sendto(self._fd, data, flags, _unix_address(address))

    def sendall(self, data, flags=0, /):
        sent = self.send(data, flags)
        while sent < len(data):
            count = self.send(data[sent:], flags)
            if not count:
                raise BrokenPipeError(32, _os.strerror(32))
            sent += count


SocketType = socket


def _pair(cls, family, type, proto):
    a, b = _os._socketpair(family, type, proto)
    try:
        return cls(family, type, proto, a), cls(family, type, proto, b)
    except BaseException:
        close(a)
        close(b)
        raise


def socketpair(family=AF_UNIX, type=SOCK_STREAM, proto=0):
    return _pair(socket, family, type, proto)
