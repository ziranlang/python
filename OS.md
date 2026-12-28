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
`pathconf`, `fpathconf` and `sysconf` look up names in those live dictionaries.
Files and pipes use the image's descriptor table. Fixed path limits may be
available for a missing path or closed descriptor. A filesystem's hard link
limit can differ from that of the filesystem hosting the interpreter.

The generator uses `cc -E` and the reference Linux headers for fixed limits
and option levels where the ZX C library uses a different ABI. The process
provider supplies live processor, memory and resource data on Linux.
`SC_MINSIGSTKSZ` requires the kernel's signal frame size and currently raises
`NotImplementedError`. A browser has no Linux process configuration provider.
Scheduler priority limits come from `<sched.h>` after argument conversion.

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
Environment enumeration and mutation through `os.environ` remain separate work.
