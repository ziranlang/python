"""Reference wrappers, mappings and explicit finalizers."""
from _weakref import ReferenceType, getweakrefcount, getweakrefs, proxy, ref
from _weakrefset import WeakSet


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
