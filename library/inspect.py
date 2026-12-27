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
    return isinstance(value, types.FunctionType)


def ismodule(value):
    return isinstance(value, types.ModuleType)


def isclass(value):
    return isinstance(value, type)


def signature(value):
    raise NotImplementedError('signature is not available here')
