"""Public CPython 3.13 instruction tables derived from the shared C99 adapters."""

import _opcode
from _opcode import stack_effect
from _opcode_metadata import HAVE_ARGUMENT, MIN_INSTRUMENTED_OPCODE, opmap

__all__ = ['cmp_op', 'stack_effect', 'hascompare', 'opname', 'opmap',
           'HAVE_ARGUMENT', 'EXTENDED_ARG', 'hasarg', 'hasconst', 'hasname',
           'hasjump', 'hasjrel', 'hasjabs', 'hasfree', 'haslocal', 'hasexc']

cmp_op = ('<', '<=', '==', '!=', '>', '>=')
EXTENDED_ARG = opmap['EXTENDED_ARG']
hascompare = [opmap['COMPARE_OP']]


def _names():
    # Pseudo instructions can have a code above 255. Leave gaps addressable.
    result = ['<' + str(i) + '>' for i in range(max(opmap.values()) + 1)]
    for name, code in opmap.items():
        result[code] = name
    return result


def _matching(predicate):
    # Classification lists follow the map's insertion order, independent of
    # how opcode numbers were assigned.
    return [code for code in opmap.values() if predicate(code)]


opname = _names()
hasarg = _matching(_opcode.has_arg)
hasconst = _matching(_opcode.has_const)
hasname = _matching(_opcode.has_name)
hasjump = _matching(_opcode.has_jump)
hasjrel = hasjump
hasjabs = []
hasfree = _matching(_opcode.has_free)
haslocal = _matching(_opcode.has_local)
hasexc = _matching(_opcode.has_exc)
