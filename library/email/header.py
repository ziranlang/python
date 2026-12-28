"""RFC 2047 decoding adapted from CPython 3.13.5 Lib/email/header.py.

Copyright (C) 2002-2007 Python Software Foundation. See LICENSE-CPython.txt.
"""
import binascii
from email import base64mime, quoprimime
from email.errors import HeaderParseError


def _words(line):
    # Use Python character indices throughout, including after non-BMP text.
    offset = 0
    while True:
        start = line.find('=?', offset)
        if start < 0:
            break
        sep = line.find('?', start + 2)
        if sep < 0 or sep + 2 >= len(line):
            break
        if line[sep + 1] in 'qQbB' and line[sep + 2] == '?':
            end = line.find('?=', sep + 3)
            if end < 0:
                break
            yield (start, end + 2, line[start + 2:sep].lower(),
                   line[sep + 1].lower(), line[sep + 3:end])
            offset = end + 2
        else:
            offset = start + 2


def _decode_word(payload, encoding):
    if encoding == 'q':
        return base64mime._raw_bytes(quoprimime.header_decode(payload))
    if encoding == 'b':
        try:
            return base64mime.decode(payload + '=' * (-len(payload) % 4))
        except binascii.Error:
            raise HeaderParseError('Base64 decoding error')
    return base64mime._raw_bytes(payload)


def decode_header(header):
    """Return the payload and charset of each run, without charset conversion."""
    encoded = False
    words = []
    for line in header.splitlines():
        start = 0
        for pos, end, charset, encoding, payload in _words(line):
            encoded = True
            plain = line[start:pos]
            if start == 0:
                plain = plain.lstrip()
            if plain:
                words.append((plain, None, None))
            words.append((payload, encoding, charset))
            start = end
        rest = line[start:] if start else line.lstrip()
        if rest:
            words.append((rest, None, None))

    if not encoded:
        return [(header, None)]

    runs = []
    chunks = []
    current = None
    for index, (payload, encoding, charset) in enumerate(words):
        # Ignore linear whitespace between adjacent encoded words, including
        # when the words use different encodings or different charsets.
        if (index and index + 1 < len(words) and payload.isspace()
                and words[index - 1][1] and words[index + 1][1]):
            continue
        if chunks and current != charset:
            runs.append((b''.join(chunks), current))
            chunks = []
        if chunks and charset is None:
            chunks.append(b' ')
        chunks.append(_decode_word(payload, encoding))
        current = charset
    runs.append((b''.join(chunks), current))
    return runs
