"""Line-oriented Apple system log streams for an embedding host's log callback.

Adapted from CPython 3.13.5 Lib/_apple_support.py. See LICENSE-CPython.txt.
"""
import io
import sys


def init_streams(log_write, stdout_level, stderr_level):
    errors = sys.stderr.errors
    sys.stdout = SystemLog(log_write, stdout_level, errors=errors)
    sys.stderr = SystemLog(log_write, stderr_level, errors=errors)


class LogStream(io.RawIOBase):
    def __init__(self, log_write, level):
        super().__init__()
        self.log_write = log_write
        self.level = level

    def __repr__(self):
        return f'<LogStream (level {self.level!r})>'

    def writable(self):
        return True

    def write(self, b):
        if type(b) is not bytes:
            try:
                b = bytes(memoryview(b))
            except TypeError:
                raise TypeError(f'write() argument must be bytes-like, not {type(b).__name__}') from None
        if b:
            # Avoid a C string terminator without changing the byte count reported to Python.
            self.log_write(self.level, b.replace(b'\0', b'\xc0\x80'))
        return len(b)


class SystemLog(io.TextIOWrapper):
    def __init__(self, log_write, level, **kwargs):
        kwargs.setdefault('encoding', 'UTF-8')
        kwargs.setdefault('line_buffering', True)
        super().__init__(LogStream(log_write, level), **kwargs)

    def __repr__(self):
        return f'<SystemLog (level {self.buffer.level})>'

    @property
    def closed(self):
        return self.buffer.closed

    def write(self, s):
        if not isinstance(s, str):
            raise TypeError(f'write() argument must be str, not {type(s).__name__}')
        text = str.__str__(s)
        for line in text.splitlines(keepends=True):
            super().write(line)
        return len(text)
