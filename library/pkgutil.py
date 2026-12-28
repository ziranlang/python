"""Package discovery for Python source trees and ZIP archives.

Adapted from CPython 3.13.5 Lib/pkgutil.py, see LICENSE-CPython.txt.
Discovery reads directory entries without importing the discovered files.
Names resolve against the modules linked into the running ZX image.
"""

import importlib
import os
import sys
import zipimport
from collections import namedtuple

ModuleInfo = namedtuple('ModuleInfo', 'module_finder name ispkg')


def _module_name(filename):
    # Recognizing a file during enumeration does not load its code.
    for suffix in ('.py', '.pyc', '.cpython-313-x86_64-linux-gnu.so', '.abi3.so', '.so'):
        if filename.endswith(suffix):
            return filename[:-len(suffix)]
    return None


def _contents(path):
    try:
        return os.listdir(path)
    except OSError:
        return []


class _Directory:
    def __init__(self, path):
        self.path = os.path.abspath(path)

    def iter_modules(self, prefix):
        # A package sorts before the module of the same name.
        seen = set()
        for filename in sorted(_contents(self.path)):
            name = _module_name(filename)
            if name in seen or name == '__init__':
                continue
            if name and '.' not in name:
                seen.add(name)
                yield prefix + name, False
            elif not name and '.' not in filename:
                folder = os.path.join(self.path, filename)
                if os.path.isdir(folder):
                    for child in _contents(folder):
                        if _module_name(child) == '__init__':
                            seen.add(filename)
                            yield prefix + filename, True
                            break

    def portion(self, name):
        folder = os.path.join(self.path, name)
        if os.path.isdir(folder):
            if any(_module_name(f) == '__init__' for f in _contents(folder)):
                return folder
            # An ordinary module shadows a namespace package in this entry.
            if not any(_module_name(f) == name for f in _contents(self.path)):
                return folder
        return None


def _zip_modules(finder, prefix):
    seen = set()
    for entry in sorted(finder._get_files()):
        if not entry.startswith(finder.prefix):
            continue
        parts = entry[len(finder.prefix):].split('/')
        if len(parts) == 2 and parts[1].startswith('__init__.py'):
            name = parts[0]
            ispkg = True
        elif len(parts) == 1:
            name = _module_name(parts[0])
            if not name or name == '__init__' or '.' in name:
                continue
            ispkg = False
        else:
            continue
        if name not in seen:
            seen.add(name)
            yield prefix + name, ispkg


def _zip_portion(finder, name):
    folder = finder.prefix + name
    try:
        if not finder.is_package(name):
            return None
    except zipimport.ZipImportError:
        if folder + '/' not in finder._get_files():
            return None
    return os.path.join(finder.archive, folder)


_finders = {}


def get_importer(path_item):
    path = os.fsdecode(path_item)
    if path in _finders:
        return _finders[path]
    if os.path.isdir(path or '.'):
        finder = _Directory(path or '.')
    else:
        try:
            finder = zipimport.zipimporter(path)
        except zipimport.ZipImportError:
            return None
    _finders[path] = finder
    return finder


def iter_importers(fullname=''):
    if fullname.startswith('.'):
        raise ImportError('Relative module name %r not supported' % fullname)
    if '.' in fullname:
        package = importlib.import_module(fullname.rpartition('.')[0])
        paths = getattr(package, '__path__', ())
    else:
        paths = sys.path
    for item in paths:
        yield get_importer(item)


def iter_importer_modules(importer, prefix=''):
    if isinstance(importer, zipimport.zipimporter):
        return _zip_modules(importer, prefix)
    if hasattr(importer, 'iter_modules'):
        return importer.iter_modules(prefix)
    return []


def iter_modules(path=None, prefix=''):
    if path is None:
        importers = iter_importers()
    elif isinstance(path, str):
        raise ValueError('path must be None or list of paths to look for modules in')
    else:
        importers = map(get_importer, path)
    seen = set()
    for finder in importers:
        for name, ispkg in iter_importer_modules(finder, prefix):
            if name not in seen:
                seen.add(name)
                yield ModuleInfo(finder, name, ispkg)


def walk_packages(path=None, prefix='', onerror=None):
    seen = set()
    for info in iter_modules(path, prefix):
        yield info
        if not info.ispkg:
            continue
        try:
            package = importlib.import_module(info.name)
        except ImportError:
            if onerror is not None:
                onerror(info.name)
        except Exception:
            if onerror is None:
                raise
            onerror(info.name)
        else:
            paths = []
            for item in getattr(package, '__path__', ()):
                if item not in seen:
                    paths.append(item)
                    seen.add(item)
            yield from walk_packages(paths, info.name + '.', onerror)


def extend_path(path, name):
    if not isinstance(path, list):
        return path
    result = path[:]
    parent, _, leaf = name.rpartition('.')
    if parent:
        try:
            search = sys.modules[parent].__path__
        except (KeyError, AttributeError):
            return result
    else:
        search = sys.path
    for directory in search:
        if not isinstance(directory, str):
            continue
        finder = get_importer(directory)
        if finder is not None:
            if isinstance(finder, zipimport.zipimporter):
                portion = _zip_portion(finder, leaf)
            else:
                portion = finder.portion(leaf)
            if portion is not None and portion not in result:
                result.append(portion)
        filename = os.path.join(directory, name + '.pkg')
        if os.path.isfile(filename):
            try:
                stream = open(filename)
            except OSError as error:
                sys.stderr.write("Can't open %s: %s\n" % (filename, error))
            else:
                with stream:
                    for line in stream:
                        line = line.rstrip('\n')
                        if line and not line.startswith('#'):
                            result.append(line)
    return result


_NAME_PATTERN = None


def resolve_name(name):
    global _NAME_PATTERN
    if _NAME_PATTERN is None:
        import re
        dotted = r'(?!\d)\w+(?:\.(?!\d)\w+)*'
        _NAME_PATTERN = re.compile('^' + dotted + '(?::(?:' + dotted + ')?)?$')
    match = _NAME_PATTERN.match(name)
    if not match:
        raise ValueError(f'invalid format: {name!r}')
    name = match.group(0)
    package, colon, attribute = name.partition(':')
    if colon:
        obj = importlib.import_module(package)
        parts = attribute.split('.') if attribute else []
    else:
        parts = name.split('.')
        package = parts.pop(0)
        obj = importlib.import_module(package)
        while parts:
            candidate = package + '.' + parts[0]
            try:
                obj = importlib.import_module(candidate)
            except ImportError:
                break
            parts.pop(0)
            package = candidate
    for part in parts:
        obj = getattr(obj, part)
    return obj
