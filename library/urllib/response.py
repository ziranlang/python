"""Stream wrappers for URL responses. Adapted from CPython 3.13 (PSF)."""

__all__ = ['addbase', 'addclosehook', 'addinfo', 'addinfourl']


class addbase:
    def __init__(self, fp):
        self.fp = fp
        self.file = fp
        self.name = '<urllib response>'

    def __getattr__(self, name):
        return getattr(self.file, name)

    def __iter__(self):
        yield from self.file

    def __next__(self):
        return next(self.file)

    def __enter__(self):
        if self.fp.closed:
            raise ValueError('I/O operation on closed file')
        return self

    def __exit__(self, exc_type, exc, tb):
        self.close()

    def close(self):
        self.file.close()

    def __repr__(self):
        return '<%s at %r whose fp = %r>' % (type(self).__name__, id(self), self.file)


class addclosehook(addbase):
    def __init__(self, fp, closehook, *hookargs):
        super().__init__(fp)
        self.closehook = closehook
        self.hookargs = hookargs

    def close(self):
        try:
            hook = self.closehook
            if hook:
                args = self.hookargs
                self.closehook = self.hookargs = None
                hook(*args)
        finally:
            super().close()


class addinfo(addbase):
    def __init__(self, fp, headers):
        super().__init__(fp)
        self.headers = headers

    def info(self):
        return self.headers


class addinfourl(addinfo):
    def __init__(self, fp, headers, url, code=None):
        super().__init__(fp, headers)
        self.url = url
        self.code = code

    @property
    def status(self):
        return self.code

    def getcode(self):
        return self.code

    def geturl(self):
        return self.url
