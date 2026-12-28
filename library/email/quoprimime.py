"""MIME quoted-printable. Adapted from CPython 3.13.5 Lib/email/quoprimime.py.

Copyright (C) 2001-2006 Python Software Foundation. See LICENSE-CPython.txt.
"""
import re
from string import ascii_letters, digits


CRLF = '\r\n'
NL = '\n'
_quoted = ['=%02X' % n for n in range(256)]
_header = _quoted.copy()
_body = _quoted.copy()
for _char in '-!*+/' + ascii_letters + digits:
    _header[ord(_char)] = _char
_header[32] = '_'
for _value in range(32, 127):
    if _value != 61:
        _body[_value] = chr(_value)
_body[9] = '\t'


def header_check(octet):
    return chr(octet) != _header[octet]


def body_check(octet):
    return chr(octet) != _body[octet]


def header_length(bytearray):
    return sum(len(_header[n]) for n in bytearray)


def body_length(bytearray):
    return sum(len(_body[n]) for n in bytearray)


def quote(c):
    return _quoted[ord(c)]


def unquote(s):
    return chr(int(s[1:3], 16))


def header_encode(header_bytes, charset='iso-8859-1'):
    if not header_bytes:
        return ''
    text = header_bytes.decode('latin1')
    payload = ''.join(_header[ord(c)] for c in text)
    return '=?%s?q?%s?=' % (charset, payload)


def _decode_escapes(text):
    return re.sub(r'=[a-fA-F0-9]{2}', lambda m: unquote(m.group(0)), text)


def header_decode(s):
    return _decode_escapes(s.replace('_', ' '))


def _body_char(c):
    if c in CRLF or ord(c) > 255:
        return c
    return _body[ord(c)]


def body_encode(body, maxlinelen=76, eol=NL):
    if maxlinelen < 4:
        raise ValueError('maxlinelen must be at least 4')
    if not body:
        return body
    # Escape controls such as vertical tab before splitting physical lines.
    text = ''.join(_body_char(c) for c in body)
    lines = []
    for line in text.splitlines():
        start = 0
        while len(line) - start > maxlinelen:
            end = start + maxlinelen - 1
            # Reserve the soft break and keep each escape together.
            if line[end - 2] == '=':
                end -= 2
            elif line[end - 1] == '=':
                end -= 1
            lines.append(line[start:end] + '=')
            start = end
        tail = line[start:]
        if tail and tail[-1] in ' \t':
            room = maxlinelen - len(tail)
            if room == 0:
                lines.append(tail[:-1] + '=')
                tail = quote(tail[-1])
            elif room == 1:
                lines.append(tail + '=')
                tail = ''
            else:
                tail = tail[:-1] + quote(tail[-1])
        lines.append(tail)
    if text[-1] in CRLF:
        lines.append('')
    return eol.join(lines)


def decode(encoded, eol=NL):
    if not encoded:
        return encoded
    pieces = []
    for line in encoded.splitlines():
        line = line.rstrip()
        if line.endswith('='):
            pieces.append(_decode_escapes(line[:-1]))
        else:
            pieces.append(_decode_escapes(line) + eol)
    result = ''.join(pieces)
    if encoded[-1] not in CRLF and result.endswith(eol):
        # CPython removes one character even for a custom multi-byte EOL.
        return result[:-1]
    return result


body_decode = decode
decodestring = decode
