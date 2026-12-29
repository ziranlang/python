"""Archive operations for shutil, based on CPython 3.13.5 Lib/shutil.py.

See LICENSE-CPython.txt. The archive codecs belong to tarfile and zipfile.
"""
import os
import sys
import tarfile
import zipfile
from _archive_fs import _filesystem


class ReadError(OSError):
    pass


class RegistryError(Exception):
    pass


_writers = {}
_readers = {}
__warningregistry__ = {}


def get_archive_formats():
    return sorted((name, entry[2]) for name, entry in _writers.items())


def get_unpack_formats():
    return sorted((name, entry[0], entry[3]) for name, entry in _readers.items())


def register_archive_format(name, function, extra_args=None, description=''):
    if not callable(function):
        raise TypeError('The %s object is not callable' % function)
    if extra_args is None:
        extra_args = []
    if not isinstance(extra_args, (list, tuple)):
        raise TypeError('extra_args needs to be a sequence')
    for arg in extra_args:
        if not isinstance(arg, (list, tuple)) or len(arg) != 2:
            raise TypeError('extra_args elements are : (arg_name, value)')
    _writers[name] = (function, extra_args, description)


def unregister_archive_format(name):
    del _writers[name]


def register_unpack_format(name, extensions, function, extra_args=None, description=''):
    known = {}
    for key, reader in _readers.items():
        for extension in reader[0]:
            known[extension] = key
    for extension in extensions:
        if extension in known:
            raise RegistryError('%s is already registered for "%s"' % (extension, known[extension]))
    if not callable(function):
        raise TypeError('The registered function must be a callable')
    if extra_args is None:
        extra_args = []
    _readers[name] = (extensions, function, extra_args, description)


def unregister_unpack_format(name):
    del _readers[name]


def make_archive(base_name, format, root_dir=None, base_dir=None, verbose=0,
                 dry_run=0, owner=None, group=None, logger=None):
    sys.audit('shutil.make_archive', base_name, format, root_dir, base_dir)
    try:
        writer, extra, description = _writers[format]
    except KeyError:
        raise ValueError("unknown archive format '%s'" % format) from None
    options = {'dry_run': dry_run, 'logger': logger, 'owner': owner, 'group': group}
    for key, value in extra:
        options[key] = value
    if base_dir is None:
        base_dir = os.curdir
    supports_root_dir = getattr(writer, 'supports_root_dir', False)
    restore = None
    if root_dir is not None:
        if os.stat(root_dir).st_mode & 0o170000 != 0o040000:
            raise NotADirectoryError(20, 'Not a directory', root_dir)
        if supports_root_dir:
            base_name = os.fspath(base_name)
            options['root_dir'] = root_dir
        else:
            restore = os.getcwd()
            if logger is not None:
                logger.debug("changing into '%s'", root_dir)
            base_name = os.path.abspath(base_name)
            if not dry_run:
                os.chdir(root_dir)
    try:
        return writer(base_name, base_dir, **options)
    finally:
        if restore is not None:
            if logger is not None:
                logger.debug("changing back to '%s'", restore)
            os.chdir(restore)


def _detect(name):
    for key, entry in _readers.items():
        for extension in entry[0]:
            if name.endswith(extension):
                return key
    raise ReadError("Unknown archive format '%s'" % name)


def unpack_archive(filename, extract_dir=None, format=None, *, filter=None):
    sys.audit('shutil.unpack_archive', filename, extract_dir, format)
    if extract_dir is None:
        extract_dir = os.getcwd()
    extract_dir = os.fspath(extract_dir)
    filename = os.fspath(filename)
    filters = {} if filter is None else {'filter': filter}
    if format is not None:
        try:
            extensions, reader, extra, description = _readers[format]
        except KeyError:
            raise ValueError("Unknown unpack format '%s'" % format) from None
        reader(filename, extract_dir, **dict(extra), **filters)
    else:
        extensions, reader, extra, description = _readers[_detect(filename)]
        options = dict(extra)
        options.update(filters)
        reader(filename, extract_dir, **options)


def _prepare(name, logger, dry_run):
    parent = os.path.dirname(name)
    if parent and not os.path.exists(parent):
        if logger is not None:
            logger.info('creating %s', parent)
        if not dry_run:
            os.makedirs(parent)


def _owner_id(name, group):
    if name is None:
        return None
    if not isinstance(name, str):
        arg = "getgrnam() argument 'name'" if group else 'getpwnam() argument'
        raise TypeError(arg + ' must be str, not ' + type(name).__name__)
    if '\x00' in name:
        raise ValueError('embedded null byte')
    return _filesystem('owner_id', name, group)


def _pack_tar(name, base, *, codec, dry_run, logger, owner, group, root_dir=None):
    path = name + '.tar'
    if codec:
        path += '.' + codec
    _prepare(path, logger, dry_run)
    if logger is not None:
        logger.info('Creating tar archive')
    uid = _owner_id(owner, False)
    gid = _owner_id(group, True)

    def set_owner(entry):
        if uid is not None:
            entry.uid = uid
            entry.uname = owner
        if gid is not None:
            entry.gid = gid
            entry.gname = group
        return entry

    if not dry_run:
        source = base if root_dir is None else os.path.join(root_dir, base)
        # TarFile.__exit__ skips finalization on error. Like CPython's shutil,
        # finish the archive even if adding a member fails.
        archive = tarfile.open(path, 'w:' + codec)
        try:
            archive.add(source, arcname=base, filter=set_owner)
        finally:
            archive.close()
    return path if root_dir is None else os.path.abspath(path)


def _pack_zip(name, base, *, dry_run, logger, owner, group, root_dir=None):
    path = name + '.zip'
    _prepare(path, logger, dry_run)
    if logger is not None:
        logger.info("creating '%s' and adding '%s' to it", path, base)
    if not dry_run:
        source = base if root_dir is None else os.path.join(root_dir, base)
        source = os.path.normpath(source)
        prefix = os.path.normpath(base)
        with zipfile.ZipFile(path, 'w', compression=zipfile.ZIP_DEFLATED) as archive:
            if prefix != os.curdir:
                archive.write(source, prefix)
                if logger is not None:
                    logger.info("adding '%s'", source)
            for parent, dirs, files in os.walk(source):
                folder = parent if root_dir is None else os.path.relpath(parent, root_dir)
                folder = os.path.normpath(folder)
                for item in sorted(dirs):
                    child = os.path.join(parent, item)
                    archive.write(child, os.path.join(folder, item))
                    if logger is not None:
                        logger.info("adding '%s'", child)
                for item in files:
                    child = os.path.normpath(os.path.join(parent, item))
                    if os.path.isfile(child):
                        archive.write(child, os.path.join(folder, item))
                        if logger is not None:
                            logger.info("adding '%s'", child)
    return path if root_dir is None else os.path.abspath(path)


def _unpack_tarfile(name, folder, *, filter=None):
    try:
        archive = tarfile.open(name)
    except tarfile.TarError:
        raise ReadError('%s is not a compressed or uncompressed tar file' % name)
    with archive:
        if filter is None and archive.extraction_filter is None:
            # Library frames are omitted from ZX tracebacks. Attribute the 3.13
            # tarfile warning to its caller in Lib/shutil.py, as stacklevel=3 does.
            import warnings
            warnings.warn_explicit(
                'Python 3.14 will, by default, filter extracted tar archives and '
                'reject files or modify their metadata. Use the filter argument '
                'to control this behavior.', DeprecationWarning,
                'shutil.py', 1281, 'shutil', __warningregistry__)
            filter = tarfile.fully_trusted_filter
        archive.extractall(folder, filter=filter)


def _unpack_zipfile(name, folder):
    if not zipfile.is_zipfile(name):
        raise ReadError('%s is not a zip file' % name)
    with zipfile.ZipFile(name) as archive:
        for item in archive.infolist():
            member = item.filename
            if member.startswith('/') or '..' in member:
                continue
            archive.extract(item, folder)


def _tar_format(name, codec, extensions, label):
    register_archive_format(name, _pack_tar, [('codec', codec)], label)
    register_unpack_format(name, extensions, _unpack_tarfile, description=label)


_pack_tar.supports_root_dir = True
_pack_zip.supports_root_dir = True
_tar_format('tar', '', ['.tar'], 'uncompressed tar file')
register_archive_format('zip', _pack_zip, description='ZIP file')
register_unpack_format('zip', ['.zip'], _unpack_zipfile, description='ZIP file')
if hasattr(tarfile.TarFile, 'gzopen'):
    _tar_format('gztar', 'gz', ['.tar.gz', '.tgz'], "gzip'ed tar-file")
if hasattr(tarfile.TarFile, 'bz2open'):
    _tar_format('bztar', 'bz2', ['.tar.bz2', '.tbz2'], "bzip2'ed tar-file")
if hasattr(tarfile.TarFile, 'xzopen'):
    _tar_format('xztar', 'xz', ['.tar.xz', '.txz'], "xz'ed tar-file")
