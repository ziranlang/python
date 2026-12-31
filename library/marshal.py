"""Python 3.13 marshal data records, versions 0 through 4.

Only use with trusted input. Code objects depend on the CPython VM and
cannot be represented by a portable image.
"""
import io as _io
import operator as _operator
import struct as _struct
import sys as _sys

version = 4
_null = object()
_pending = object()


def _bad(message):
    raise ValueError('bad marshal data (' + message + ')')


class _Writer:
    def __init__(self, format):
        self.format = _operator.index(format)
        self.data = bytearray()
        self.refs = {}
        self.active = set()

    def _int(self, n):
        self.data.extend(_struct.pack('<i', n))

    def _float(self, value):
        if self.format >= 2:
            self.data.extend(_struct.pack('<d', value))
        else:
            digits = format(value, '.17g').encode('ascii')
            self.data.append(len(digits))
            self.data.extend(digits)

    def _long(self, value):
        n = abs(value)
        count = (n.bit_length() + 14) // 15
        self._int(-count if value < 0 else count)
        for i in range(count):
            digit = n & 32767
            self.data.append(digit & 255)
            self.data.append(digit >> 8)
            n >>= 15

    def write(self, obj):
        if obj is None:
            self.data.append(ord('N'))
            return
        if obj is True:
            self.data.append(ord('T'))
            return
        if obj is False:
            self.data.append(ord('F'))
            return
        if obj is StopIteration:
            self.data.append(ord('S'))
            return
        if obj is Ellipsis:
            self.data.append(ord('.'))
            return
        key = id(obj)
        if self.format >= 3:
            # Keep the original alive. In contrast to CPython, ZX has no
            # reference count with which to omit single-owner values.
            if key in self.refs and self.refs[key][0] is obj:
                self.data.append(ord('r'))
                self._int(self.refs[key][1])
                return
            self.refs[key] = (obj, len(self.refs))
            flag = 128
        else:
            flag = 0
        # Integer records have no children, so older formats need no cycle guard.
        if type(obj) is int:
            if -2147483648 <= obj <= 2147483647:
                self.data.extend(_struct.pack('<Bi', ord('i') | flag, obj))
            else:
                self.data.append(ord('l') | flag)
                self._long(obj)
        elif flag:
            self._payload(obj, flag)
        else:
            if key in self.active:
                raise ValueError('object too deeply nested to marshal')
            self.active.add(key)
            try:
                self._payload(obj, 0)
            finally:
                self.active.remove(key)

    def _sequence(self, items):
        # Integer and reference records share the same five-byte layout.
        # Assign reference numbers in order, before traversing another child.
        records = []
        refs = self.refs
        tracked = self.format >= 3
        integer_tag = ord('i') | (128 if tracked else 0)
        reference_tag = ord('r')

        def flush():
            self.data.extend(_struct.pack('<' + 'Bi' * (len(records) // 2), *records))
            records.clear()

        for item in items:
            if type(item) is int and -2147483648 <= item <= 2147483647:
                tag = integer_tag
                if tracked:
                    key = id(item)
                    if key in refs and refs[key][0] is item:
                        tag = reference_tag
                        item = refs[key][1]
                    else:
                        refs[key] = (item, len(refs))
                records.append(tag)
                records.append(item)
                if len(records) == 64:
                    flush()
            else:
                if records:
                    flush()
                self.write(item)
        if records:
            flush()

    def _payload(self, obj, flag):
        kind = type(obj)
        out = self.data
        if kind is float:
            out.append(ord('g' if self.format >= 2 else 'f') | flag)
            self._float(obj)
        elif kind is complex:
            out.append(ord('y' if self.format >= 2 else 'x') | flag)
            self._float(obj.real)
            self._float(obj.imag)
        elif kind is str:
            if self.format >= 4 and obj.isascii():
                if len(obj) < 256:
                    out.append(ord('z') | flag)
                    out.append(len(obj))
                else:
                    out.append(ord('a') | flag)
                    self._int(len(obj))
                out.extend(obj.encode('ascii'))
            else:
                raw = obj.encode('utf-8', 'surrogatepass')
                out.append(ord('u') | flag)
                self._int(len(raw))
                out.extend(raw)
        elif kind is dict:
            out.append(ord('{') | flag)
            for name, value in obj.items():
                self.write(name)
                self.write(value)
            out.append(ord('0'))
        elif kind in (list, tuple, set, frozenset):
            if kind is tuple and self.format >= 4 and len(obj) < 256:
                out.append(ord(')') | flag)
                out.append(len(obj))
            else:
                tag = '(' if kind is tuple else '[' if kind is list else '<' if kind is set else '>'
                out.append(ord(tag) | flag)
                self._int(len(obj))
            if kind is set or kind is frozenset:
                # The sort key has its own isolated reference table.
                obj = sorted(obj, key=lambda item: dumps(item, self.format))
            if len(obj) >= 16:
                self._sequence(obj)
            else:
                for item in obj:
                    self.write(item)
        else:
            try:
                with memoryview(obj) as view:
                    if not view.c_contiguous:
                        raise ValueError('unmarshallable object')
                    raw = view.tobytes()
            except TypeError:
                raise ValueError('unmarshallable object') from None
            out.append(ord('s') | flag)
            self._int(len(raw))
            out.extend(raw)


def dumps(value, version=version, /, *, allow_code=True):
    writer = _Writer(version)
    writer.write(value)
    return bytes(writer.data)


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


class _Reader:
    def __init__(self, stream, allow_code, buffered):
        self.seekable = buffered or _plain_buffer(stream)
        self.stream = stream if self.seekable else _FileReader(stream)
        self.allow_code = allow_code
        self.buffered = buffered
        self.refs = []
        self.fixups = []

    def _take(self, n):
        raw = self.stream.read(n)
        if len(raw) != n:
            if self.buffered:
                raise EOFError('marshal data too short')
            raise EOFError('EOF read where not expected')
        return raw

    def _byte(self, tag=False):
        b = self.stream.read(1)
        if not b:
            if tag:
                raise EOFError('EOF read where object expected')
            raise EOFError('EOF read where not expected')
        return b[0]

    def _int(self):
        return _struct.unpack('<i', self._take(4))[0]

    def _size(self, what):
        n = self._int()
        if n < 0:
            _bad(what + ' size out of range')
        return n

    def _long(self):
        count = self._int()
        if count == -2147483648:
            _bad('long size out of range')
        n = 0
        for i in range(abs(count)):
            pair = self._take(2)
            if pair[1] >= 128:
                _bad('digit out of range in long')
            digit = pair[0] + (pair[1] << 8)
            if digit == 0 and i == abs(count) - 1:
                _bad('unnormalized long data')
            n |= digit << (15 * i)
        return -n if count < 0 else n

    def _float(self, binary):
        if binary:
            return _struct.unpack('<d', self._take(8))[0]
        return float(self._take(self._byte()).decode('ascii'))

    def read(self, context='object', target=None, key=None):
        code = self._byte(True)
        # A fixed-width integer cannot refer back to its own slot.
        if code & 127 == ord('i'):
            value = self._int()
            if code & 128:
                self.refs.append(value)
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
            index = self._int()
            if index < 0 or index >= len(self.refs):
                _bad('invalid reference')
            if self.refs[index] is _pending:
                # A tuple can contain a list or dict that points back to it.
                if target is None:
                    _bad('invalid reference')
                self.fixups.append((target, key, index))
            return self.refs[index]
        slot = None
        if code & 128:
            slot = len(self.refs)
            self.refs.append(_pending)
        value = self._payload(tag, slot)
        if slot is not None:
            self.refs[slot] = value
        return value

    def _integer_prefix(self, n, values):
        # Only look ahead in a plain in-memory buffer. Restore the cursor
        # before returning so a following record remains available to load().
        if not self.seekable:
            return
        while n >= 16:
            pos = self.stream.tell()
            data = self.stream.read(5 * min(n, 256))
            # Stop before a partial record or a different reference flag.
            # The scalar decoder handles any following tag and EOF diagnostics.
            tags = data[:len(data) // 5 * 5:5]
            first = tags[:1]
            count = 0
            if first in (b'i', b'\xe9'):
                count = len(tags) - len(tags.lstrip(first))
            if count < 16:
                self.stream.seek(pos)
                return
            if count * 5 != len(data):
                self.stream.seek(pos + count * 5)
                data = data[:count * 5]
            integers = _struct.unpack('<' + 'xi' * count, data)
            values.extend(integers)
            if first == b'\xe9':
                self.refs.extend(integers)
            n -= count

    def _payload(self, tag, slot):
        if tag == 'I':
            return _struct.unpack('<q', self._take(8))[0]
        if tag == 'l':
            return self._long()
        if tag in 'fg':
            return self._float(tag == 'g')
        if tag in 'xy':
            return complex(self._float(tag == 'y'), self._float(tag == 'y'))
        if tag == 's':
            return self._take(self._size('bytes object'))
        if tag in 'aAzZut':
            size = self._byte() if tag in 'zZ' else self._size('string')
            raw = self._take(size)
            if tag in 'ut':
                text = raw.decode('utf-8', 'surrogatepass')
            else:
                text = raw.decode('latin-1')
            return _sys.intern(text) if tag in 'AZt' else text
        if tag in '()':
            n = self._byte() if tag == ')' else self._size('tuple')
            values = []
            self._integer_prefix(n, values)
            for i in range(len(values), n):
                values.append(self.read('tuple'))
            return tuple(values)
        if tag == '[':
            values = []
            if slot is not None:
                self.refs[slot] = values
            n = self._size('list')
            self._integer_prefix(n, values)
            for i in range(len(values), n):
                values.append(self.read('list', values, i))
            return values
        if tag == '{':
            mapping = {}
            if slot is not None:
                self.refs[slot] = mapping
            while True:
                key = self.read('dict')
                if key is _null:
                    break
                value = self.read('dict', mapping, key)
                if value is _null:
                    break
                mapping[key] = value
            return mapping
        if tag in '<>':
            items = set()
            for i in range(self._size('set')):
                items.add(self.read('set'))
            return items if tag == '<' else frozenset(items)
        if tag == 'c':
            if not self.allow_code:
                raise ValueError('unmarshalling code objects is disallowed')
            raise NotImplementedError('CPython code objects require the CPython VM')
        _bad('unknown type code')

    def finish(self):
        value = self.read()
        for target, key, index in self.fixups:
            target[key] = self.refs[index]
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
    with _io.BytesIO(_buffer(bytes)) as stream:
        return _Reader(stream, allow_code, True).finish()


def load(file, /, *, allow_code=True):
    probe = file.read(0)
    if not isinstance(probe, bytes):
        raise TypeError('file.read() returned not bytes but ' + type(probe).__name__)
    return _Reader(file, allow_code, False).finish()
