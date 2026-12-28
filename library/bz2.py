"""bzip2 byte streams, with Python argument and concatenation semantics."""
# File interface adapted from CPython 3.13.5 Lib/bz2.py by Nadeem Vawda.
# Copyright (c) 2001-2025 Python Software Foundation. All Rights Reserved.
# SPDX-License-Identifier: PSF-2.0
import io
from _compressed_file import CompressedFile, binary_mode
from _bz2 import BZ2Compressor, BZ2Decompressor, _byteslike, _level
from _bz_core import pack as _pack, unpack as _unpack

__all__ = ['BZ2File', 'BZ2Compressor', 'BZ2Decompressor', 'open', 'compress', 'decompress']


def compress(data, compresslevel=9):
    level = _level(compresslevel)
    return _pack(_byteslike(data), level)


def decompress(data):
    if not data:
        return b''
    data = _byteslike(data)
    parts = []
    while data:
        try:
            chunk, count = _unpack(data)
        except OSError:
            if not parts:
                raise
            break
        parts.append(chunk)
        data = data[count:]
    return b''.join(parts)


class BZ2File(CompressedFile):
    def __init__(self, filename, mode='r', *, compresslevel=9):
        self._file = None
        level = _level(compresslevel)
        if mode not in ('', 'r', 'rb', 'w', 'wb', 'a', 'ab', 'x', 'xb'):
            raise ValueError('Invalid mode: ' + repr(mode))
        action = mode[:1] or 'r'
        writer = None if action == 'r' else BZ2Compressor(level)
        self._setup(filename, action, writer, BZ2Decompressor, OSError)


def open(filename, mode='rb', compresslevel=9, encoding=None, errors=None, newline=None):
    binary = binary_mode(mode, encoding, errors, newline)
    file = BZ2File(filename, binary, compresslevel=compresslevel)
    if 't' in mode:
        return io.TextIOWrapper(file, encoding, errors, newline)
    return file
