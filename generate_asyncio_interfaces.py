#!/usr/bin/env python3
"""Check the abstract asyncio contracts against the pinned CPython version."""
import argparse
import ast
import asyncio
import enum
import inspect
from pathlib import Path
import sys
import textwrap


# Only the CPython base interfaces belong here. Concrete event loops, servers,
# watchers and protocols must implement their own operations.
INTERFACES = (
    'BaseTransport', 'ReadTransport', 'WriteTransport', 'Transport',
    'DatagramTransport', 'SubprocessTransport', 'AbstractServer',
    'AbstractEventLoopPolicy', 'AbstractChildWatcher', 'AbstractEventLoop',
)
START = '# Begin generated asyncio interfaces.'
END = '# End generated asyncio interfaces.'

# Non-abstract behavior remains explicit. In particular, the calls below
# dispatch to the subclass, including a user-defined transport or server.
IMPLEMENTATIONS = {
    'BaseTransport.__init__': 'self._extra = {} if extra is None else extra',
    'BaseTransport.get_extra_info': 'return self._extra.get(name, default)',
    'WriteTransport.writelines': 'self.write(b"".join(list_of_data))',
    'AbstractServer.__aenter__': 'return self',
    'AbstractServer.__aexit__': 'self.close()\nawait self.wait_closed()',
    'AbstractEventLoop.call_soon': 'return self.call_later(0, callback, *args, context=context)',
}


def method_body(cls, name, method):
    key = f'{cls.__name__}.{name}'
    if key in IMPLEMENTATIONS:
        return IMPLEMENTATIONS[key]
    # Never turn a method with actual behavior into an abstract operation.
    node = ast.parse(textwrap.dedent(inspect.getsource(method))).body[0]
    body = node.body[1:] if ast.get_docstring(node) is not None else node.body
    if len(body) != 1 or ast.unparse(body[0]) not in (
            'raise NotImplementedError', 'raise NotImplementedError()'):
        raise ValueError(f'Review the implementation of {key}')
    return 'raise NotImplementedError()'


def generate():
    if sys.implementation.name != 'cpython' or sys.version_info[:3] != (3, 13, 5):
        raise RuntimeError('Run with CPython 3.13.5')
    lines = [START, '# Only abstract operations raise. See generate_asyncio_interfaces.py.']
    for name in INTERFACES:
        cls = getattr(asyncio, name)
        parents = ', '.join(base.__name__ for base in cls.__bases__ if base is not object)
        bases = f'({parents})' if parents else ''
        lines.extend(['', '', f'class {name}{bases}:'])
        methods = [(key, method) for key, method in vars(cls).items() if inspect.isfunction(method)]
        if not methods:
            if name != 'Transport' or not parents:
                raise ValueError(name)
            lines.append('    pass')
        for i, (key, method) in enumerate(methods):
            sig = inspect.signature(method)
            # The two socket IntEnum defaults have the same integer ABI.
            params = [p.replace(default=int(p.default)) if isinstance(p.default, enum.Enum) else p
                      for p in sig.parameters.values()]
            prefix = 'async ' if inspect.iscoroutinefunction(method) else ''
            if i:
                lines.append('')
            lines.append(f'    {prefix}def {key}{sig.replace(parameters=params)}:')
            lines.append(textwrap.indent(method_body(cls, key, method), '        '))
    return '\n'.join([*lines, '', '', END])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    options = parser.parse_args()
    path = Path(__file__).with_name('asyncio_sync.py')
    source = path.read_text()
    a, b = source.index(START), source.index(END) + len(END)
    updated = source[:a] + generate() + source[b:]
    if options.check:
        if updated != source:
            raise SystemExit('Stale asyncio base contracts')
    else:
        path.write_text(updated)
