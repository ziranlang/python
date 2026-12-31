"""Python 3.13 marshal data records, versions 0 through 4.

Only use with trusted input. Code objects depend on the CPython VM and
cannot be represented by a portable image.
"""
import _marshal_records
import io as _io
import operator as _operator
import struct as _struct
import sys as _sys

version = 4
_null = object()
_pending = object()


def _bad(message):
    raise ValueError('bad marshal data (' + message + ')')


def _write_int(writer, n):
    writer.data.extend(_struct.pack('<i', n))


def _write_float(writer, value):
    if writer.format >= 2:
        writer.data.extend(_struct.pack('<d', value))
    else:
        digits = format(value, '.17g').encode('ascii')
        writer.data.append(len(digits))
        writer.data.extend(digits)


def _write_long(writer, value):
    n = abs(value)
    count = (n.bit_length() + 14) // 15
    _write_int(writer, -count if value < 0 else count)
    for i in range(count):
        digit = n & 32767
        writer.data.append(digit & 255)
        writer.data.append(digit >> 8)
        n >>= 15


def _write(writer, obj):
    if obj is None:
        writer.data.append(ord('N'))
        return
    if obj is True:
        writer.data.append(ord('T'))
        return
    if obj is False:
        writer.data.append(ord('F'))
        return
    if obj is StopIteration:
        writer.data.append(ord('S'))
        return
    if obj is Ellipsis:
        writer.data.append(ord('.'))
        return
    if writer.format >= 3:
        slot = writer.reference(obj)
        if slot >= 0:
            writer.data.append(ord('r'))
            _write_int(writer, slot)
            return
        flag = 128
    else:
        flag = 0
    # Integer records have no children, so older formats need no cycle guard.
    kind = type(obj)
    if kind is int:
        if -2147483648 <= obj <= 2147483647:
            writer.data.extend(_struct.pack('<Bi', ord('i') | flag, obj))
        else:
            writer.data.append(ord('l') | flag)
            _write_long(writer, obj)
    elif flag or kind not in (dict, list, tuple):
        _write_payload(writer, obj, kind, flag)
    else:
        key = id(obj)
        if key in writer.active:
            raise ValueError('object too deeply nested to marshal')
        writer.active.add(key)
        try:
            _write_payload(writer, obj, kind, 0)
        finally:
            writer.active.remove(key)


def _write_sequence(writer, items):
    index = 0
    while index < len(items):
        index = writer.words(items, index)
        if index < len(items):
            _write(writer, items[index])
            index += 1


def _write_payload(writer, obj, kind, flag):
    out = writer.data
    if kind is float:
        out.append(ord('g' if writer.format >= 2 else 'f') | flag)
        _write_float(writer, obj)
    elif kind is complex:
        out.append(ord('y' if writer.format >= 2 else 'x') | flag)
        _write_float(writer, obj.real)
        _write_float(writer, obj.imag)
    elif kind is str:
        if writer.format >= 4 and obj.isascii():
            if len(obj) < 256:
                out.append(ord('z') | flag)
                out.append(len(obj))
            else:
                out.append(ord('a') | flag)
                _write_int(writer, len(obj))
            out.extend(obj.encode('ascii'))
        else:
            raw = obj.encode('utf-8', 'surrogatepass')
            out.append(ord('u') | flag)
            _write_int(writer, len(raw))
            out.extend(raw)
    elif kind is bytes:
        out.append(ord('s') | flag)
        _write_int(writer, len(obj))
        out.extend(obj)
    elif kind is dict:
        out.append(ord('{') | flag)
        for name, value in obj.items():
            _write(writer, name)
            _write(writer, value)
        out.append(ord('0'))
    elif kind in (list, tuple, set, frozenset):
        if kind is tuple and writer.format >= 4 and len(obj) < 256:
            out.append(ord(')') | flag)
            out.append(len(obj))
        else:
            tag = '(' if kind is tuple else '[' if kind is list else '<' if kind is set else '>'
            out.append(ord(tag) | flag)
            _write_int(writer, len(obj))
        if kind is set or kind is frozenset:
            # The sort key has its own isolated reference table.
            obj = sorted(obj, key=lambda item: dumps(item, writer.format))
        if len(obj) >= 16:
            _write_sequence(writer, obj)
        else:
            for item in obj:
                _write(writer, item)
    else:
        try:
            with memoryview(obj) as view:
                if not view.c_contiguous:
                    raise ValueError('unmarshallable object')
                raw = view.tobytes()
        except TypeError:
            raise ValueError('unmarshallable object') from None
        out.append(ord('s') | flag)
        _write_int(writer, len(raw))
        out.extend(raw)


def dumps(value, version=version, /, *, allow_code=True):
    version = _operator.index(version)
    writer = _marshal_records.writer(version)
    _write(writer, value)
    return _marshal_records.finish(writer.data)


def dump(value, file, version=version, /, *, allow_code=True):
    return file.write(dumps(value, version, allow_code=allow_code))


class _FileReader:
    """After the read(0) probe, marshal uses writable views for file input."""
    def __init__(self, file):
        self.file = file

    def read(self, n):
        data = bytearray(n)
        count = _operator.index(self.file.readinto(memoryview(data)))
        if not -_sys.maxsize - 1 <= count <= _sys.maxsize:
            raise ValueError("cannot fit 'int' into an index-sized integer")
        if count > n:
            raise ValueError(f'read() returned too much data: {n} bytes requested, {count} returned')
        return bytes(data) if count == n else b''


def _plain_buffer(file):
    if type(file) is not _io.BytesIO:
        return False
    original = getattr(file, '$bufferMethods', None)
    return (original is not None and file.readinto is original[0] and
            file.read is original[1] and file.seek is original[2] and file.tell is original[3])


def _take(reader, n):
    if reader.buffered:
        return _marshal_records.take(reader.stream, n)
    raw = reader.stream.read(n)
    if len(raw) != n:
        raise EOFError('EOF read where not expected')
    return raw


def _read_byte(reader, tag=False):
    if reader.buffered:
        return _marshal_records.read_byte(reader.stream, tag)
    b = reader.stream.read(1)
    if not b:
        if tag:
            raise EOFError('EOF read where object expected')
        raise EOFError('EOF read where not expected')
    return b[0]


def _read_int(reader):
    if reader.buffered:
        return _marshal_records.read_int(reader.stream)
    return _struct.unpack('<i', _take(reader, 4))[0]


def _size(reader, what):
    n = _read_int(reader)
    if n < 0:
        _bad(what + ' size out of range')
    return n


def _read_long(reader):
    count = _read_int(reader)
    if count == -2147483648:
        _bad('long size out of range')
    n = 0
    for i in range(abs(count)):
        pair = _take(reader, 2)
        if pair[1] >= 128:
            _bad('digit out of range in long')
        digit = pair[0] + (pair[1] << 8)
        if digit == 0 and i == abs(count) - 1:
            _bad('unnormalized long data')
        n |= digit << (15 * i)
    return -n if count < 0 else n


def _read_float(reader, binary):
    if binary:
        return _struct.unpack('<d', _take(reader, 8))[0]
    return float(_take(reader, _read_byte(reader)).decode('ascii'))


def _read(reader, context='object', target=None, key=None):
    code = _read_byte(reader, True)
    # A fixed-width integer cannot refer back to its own slot.
    if code & 127 == ord('i'):
        value = _read_int(reader)
        if code & 128:
            reader.refs.append(value)
        return value
    tag = chr(code & 127)
    if tag == '0':
        if context == 'dict':
            return _null
        raise TypeError('NULL object in marshal data for ' + context)
    if tag == 'N':
        return None
    if tag == 'T':
        return True
    if tag == 'F':
        return False
    if tag == '.':
        return Ellipsis
    if tag == 'S':
        return StopIteration
    if tag == 'r':
        index = _read_int(reader)
        if index < 0 or index >= len(reader.refs):
            _bad('invalid reference')
        if reader.refs[index] is _pending:
            # A tuple can contain a list or dict that points back to it.
            if target is None:
                _bad('invalid reference')
            reader.fixups.append((target, key, index))
        return reader.refs[index]
    slot = None
    if code & 128:
        slot = len(reader.refs)
        reader.refs.append(_pending)
    value = _read_payload(reader, tag, slot)
    if slot is not None:
        reader.refs[slot] = value
    return value


def _integer_prefix(reader, n, values):
    # Only look ahead in a plain in-memory buffer. Restore the cursor
    # before returning so a following record remains available to load().
    if reader.buffered:
        _marshal_records.read_words(reader.stream, values, reader.refs, n)
        return
    if not reader.seekable:
        return
    while n >= 16:
        pos = reader.stream.tell()
        data = reader.stream.read(5 * min(n, 256))
        count = _marshal_records.read_words([data, 0], values, reader.refs, n)
        if count * 5 != len(data):
            reader.stream.seek(pos + count * 5)
            return
        if not count:
            return
        n -= count


def _read_payload(reader, tag, slot):
    if tag == 'I':
        return _struct.unpack('<q', _take(reader, 8))[0]
    if tag == 'l':
        return _read_long(reader)
    if tag in 'fg':
        return _read_float(reader, tag == 'g')
    if tag in 'xy':
        return complex(_read_float(reader, tag == 'y'), _read_float(reader, tag == 'y'))
    if tag == 's':
        return _take(reader, _size(reader, 'bytes object'))
    if tag in 'aAzZut':
        size = _read_byte(reader) if tag in 'zZ' else _size(reader, 'string')
        raw = _take(reader, size)
        if tag in 'ut':
            text = raw.decode('utf-8', 'surrogatepass')
        else:
            text = raw.decode('latin-1')
        return _sys.intern(text) if tag in 'AZt' else text
    if tag in '()':
        n = _read_byte(reader) if tag == ')' else _size(reader, 'tuple')
        values = []
        _integer_prefix(reader, n, values)
        for i in range(len(values), n):
            values.append(_read(reader, 'tuple'))
        return tuple(values)
    if tag == '[':
        values = []
        if slot is not None:
            reader.refs[slot] = values
        n = _size(reader, 'list')
        _integer_prefix(reader, n, values)
        for i in range(len(values), n):
            values.append(_read(reader, 'list', values, i))
        return values
    if tag == '{':
        mapping = {}
        if slot is not None:
            reader.refs[slot] = mapping
        while True:
            key = _read(reader, 'dict')
            if key is _null:
                break
            value = _read(reader, 'dict', mapping, key)
            if value is _null:
                break
            mapping[key] = value
        return mapping
    if tag in '<>':
        items = set()
        for i in range(_size(reader, 'set')):
            items.add(_read(reader, 'set'))
        return items if tag == '<' else frozenset(items)
    if tag == 'c':
        if not reader.allow_code:
            raise ValueError('unmarshalling code objects is disallowed')
        raise NotImplementedError('CPython code objects require the CPython VM')
    _bad('unknown type code')


def _finish(reader):
    value = _read(reader)
    for target, key, index in reader.fixups:
        target[key] = reader.refs[index]
    return value


def _buffer(data):
    if type(data) is not bytes:
        try:
            view = memoryview(data)
        except TypeError:
            raise TypeError("a bytes-like object is required, not '" + type(data).__name__ + "'") from None
        with view:
            if not view.c_contiguous:
                raise BufferError('memoryview: underlying buffer is not C-contiguous')
            data = view.tobytes()
    return data


def loads(bytes, /, *, allow_code=True):
    reader = _marshal_records.reader([_buffer(bytes), 0], allow_code, True, True)
    return _finish(reader)


def load(file, /, *, allow_code=True):
    probe = file.read(0)
    if not isinstance(probe, bytes):
        raise TypeError('file.read() returned not bytes but ' + type(probe).__name__)
    seekable = _plain_buffer(file)
    stream = file if seekable else _FileReader(file)
    return _finish(_marshal_records.reader(stream, allow_code, False, seekable))
