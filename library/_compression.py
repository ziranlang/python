"""Stream adapters for incremental decompressors.

Adapted from CPython 3.13.5 Lib/_compression.py under PSF License Version 2.
See LICENSE-CPython.txt.
"""
import io
import sys

BUFFER_SIZE = io.DEFAULT_BUFFER_SIZE


class BaseStream(io.BufferedIOBase):
    def _check_not_closed(self):
        if self.closed:
            raise ValueError('I/O operation on closed file')

    def _check_can_read(self):
        if not self.readable():
            raise io.UnsupportedOperation('File not open for reading')

    def _check_can_write(self):
        if not self.writable():
            raise io.UnsupportedOperation('File not open for writing')

    def _check_can_seek(self):
        if not self.readable():
            raise io.UnsupportedOperation('Seeking is only supported on files open for reading')
        if not self.seekable():
            raise io.UnsupportedOperation('The underlying file object does not support seeking')


class DecompressReader(io.RawIOBase):
    def __init__(self, fp, decomp_factory, trailing_error=(), **decomp_args):
        super().__init__()
        self._fp = fp
        self._decomp_factory = decomp_factory
        self._decomp_args = decomp_args
        self._trailing_error = trailing_error
        self._size = -1
        self._pos = 0
        self._eof = False
        self._decompressor = decomp_factory(**decomp_args)

    def __enter__(self):
        if self.closed:
            raise ValueError('I/O operation on closed file.')
        return self

    def __exit__(self, *args):
        self.close()

    def close(self):
        self._decompressor = None
        return super().close()

    def readable(self):
        return True

    def seekable(self):
        return self._fp.seekable()

    def tell(self):
        return self._pos

    def readinto(self, b):
        with memoryview(b) as view, view.cast('B') as dest:
            data = self.read(len(dest))
            dest[:len(data)] = data
        return len(data)

    def read(self, size=-1):
        if size < 0:
            return self.readall()
        if not size or self._eof:
            return b''
        while True:
            decoder = self._decompressor
            if decoder.eof:
                # Unconsumed input after the end marker belongs to the next member.
                block = decoder.unused_data or self._fp.read(BUFFER_SIZE)
                if not block:
                    break
                self._decompressor = self._decomp_factory(**self._decomp_args)
                try:
                    data = self._decompressor.decompress(block, size)
                except self._trailing_error:
                    break
            else:
                block = b''
                if decoder.needs_input:
                    block = self._fp.read(BUFFER_SIZE)
                    if not block:
                        raise EOFError('Compressed file ended before the end-of-stream marker was reached')
                data = decoder.decompress(block, size)
            if data:
                self._pos += len(data)
                return data
        self._eof = True
        self._size = self._pos
        return b''

    def readall(self):
        chunks = []
        while True:
            data = self.read(sys.maxsize)
            if not data:
                return b''.join(chunks)
            chunks.append(data)

    def _rewind(self):
        self._fp.seek(0)
        self._decompressor = self._decomp_factory(**self._decomp_args)
        self._pos = 0
        self._eof = False

    def seek(self, offset, whence=io.SEEK_SET):
        if whence == io.SEEK_CUR:
            offset += self._pos
        elif whence == io.SEEK_END:
            if self._size < 0:
                while self.read(io.DEFAULT_BUFFER_SIZE):
                    pass
            offset += self._size
        elif whence != io.SEEK_SET:
            raise ValueError('Invalid value for whence: {}'.format(whence))
        if offset < self._pos:
            self._rewind()
        while self._pos < offset:
            if not self.read(min(io.DEFAULT_BUFFER_SIZE, offset - self._pos)):
                break
        return self._pos
