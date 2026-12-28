"""Helpers for decimal conversion and integer division on ZX integers."""
import decimal
import re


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
    # Construction from digits is exact even under a low precision context.
    return decimal.Decimal(int_to_decimal_string(n))


def int_to_decimal_string(n):
    if n < 0:
        return '-' + int_to_decimal_string(-n)
    # 0.30103 rounds log10(2) up. Only the most significant block can
    # contain leading zeroes, so strip those once after joining the blocks.
    width = n.bit_length() * 30103 // 100000 + 1
    powers = compute_powers(width, 10, 256)

    def convert(value, size):
        if size <= 256:
            return str(value).zfill(size)
        half = size // 2
        upper, lower = divmod(value, powers[half])
        return convert(upper, size - half) + convert(lower, half)

    return convert(n, width).lstrip('0') or '0'


def _str_to_int_inner(s):
    powers = compute_powers(len(s), 10, 256)

    def convert(start, end):
        if end - start <= 256:
            return int(s[start:end])
        half = (end - start) // 2
        split = end - half
        return convert(start, split) * powers[half] + convert(split, end)

    return convert(0, len(s))


def int_from_string(s):
    return _str_to_int_inner(s.rstrip().replace('_', ''))


def str_to_int(s):
    match = re.match(r'\s*([+-]?)([0-9_]+)\s*', s)
    if not match:
        raise ValueError('invalid literal for int() with base 10')
    value = int_from_string(match.group(2))
    return -value if match.group(1) == '-' else value


def int_divmod(a, b):
    if not b:
        raise ZeroDivisionError
    return divmod(a, b)
