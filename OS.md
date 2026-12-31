# Python POSIX values and path protocol

`os.c` exposes the public integer and path constants of CPython 3.13.5 on
x86-64 Linux. Run `python3 -I generate_os.py --check` in this directory on
that reference system to check the generated metadata. The same ZX image
uses those values on each target. A flag value does not imply that a host
supports the associated system call.

The generator reads public names and values from CPython's `os` module
(PSF License Version 2, see `LICENSE-CPython.txt`). The implementation uses
our argument parser, exception registry and byte representation. Python
imports attach the existing `python-pathlib/os_path.c` namespace. The text
path converter in `python-pathlib/path_protocol.h` requires a text result,
whereas `fspath` also preserves bytes and must return the original object.

The three configuration name dictionaries preserve the reference insertion
order and are shared by `os` and `posix`. Their public numbers are Linux
selectors, independent of the C library's numbering on a particular host.
`confstr`, `pathconf`, `fpathconf` and `sysconf` resolve names in those dictionaries.
Files and pipes use the image's descriptor table. Fixed path limits may be
available for a missing path or closed descriptor. A filesystem's hard link
limit can differ from that of the filesystem hosting the interpreter.

The generator uses `cc -E` and the reference Linux headers for fixed limits
and option levels where the ZX C library uses a different ABI. The process
provider supplies live processor, memory and resource data on Linux.
`SC_MINSIGSTKSZ` requires the kernel's signal frame size and currently raises
`NotImplementedError`. A browser has no Linux process configuration provider.
`cpu_count` queries the online processor count and returns `None` when the
provider cannot determine it. `ctermid` uses the C library's controlling
terminal path. Scheduler priority limits come from `<sched.h>`.

`confstr` describes the pinned x86-64 Linux build environment. Its 64 numeric
selectors include 27 names exposed by CPython. The generator reads glibc's
`<unistd.h>` selector groups, LP64 flags and libc version via `cc -E`. The
GNU version fields query the executing glibc through `host.machine` kind 7.
Hosts without a GNU ABI retain the image's reference version strings.
Native query errors propagate to Python. The generator does not sample `os.confstr`.
The test program compares all strings with Python on the reference system.

The status functions decode an integer supplied by the caller. The host
process module uses native wait macros when it manages real child processes.
These pure operations need the Linux status layout on all hosts, even in a
browser. I checked the layout against glibc `bits/waitstatus.h` (LGPL 2.1 or
later) and the results against CPython, including signal deaths, stops and
continuations. No libc or CPython implementation code is included.

`getenv` and `getenvb` read inherited keys through the existing C environment
in `builtin_io.c`. They keep empty values separate from missing keys. The
host interface supplies strings, so arbitrary non-UTF-8 host bytes cannot yet
be recovered. `get_exec_path` also accepts user mappings with text or byte
keys, decodes byte paths with surrogateescape and preserves empty components.
`putenv` and `unsetenv` change the image's C environment with `setenv` and
`unsetenv`. Python preserves each affected key before its first change so
`getenv`, `getenvb` and `get_exec_path` keep reading their initial mapping.
The host process stays unchanged. Enumeration and mutation through
`os.environ` remain separate work.

`mkfifo` and `mknod` use the same image-local namespace as `open`, including
its creation mask and directory descriptors. `fstat` follows a named FIFO's
open endpoint even after unlinking it. The C99 layer reports `ENOTSUP` for
anonymous pipe metadata and creation of special device nodes.

`statvfs` accepts text, bytes, path-like objects and open descriptors.
`fstatvfs` takes a descriptor. Both use the C99 volume shared by image files
and expose `f_fsid` separately from the ten tuple fields. The volume is
memory-backed. Block counts come from a live host memory sample. There is
no separate inode quota, and the volume flags disallow device nodes and
set-ID execution. A host without memory statistics cannot report capacity.
`shutil.disk_usage` converts blocks to bytes using `f_frsize`. It subtracts
`f_bfree` to calculate use and reports `f_bavail` as free space.

`times` converts all five host tick counts to seconds with `SC_CLK_TCK`.
`uname` decodes the five Linux system identifiers using UTF-8 with
surrogateescape. Each call returns a fresh struct sequence from the same
provider used by C99. Both calls require Linux host support.

Process, session and group identifiers come from the C99 `<unistd.h>`
interface. User and group queries read the real, effective and saved IDs
in one operation so provider failures remain distinguishable from unsigned
values. Supplementary groups retain the kernel's order. The scheduling
queries, `sched_yield`, `getpriority` and `getloadavg` share the live C99
process providers. `nice` adjusts the calling process's priority and
`setpriority` applies an absolute priority to the selected target. A return
value of -1 from `nice` or `getpriority` signals failure only when the host
sets an error. These Linux operations are unavailable in the browser.

On Linux, `posix_spawn` and `posix_spawnp` share the C99 child process
provider and the descriptor table used by `os.pipe`. Child actions can open,
close and duplicate descriptors. `POSIX_SPAWN_CLOSEFROM` is unavailable.
`wait` and `waitpid` return the child PID and the raw Linux wait status.
The provider limits waits and `pidfd_open` to children of this image.

The `spawnv` and `spawnl` families use the same provider. Search variants
use `get_exec_path` with the child's environment. `P_WAIT` returns the exit
code or negative signal number. `P_NOWAIT` returns a PID for the caller to
reap. When the executable cannot be started, `P_WAIT` reports status 127.
The provider reports launch errors synchronously in `P_NOWAIT` mode because
there is no child PID to return on failure.
