"""LZMA file and stream interfaces. Adapted from CPython 3.13.5 Lib/lzma.py.
See LICENSE-CPython.txt for the PSF license.
"""
import io
from _lzma import (CHECK_NONE, CHECK_CRC32, CHECK_CRC64, CHECK_SHA256,
                   CHECK_ID_MAX, CHECK_UNKNOWN, FILTER_LZMA1, FILTER_LZMA2,
                   FILTER_DELTA, FILTER_X86, FILTER_IA64, FILTER_ARM,
                   FILTER_ARMTHUMB, FILTER_POWERPC, FILTER_SPARC, FORMAT_AUTO,
                   FORMAT_XZ, FORMAT_ALONE, FORMAT_RAW, MF_HC3, MF_HC4,
                   MF_BT2, MF_BT3, MF_BT4, MODE_FAST, MODE_NORMAL,
                   PRESET_DEFAULT, PRESET_EXTREME, LZMACompressor,
                   LZMADecompressor, LZMAError, is_check_supported,
                   _encode_filter_properties, _decode_filter_properties)
from _compressed_file import CompressedFile, binary_mode

__all__ = ['CHECK_NONE', 'CHECK_CRC32', 'CHECK_CRC64', 'CHECK_SHA256',
           'CHECK_ID_MAX', 'CHECK_UNKNOWN', 'FILTER_LZMA1', 'FILTER_LZMA2',
           'FILTER_DELTA', 'FILTER_X86', 'FILTER_IA64', 'FILTER_ARM',
           'FILTER_ARMTHUMB', 'FILTER_POWERPC', 'FILTER_SPARC', 'FORMAT_AUTO',
           'FORMAT_XZ', 'FORMAT_ALONE', 'FORMAT_RAW', 'MF_HC3', 'MF_HC4',
           'MF_BT2', 'MF_BT3', 'MF_BT4', 'MODE_FAST', 'MODE_NORMAL',
           'PRESET_DEFAULT', 'PRESET_EXTREME', 'LZMACompressor',
           'LZMADecompressor', 'LZMAFile', 'LZMAError', 'open', 'compress',
           'decompress', 'is_check_supported']


def compress(data, format=FORMAT_XZ, check=-1, preset=None, filters=None):
    writer = LZMACompressor(format, check, preset, filters)
    return writer.compress(data) + writer.flush()


def decompress(data, format=FORMAT_AUTO, memlimit=None, filters=None):
    parts = []
    while True:
        reader = LZMADecompressor(format, memlimit, filters)
        try:
            chunk = reader.decompress(data)
        except LZMAError:
            if parts:
                break
            raise
        if not reader.eof:
            raise LZMAError('Compressed data ended before the end-of-stream marker was reached')
        parts.append(chunk)
        data = reader.unused_data
        if not data:
            break
    return b''.join(parts)


class LZMAFile(CompressedFile):
    def __init__(self, filename=None, mode='r', *, format=None, check=-1, preset=None, filters=None):
        self._file = None
        if mode in ('r', 'rb'):
            if check != -1:
                raise ValueError('Cannot specify an integrity check when opening a file for reading')
            if preset is not None:
                raise ValueError('Cannot specify a preset compression level when opening a file for reading')
            if format is None:
                format = FORMAT_AUTO
            writer = None
        elif mode in ('w', 'wb', 'a', 'ab', 'x', 'xb'):
            if format is None:
                format = FORMAT_XZ
            writer = LZMACompressor(format, check, preset, filters)
        else:
            raise ValueError('Invalid mode: ' + repr(mode))
        self._setup(filename, mode[0], writer, LZMADecompressor, LZMAError, format=format, filters=filters)


def open(filename, mode='rb', *, format=None, check=-1, preset=None, filters=None,
         encoding=None, errors=None, newline=None):
    binary = binary_mode(mode, encoding, errors, newline)
    file = LZMAFile(filename, binary, format=format, check=check, preset=preset, filters=filters)
    if 't' in mode:
        return io.TextIOWrapper(file, encoding, errors, newline)
    return file
