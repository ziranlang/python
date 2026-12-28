"""Character operations for CPython 3.13 regular expression programs."""

from operator import index as _index

MAGIC = 20230612
CODESIZE = 4
MAXREPEAT = (1 << (8 * CODESIZE)) - 1
MAXGROUPS = MAXREPEAT // CODESIZE


def getcodesize():
    return CODESIZE


def _code(value):
    code = _index(value)
    if not -2147483648 <= code <= 2147483647:
        raise OverflowError('Python int too large to convert to C int')
    return code


def ascii_iscased(character, /):
    code = _code(character)
    return 65 <= code <= 90 or 97 <= code <= 122


def ascii_tolower(character, /):
    code = _code(character)
    return code + 32 if 65 <= code <= 90 else code


def unicode_iscased(character, /):
    code = _code(character)
    if not 0 <= code <= 0x10ffff:
        return False
    char = chr(code)
    return char.lower()[0] != char or char.upper()[0] != char


def unicode_tolower(character, /):
    code = _code(character)
    if not 0 <= code <= 0x10ffff:
        return code
    # The engine uses the first code point of expanded mappings, e.g. İ.
    return ord(chr(code).lower()[0])
