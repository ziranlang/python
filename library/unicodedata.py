"""Unicode 15.1 and 3.2 character properties and normalization for Python."""

import bisect as _bisect
import _ucd_data as _data
from ziran.text.standards import transform as _transform


_missing = object()
_modes = {'NFD': 0, 'NFC': 1, 'NFKD': 2, 'NFKC': 3}


def _point(ch, function, numbered=False):
    if not isinstance(ch, str) or len(ch) != 1:
        arg = ' argument 1' if numbered else ' argument'
        raise TypeError(function + '()' + arg + ' must be a unicode character, not '
                        + type(ch).__name__)
    return ord(ch)


class UCD:
    def __init__(self, version, starts, ranges, corrections):
        self.unidata_version = version
        self._starts = starts
        self._ranges = ranges
        self._corrections = corrections

    def _properties(self, point):
        # The low ten bits select a property tuple. Search past every index
        # at this point, then take the last range that has already started.
        key = point * 1024 + 1023
        block = self._ranges[_bisect.bisect_right(self._starts, key) - 1]
        index = block[_bisect.bisect_right(block, key) - 1] % 1024
        return _data.PROPERTIES[index // 64][index % 64]

    def category(self, ch, /):
        return self._properties(_point(ch, 'category'))[0]

    def bidirectional(self, ch, /):
        return self._properties(_point(ch, 'bidirectional'))[1]

    def combining(self, ch, /):
        return self._properties(_point(ch, 'combining'))[2]

    def east_asian_width(self, ch, /):
        return self._properties(_point(ch, 'east_asian_width'))[3]

    def mirrored(self, ch, /):
        return self._properties(_point(ch, 'mirrored'))[4]

    def decimal(self, ch, default=_missing, /):
        value = self._properties(_point(ch, 'decimal', True))[5]
        if value is not None:
            return value
        if default is _missing:
            raise ValueError('not a decimal')
        return default

    def digit(self, ch, default=_missing, /):
        value = self._properties(_point(ch, 'digit', True))[6]
        if value is not None:
            return value
        if default is _missing:
            raise ValueError('not a digit')
        return default

    def numeric(self, ch, default=_missing, /):
        value = self._properties(_point(ch, 'numeric', True))[7]
        if value is not None:
            return value
        if default is _missing:
            raise ValueError('not a numeric character')
        return default

    def decomposition(self, ch, /):
        point = _point(ch, 'decomposition')
        page = _bisect.bisect_right(_data.DECOMP_STARTS, point) - 1
        if page < 0 or self._properties(point)[0] == 'Cn':
            return ''
        block = _data.POINTS[page]
        index = _bisect.bisect_right(block, point) - 1
        if block[index] != point:
            return ''
        return _data.DECOMP[page][index]

    def _normalize(self, form, text, function):
        if not isinstance(form, str):
            raise TypeError(function + '() argument 1 must be str, not ' + type(form).__name__)
        if not isinstance(text, str):
            raise TypeError(function + '() argument 2 must be str, not ' + type(text).__name__)
        if not text:
            return text
        if form not in _modes:
            raise ValueError('invalid normalization form')
        mode = _modes[form]
        # Newer assignments and lone surrogates are inert in this database.
        # Normalize the contiguous assigned spans in the shared C99 core.
        parts = []
        start = 0
        for index, ch in enumerate(text):
            point = ord(ch)
            if point < 128:
                continue
            if self._properties(point)[0] in ('Cn', 'Cs') or point in self._corrections:
                if start < index:
                    parts.append(_transform(text[start:index], mode))
                parts.append(self._corrections.get(point, ch))
                start = index + 1
        if not start:
            return _transform(text, mode)
        if start < len(text):
            parts.append(_transform(text[start:], mode))
        return ''.join(parts)

    def normalize(self, form, text, /):
        return self._normalize(form, text, 'normalize')

    def is_normalized(self, form, text, /):
        return self._normalize(form, text, 'is_normalized') == text


unidata_version = '15.1.0'
_current = UCD(unidata_version, _data.CURRENT_STARTS, _data.CURRENT, {})
ucd_3_2_0 = UCD('3.2.0', _data.LEGACY_STARTS, _data.LEGACY, _data.CORRECTIONS)
category = _current.category
bidirectional = _current.bidirectional
combining = _current.combining
east_asian_width = _current.east_asian_width
mirrored = _current.mirrored
decimal = _current.decimal
digit = _current.digit
numeric = _current.numeric
decomposition = _current.decomposition
normalize = _current.normalize
is_normalized = _current.is_normalized
