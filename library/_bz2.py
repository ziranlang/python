"""Incremental bzip2 streams."""
from operator import index as _index
from _bz_core import writer as _writer, reader as _reader


def _byteslike(data):
    if isinstance(data, bytes):
        return data
    try:
        view = memoryview(data)
    except TypeError:
        raise TypeError("a bytes-like object is required, not '" + type(data).__name__ + "'") from None
    if not view.c_contiguous:
        raise BufferError('memoryview: underlying buffer is not C-contiguous')
    return view.tobytes()


def _level(value):
    level = _index(value)
    if level < -2147483648 or level > 2147483647:
        raise OverflowError('Python int too large to convert to C int')
    if level < 1 or level > 9:
        raise ValueError('compresslevel must be between 1 and 9')
    return level


class BZ2Compressor:
    def __init__(self, compresslevel=9, /):
        self._feed = _writer(_level(compresslevel))

    def compress(self, data, /):
        if self._feed is None:
            raise ValueError('Compressor has been flushed')
        return self._feed(_byteslike(data), False)

    def flush(self):
        if self._feed is None:
            raise ValueError('Repeated call to flush()')
        tail = self._feed(b'', True)
        self._feed = None
        return tail


class BZ2Decompressor:
    def __init__(self):
        self._step = _reader()
        self._encoded = b''
        self._decoded = b''
        self._needs_input = True
        self._eof = False
        self._unused = b''

    @property
    def needs_input(self):
        return self._needs_input

    @property
    def eof(self):
        return self._eof

    @property
    def unused_data(self):
        return self._unused

    def decompress(self, data, max_length=-1):
        if self._eof:
            raise EOFError('End of stream already reached')
        remaining = _index(max_length)
        if remaining < -(2**63) or remaining >= 2**63:
            raise OverflowError('Python int too large to convert to C ssize_t')
        self._encoded += _byteslike(data)
        result = []
        while True:
            if self._decoded:
                if 0 <= remaining < len(self._decoded):
                    result.append(self._decoded[:remaining])
                    self._decoded = self._decoded[remaining:]
                    self._needs_input = False
                    break
                result.append(self._decoded)
                if remaining > 0:
                    remaining -= len(self._decoded)
                self._decoded = b''
            part = self._step(self._encoded)
            if part is None:
                self._needs_input = True
                break
            block, used, final = part
            self._encoded = self._encoded[used:]
            if final:
                self._eof = True
                self._needs_input = False
                self._unused = self._encoded
                self._encoded = b''
                break
            self._decoded = block
        return b''.join(result)
