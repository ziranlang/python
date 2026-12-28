"""Coroutine recognition shared with the program's inspect module."""

import inspect
from _asyncio import iscoroutine


_is_coroutine = object()


def iscoroutinefunction(func):
    return (inspect.iscoroutinefunction(func)
            or getattr(func, '_is_coroutine', None) is _is_coroutine)
