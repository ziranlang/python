"""File ownership and buffering shared by bz2 and lzma.

Adapted from CPython 3.13.5 Lib/bz2.py and Lib/lzma.py. See LICENSE-CPython.txt.
"""
import io
import _compression
from builtins import open as _open


class CompressedFile(_compression.BaseStream):
    def _setup(self, filename, action, writer, decoder, error, **options):
        self._owned = False
        self._writing = False
        if isinstance(filename, (str, bytes)) or hasattr(filename, '__fspath__'):
            self._file = _open(filename, action + 'b')
            self._owned = True
        elif hasattr(filename, 'read') or hasattr(filename, 'write'):
            self._file = filename
        else:
            raise TypeError('filename must be a str, bytes, file or PathLike object')
        self._writing = action != 'r'
        if self._writing:
            self._writer = writer
            self._position = 0
        else:
            raw = _compression.DecompressReader(self._file, decoder, trailing_error=error, **options)
            self._reader = io.BufferedReader(raw)

    def __enter__(self):
        self._check_not_closed()
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self):
        if self._file is None:
            return
        sink = self._file
        try:
            if self._writing:
                sink.write(self._writer.flush())
            else:
                self._reader.close()
        finally:
            self._file = None
            self._reader = self._writer = None
            if self._owned:
                sink.close()

    @property
    def name(self):
        self._check_not_closed()
        return self._file.name

    @property
    def mode(self):
        return 'wb' if self._writing else 'rb'

    @property
    def closed(self):
        return self._file is None

    def fileno(self):
        self._check_not_closed()
        return self._file.fileno()

    def readable(self):
        self._check_not_closed()
        return not self._writing

    def writable(self):
        self._check_not_closed()
        return self._writing

    def seekable(self):
        return self.readable() and self._reader.seekable()

    def flush(self):
        self._check_not_closed()

    def tell(self):
        self._check_not_closed()
        return self._position if self._writing else self._reader.tell()

    def seek(self, offset, whence=0):
        self._check_can_seek()
        return self._reader.seek(offset, whence)

    def write(self, data):
        self._check_can_write()
        amount = len(data) if isinstance(data, (bytes, bytearray)) else memoryview(data).nbytes
        self._file.write(self._writer.compress(data))
        self._position += amount
        return amount

    def writelines(self, lines):
        self._check_can_write()
        for part in lines:
            self.write(part)

    def peek(self, n=0):
        self._check_can_read()
        return self._reader.peek(n)

    def read(self, size=-1):
        self._check_can_read()
        return self._reader.read(size)

    def read1(self, size=-1):
        self._check_can_read()
        return self._reader.read1(io.DEFAULT_BUFFER_SIZE if size < 0 else size)

    def readinto(self, data):
        self._check_can_read()
        return self._reader.readinto(data)

    def readline(self, size=-1):
        self._check_can_read()
        return self._reader.readline(size)

    def readlines(self, size=-1):
        self._check_can_read()
        return self._reader.readlines(size)

    def __iter__(self):
        self._check_not_closed()
        return self

    def __next__(self):
        line = self.readline()
        if not line:
            raise StopIteration
        return line


def binary_mode(mode, encoding, errors, newline):
    text = 't' in mode
    if text and 'b' in mode:
        raise ValueError('Invalid mode: ' + repr(mode))
    if not text:
        for key, value in (('encoding', encoding), ('errors', errors), ('newline', newline)):
            if value is not None:
                raise ValueError('Argument ' + repr(key) + ' not supported in binary mode')
    return mode.replace('t', '')
