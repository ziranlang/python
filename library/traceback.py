"""The parts of CPython's traceback module that don't need stack frames: a program
keeps the text of its errors, and no traceback objects.

Licensed as CPython: see ../LICENSE-CPython.txt.
"""
import sys

__all__ = ['extract_tb', 'format_exception',
           'format_exception_only', 'format_list', 'format_tb', 'print_exc',
           'format_exc', 'print_exception', 'print_tb',
           'clear_frames', 'StackSummary', 'TracebackException', 'walk_tb']

_cause_message = (
    "\nThe above exception was the direct cause "
    "of the following exception:\n\n")
_context_message = (
    "\nDuring handling of the above exception, "
    "another exception occurred:\n\n")
_sentinel = object()


class StackSummary(list):
    def format(self, **kwargs):
        return []


def _pair(exc, value):
    if value is _sentinel:
        if exc is not None and not isinstance(exc, BaseException):
            raise TypeError("Exception expected for value, %s found"
                            % type(exc).__name__)
        return exc
    return value


def _some_str(value, what, func=str):
    try:
        return func(value)
    except:
        return f'<{what} {func.__name__}() failed>'


class TracebackException:
    def __init__(self, exc_type, exc_value, exc_traceback, *, limit=None,
                 lookup_lines=True, capture_locals=False, compact=False,
                 max_group_width=15, max_group_depth=10, save_exc_type=True, _seen=None):
        _seen = set() if _seen is None else _seen
        _seen.add(id(exc_value))
        self.exc_type = exc_type
        self.stack = StackSummary()
        self._str = _some_str(exc_value, 'exception')
        self.__notes__ = getattr(exc_value, '__notes__', None)
        self.__suppress_context__ = (exc_value.__suppress_context__
                                     if exc_value is not None else False)
        self.__cause__ = self.__context__ = self.exceptions = None
        if exc_value is None:
            return
        cause, context = exc_value.__cause__, exc_value.__context__
        if cause is not None and id(cause) not in _seen:
            self.__cause__ = TracebackException(type(cause), cause, None, _seen=_seen)
        if (context is not None and id(context) not in _seen and
                (not compact or (self.__cause__ is None and
                                 not self.__suppress_context__))):
            self.__context__ = TracebackException(type(context), context, None,
                                                  _seen=_seen)
        if isinstance(exc_value, BaseExceptionGroup):
            self.exceptions = [TracebackException(type(e), e, None, _seen=_seen)
                               for e in exc_value.exceptions]

    @classmethod
    def from_exception(cls, exc, *args, **kwargs):
        return cls(type(exc), exc, exc.__traceback__, *args, **kwargs)

    @property
    def exc_type_str(self):
        if self.exc_type is None:
            return None
        module = self.exc_type.__module__
        name = self.exc_type.__qualname__
        return name if module in ("__main__", "builtins") else module + '.' + name

    def __str__(self):
        return self._str

    def format_exception_only(self, *, show_group=False, _depth=0, **kwargs):
        indent = 3 * _depth * ' '
        if self.exc_type is None:
            yield indent + "NoneType: None\n"
            return
        name = self.exc_type_str
        for line in (f"{name}: {self._str}" if self._str else name).split('\n'):
            yield indent + line + '\n'
        if self.__notes__ is not None:
            for note in self.__notes__:
                for line in _some_str(note, 'note').split('\n'):
                    yield indent + line + '\n'
        if self.exceptions and show_group:
            for one in self.exceptions:
                yield from one.format_exception_only(show_group=show_group,
                                                     _depth=_depth + 1)

    def format(self, *, chain=True, **kwargs):
        if chain:
            if self.__cause__ is not None:
                yield from self.__cause__.format(chain=chain)
                yield _cause_message
            elif self.__context__ is not None and not self.__suppress_context__:
                yield from self.__context__.format(chain=chain)
                yield _context_message
        yield from self.format_exception_only()

    def print(self, *, file=None, chain=True, **kwargs):
        for line in self.format(chain=chain):
            print(line, file=sys.stderr if file is None else file, end="")


def format_exception(exc, /, value=_sentinel, tb=_sentinel, limit=None, chain=True,
                     **kwargs):
    value = _pair(exc, value)
    return list(TracebackException(type(value), value, None, compact=True)
                .format(chain=chain))


def print_exception(exc, /, value=_sentinel, tb=_sentinel, limit=None, file=None,
                    chain=True, **kwargs):
    value = _pair(exc, value)
    TracebackException(type(value), value, None, compact=True).print(file=file,
                                                                     chain=chain)


def format_exception_only(exc, /, value=_sentinel, *, show_group=False, **kwargs):
    value = _pair(exc, value)
    return list(TracebackException(type(value), value, None, compact=True)
                .format_exception_only(show_group=show_group))


def format_exc(limit=None, chain=True):
    return "".join(format_exception(sys.exception(), chain=chain))


def print_exc(limit=None, file=None, chain=True):
    print_exception(sys.exception(), file=file, chain=chain)


def walk_tb(tb):
    return iter(())


def extract_tb(tb, limit=None):
    return StackSummary()


def format_tb(tb, limit=None):
    return []


def format_list(extracted_list):
    return []


def print_tb(tb, limit=None, file=None):
    pass


def clear_frames(tb):
    pass
