"""Weak references: the collector here has no counter, so a reference answers
as a plain wrapper and the bookkeeping calls give their honest minimum."""


class ref:
    def __new__(cls, value, callback=None):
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


def finalize(value, function, *args, **kwargs):
    function(value, *args, **kwargs)
    return None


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
