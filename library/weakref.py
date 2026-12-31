"""Weak references: the collector here has no counter, so a reference answers
as a plain wrapper and the bookkeeping calls give their honest minimum."""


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


class ref:
    def __new__(cls, value, callback=None):
        kind = type(value)
        if not _supports_ref(kind):
            raise TypeError("cannot create weak reference to '" + kind.__name__ + "' object")
        self = object.__new__(cls)
        self._weak_value = value
        self._weak_callback = callback
        return self

    def __call__(self):
        return self._weak_value


class proxy:
    def __new__(cls, value, callback=None):
        return value


def getweakrefcount(value):
    return 0


def getweakrefs(value):
    return []


class finalize:
    """Explicit finalizer handles. ZX has no collection or shutdown hooks yet."""

    def __init__(self, obj, func, /, *args, **kwargs):
        self._state = (ref(obj, self), func, args, kwargs)
        self._atexit = True

    def __call__(self, _=None):
        state = self._state
        if state is not None:
            # Consume before dispatch, including recursive calls and failures.
            self._state = None
            target, func, args, kwargs = state
            return func(*args, **kwargs)

    def peek(self):
        if self._state is not None:
            target, func, args, kwargs = self._state
            obj = target()
            if obj is not None:
                return obj, func, args, kwargs or {}

    def detach(self):
        pending = self.peek()
        if pending is not None:
            self._state = None
        return pending

    @property
    def alive(self):
        return self._state is not None

    @property
    def atexit(self):
        return self.alive and self._atexit

    @atexit.setter
    def atexit(self, value):
        if self.alive:
            self._atexit = bool(value)


class WeakKeyDictionary:
    def __init__(self):
        self.data = {}

    def __getitem__(self, key):
        return self.data[key]

    def __setitem__(self, key, value):
        self.data[key] = value

    def __contains__(self, key):
        return key in self.data

    def get(self, key, default=None):
        return self.data.get(key, default)

    def __len__(self):
        return len(self.data)


class WeakValueDictionary:
    def __init__(self):
        self.data = {}

    def __getitem__(self, key):
        return self.data[key]

    def __setitem__(self, key, value):
        self.data[key] = value

    def __contains__(self, key):
        return key in self.data

    def get(self, key, default=None):
        return self.data.get(key, default)

    def __len__(self):
        return len(self.data)
