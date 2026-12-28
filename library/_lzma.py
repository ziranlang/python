"""LZMA1, LZMA2, XZ and legacy LZMA streams."""
from operator import index as _index
from _lz_core import encode as _encode, decode as _decode

CHECK_NONE = 0
CHECK_CRC32 = 1
CHECK_CRC64 = 4
CHECK_SHA256 = 10
CHECK_ID_MAX = 15
CHECK_UNKNOWN = 16
FILTER_LZMA1 = 4611686018427387905
FILTER_LZMA2 = 33
FILTER_DELTA = 3
FILTER_X86 = 4
FILTER_POWERPC = 5
FILTER_IA64 = 6
FILTER_ARM = 7
FILTER_ARMTHUMB = 8
FILTER_SPARC = 9
FORMAT_AUTO = 0
FORMAT_XZ = 1
FORMAT_ALONE = 2
FORMAT_RAW = 3
MF_BT2 = 18
MF_BT3 = 19
MF_BT4 = 20
MF_HC3 = 3
MF_HC4 = 4
MODE_FAST = 1
MODE_NORMAL = 2
PRESET_DEFAULT = 6
PRESET_EXTREME = 2147483648
_dicts = (262144, 1048576, 2097152, 4194304, 4194304, 8388608, 8388608, 16777216, 33554432, 67108864)


class LZMAError(Exception):
    pass


def is_check_supported(check_id, /):
    return _index(check_id) in (0, 1, 4, 10)


def _unsigned(value):
    n = _index(value)
    if n < 0:
        raise OverflowError("can't convert negative int to unsigned")
    return n


def _byteslike(data):
    if isinstance(data, bytes):
        return data
    try:
        view = memoryview(data)
    except TypeError:
        raise TypeError("a bytes-like object is required, not '" + type(data).__name__ + "'") from None
    if not view.c_contiguous:
        raise BufferError('memoryview: underlying buffer is not C-contiguous')
    return view.tobytes()


def _settings(spec):
    preset = _unsigned(spec.get('preset', 6))
    if preset >= PRESET_EXTREME:
        preset -= PRESET_EXTREME
    if preset > 9:
        raise LZMAError('Invalid or unsupported options')
    for key in spec:
        if key not in ('id', 'dict_size', 'lc', 'lp', 'pb', 'preset', 'mode', 'nice_len', 'mf', 'depth'):
            raise ValueError('Invalid filter specifier for LZMA filter')
    d = _unsigned(spec.get('dict_size', _dicts[preset]))
    lc = _unsigned(spec.get('lc', 3))
    lp = _unsigned(spec.get('lp', 0))
    pb = _unsigned(spec.get('pb', 2))
    if d < 4096 or d > 4294967295 or lc + lp > 4 or pb > 4:
        raise LZMAError('Invalid or unsupported options')
    return d, lc, lp, pb


def _tuning(spec):
    preset = spec.get('preset', PRESET_DEFAULT)
    extreme = preset >= PRESET_EXTREME
    if extreme:
        preset -= PRESET_EXTREME
    fast = preset < 4 and not extreme
    mode = spec.get('mode', MODE_FAST if fast else MODE_NORMAL)
    finder = spec.get('mf', (MF_HC3 if preset == 0 else MF_HC4) if fast else MF_BT4)
    nice = spec.get('nice_len', 273 if extreme else (128, 128, 273, 273, 16, 32, 64, 64, 64, 64)[preset])
    depth = spec.get('depth', (4, 8, 24, 48)[preset] if fast else 0)
    values = []
    for item in (mode, finder, nice, depth):
        try:
            number = _index(item)
        except TypeError:
            raise ValueError('Invalid filter specifier for LZMA filter') from None
        if number < 0 or number > 4294967295:
            raise ValueError('Invalid filter specifier for LZMA filter')
        values.append(number)
    mode, finder, nice, depth = values
    if mode not in (MODE_FAST, MODE_NORMAL) or finder not in (MF_HC3, MF_HC4, MF_BT2, MF_BT3, MF_BT4):
        raise LZMAError('Invalid or unsupported options')
    if nice < 2 or nice > 273:
        raise LZMAError('Invalid or unsupported options')
    if not depth:
        depth = (16 + nice // 2) if finder >= MF_BT2 else (4 + nice // 4)
    return mode, finder, nice, depth


def _config(fmt, filters, preset):
    if filters is None:
        if fmt == FORMAT_RAW:
            raise ValueError('Must specify filters for FORMAT_RAW')
        spec = {} if preset is None else {'preset': preset}
        return fmt, _settings(spec) + (0,) + _tuning(spec)
    if preset is not None:
        raise ValueError('Cannot specify both preset and filter chain')
    if not filters:
        raise LZMAError('Internal error')
    if len(filters) > 4:
        raise ValueError('Too many filters - liblzma supports a maximum of 4')
    prop = filters[-1]
    ident = prop['id']
    if fmt == FORMAT_XZ and ident == FILTER_LZMA1:
        raise LZMAError('Internal error')
    if fmt == FORMAT_ALONE and (ident != FILTER_LZMA1 or len(filters) != 1):
        raise ValueError('Invalid filter chain for FORMAT_ALONE - must be a single LZMA1 filter')
    if ident not in (FILTER_LZMA1, FILTER_LZMA2):
        raise LZMAError('Invalid or unsupported options')
    delta = 0
    if len(filters) == 2 and filters[0]['id'] == FILTER_DELTA:
        delta = _unsigned(filters[0].get('dist', 1))
        if delta < 1 or delta > 256:
            raise LZMAError('Invalid or unsupported options')
    elif len(filters) > 1:
        raise LZMAError('Invalid or unsupported options')
    if fmt == FORMAT_RAW:
        fmt = 3 if ident == FILTER_LZMA1 else 4
    return fmt, _settings(prop) + (delta,) + _tuning(prop)


def _encode_filter_properties(filter, /):
    ident = filter['id']
    if ident == FILTER_DELTA:
        return bytes([filter.get('dist', 1) - 1])
    if ident in (4, 5, 6, 7, 8, 9):
        offset = filter.get('start_offset', 0)
        return offset.to_bytes(4, 'little') if offset else b''
    if ident not in (FILTER_LZMA1, FILTER_LZMA2):
        raise ValueError('Invalid filter ID: ' + str(ident))
    d, lc, lp, pb = _settings(filter)
    if ident == FILTER_LZMA1:
        return bytes([lc + 9 * (lp + 5 * pb)]) + d.to_bytes(4, 'little')
    code = 0
    while code < 40 and (2 + code % 2) * 2 ** (code // 2 + 11) < d:
        code += 1
    return bytes([code])


def _decode_filter_properties(filter_id, encoded_props, /):
    p = _byteslike(encoded_props)
    if filter_id == FILTER_DELTA and len(p) == 1:
        return {'id': filter_id, 'dist': p[0] + 1}
    if filter_id == FILTER_LZMA1 and len(p) == 5:
        lc, lp, pb = p[0] % 9, p[0] // 9 % 5, p[0] // 45
        if lc + lp <= 4 and pb <= 4:
            return {'id': filter_id, 'lc': lc, 'lp': lp, 'pb': pb, 'dict_size': int.from_bytes(p[1:], 'little')}
    if filter_id == FILTER_LZMA2 and len(p) == 1 and p[0] <= 40:
        d = 4294967295 if p[0] == 40 else (2 + p[0] % 2) * 2 ** (p[0] // 2 + 11)
        return {'id': filter_id, 'dict_size': d}
    if filter_id in (4, 5, 6, 7, 8, 9) and len(p) in (0, 4):
        result = {'id': filter_id}
        if p:
            result['start_offset'] = int.from_bytes(p, 'little')
        return result
    raise LZMAError('Invalid or unsupported options')


class LZMACompressor:
    def __init__(self, format=FORMAT_XZ, check=-1, preset=None, filters=None):
        fmt = _index(format)
        check = _index(check)
        if fmt not in (1, 2, 3):
            raise ValueError('Invalid container format: ' + str(fmt))
        if fmt != FORMAT_XZ and check not in (-1, 0):
            raise ValueError('Integrity checks are only supported by FORMAT_XZ')
        if check == -1:
            check = CHECK_CRC64 if fmt == FORMAT_XZ else CHECK_NONE
        if not is_check_supported(check):
            raise LZMAError('Unsupported integrity check')
        self._fmt, self._opt = _config(fmt, filters, preset)
        self._check = check
        self._pending = b''
        self._records = []
        self._header = False
        self._finished = False

    def _write(self, data, op):
        return _encode(data, self._fmt, self._opt, self._check, op, len(self._records))

    def _block(self, data):
        body, record = self._write(data, 3)
        self._records.append(record)
        return body

    def compress(self, data, /):
        if self._finished:
            raise ValueError('Compressor has been flushed')
        raw = _byteslike(data)
        result = []
        if not self._header:
            if self._fmt == FORMAT_XZ:
                result.append(self._write(b'', 1))
            elif self._fmt == FORMAT_ALONE:
                result.append(self._write(b'', 5))
            self._header = True
        if self._fmt != FORMAT_XZ:
            self._pending += raw
            return b''.join(result)
        pos = 0
        while pos < len(raw):
            if not self._pending:
                result.append(self._write(b'', 2))
            end = min(len(raw), pos + 1048576 - len(self._pending))
            self._pending += raw[pos:end]
            pos = end
            if len(self._pending) == 1048576:
                result.append(self._block(self._pending))
                self._pending = b''
        return b''.join(result)

    def flush(self):
        if self._finished:
            raise ValueError('Repeated call to flush()')
        prefix = self.compress(b'')
        self._finished = True
        data = self._pending
        self._pending = b''
        if self._fmt == FORMAT_XZ:
            payload = self._block(data) if data else b''
            return prefix + payload + self._write(b''.join(self._records), 4)
        if self._fmt == FORMAT_ALONE:
            return prefix + _encode(data, 3, self._opt, 0, 0, 0)
        return self._write(data, 0)


class LZMADecompressor:
    def __init__(self, format=FORMAT_AUTO, memlimit=None, filters=None):
        fmt = _index(format)
        if fmt not in (0, 1, 2, 3):
            raise ValueError('Invalid container format: ' + str(fmt))
        if fmt == FORMAT_RAW and memlimit is not None:
            raise ValueError('Cannot specify memory limit with FORMAT_RAW')
        if fmt != FORMAT_RAW and filters is not None:
            raise ValueError('Cannot specify filters except with FORMAT_RAW')
        self._fmt, self._opt = _config(fmt, filters, None)
        self._limit = 4294967295 if memlimit is None else min(_unsigned(memlimit), 4294967295)
        self._input = b''
        self._pos = 0
        self._eof = False
        self._unused = b''
        self._need = True
        self._check = CHECK_UNKNOWN if fmt in (0, 1) else CHECK_NONE

    @property
    def eof(self):
        return self._eof

    @property
    def needs_input(self):
        return self._need

    @property
    def unused_data(self):
        return self._unused

    @property
    def check(self):
        return self._check

    def decompress(self, data, max_length=-1):
        if self._eof:
            raise EOFError('Already at end of stream')
        maximum = _index(max_length)
        if maximum < -(2**63) or maximum >= 2**63:
            raise OverflowError('Python int too large to convert to C ssize_t')
        self._input += _byteslike(data)
        encoded = self._input
        xz = self._fmt == 1 or (self._fmt == 0 and encoded[:1] == b'\xfd')
        if xz and len(encoded) < 12:
            self._need = maximum != 0
            return b''
        if xz:
            if encoded[:6] != b'\xfd7zXZ\x00':
                raise LZMAError('Input format not supported by decoder')
            self._check = encoded[7]
        elif self._fmt == 0 and len(encoded) >= 13:
            self._check = 0
        if maximum == 0 and self._fmt < 3:
            self._need = False
            return b''
        cap = 4294967295 if maximum < 0 else min(self._pos + maximum, 4294967295)
        raw, used, status = _decode(encoded, self._fmt, self._opt, cap, self._limit, self._pos)
        if status == 4:
            if self._limit < 4294967295:
                raise LZMAError('Memory usage limit exceeded')
            raise MemoryError('Insufficient memory')
        if status == 1:
            if not xz and self._fmt < 3:
                p = encoded[0]
                if p % 9 + p // 9 % 5 > 4 or p >= 225:
                    raise LZMAError('Input format not supported by decoder')
            raise LZMAError('Corrupt input data')
        self._pos += len(raw)
        self._need = status == 2 and len(raw) != maximum
        if not status:
            self._eof = True
            self._unused = encoded[used:]
            self._input = b''
        return raw
