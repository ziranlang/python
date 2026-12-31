"""Helpers for decimal conversion and integer division on ZX integers."""
import decimal
from sys import get_int_max_str_digits


def compute_powers(w, base, more_than, show=False):
    """Cache the lower-half powers needed by balanced splits of width w."""
    pending = [w]
    visited = set()
    needed = set()
    while pending:
        width = pending.pop()
        if width > more_than and width not in visited:
            visited.add(width)
            half = width // 2
            needed.add(half)
            pending.append(half)
            if width % 2:
                pending.append(half + 1)
    powers = {}
    for exponent in sorted(needed):
        if not powers:
            if show:
                print('pow at', exponent)
            power = base ** exponent
        elif exponent - 1 in powers:
            if show:
                print('* base at', exponent)
            power = powers[exponent - 1] * base
        else:
            if show:
                print('square at', exponent)
            part = powers[exponent // 2]
            power = part * part
            if exponent % 2:
                if show:
                    print('    and * base')
                power *= base
        powers[exponent] = power
    return powers


def int_to_decimal(n):
    # ZX stores the integer coefficient directly, independent of precision.
    return decimal.Decimal(n)


def int_to_decimal_string(n):
    # Match CPython's split widths, since they determine which individual
    # blocks are subject to a reduced integer string conversion limit.
    bits = n.bit_length()
    width = int(bits * 0.3010299956639812 + 1)
    # Match the CPython leaf size, including conversions under reduced digit limits.
    leaf = 1000
    if width <= leaf:
        return str(n)
    # With an unrestricted leaf, render the exact coefficient once. A lower
    # limit must still be checked independently on each CPython-sized leaf.
    limit = get_int_max_str_digits()
    if bits > 450000 or not limit or limit >= leaf:
        return str(int_to_decimal(n))
    powers = compute_powers(width, 10, leaf)

    def convert(value, size):
        if size <= leaf:
            return str(value).zfill(size)
        half = size // 2
        upper, lower = int_divmod(value, powers[half])
        return convert(upper, size - half) + convert(lower, half)

    digits = convert(abs(n), width).lstrip('0') or '0'
    return '-' + digits if n < 0 else digits


def _str_to_int_inner(s):
    leaf = 2048
    if len(s) <= leaf:
        return int(s)
    limit = get_int_max_str_digits()
    if (not limit or len(s) <= limit) and s.isascii() and s.isdigit():
        return int(s)
    # Each decimal shift is a multiply by 5**half and a binary shift.
    # This keeps the operands of the multiplication smaller.
    powers = compute_powers(len(s), 5, leaf)

    # ZX indexes strings by Unicode code point. Split each substring locally
    # so the leaves never have to scan the entire original string.
    def convert(part):
        if len(part) <= leaf:
            return int(part)
        half = len(part) // 2
        lower = convert(part[-half:])
        upper = convert(part[:-half]) * powers[half]
        return (upper << half) + lower

    return convert(s)


def int_from_string(s):
    return _str_to_int_inner(s.rstrip().replace('_', ''))


def str_to_int(s):
    # CPython accepts the initial run of ASCII digits and underscores,
    # even if more text follows. A sign must be adjacent to that run.
    if not isinstance(s, str):
        if isinstance(s, (bytes, bytearray, memoryview)):
            raise TypeError('cannot use a string pattern on a bytes-like object')
        raise TypeError("expected string or bytes-like object, got '" + type(s).__name__ + "'")
    s = s.lstrip()
    sign = s[:1]
    if sign == '-' or sign == '+':
        s = s[1:]
    suffix = s.lstrip('0123456789_')
    if len(suffix) == len(s):
        raise ValueError('invalid literal for int() with base 10')
    digits = s[:-len(suffix)] if suffix else s
    value = _str_to_int_inner(digits.replace('_', ''))
    return -value if sign == '-' else value


def int_divmod(a, b):
    if not b:
        raise ZeroDivisionError
    # ZX lowers divmod to separate // and % operations. Reuse the floor
    # quotient instead of repeating its division for the remainder.
    quotient = a // b
    return quotient, a - quotient * b
