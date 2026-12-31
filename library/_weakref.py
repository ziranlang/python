"""Live references. ZX retains the target and has no weak-reference registry."""


def _supports_ref(kind):
    # Subclasses of variable-sized tuples, integers and bytes cannot add a
    # weak reference slot. List and dict subclasses can add one normally.
    if issubclass(kind, (int, tuple, bytes)):
        return False
    for base in kind.__mro__:
        if base in (object, type(None), list, dict, str, bytearray, float,
                    complex, range, slice, type(Ellipsis), type(NotImplemented)):
            continue
        slots = vars(base).get('__slots__')
        if isinstance(slots, str):
            slots = (slots,)
        if slots is None or '__weakref__' in slots:
            return True
    return False


class ReferenceType:
    def __new__(cls, *args, **kwargs):
        if kwargs:
            raise TypeError('ref() takes no keyword arguments')
        if not args:
            raise TypeError('__new__ expected at least 1 argument, got 0')
        if len(args) > 2:
            raise TypeError(f'__new__ expected at most 2 arguments, got {len(args)}')
        value = args[0]
        callback = args[1] if len(args) == 2 else None
        kind = type(value)
        if not _supports_ref(kind):
            raise TypeError("cannot create weak reference to '" + kind.__name__ + "' object")
        self = object.__new__(cls)
        self._weak_value = value
        self._weak_callback = callback
        return self

    def __call__(self):
        return self._weak_value

    @property
    def __callback__(self):
        return self._weak_callback

    def __hash__(self):
        if not hasattr(self, '_weak_hash'):
            self._weak_hash = hash(self._weak_value)
        return self._weak_hash

    def __eq__(self, other):
        if not isinstance(other, ReferenceType):
            return NotImplemented
        return self._weak_value == other._weak_value

    def __ne__(self, other):
        if not isinstance(other, ReferenceType):
            return NotImplemented
        return self._weak_value != other._weak_value


ReferenceType.__module__ = 'weakref'
ref = ReferenceType


class proxy:
    def __new__(cls, value, callback=None):
        return value


def getweakrefcount(value):
    return 0


def getweakrefs(value):
    return []
