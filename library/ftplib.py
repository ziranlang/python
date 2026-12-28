"""FTP reply parsing, following CPython 3.13.5 ftplib (PSF license)."""

import re as _re


class Error(Exception):
    pass


class error_reply(Error):
    pass


class error_temp(Error):
    pass


class error_perm(Error):
    pass


class error_proto(Error):
    pass


all_errors = (Error, OSError, EOFError)
_size = _re.compile(r'150 .* \(([0-9]+) bytes\)', _re.IGNORECASE | _re.ASCII)
_address = _re.compile(r'([0-9]+),([0-9]+),([0-9]+),([0-9]+),([0-9]+),([0-9]+)')


def parse150(resp):
    if resp[:3] != '150':
        raise error_reply(resp)
    match = _size.match(resp)
    if match is not None:
        return int(match.group(1))
    return None


def parse227(resp):
    if resp[:3] != '227':
        raise error_reply(resp)
    match = _address.search(resp)
    if match is None:
        raise error_proto(resp)
    parts = match.groups()
    return '.'.join(parts[:4]), int(parts[4]) * 256 + int(parts[5])


def parse229(resp, peer):
    if resp[:3] != '229':
        raise error_reply(resp)
    before, opening, after = resp.partition('(')
    body, closing, tail = after.partition(')')
    if not opening or not closing or not body or body[0] != body[-1]:
        raise error_proto(resp)
    fields = body.split(body[0])
    if len(fields) != 5:
        raise error_proto(resp)
    return peer[0], int(fields[3])


def parse257(resp):
    if resp[:3] != '257':
        raise error_reply(resp)
    if resp[3:5] != ' "':
        return ''
    # A doubled quote inside the name stands for one literal quote.
    parts = []
    start = 5
    while True:
        end = resp.find('"', start)
        if end < 0:
            parts.append(resp[start:])
            break
        parts.append(resp[start:end])
        if resp[end + 1:end + 2] != '"':
            break
        start = end + 2
    return '"'.join(parts)
