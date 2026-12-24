"""A small inspect: the predicates and readers the standard tests reach."""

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
    return hasattr(value, '__code__') and hasattr(value, '__name__')


def ismodule(value):
    return hasattr(value, '__dict__') and hasattr(value, '__name__') and hasattr(value, '__spec__')


def isclass(value):
    return hasattr(value, '__mro__') and hasattr(value, '__name__') and hasattr(value, '__bases__')


def signature(value):
    raise NotImplementedError('signature is not available here')
