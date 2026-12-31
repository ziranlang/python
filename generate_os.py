#!/usr/bin/env python3
"""Generate the Linux ABI values exposed by the pinned Python reference."""
import argparse
import inspect
import json
import locale
import os
from pathlib import Path
import platform
import posix
import re
import subprocess
import sys
import termios


WAIT = ('WCOREDUMP', 'WEXITSTATUS', 'WIFCONTINUED', 'WIFEXITED', 'WIFSIGNALED',
        'WIFSTOPPED', 'WSTOPSIG', 'WTERMSIG', 'waitstatus_to_exitcode')
PATH = ('altsep', 'curdir', 'defpath', 'devnull', 'extsep', 'linesep', 'name',
        'pardir', 'pathsep', 'sep')


CONFIGS = ('confstr_names', 'pathconf_names', 'sysconf_names')


FILES = {
    'os_getenv': ('getenv', 'getenvb'),
    'os_exec_path': ('get_exec_path',),
    'os_priority': ('sched_get_priority_min', 'sched_get_priority_max'),
    'os_read_stat': ('stat', 'lstat', 'fstat'),
    'os_scandir': ('scandir',),
    'os_walk': ('walk', 'fwalk'),
    'os_fdopen': ('fdopen',),
    'os_utime': ('utime',),
    'os_mask': ('umask',),
    'os_path_codec': ('fsencode', 'fsdecode', 'getcwd', 'getcwdb'),
    'os_single_path': ('mkdir', 'makedirs', 'rmdir', 'removedirs', 'chmod', 'remove', 'unlink',
                       'readlink', 'listdir', 'chdir'),
    'os_two_paths': ('rename', 'renames', 'replace', 'symlink', 'link'),
    'os_spawn_mode': ('spawnv', 'spawnve', 'spawnvp', 'spawnvpe', 'spawnl', 'spawnle', 'spawnlp', 'spawnlpe'),
    'os_spawn': ('posix_spawn', 'posix_spawnp'),
}


DESCRIPTORS = (
    'open', 'close', 'closerange', 'read', 'write', 'pread', 'pwrite', 'lseek', 'dup', 'dup2',
    'major', 'minor', 'makedev', 'device_encoding', 'urandom', 'getrandom',
    'pipe', 'pipe2', 'eventfd', 'eventfd_read', 'eventfd_write', 'get_blocking', 'set_blocking',
    'get_inheritable', 'set_inheritable', 'access', 'fchmod', 'fchdir', 'posix_fadvise',
    'posix_fallocate', 'truncate', 'ftruncate', 'fsync', 'fdatasync', 'isatty', 'strerror',
    'copy_file_range', 'sendfile', 'readv', 'writev', 'preadv', 'pwritev', 'splice',
    'getxattr', 'setxattr', 'listxattr', 'removexattr', 'lockf',
    'timerfd_create', 'timerfd_settime_ns', 'timerfd_gettime_ns',
    'timerfd_gettime', 'timerfd_settime', 'memfd_create',
    'pathconf', 'fpathconf', 'sysconf', 'confstr', 'ctermid', 'cpu_count', 'putenv', 'unsetenv',
    'mkfifo', 'mknod',
    'getpid', 'getppid', 'getpgid', 'getpgrp', 'getsid', 'getuid', 'geteuid', 'getresuid',
    'getgid', 'getegid', 'getresgid', 'getgroups', 'getpriority', 'getloadavg',
    'sched_getscheduler', 'sched_getaffinity', 'sched_rr_get_interval', 'sched_yield',
    'openpty', 'posix_openpt', 'grantpt', 'unlockpt', 'ptsname', 'ttyname', 'tcgetpgrp',
    'chown', 'lchown', 'fchown', 'get_terminal_size',
    'sched_getparam', 'sched_setparam', 'sched_setscheduler', 'sched_setaffinity',
    'statvfs', 'fstatvfs', 'nice', 'setpriority', 'times', 'uname',
    'wait', 'waitpid', 'pidfd_open',
)


def terminal_constants():
    lines = ['# Linux constants generated from CPython 3.13.5 by generate_os.py.']
    for name, value in sorted(vars(termios).items()):
        if type(value) is int and not name.startswith('_'):
            lines.append(f'{name} = {value}')
    return '\n'.join(lines) + '\n'


def errors():
    # The portable C library has a different strerror locale and vocabulary.
    locale.setlocale(locale.LC_MESSAGES, 'C')
    lines = ['/* Linux errno messages from CPython 3.13.5 in the C locale. */',
             'static const char *const os_messages[] = {']
    for code in range(134):
        lines.append(f'    {json.dumps(os.strerror(code))},')
    return '\n'.join(lines + ['};', ''])


def descriptor_signatures():
    # Named parameters form a suffix after any positional-only arguments.
    lines = ['static const OsSignature descriptor_signatures[] = {']
    for name in DESCRIPTORS:
        if name == 'get_terminal_size':
            # Argument Clinic spells the stdout descriptor as <unrepresentable>.
            assert os.get_terminal_size.__text_signature__ == '($module, fd=<unrepresentable>, /)'
            params = [inspect.Parameter('fd', inspect.Parameter.POSITIONAL_ONLY, default=1)]
        else:
            params = list(inspect.signature(getattr(os, name)).parameters.values())
        required = sum(p.default is inspect.Parameter.empty for p in params)
        positional = sum(p.kind != p.KEYWORD_ONLY for p in params)
        named = [json.dumps(p.name) for p in params if p.kind != p.POSITIONAL_ONLY]
        assert len(params) <= 6
        if named:
            named = ['NULL'] * (len(params) - len(named)) + named
        fields = ', '.join(named) or 'NULL'
        lines.append(f'    {{"{name}", {required}, {positional}, {len(params) if named else 0}, {{{fields}}}}},')
    return lines + ['};', '']


def posix_source():
    # Only expose names shared by the native module and this OS adapter.
    # In particular, Python-level os helpers do not belong to posix.
    records = ('statvfs_result', 'times_result', 'uname_result')
    names = set(WAIT + DESCRIPTORS + CONFIGS + records + ('DirEntry', 'error', 'fspath'))
    for group in FILES.values():
        names.update(group)
    names.update(n for n in os.__all__ if n.isupper() and type(getattr(os, n)) is int)
    lines = ['"""Generated by generate_os.py from shared CPython 3.13.5 Linux exports."""',
             '', 'from os import (']
    for name in sorted(names.intersection(dir(posix))):
        if getattr(os, name) is not getattr(posix, name):
            raise ValueError(f'{name} does not refer to the POSIX implementation')
        lines.append(f'    {name},')
    return '\n'.join(lines + [')', ''])


def linux_limits():
    # Read the fixed Linux ABI from headers. Never freeze live sysconf readings
    # (including CPU counts, memory or resource limits) into the image.
    macros = {key: key for key in (
        'AIO_PRIO_DELTA_MAX CHARCLASS_NAME_MAX COLL_WEIGHTS_MAX DELAYTIMER_MAX '
        'MB_LEN_MAX MQ_PRIO_MAX NL_ARGMAX NL_LANGMAX NL_MSGMAX NL_NMAX NL_SETMAX '
        'NL_TEXTMAX NZERO RE_DUP_MAX SEM_VALUE_MAX').split()}
    for key in ('ASYNCHRONOUS_IO JOB_CONTROL MESSAGE_PASSING PRIORITIZED_IO '
                'SHARED_MEMORY_OBJECTS SSIZE_MAX THREAD_PRIO_INHERIT '
                'THREAD_PRIO_PROTECT').split():
        macros[key] = '_POSIX_' + key
    for key in ('C_DEV C_VERSION LOCALEDEF SW_DEV').split():
        macros['2_' + key] = '_POSIX2_' + key
    for key in ('XOPEN_LEGACY XOPEN_XCU_VERSION XOPEN_XPG2 XOPEN_XPG3 XOPEN_XPG4 '
                'XBS5_LP64_OFF64 XBS5_LPBIG_OFFBIG').split():
        macros[key] = '_' + key
    macros.update(ATEXIT_MAX='INT_MAX', PASS_MAX='BUFSIZ', STREAM_MAX='FOPEN_MAX',
                  THREAD_KEYS_MAX='PTHREAD_KEYS_MAX')
    headers = ('unistd.h', 'limits.h', 'stdio.h', 'pthread.h', 'aio.h')
    source = ['#define _GNU_SOURCE'] + [f'#include <{h}>' for h in headers]
    source.extend(f'ZX_LIMIT {macro}' for macro in macros.values())
    output = subprocess.check_output(['cc', '-E', '-P', '-x', 'c', '-'],
                                     text=True, input='\n'.join(source) + '\n')
    values = re.findall(r'^ZX_LIMIT (.*)$', output, re.MULTILINE)
    limits = {'SC_' + key: str(int(value.strip('()').rstrip('L'), 0))
              for key, value in zip(macros, values, strict=True)}
    # Integer widths follow the image. sysconf returns a signed long.
    for key in ('CHAR_BIT CHAR_MAX CHAR_MIN SCHAR_MAX SCHAR_MIN UCHAR_MAX SHRT_MAX '
                'SHRT_MIN USHRT_MAX INT_MAX INT_MIN UINT_MAX').split():
        limits['SC_' + key] = key
    limits.update(SC_LONG_BIT='sizeof(long) * CHAR_BIT', SC_WORD_BIT='sizeof(int) * CHAR_BIT',
                  SC_ULONG_MAX='(long)ULONG_MAX')
    # Indeterminate POSIX limits and absent option groups return -1 without errno.
    for key in ('AIO_LISTIO_MAX AIO_MAX MQ_OPEN_MAX PII PII_INTERNET PII_INTERNET_DGRAM '
                'PII_INTERNET_STREAM PII_OSI PII_OSI_CLTS PII_OSI_COTS PII_OSI_M '
                'PII_SOCKET PII_XTI POLL SELECT SEM_NSEMS_MAX TIMER_MAX TZNAME_MAX '
                'T_IOV_MAX XBS5_ILP32_OFF32 XBS5_ILP32_OFFBIG').split():
        limits['SC_' + key] = '-1'
    if not limits.keys() <= os.sysconf_names.keys():
        raise ValueError('Unexpected Linux sysconf selectors')
    return limits


def configuration_strings():
    # confstr describes the target compilation environment. Include the Linux
    # numeric selectors that have no spelling in Python's public dictionary.
    source = """#define _GNU_SOURCE
#include <unistd.h>
ZX_LIBC __GLIBC__ __GLIBC_MINOR__
ZX_FLAGS __LP64_OFF64_CFLAGS __LP64_OFF64_LDFLAGS
"""
    headers = subprocess.check_output(['cc', '-E', '-P', '-x', 'c', '-'],
                                      text=True, input=source)
    version = '.'.join(re.search(r'^ZX_LIBC (\d+) (\d+)$', headers, re.M).groups())
    cflags, ldflags = re.search(r'^ZX_FLAGS "([^"]*)" "([^"]*)"$', headers, re.M).groups()
    # bits/confname.h defines consecutive groups with explicit starting values.
    keys = {}
    number = 0
    for name, explicit in re.findall(r'^\s*_(CS_\w+)(?:\s*=\s*(\d+))?[,\s]*$', headers, re.M):
        if explicit:
            number = int(explicit)
        keys[name] = number
        number += 1
    if len(keys) != 64 or not os.confstr_names.items() <= keys.items():
        raise ValueError('Review the Linux confstr ABI')
    strings = {'CS_PATH': os.defpath, 'CS_GNU_LIBC_VERSION': 'glibc ' + version,
               'CS_GNU_LIBPTHREAD_VERSION': 'NPTL ' + version,
               'CS_LFS64_CFLAGS': '-D_LARGEFILE64_SOURCE',
               'CS_LFS64_LINTFLAGS': '-D_LARGEFILE64_SOURCE'}
    for generation, spec in ((5, 'XBS5'), (6, 'POSIX_V6'), (7, 'POSIX_V7')):
        model = spec + '_LP64_OFF64'
        strings[f'CS_V{generation}_WIDTH_RESTRICTED_ENVS'] = model
        strings[f'CS_{model}_CFLAGS'] = cflags
        strings[f'CS_{model}_LDFLAGS'] = ldflags
        if generation >= 6:
            strings[f'CS_V{generation}_ENV'] = 'POSIXLY_CORRECT=1'
    if not strings.keys() <= keys.keys():
        raise ValueError('Missing Linux build environment names')
    groups = {}
    for name, key in keys.items():
        groups.setdefault(strings.get(name, ''), []).append(key)
    lines = ['static Value os_confstr(int key) {',
             '  if (key == 2 || key == 3) {',
             '    Value result;',
             '    if (__c_machine(7, key, &result) < 0) {',
             '      return os_raise_errno(errno);',
             '    }',
             '    if (zx_length(result) == 2) {',
             '      return zx_get(result, 1);',
             '    }',
             '  }', '  switch (key) {']
    for string, group in groups.items():
        lines.extend(f'  case {key}:' for key in group)
        lines.append(f'    return zx({json.dumps(string)});')
    return lines + ['  default:', '    return os_raise_errno(EINVAL);', '  }', '}', '']


def configuration_tables():
    # Translate Linux selector numbers to symbolic ZX libc selectors.
    limits = linux_limits()
    lines = []
    for table in CONFIGS:
        lines.append(f'static const OsSelector {table}[] = {{')
        for name, value in getattr(os, table).items():
            native = '_' + name
            if name in limits:
                native = 'OS_FIXED_LIMIT'
            elif name == 'PC_SOCK_MAXBUF':
                native = 'OS_SOCKET_LIMIT'
            elif name == 'SC_MINSIGSTKSZ':
                native = 'OS_SIGNAL_STACK'
            elif table == 'confstr_names' or name == 'SC_EQUIV_CLASS_MAX':
                native = 'OS_NO_SELECTOR'
            lines.append(f'    {{{json.dumps(name)}, {value}, {native}, {limits.get(name, 0)}}},')
        lines += ['};', '']
    return lines


def source():
    if (sys.implementation.name != 'cpython' or sys.version_info[:3] != (3, 13, 5)
            or sys.platform != 'linux' or platform.machine() != 'x86_64'):
        raise SystemExit('Regenerate with CPython 3.13.5 on x86-64 Linux')
    constants = {n: getattr(os, n) for n in os.__all__
                 if n.isupper() and type(getattr(os, n)) is int}
    if len(constants) != 163:
        raise SystemExit('Unexpected POSIX build features. Review the reference ABI.')
    lines = ['/* Generated by generate_os.py from CPython 3.13.5 on x86-64 Linux.',
             ' * Keep these public ABI values independent of the build host. */',
             f'#define OS_DEFPATH {json.dumps(os.defpath)}',
             f'#define OS_PATHSEP {json.dumps(os.pathsep)}',
             '#include "os_directory.h"', '']
    lines += descriptor_signatures()
    lines += configuration_strings() + configuration_tables() + ['#include "os_arguments.h"', '']
    for name in WAIT:
        result = 'int' if name in ('WEXITSTATUS', 'WSTOPSIG', 'WTERMSIG', 'waitstatus_to_exitcode') else '_Bool'
        lines.append(f'extern {result} {name}(int status);')
    lines += ['extern Value fspath(Value path);', '', 'static void zx_module_init(void) {']
    for name in WAIT:
        sep = '\n             ' if name == 'waitstatus_to_exitcode' else ' '
        lines.append(f'  zxv_export("{name}",{sep}zxv_bind(wait_status, zx("{name}")));')
    lines += ['  zxv_export("fspath", zxv_bind(path_value, zx_null()));',
              '  zxv_export("error", zx_get(zxv_import("./exceptions.c", "types"), "OSError"));']
    lines.append('  zxv_export("_python_numeric", zxv_bind(os_numeric, zx_null()));')
    for op in ('fcntl', 'flock', 'select', 'poll', 'epoll_create', 'epoll_ctl', 'epoll_wait',
               'socket', 'socketpair', 'getsockopt', 'setsockopt', 'shutdown', 'send', 'recv',
               'bind', 'connect', 'listen', 'accept', 'getsockname', 'getpeername',
               'sendto', 'recvfrom', 'prlimit', 'getrusage',
               'tcgetattr', 'tcsetattr', 'tcgetwinsize', 'tcsetwinsize',
               'tcdrain', 'tcflush', 'tcflow', 'tcsendbreak'):
        lines.append(f'  zxv_export("_{op}", zxv_bind(os_file_control, zx("{op}")));')
    lines.append('  zxv_export("_stat_records", zxv_bind(os_stat_records, zx_null()));')
    lines.append('  zxv_export("DirEntry", os_entry_class());')
    for handler, names in FILES.items():
        for name in names:
            sep = '\n             ' if handler == 'os_priority' else ' '
            lines.append(f'  zxv_export("{name}",{sep}zxv_bind({handler}, zx("{name}")));')
    for index, name in enumerate(DESCRIPTORS):
        lines.append(f'  zxv_export("{name}", zxv_bind(os_descriptor, zx({index})));')
    for name in CONFIGS:
        factory = f'os_config_names({name}, sizeof {name} / sizeof *{name})'
        lines += [f'  os_{name} =', f'      {factory};',
                  f'  zxv_export("{name}", os_{name});']
    lines.append('  os_environment_snapshot = zxv_new_map(zx_array());')
    lines.append('  zxv_export("_attach_environment", zxv_bind(os_attach_environment, zx_null()));')
    for name in PATH:
        value = getattr(os, name)
        expr = 'zx_null()' if value is None else f'zx({json.dumps(value)})'
        if name in ('defpath', 'pathsep'):
            expr = f'zx(OS_{name.upper()})'
        lines.append(f'  zxv_export("{name}", {expr});')
    for name, value in sorted(constants.items()):
        lines.append(f'  zxv_export("{name}", zx({value}));')
    lines.append('}')
    return '\n'.join(lines) + '\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    options = parser.parse_args()
    for filename, text in [('os.c', source()), ('os_errors.h', errors()),
                           ('library/posix.py', posix_source()),
                           ('library/_termios_constants.py', terminal_constants())]:
        target = Path(__file__).parent / filename
        if options.check:
            if target.read_text() != text:
                raise SystemExit(f'Python POSIX metadata is stale in {filename}')
        else:
            target.write_text(text)
