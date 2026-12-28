"""MIME Base64. Adapted from CPython 3.13.5 Lib/email/base64mime.py.

Copyright (C) 2002-2007 Python Software Foundation. See LICENSE-CPython.txt.
"""
import binascii


CRLF = '\r\n'
NL = '\n'
MISC_LEN = 7


def header_length(bytearray):
    return ((len(bytearray) + 2) // 3) * 4


def header_encode(header_bytes, charset='iso-8859-1'):
    if not header_bytes:
        return ''
    if isinstance(header_bytes, str):
        header_bytes = header_bytes.encode(charset)
    data = binascii.b2a_base64(header_bytes, newline=False)
    return '=?%s?b?%s?=' % (charset, data.decode('ascii'))


def body_encode(s, maxlinelen=76, eol=NL):
    if not s:
        return ''
    width = maxlinelen * 3 // 4
    lines = []
    for start in range(0, len(s), width):
        chunk = binascii.b2a_base64(s[start:start + width], newline=False)
        lines.append(chunk.decode('ascii') + eol)
    return ''.join(lines)


def _raw_bytes(text):
    # The MIME reader uses raw-unicode-escape, leaving existing backslashes
    # and every Latin-1 octet intact, including unlabelled 8-bit input.
    data = bytearray()
    for char in text:
        point = ord(char)
        if point < 256:
            data.append(point)
        else:
            pattern = '\\u%04x' if point <= 65535 else '\\U%08x'
            data.extend((pattern % point).encode('ascii'))
    return bytes(data)


def decode(string):
    if not string:
        return b''
    if isinstance(string, str):
        string = _raw_bytes(string)
    return binascii.a2b_base64(string)


body_decode = decode
decodestring = decode
