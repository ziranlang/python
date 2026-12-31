"""Python name completion without a terminal dependency.

Adapted from CPython 3.13's rlcompleter (see ../LICENSE-CPython.txt).
Resolve dotted identifiers directly, without evaluating expressions.
"""
from bisect import bisect_left
import builtins
import keyword
import sys

__all__ = ['Completer']


# ZX does not expose __text_signature__ for native callables. These public
# methods have an empty bound signature in CPython 3.13 (optional parameters
# still leave the opening parenthesis for further input).
_binary = 'capitalize isalnum isalpha isascii isdigit islower isspace istitle isupper lower swapcase title upper'
_no_args = {
    str: (_binary + ' casefold isdecimal isidentifier isnumeric isprintable').split(),
    bytes: _binary.split(),
    bytearray: (_binary + ' clear copy reverse').split(),
    list: ('clear', 'copy', 'reverse'),
    dict: ('clear', 'copy', 'items', 'keys', 'popitem', 'values'),
    set: ('clear', 'copy', 'pop'),
    frozenset: ('copy',),
    int: ('as_integer_ratio', 'bit_count', 'bit_length', 'conjugate', 'is_integer'),
    float: ('as_integer_ratio', 'conjugate', 'hex', 'is_integer'),
    complex: ('conjugate',),
    memoryview: ('release', 'tolist', 'toreadonly'),
}


def _matching_names(obj, prefix):
    # dir() returns sorted names. Search each fresh result so mutations between
    # completions remain visible without scanning every unrelated attribute.
    names = dir(obj)
    if not prefix:
        return names
    start = bisect_left(names, prefix)
    end = start
    while end < len(names) and names[end].startswith(prefix):
        end += 1
    return names[start:end]


class Completer:
    def __init__(self, namespace=None):
        if namespace and not isinstance(namespace, dict):
            raise TypeError('namespace must be a dictionary')
        self.use_main_ns = namespace is None
        if namespace is not None:
            self.namespace = namespace

    def complete(self, text, state):
        if self.use_main_ns and state == 0:
            main = sys.modules['__main__']
            self.namespace = {name: getattr(main, name) for name in dir(main)}
        if not text.strip():
            return '\t' if state == 0 else None
        if state == 0:
            self.matches = self.attr_matches(text) if '.' in text else self.global_matches(text)
        try:
            return self.matches[state]
        except IndexError:
            return None

    def _callable_postfix(self, value, name):
        if not callable(value):
            return name
        if (value is object or value is getattr(builtins, 'globals', None)
                or value is getattr(builtins, 'locals', None)):
            return name + '()'
        owner = getattr(value, '__self__', None)
        if getattr(value, '__name__', None) in _no_args.get(type(owner), ()):
            return name + '()'
        # Bound methods already supply their first positional argument.
        function = getattr(value, '__func__', value)
        code = getattr(function, '__code__', None)
        if code is not None and code.co_argcount == int(function is not value):
            # Neither *args nor **kwargs has an empty signature.
            if not code.co_kwonlyargcount and not code.co_flags & (0x04 | 0x08):
                return name + '()'
        return name + '('

    def global_matches(self, text):
        seen = {'__builtins__'}
        matches = []
        for word in keyword.kwlist + keyword.softkwlist:
            if word.startswith(text):
                seen.add(word)
                if word in ('finally', 'try'):
                    word += ':'
                elif word not in ('False', 'None', 'True', 'break', 'continue', 'pass', 'else', '_'):
                    word += ' '
                matches.append(word)
        for word, value in self.namespace.items():
            if word.startswith(text) and word not in seen:
                seen.add(word)
                matches.append(self._callable_postfix(value, word))
        for word in _matching_names(builtins, text):
            if word not in seen:
                matches.append(self._callable_postfix(getattr(builtins, word), word))
        return matches

    def attr_matches(self, text):
        expr, _, prefix = text.rpartition('.')
        parts = expr.split('.')
        if not all(part.isidentifier() for part in parts):
            return []
        try:
            root = parts[0]
            obj = self.namespace[root] if root in self.namespace else getattr(builtins, root)
            for part in parts[1:]:
                obj = getattr(obj, part)
        except Exception:
            return []
        words = [word for word in _matching_names(obj, prefix) if word != '__builtins__']
        # Show private names only when no less private alternatives match.
        if prefix == '' or prefix == '_':
            if not prefix:
                words = [word for word in words if not word.startswith('_')] or words
            words = [word for word in words if not word.startswith('__')] or words
        matches = []
        for word in words:
            name = expr + '.' + word
            if not isinstance(getattr(type(obj), word, None), property):
                value = getattr(obj, word, None)
                if value is None and isinstance(obj, type) and word in _no_args.get(obj, ()):
                    # Some native methods are only materialized on instances.
                    name += '('
                else:
                    name = self._callable_postfix(value, name)
            matches.append(name)
        return sorted(matches)
