"""Exclusive temporary files and directories in the image filesystem."""

import os as _os
import shutil as _shutil

TMP_MAX = _os.TMP_MAX
template = 'tmp'
tempdir = None
_flags = _os.O_RDWR | _os.O_CREAT | _os.O_EXCL | _os.O_NOFOLLOW
_alphabet = 'abcdefghijklmnopqrstuvwxyz0123456789_'


def gettempprefix():
    return _os.fsdecode(template)


def gettempprefixb():
    return _os.fsencode(template)


def _name():
    # Six complete sets of 37 values fit in a byte. Discard the short tail
    # to keep the distribution uniform and obtain fresh entropy on collision.
    result = ''
    while len(result) < 8:
        for byte in _os.urandom(12):
            if byte < 222:
                result += _alphabet[byte % 37]
                if len(result) == 8:
                    break
    return result


def _default_directory():
    # Test creation and writes, since a directory may exist without being usable.
    for folder in ('/tmp', '/var/tmp', '/usr/tmp', _os.getcwd()):
        for attempt in range(100):
            path = _os.path.join(folder, _name())
            try:
                fd = _os.open(path, _flags, 0o600)
            except FileExistsError:
                continue
            except OSError:
                break
            try:
                try:
                    _os.write(fd, b'blat')
                finally:
                    _os.close(fd)
            except OSError:
                break
            finally:
                _os.unlink(path)
            return folder
    raise FileNotFoundError(2, 'No usable temporary directory found')


def _tempdir():
    global tempdir
    if tempdir is None:
        tempdir = _default_directory()
    return tempdir


def gettempdir():
    return _os.fsdecode(_tempdir())


def gettempdirb():
    return _os.fsencode(_tempdir())


def _parts(suffix, prefix, directory):
    binary = None
    for part in (suffix, prefix, directory):
        if part is not None:
            is_bytes = isinstance(_os.fspath(part), bytes)
            if binary is not None and binary != is_bytes:
                raise TypeError("Can't mix bytes and non-bytes in path components.")
            binary = is_bytes
    if binary is None:
        binary = isinstance(tempdir, bytes)
    if directory is None:
        directory = gettempdirb() if binary else gettempdir()
    if suffix is None:
        suffix = b'' if binary else ''
    if prefix is None:
        prefix = gettempprefixb() if binary else gettempprefix()
    return _os.path.abspath(_os.fspath(directory)), prefix, suffix, binary


def _create(suffix, prefix, directory, folder):
    parent, start, end, binary = _parts(suffix, prefix, directory)
    for attempt in range(TMP_MAX):
        token = _name()
        if binary:
            token = _os.fsencode(token)
        path = _os.path.join(parent, start + token + end)
        try:
            if folder:
                _os.mkdir(path, 0o700)
                return path
            fd = _os.open(path, _flags, 0o600)
            return fd, path
        except FileExistsError:
            continue
    raise FileExistsError(17, 'No usable temporary file name found')


def mkstemp(suffix=None, prefix=None, dir=None, text=False):
    # Linux uses the same descriptor flags for binary and text files.
    return _create(suffix, prefix, dir, False)


def mkdtemp(suffix=None, prefix=None, dir=None):
    return _create(suffix, prefix, dir, True)


class TemporaryDirectory:
    def __init__(self, suffix=None, prefix=None, dir=None, ignore_cleanup_errors=False, *, delete=True):
        self.name = mkdtemp(suffix, prefix, dir)
        self._ignore = ignore_cleanup_errors
        self._delete = delete

    def __enter__(self):
        return self.name

    def __exit__(self, *args):
        if self._delete:
            self.cleanup()

    def cleanup(self):
        if _os.path.lexists(self.name):
            _shutil.rmtree(self.name, ignore_errors=self._ignore)
