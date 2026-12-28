"""Inspect Python modules and resources in ZIP archives.

Adapted from CPython 3.13.5 Lib/zipimport.py, see LICENSE-CPython.txt.
The ZX image links executable modules at build time.
"""

import os
import zipfile

__all__ = ['ZipImportError', 'zipimporter']


class ZipImportError(ImportError):
    pass


_zip_directory_cache = {}


def _directory(archive):
    if archive not in _zip_directory_cache:
        try:
            with zipfile.ZipFile(archive) as source:
                names = set(source.namelist())
        except (OSError, zipfile.BadZipFile) as error:
            raise ZipImportError('not a Zip file', path=archive) from error
        _zip_directory_cache[archive] = names
    return _zip_directory_cache[archive]


class zipimporter:
    def __init__(self, path):
        if not isinstance(path, str):
            raise TypeError(f'expected str, not {type(path)!r}')
        if not path:
            raise ZipImportError('archive path is empty', path=path)
        prefix = ''
        while not os.path.isfile(path):
            parent, leaf = os.path.split(path)
            if not parent or parent == path or os.path.isdir(path):
                raise ZipImportError('not a Zip file', path=path)
            if leaf:
                prefix = leaf + '/' + prefix
            path = parent
        _directory(path)
        self.archive = path
        self.prefix = prefix

    def _get_files(self):
        try:
            return _directory(self.archive)
        except ZipImportError:
            return set()

    def invalidate_caches(self):
        _zip_directory_cache.pop(self.archive, None)

    def _read(self, key):
        if key not in self._get_files():
            raise OSError(0, '', key)
        with zipfile.ZipFile(self.archive) as source:
            return source.read(key)

    def get_data(self, pathname):
        return self._read(pathname.removeprefix(self.archive + '/'))

    def is_package(self, fullname):
        path = self.prefix + fullname.rpartition('.')[2]
        names = self._get_files()
        if path + '/__init__.pyc' in names or path + '/__init__.py' in names:
            return True
        if path + '.pyc' in names or path + '.py' in names:
            return False
        raise ZipImportError(f"can't find module {fullname!r}", name=fullname)

    def get_source(self, fullname):
        path = self.prefix + fullname.rpartition('.')[2]
        path += '/__init__.py' if self.is_package(fullname) else '.py'
        if path not in self._get_files():
            return None
        return self._read(path).decode()

    def __repr__(self):
        return f'<zipimporter object "{self.archive}/{self.prefix}">'
