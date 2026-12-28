"""A small inspect: the predicates and readers the standard tests reach."""

import functools
import types


def isawaitable(value):
    if isinstance(value, types.CoroutineType):
        return True
    if hasattr(value, '__await__'):
        return True
    return False


def isdatadescriptor(value):
    return hasattr(value, '__get__') and (hasattr(value, '__set__') or hasattr(value, '__delete__'))


def isfunction(value):
    return isinstance(value, types.FunctionType)


CO_COROUTINE = 0x80
_is_coroutine_mark = object()
_missing = object()


def _functionlike(obj):
    if not callable(obj) or isclass(obj):
        return False
    name = getattr(obj, '__name__', None)
    code = getattr(obj, '__code__', None)
    defaults = getattr(obj, '__defaults__', _missing)
    keywords = getattr(obj, '__kwdefaults__', _missing)
    annotations = getattr(obj, '__annotations__', None)
    return (isinstance(name, str) and isinstance(code, types.CodeType)
            and (defaults is None or isinstance(defaults, tuple))
            and (keywords is None or isinstance(keywords, dict))
            and (annotations is None or isinstance(annotations, dict)))


def markcoroutinefunction(func):
    if hasattr(func, '__func__'):
        func = func.__func__
    func._is_coroutine_marker = _is_coroutine_mark
    return func


def iscoroutinefunction(obj):
    # A partial of a bound method uses its underlying function's code. The
    # explicit marker, however, belongs to the callable after unwrapping.
    while isinstance(obj, types.MethodType):
        obj = obj.__func__
    while isinstance(obj, functools.partial):
        obj = obj.func
    target = obj
    while isinstance(target, types.MethodType):
        target = target.__func__
    if isinstance(target, (types.FunctionType, types.BuiltinFunctionType)):
        if getattr(target, '$pythonCoroutine', False) is True:
            return True
    if isfunction(target) or _functionlike(target):
        code = getattr(target, '__code__', None)
        if code is not None and code.co_flags & CO_COROUTINE:
            return True
    return getattr(obj, '_is_coroutine_marker', None) is _is_coroutine_mark


def ismodule(value):
    return isinstance(value, types.ModuleType)


def isclass(value):
    return isinstance(value, type)


def signature(value):
    raise NotImplementedError('signature is not available here')
