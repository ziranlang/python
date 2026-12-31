# Compressed files

The `bz2` and `lzma` adapters use `ziran/python-compression` for byte streams.
Both file classes share `_compressed_file`, `_compression.DecompressReader`
and `io` for seeking, text conversion and file ownership. The adapter design
and file interfaces follow [CPython 3.13.5 bz2](https://github.com/python/cpython/blob/v3.13.5/Lib/bz2.py)
and [lzma](https://github.com/python/cpython/blob/v3.13.5/Lib/lzma.py), under
the [Python Software Foundation license](LICENSE-CPython.txt). The codecs and
checksum checks live in `ziran/zip`. CPython 3.13.5 on Linux supplies the
stream, memory-limit and error comparisons. XZ writes independent blocks,
while raw and legacy writes buffer payloads until flush. Incremental LZMA
reads retain and decode the current member prefix as more data arrives.

# BLAKE2 objects

`blake2.c` adapts the shared portable `ziran/crypto` BLAKE2 core. Buffer and
keyword validation, constants, readonly metadata and independent copies stay
in the Python adapter; no compression code is duplicated. The review used
CPython 3.13.5's public-domain `_blake2` wrapper and its documented parameter
ranges. The core reuse and licensing review is in `ziran/crypto/BLAKE2.md`.

Integer arguments are validated before packing the parameter block. C-int
fields apply `__index__`; unsigned fields require an integer. Decimal integer
conversion fills the original 4-, 6- or 8-byte field directly, so a 64-bit
node offset never passes through a floating-point approximation. Python's
integral-float distinction remains a separate shared runtime limitation.

# MIME databases

The implementation and reuse decision are recorded in [MIMETYPES.md](MIMETYPES.md).
The adapter shares HTTP's configurable C99 resolver and parser and Text's URI
and Unicode helpers. CPython's licensed default tables and their exact source
hash are retained separately from the neutral HTTP core.

# User exception construction

Python class allocation now forwards constructor arguments through the generic
base setup hook. The exception registry supplies that hook and a bound
initializer: allocation fills BaseException state before a user initializer,
while `super().__init__` can replace the inherited arguments without resetting
exception chaining. Instance class identity stays with the user class;
matching walks that class's bases rather than requiring a builtin kind on the
catch target. The existing tuple builder and exception constructors own the
state; no new exception hierarchy or frontend-specific constructor is added.

# Python SHA-3 adapter

The six `_sha3` constructors use `ziran/crypto:sha3.h`; no permutation or
sponge logic lives in the adapter. Research and licensing are recorded in
the crypto package's `SHA3.md`. The existing `py_common.h` buffer conversion,
byte construction and keyword validation support streaming updates, isolated
copies and snapshot digests. SHAKE requires a length and can squeeze beyond
one rate block; SHA-3 rejects a digest length. Constructors accept the
CPython 3.13.5 data/string and usedforsecurity keyword contract.

# Shared Python decoder policies

The C99 headers are BSD-3-Clause and operate on portable ZX values. They do not
depend on CPython headers, refcounts, a native allocator ABI or host JSON errors.

For truth conversion, reviewed the existing `_json.scanstring` option handling,
`py_common.h`, Python frontend intrinsics and CPython 3.13.5
[PyObject_IsTrue](https://github.com/python/cpython/blob/v3.13.5/Objects/object.c)
and [type slots](https://github.com/python/cpython/blob/v3.13.5/Objects/typeobject.c).
CPython's PSF-licensed C implementation relies on its object layout and cannot
be reused directly as a portable module. No upstream source is copied.
Extract the local option handling once into `py_truth`, correcting numeric NaN,
empty containers, custom boolean/length methods and their tested errors.
Requests caches the truth-selected numeric callbacks before parsing; that
selection order remains Requests/JSON decoder policy, not neutral JSON grammar.

The existing `ziran/json` scanner supplies neutral grammar codes and UTF-16
offsets. `py_json_error.h` converts them to Python messages and codepoint
positions and constructs shared JSON error fields. Requests supplies its own
exception hierarchy. CPython requires a following character after four Unicode
escape digits; the adapter distinguishes that terminal escape from a literal
backslash using its preceding backslash-run parity. The neutral scanner's
unterminated-string diagnostic remains unchanged.

The six-frontend `_json` consumer also exposed a missing public text conversion:
Lua supplies UTF-8 byte strings, while these operations count UTF-16 units before
mapping Python character indexes. Reuse the existing `zxv_to_string` boundary
conversion for both encoders and `scanstring`; no codec implementation is copied.
The `strict` declaration accepts any value because Python applies truth
conversion. Assertions include literal café/astral input and ASCII Unicode
escapes, as well as raw controls with false and empty-sequence strict options.

Managed `28e1d48abae6de1fb27b47f2e24da6b1dfcd` passes the corrected `_json`
clients on TS, JS, Lua, C99 and Java and all six Requests consumers. Its first
Python cell is invalid because the compiler binary changed. After building the
checkout first, `da12de8cfded5a09118aa6c31a6495f56637` passes that Python cell
and all 68 aggregate Python-library entries on each of the six frontends.
Earlier `4754e3cdf265631b70206d9929509eadb192` exposed the missing UTF-8
conversion, overly narrow declaration and a C99 empty-array fixture rendering
error; those failed observations are retained outside Git.

Focused Requests evidence `a68ad3f9f09d26957d58639460e4876334a9` compares 65
callback observations and 41 error observations with CPython on Linux ZX and
the corresponding identical images in Chromium. This
includes truth-selection order, false/true containers, NaN, custom `__bool__`
and `__len__`, negative length and non-boolean return errors. It does not prove
every Python object slot, descriptor, scalar type distinction or length/index
conversion. Integral floating-point provenance is still limited by the shared
value representation. Package and six-frontend consumer verification are
recorded with the SDK milestone; these focused checks alone do not establish
complete Python or Requests conformance.

# Public digest constructors

`hashlib.c` reuses the existing Python BLAKE2 and SHA-3 adapters, including
SHAKE output lengths, buffer handling and copy semantics. CPython 3.13.5's
`Lib/hashlib.py` and direct constructor probes distinguish the canonical
names from case-insensitive provider aliases. The advertised sets include
only implemented algorithms. No provider or hash core is duplicated.

# File names and directory operations

`os_files.h` adapts CPython 3.13.5 `Lib/os.py` directory behavior to the
portable C99 file namespace in `builtin_io.c`. The existing file table owns
links, permissions, working directory and creation mask. `os_encoding.h`
uses the shared `ziran/text` UTF-8 primitives for the Linux target's
surrogateescape policy on path conversion, file opening and directory reads.
The same validation applies when a path comes from `__fspath__`. No native
filesystem, external library or alternative provider was added.

`os_directory.h` uses the same file table for `stat`, `lstat`, `fstat` and
`scandir`. CPython 3.13.5 on Linux supplies the reference for bytes paths,
entry type queries, inode identity, symbolic links, separate stat caches and
iterator closure. Enumeration snapshots names and checks each entry when
consumed. It does not report physical block counts
or device metadata absent from the portable file model.

# File descriptors

`os_descriptors.h` uses the C99 descriptor table, vector I/O, transfer and
channel operations inside `builtin_io.c`. A Python stream holds its own inode
reference and synchronizes its cursor with the shared open file description.
Duplicates can outlive the original stream. Positioned I/O leaves that cursor
alone. Python event counters cross the Value boundary in two 32-bit words.

The reference is CPython 3.13.5 on x86-64 Linux. `generate_os.py` records
argument layouts and C-locale error messages. Executable comparisons cover
shared offsets, short scatter reads, nonblocking pipes, counter overflow,
relative open, resizing and descriptor errors. The virtual table has a finite
slot limit. A blocking wait requiring another concurrent guest cannot complete
in the single-threaded provider. `fstat` requires a file-backed description.

`os_path_limits.py` checks all 20 names on regular files, directories, pipes,
missing paths and closed descriptors. `os_system_limits.py` compares the 123
fixed names by string and number, including invalid and indeterminate limits.
The Linux build uses `unistd.h`, `limits.h`, `stdio.h`, `pthread.h` and `aio.h`
for ABI constants. The other 12 selectors depend on live host information.
Linux reports available pages from free memory excluding buffers, and the
queued signal limit comes from `getrlimit(RLIMIT_SIGPENDING)`. See `OS.md`
for host restrictions.

`os_linux.h` handles Linux device encoding, host entropy and timestamps.
The reference includes component sentinels, invalid flags, negative fractional
seconds and signed nanosecond pairs. `stat` and `utime` resolve relative paths
at the time of the call, including after renaming an open directory. Exact
nanosecond arithmetic precedes conversion to the portable file table's signed
32-bit seconds. The host supplies 16 random bytes per `randomId` call. Tests
compare byte types, lengths, independent draws and errors, never a fixed sample.

`os_walk.h` follows the iterator semantics in CPython 3.13.5 `Lib/os.py`.
Top-down traversal reads the caller's directory list after yielding. `fwalk`
opens children relative to the live parent description and uses `O_NOFOLLOW`
when links are excluded. Exhaustion, explicit closure and callback exceptions
release the stack of open directories. Iterators abandoned before exhaustion
need explicit `close()` because there is no Python generator finalizer here.

# Asyncio callbacks and base interfaces

The event loop schedules callbacks through the same delay provider as tasks.
`Handle` captures a context at registration. `TimerHandle` uses monotonic
absolute deadlines. Equal timers may have different contexts, so the pending
set tracks object identity. Finishing a run cancels outstanding tickets.

`generate_asyncio_interfaces.py` checks CPython 3.13.5's base classes. It
rejects an unreviewed method unless the reference body solely raises
`NotImplementedError`. The tests invoke the operations on real base instances,
await the coroutine methods and verify subclass dispatch for combined writes,
server shutdown and scheduling. These base classes do not supply concrete
network transports, child processes or platform event loop backends.

The selector socket operations follow CPython 3.13.5 `Lib/asyncio/selector_events.py`
and `Modules/socketmodule.c` (PSF License Version 2, `LICENSE-CPython.txt`).
They reuse the C99 descriptor table in `os_descriptors.h`, the existing
selector and the Python buffer protocol. The CPython extension depends on
its interpreter and native descriptors, so no second socket stack is linked.
The Python adapter checks the destination before reading, retains the byte
offset across short writes and removes only its own readiness callback when
a wait ends. The tests use local socket pairs with nonblocking descriptors.

The same methods support Linux abstract Unix socket names using the existing
C99 `sys/socket.h`, `sys/un.h` and `__socket_names.h` implementation. Both
length and raw bytes identify an address. Empty binds allocate a name, while
an anonymous datagram sender has no address. The socket layer owns queues,
backlog, readiness and descriptor lifetimes. Python wraps accepted descriptors
and sets them nonblocking for `sock_accept`. The image has no Internet or
filesystem-named endpoints. Tests compare immediate and delayed operations,
packet boundaries, partial receives, sender identity and cancellation.

`sock_sendfile` follows CPython 3.13.5 `Lib/asyncio/base_events.py` and
`unix_events.py` for argument checks, explicit offsets and file position.
The selector resumes the image's `os.sendfile` on write readiness and releases
its watch when cancelled. `loop_sendfile.py` checks real binary files, EOF,
full socket buffers and cancellation. Only the native descriptor transfer is
implemented. A source without a descriptor raises `SendfileNotAvailableError`
even when the caller allows an executor-based transfer.

# Command interpreters

`library/cmd.py` adapts the dispatch rules in CPython 3.13.5 `Lib/cmd.py`
and the help indentation rules in `Lib/inspect.py` under the PSF license
in `LICENSE-CPython.txt`. This Python library asset uses the existing C99
text, stream and input operations. Command methods, inspection and hooks
belong to the Python object model. A terminal line editor cannot supply
that behavior and would introduce an external host dependency.

The portable checks use explicit streams, command queues, subclass hooks,
help topics and column layout. The raw input check uses `completekey=None`.
The default input stream needs `sys.stdin` and interactive completion needs
`readline`. Neither is supplied by this library asset.

# Typed memory views

The reference is CPython 3.13.5 running native casts over bytes and bytearrays.
The C99 adapter retains the existing exporter and its lifetime counter. The
first dimension can be sliced, and each row keeps its inner dimensions in C
order. The start and length passed to other buffer consumers stay in bytes.
The shape product is checked by dividing the available element count.

The Python binding supplies the scalar codec from `ziran/python-struct`.
This keeps wide integers and boxed floats with the importing program and
avoids a circular dependency between the packages. The checks include
mutations through aliases, order conversions and read-only views after the
parent is released. No CPython object layout or host pointer is used.

# HTTP status codes and methods

`library/http/__init__.py` adapts the status and method definitions from
[CPython 3.13.5](https://github.com/python/cpython/blob/v3.13.5/Lib/http/__init__.py)
under PSF License Version 2 (`LICENSE-CPython.txt`). It uses the existing
Python `IntEnum` and `StrEnum` implementations for lookup, alias identity
and iteration. `ziran/http` supplies transport and MIME support. These
Python names, descriptions and aliases are independent of host networking.
The CPython comparison iterates all 62 statuses, four aliases and nine
methods, including invalid lookups. This does not cover HTTP clients or servers.

# Compressed streams and writable views

`library/_compression.py` adapts the incremental reader and mode checks from
[CPython 3.13.5](https://github.com/python/cpython/blob/v3.13.5/Lib/_compression.py)
under PSF License Version 2 (`LICENSE-CPython.txt`). The reader decodes each
member with a fresh decoder, preserves unused bytes across member boundaries
and rewinds the underlying source for backward seeks. Its context manager
closes the reader and leaves the caller's source open. The comparison uses
real zlib streams with short input blocks, empty and concatenated members,
truncated data, a trailing decoding error and typed destinations.

`buffers.c` applies one-dimensional memoryview slice writes in logical order.
Both source and destination must have the same format and element count.
Reading the source before writing protects overlapping slices, including
strided views on the same exporter. The reference exercises byte, signed
byte and native unsigned short formats and released and read-only views.

# Markup declarations

`library/_markupbase.py` adapts the parser subclass hooks from
[CPython 3.13.5](https://github.com/python/cpython/blob/v3.13.5/Lib/_markupbase.py)
under PSF License Version 2 (`LICENSE-CPython.txt`). Entity and notation
scanners share the handling of external identifiers. The comparison covers
partial input at each character boundary, declaration and comment callbacks,
internal subsets, marked sections, and positions after malformed input.

# Long integer conversions and name suggestions

`library/_pylong.py` follows CPython 3.13.5 `Lib/_pylong.py` for its six
module functions. ZX already implements arbitrary precision integer arithmetic,
including signed floor division and remainders. The adapter uses those operations
and the existing decimal constructor. Balanced decimal blocks keep each call to
`int` or `str` below the interpreter's conversion limit. It does not require
CPython's private integer representation or an external arithmetic library.

`library/_suggestions.py` implements the name matching policy from CPython
3.13.5 [suggestions.c](https://github.com/python/cpython/blob/v3.13.5/Python/suggestions.c)
and its [module interface](https://github.com/python/cpython/blob/v3.13.5/Modules/_suggestions.c).
It uses the existing UTF-8 encoder and applies CPython's byte limits, edit costs
and tie order to a single row of up to 41 integers. CPython's extension uses its
own string and list layout. Both adapters use PSF License Version 2 references
(`LICENSE-CPython.txt`).

# Python logging

The portable adapter in `library/logging.py` implements logger hierarchy,
record creation, filters, adapters, formatting and stream and file handlers.
The reference is the installed CPython 3.13.5 `Lib/logging/__init__.py`
(PSF License Version 2, see `LICENSE-CPython.txt`). The format validation
patterns and error messages follow that implementation. The SDK has no
shared logging registry. Python owns logger identity, propagation, thresholds
and record replacement. The implementation uses the existing `string`, `re`,
`traceback`, `time` and file APIs. SDK library frames have no user positions,
so caller lookup starts at the first visible frame. Thread, process and task
metadata, automatic shutdown and the `config` and `handlers` submodules remain
outside this implementation.

File logging requests `backslashreplace` for UTF-8 output. The Python file
adapter uses `py_string_point` to preserve explicit surrogates and the shared
C99 `zx_text_utf8_put` for scalar values. A lone surrogate produces six ASCII
bytes and counts as one input character. `python-codecs` depends on Python,
so importing it into the base file adapter would create a dependency cycle.
This change supports write-only text streams. Reading or updating a file with
that error policy remains unsupported.

# Email transfer encodings

The `library/email` adapters follow CPython 3.13.5 `Lib/email` under PSF
License Version 2 (`LICENSE-CPython.txt`). They use the existing C99
`python-binascii` Base64 conversion and exceptions. The C99 quoted-printable
writer wraps at 76 columns and has different header punctuation rules.
`email.quoprimime` needs distinct header and body alphabets, adjustable line
widths, and preservation of malformed escapes. Those policies stay in the
Python adapter. The encoded-word reader uses Python string positions so an
astral character before a match does not displace the payload. Text payloads
use the raw Unicode escape representation required by `decode_header`.

The supported scope is string input to `decode_header`, Base64 and
quoted-printable header and body functions, and the header parsing error
hierarchy. It does not include `Header` objects or the message parser.

# Command-line options and unittest log capture

`library/optparse.py` adapts CPython 3.13.5 `Lib/optparse.py` (Optik 1.5.3,
BSD three-clause terms retained in `__copyright__`, source SHA-256
`07d224301cba312fa0697bff9cd5a4bb4f778a90629632091b3f4ae874d89af5`).
The C99 `python-argparse` option consumer owns a different action model,
error syntax and help layout. Optik exposes its mutable remaining argument
lists to callbacks, allows replacement of option aliases and has its own
abbreviation and conversion rules. These stay in the portable Python adapter.
It uses `os.getenv` for the terminal width and the existing gettext and
textwrap adapters. `Values.read_module` and `Values.read_file` depend on
dynamic imports and `exec` respectively and are not implemented.

`library/unittest/_log.py` adapts CPython 3.13.5 `Lib/unittest/_log.py`
(PSF License Version 2, `LICENSE-CPython.txt`). It uses the existing logging
handler, formatter and level registry and `unittest`'s failure handling.
A capture temporarily isolates a logger and restores its handlers, level and
propagation before checking the assertion, including on exceptional exits.

# Unicode databases and StringPrep

`generate_unicode.py` reads the CPython 3.13.5 Unicode 15.1.0 and 3.2.0
property databases. Regenerate with `python3 -I generate_unicode.py` and
verify with `--check`. The generated file includes the Unicode license from
`ziran/text`. No Python runtime or system Unicode database is linked. Python's
classification predicates in `ziran/text` do not supply the category,
directional class, numeric values or original decomposition notation for
both releases. The Python adapter stores changes to eight properties as
sorted ranges and shares property tuples across both versions. Disjoint
64-entry blocks keep the portable image's tuple sizes bounded. Assigned
characters share their decomposition strings across both databases.

`library/unicodedata.py` uses the C99 `ziran/text` standards transform for
canonical and compatibility normalization. It separates code points absent
from the selected version and applies the five legacy ideograph corrections
before the newer normalizer can change them. The character name and reverse
lookup APIs remain open. The C99 name table belongs to `python-string`,
which depends on this adapter and cannot be a package dependency here.

`library/stringprep.py` adapts CPython 3.13.5 `Lib/stringprep.py` (source
SHA-256 `60b6c83581093029312efb6670b11c540090b3f78bcf72264467b494f02f21a5`,
PSF License Version 2 in `LICENSE-CPython.txt`). Its RFC 3454 tables require
Unicode 3.2.0 and B.3 exceptions. The newer IDNA mapping in `python-urllib`
has different assignment and case mapping rules.

# Configuration files and interactive output

The adapters below use CPython 3.13.5 library sources under the PSF License
Version 2 in `LICENSE-CPython.txt`. The C99 stream and descriptor adapters
already provide file input, terminal detection and environment lookup. No
extra host calls are needed for an explicit configuration file or notice.

- `Lib/netrc.py` by Eric S. Raymond, SHA-256
  `229da6d0cbe6a10295be6c64ac3806420ea018124c09e4887410548fc2fc8b5d`.
  The lexer handles quoted tokens, backslash escapes, comments and raw
  macro lines with their own terminator. The adapter reads explicit UTF-8
  files. It rejects an omitted filename before opening any file because
  ownership checks for the implicit home file require the effective host
  identity. Locale-dependent decoding is outside this adapter.
- `Lib/_colorize.py`, SHA-256
  `83d39ba60fb9844f2de83a6e19237bb127549809e67bf8752fa67c0ddd227b2a`.
  The POSIX adapter reads the ZX process environment and checks the stream
  descriptor. CPython command-line isolation flags and the Windows console
  mode query are unavailable in this environment.
- `Lib/site.py`, SHA-256
  `f2dc75d58f273ef34c5e552ed3a429ad4bb00c9490ba2d205e06dc20640a59ea`.
  Reuse the Python path adapter and the runtime's `sys.path` list for
  `makepath`, `removeduppaths` and `_init_pathinfo`. Preserve the list's
  identity and the first spelling of each normalized path. The adapter
  only changes paths when called. It does not load host site packages,
  execute `.pth` files or run user startup scripts.
- `Lib/_sitebuiltins.py`, SHA-256
  `b9388bc1d6d12ed6be12da420ab1feca40f99c0e33ec315d92b1e01cb69b25bc`.
  The printer reads and caches text, paginates it and prompts for input.
  `Quitter` closes standard input before raising `SystemExit`. The help
  object depends on `pydoc` and is not included. Startup and explicit
  `site.setquit()` and `site.setcopyright()` calls share the factories for
  exit hints and credits from `Lib/site.py`. The bundled license is byte
  identical to CPython 3.13.5's `LICENSE.txt` (SHA-256
  `78b12c3a81360b357002334f0e70ea0e92eebf7a9b358805c03c48484945f3bb`).

# Python regular expression syntax and instruction lists

`ziran/text` already compiles and executes regular expressions in C99 for
`ziran/python-re`. Its instructions, group table and optimization choices
differ from the Python 3.13 inspection APIs. The Python adapters expose the
Python syntax tree, width calculations, replacement templates, opcode tables,
case maps, instruction generation and disassembly. Character operations use
the existing Python string case tables. Text pattern execution stays in
`python-re`. The adapter does not execute arbitrary SRE instruction streams,
compile edited trees, implement `_sre.template` or create byte match objects.
Named Unicode escapes require the unavailable `unicodedata.lookup` table.

Adapted from the following CPython 3.13.5 `Lib/re` sources. The original
Secret Labs AB and CNRI notices are retained, with the PSF and CNRI licenses
in `LICENSE-CPython.txt`. The case equivalence data includes the Unicode
license from `ziran/text`. Static bindings replace module dictionary updates.
The parser uses explicit slicing and iteration for ZX sequence objects.

| File            | Original SHA-256                                                   |
| --------------- | ------------------------------------------------------------------ |
| `_constants.py` | `1dbe236d34fa934e3e7172ba9d6b0dcfab338ecf7717f370f1fd4a9d24b2ecdb` |
| `_parser.py`    | `c7a6c80b3b448f50684c320265a7b5efb5d0b1daf0a36fb5dee8dd83628359d7` |
| `_compiler.py`  | `83537237a82294d084d40abaa42e86149be33eef338a5ef028a7fd2fad0dafd5` |
| `_casefix.py`   | `1b12d9136f23db6c3f6f26053fefc15ca964b886838c7b9c1fabf8d2efc1e5c8` |

# Python marshal data records

`library/marshal.py` implements the data formats emitted by the installed
CPython 3.13.5 `marshal` module (PSF License Version 2). The reference was
queried for versioned byte streams, type markers, shared objects, numeric
boundaries and errors. No CPython source was incorporated. The Python
adapter uses the C99 struct and codec modules for fixed-width numbers and
UTF-8, including the registered `surrogatepass` callback. Pickle uses a
different instruction format and object construction model.

The private C99 helper `marshal_records.c` assigns reference slots with the
same ZX map identity used by Python's `id`. It emits references, signed
32-bit integers and ASCII strings directly into the writer's output array.
The writer checks the entire string before emitting its tag so that Unicode
strings still use the existing UTF-8 codec. The reader handles runs of
signed integers, consuming complete five-byte records and stopping before a
partial record or another type so the reader can handle recursion and
stream errors. The existing struct codec handles the remaining fixed-width
fields. The helper uses the portable value API and has no host dependencies.

Formats 0–2 use inline values. Formats 3 and 4 carry object references.
ZX records all eligible values because it has no CPython reference counts.
It writes ordinary strings and reads both ordinary and interned strings.
Those choices can change bytes without changing the decoded graph. The
reader resolves references to mutable containers and tuple cycles through
lists and dictionaries. A direct reference to an unfinished immutable
object cannot be represented. CPython code objects are unsupported. Use
only with trusted data, as with CPython's marshal module.

# Python profile statistics

`library/pstats.py` adapts James Roskind's `Lib/pstats.py` from CPython
3.13.5, source SHA-256
`6e80c883f5cb958926e511b38bb0c328a15ae7e2480722e5c0fceb32f18747b8`.
The Disney Enterprises notice remains in the source. Apache License 2.0
is included in `LICENSE-Apache-2.0.txt`. The public `StrEnum` and its
`_missing_` hook resolve sort aliases without the private `_simple_enum`
decorator. The interactive command interpreter is excluded.

The C99 binary streams and `marshal` data adapter already read the Python
profiler's file format. The report code handles Python-specific function
keys, cumulative and primitive calls, caller tables and sort keys. The
coverage program uses a CPython 3.13.5 `cProfile.Profile.runcall` recording
of a recursive function called from a generator. It keeps the same timings
across targets. Reading these statistics does not implement the profiler
or imply that ZX can collect the same execution events.

# Python platform records, callable timers and import output

The platform adapter uses the shared C99 file, codec and regex modules. It
scans explicit files as Latin-1 so that every byte has one character offset.
Python version queries use the runtime version. The OS release parser reads
ZX filesystem data. A ZX program has no implicit access to the host's
interpreter executable or its `/etc` directory. The Linux comparison supplied
`/usr/bin/true` and `/etc/os-release` through stdin and checked the results
against direct CPython calls.

`library/platform.py` adapts CPython 3.13.5 `Lib/platform.py`, SHA-256
`ca4f6e60e0d6cf7680eb6f35c6f762aa40eaea3f723624edf4807bac8992ac33`.
The original license and attribution follow.

    Copyright (c) 1999-2000, Marc-Andre Lemburg; mailto:mal@lemburg.com
    Copyright (c) 2000-2010, eGenix.com Software GmbH; mailto:info@egenix.com

    Permission to use, copy, modify, and distribute this software and its
    documentation for any purpose and without fee or royalty is hereby granted,
    provided that the above copyright notice appear in all copies and that
    both that copyright notice and this permission notice appear in
    supporting documentation or portions thereof, including modifications,
    that you make.

    EGENIX.COM SOFTWARE GMBH DISCLAIMS ALL WARRANTIES WITH REGARD TO
    THIS SOFTWARE, INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND
    FITNESS, IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL,
    INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING
    FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT,
    NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION
    WITH THE USE OR PERFORMANCE OF THIS SOFTWARE !

The callable `timeit` implementation uses `time.perf_counter` from the
existing time provider. It runs setup outside the interval, repeats the
callable and supports custom clocks and automatic loop selection. ZX has
no Python bytecode evaluator or CPython cyclic garbage collector to toggle.
Timing source strings other than the empty statement and `pass` is unsupported.
The reference was CPython 3.13.5 `Lib/timeit.py`, SHA-256
`5b435689a08f8319ea4109f3f76b530a2d24c4b2a378943cfc72d123cb481b8d`.

`library/this.py` adapts CPython 3.13.5 `Lib/this.py` by Tim Peters, SHA-256
`481d0cb3de511eae0b5713dad18542b07eafd9c013bb7690f7497bad49923a71`.
The substitution table uses existing character and dictionary operations.
The module prints on first import. See `LICENSE-CPython.txt`.

# Linux configuration strings and environment changes

The shared ZX C headers `__environment.h`, `stdio.h` and `__sysconf.h` own
image-local environment storage, terminal names and online CPU queries.
The Python adapter handles path conversion and the mapping snapshot. I
checked CPython 3.13.5's public `os` and `posix` interfaces (PSF License 2)
and the x86-64 glibc `bits/confname.h` and `bits/environments.h` ABI definitions
(LGPL 2.1 or later). The generator derives fixed target data from public
headers without importing libc implementation code. See [OS.md](OS.md).

# Named pipes and filesystem nodes

The ZX C99 `sys/stat.h` implementation already supplies `mkfifoat`, `mknodat`
and `fstat` for file-backed descriptors. Python now delegates all three to
that table, keeping path conversion, device integer validation and exceptions
in the adapter. I checked the CPython 3.13.5 Linux `posix` signatures and
compared the modes and errors on a local filesystem. The portable namespace
supports regular files and FIFOs. It cannot create host device nodes.

For `connect_read_pipe` and `connect_write_pipe` I compared the behavior of
CPython 3.13.5 `Lib/asyncio/base_events.py`, `unix_events.py` and `transports.py`
(PSF License Version 2). The Python adapter schedules connection, flow control,
EOF and close callbacks on the existing selector. All data movement and
readiness use ZX C99 pipe descriptors. The regression fills a named pipe until
it would block and checks that pending writes retain their own bytes and drain
before closing. Anonymous pipes still need C99 `fstat` metadata.

# Datagram endpoints

I checked CPython 3.13.5 `Lib/asyncio/base_events.py`, `selector_events.py`
and `trsock.py` (PSF License Version 2). The adapter uses the same ZX C99 Unix
sockets, selector callbacks and flow-control limits as the existing adapters.
A transport retains packet boundaries and destination addresses while the
socket would block. It exposes socket metadata without giving the protocol
ownership of the descriptor. Coverage uses a supplied socket and a connected
abstract Unix endpoint, fills the queue to its actual limit and checks both
pending packets on close. IP address resolution remains unsupported.

# Unix stream transports

CPython 3.13.5 `Lib/asyncio/base_events.py`, `unix_events.py` and
`selector_events.py` (PSF License Version 2) define protocol setup and the
ordering of reads, writes, half-closes and descriptor transfers. The adapter
shares the pipe read controls and the datagram socket view. The C99 socket
queue, selector and `os.sendfile` perform the actual I/O. The test connects
an abstract Unix listener, wraps both a socket pair and an accepted socket,
changes protocols and sends a file behind a full queue. The outer task loop
owns the futures while the explicit selector is dispatched separately.
Internet connections, TLS and transfers without a file descriptor remain
unsupported. The transfer takes ownership only after the write queue drains.
As in CPython 3.13.5, cancellation during this initial wait leaves reading
paused and new writes blocked. Connection loss completes the drain waiter
after closing the socket. If cancellation already completed that waiter,
the selector reports `InvalidStateError` through its exception handler.

# Unix stream servers

The lifecycle follows CPython 3.13.5 `Lib/asyncio/base_events.py`,
`selector_events.py`, `unix_events.py` and `trsock.py` (PSF License Version 2).
The selector watches a supplied stream listener or an abstract Unix socket
bound by the loop. Each accepted descriptor belongs to a stream transport.
Closing the listener stops accepts. Existing clients can still exchange data,
and `wait_closed()` waits for their `connection_lost` callbacks. The tests
cover two simultaneous clients, duplicate addresses, graceful and immediate
shutdown, cancellation and socket views that reflect descriptor closure.
Abstract names require no filesystem cleanup. Filesystem listeners, TCP and
TLS remain unsupported. The compiler still needs to expose `asyncio.Server`
for direct lookup by name. Tests use the concrete server returned by the loop.

# Linux process information

I compared the CPython 3.13.5 Linux `os` and `posix` signatures and results
(PSF License Version 2) with the existing ZX C99 `unistd.h`, `sched.h`,
`sys/resource.h` and `stdlib.h` operations. Those already use the Linux
identity, scheduler, resource and machine providers. The adapter handles
Python arguments, return types and exceptions. ID triples and supplementary
groups preserve their order. CPU numbers refer to the calling process's
allowed mask, which can be sparse and differ from the online processor count.

# Apple system log streams

`library/_apple_support.py` adapts CPython 3.13.5 `Lib/_apple_support.py`
(PSF License Version 2, see `LICENSE-CPython.txt`, source SHA-256
`3bde7533b66dafa0c755c92bf09b30932a723ca58905a3fac670d53e3149f47b`).
The existing Python I/O module owns text encoding, line buffering and raw
stream operations. The adapter passes each message to the caller's log
callback, preserving embedded NULs in modified UTF-8. The callback tests
exercise the Python stream contract independently of Apple device logging.

# Process resource limits and usage

`library/resource.py` follows the Linux CPython 3.13.5 `resource` module
(PSF License Version 2). The reference supplies the constant values, tuple
layout and error behavior. `os_resource.h` reuses the SDK's C99
`sys/resource.h` and its host accounting provider. Limit pairs travel through
`prlimit64` so unlimited values and wide limits survive the portable ABI.
Updates use the image's existing descriptor table and never change the
runner's own limits. The provider can change `RLIMIT_NOFILE` for the current
image. It cannot change other process limits or inspect arbitrary processes.

# Private terminals

The C99 SDK's `pty.h`, `termios.h` and descriptor table already route private
terminal pairs through `host.terminal`. Reuse that provider and keep its
no-controlling-terminal policy. The Python adapter maps Linux's 19 kernel
control bytes to the 32 slots in CPython 3.13.5's glibc layout and validates
master descriptors before calling `grantpt`. Constants come from the same
reference as `os`. The mode transformations adapt Steen Lumholt's CPython
3.13.5 `Lib/tty.py` under `LICENSE-CPython.txt`. No process fork, child
session management or terminal emulation is provided by this adapter.

# URL requests and responses

The Python package exposes the existing `python-urllib` C99 parser through
`urllib.parse`. Request preparation, stream wrappers, exception behavior and
local handlers adapt CPython 3.13.5 `Lib/urllib` under `LICENSE-CPython.txt`.
They reuse Python's byte streams, Base64 decoding, MIME lookup, UTC formatting
and descriptor operations. Files remain in the image filesystem. No additional
host I/O is needed for data URLs. The local handlers expose the MIME fields
they produce. They do not implement a general email parser. Network handlers,
TLS contexts, automatic proxy discovery and redirects remain open. The shared
HTTP transport used by `requests` has different response and error semantics.

# FTP and IMAP replies

The reference was the installed CPython 3.13.5 `ftplib.py` and `imaplib.py`
under the [PSF license](LICENSE-CPython.txt). The Python library adapters
use the existing `python-re` and `text` C99 matcher for byte and text
patterns, `calendar.timegm` for civil dates, `time.localtime` for local
conversion and `datetime` for formatting aware timestamps. The HTTP module
has no FTP or IMAP reply parser. No network provider or additional regex
engine is required to parse already received replies. FTP transfer sizes,
passive endpoints and quoted paths and IMAP tags, flags and internal dates
are tested separately from network sessions. Neither module implements a
network client yet.

The same C99 literal formatter now quotes `OSError` filenames and regex
captures, including non-UTF-8 byte sequences. It continues to use the
Python printable-character table for Unicode strings. The exception registry
imports that table by its fixed sibling path. This keeps implicitly linked
scripts eligible for image reuse without changing the compiler's checks for
package resolution or changes to source files.

XML-RPC transports and proxies follow the installed CPython 3.13.5
`Lib/xmlrpc/client.py` and `Lib/http/client.py` under the PSF license.
The adapter uses the existing XML-RPC codec, urllib parser, Base64 and gzip
implementations. The HTTP connection operations needed by XML-RPC use
`ziran/http/text` and its C99 `executeBinary` service, as the requests package
uses the underlying binary client. No socket or TLS engine is duplicated.
The provider owns content length, accepted compression and response decoding.
It reports status codes without reason phrases, so the adapter uses HTTPStatus
for standard phrases. Its transfer limits and header rules apply, including
browser restrictions on User-Agent. Custom TLS contexts are unsupported.
The loopback test compares real HTTP POST requests with CPython, while the
portable programs check proxy dispatch, connection reuse, local transport
hooks, fault handling and compressed streams without requiring a network.

## Coroutine function inspection

The predicates follow CPython 3.13.5 `Lib/inspect.py` and
`Lib/asyncio/coroutines.py` under the PSF license. They use the linked code
object's `CO_COROUTINE` bit, the existing `types` and `functools.partial`
classes and separate identity markers for the two marking conventions.
Separately compiled async functions and the deferred C99 `sleep` operation
carry the coroutine flag on their callable. Inspecting a function never
starts its body or schedules a timer. The asyncio adapter shares the
program's `inspect` module so marking a synchronous wrapper affects both
predicates. The library does not implement `functools.partialmethod`.

# SAX event processing

`library/xml/sax` adapts the six modules in CPython 3.13.5 `Lib/xml/sax`
under the PSF license in `LICENSE-CPython.txt`. Ziran's existing portable
`xml.parsers.expat` parser already tracks input, decodes UTF-8, expands
namespaces and dispatches XML events. The Python driver converts those
callbacks into SAX events, shares the standard attribute and error classes,
and uses the existing stream and URL handlers. No additional C parser,
native Python extension or host XML library is required.

The portable image links the Expat driver statically. Runtime discovery of
third-party parser plugins is unsupported. The locator holds the parser
through a normal reference in the tracing collector. The adapter omits the
upstream command-line demos and optional probes for earlier Expat versions.
External general entities remain disabled by default.

# Python modules in ZIP archives

`library/zipimport.py` adapts CPython 3.13.5 `Lib/zipimport.py` under the
PSF license in `LICENSE-CPython.txt`. The existing Python `zipfile` adapter
reads the central directory, stored members and compressed members using
shared zlib support. This keeps file access and decompression in the existing
implementations. Python code handles module precedence, resource paths and
cache invalidation. It does not execute archive members or load CPython
bytecode.

# Python package discovery

`library/pkgutil.py` adapts CPython 3.13.5 `Lib/pkgutil.py` under the PSF
license in `LICENSE-CPython.txt`. Existing `os` and file adapters handle
directory and line access. The same ZIP directory cache serves `zipimport`
and package enumeration. Python code handles package precedence, namespace
paths and name resolution through the linked `importlib` module. Extension
suffixes follow the CPython 3.13 Linux x86-64 reference. Discovery does not
load shared libraries or execute unlinked source files. The path finders
cover directories and ZIP archives. Custom import hooks are unsupported.

# Files backed by sockets

`library/socket.py` adapts `SocketIO`, descriptor ownership and `makefile`
from CPython 3.13.5 `Lib/socket.py` under [the PSF license](LICENSE-CPython.txt).
`_socket` already transfers bytes through the C99 host descriptor provider.
The raw stream delegates reads and writes to that provider, while `io` owns
buffering and text conversion. A file keeps the original descriptor open
after `socket.close()` until the last stream closes. This avoids introducing
a second descriptor table or protocol-specific file readers.

# Local mail protocols

The installed CPython 3.13.5 `Lib/poplib.py`, `Lib/smtplib.py`,
`Lib/email/_parseaddr.py` and `Lib/email/utils.py` supply the protocol and
address handling under [the PSF license](LICENSE-CPython.txt). The address
parser is by Ben Escoto. The `ip` module builds individual greeting packets.
The Python clients need persistent streams, response codes, multiline
framing, per-recipient errors and command auditing. They use the existing
`socket` and `io` modules with C99 descriptor operations. Byte messages keep
their line endings. Text messages use CRLF before dot quoting.

The tests exercise SMTP, LMTP and POP3 through connected socket pairs. The
C99 provider supports abstract Unix addresses, but it rejects filesystem
socket paths with `ENOTSUP`. This prevents LMTP connections by pathname.
Internet connections, DNS greeting lookup, timed connect, TLS and SMTP
login remain unsupported. No test sends messages to an external service.

# Synchronous local request handlers

`library/socketserver.py` adapts the synchronous server and handler classes
from CPython 3.13.5 `Lib/socketserver.py` under [the PSF license](LICENSE-CPython.txt).
The shared C99 socket provider already implements abstract Unix stream and
datagram addresses, `accept`, `recvfrom`, `sendto` and descriptor readiness.
`selectors.PollSelector` supplies the wait for one request. `socket.makefile`
and `io.BytesIO` supply the stream and datagram buffers. Python owns request
validation, dispatch, cleanup and the exception hooks. Each datagram read is
bounded by `max_packet_size`. Stream writes use `sendall` unless the handler
requests file buffering.

The synchronous tests bind private addresses with `bind(b'')` and check
round trips, timeouts, rejected clients and failed handlers. Internet and
filesystem addresses, per-connection timeouts, TCP options and concurrent
serving with threads or processes are unsupported. `serve_forever` and its
cross-thread `shutdown` handshake require thread synchronization.

# shutil archive operations

`library/_shutil_archive.py` adapts the archive half of CPython 3.13.5
[Lib/shutil.py](https://github.com/python/cpython/blob/v3.13.5/Lib/shutil.py)
under [the PSF license](LICENSE-CPython.txt). `make_archive`, `unpack_archive`
and the format registry reuse the existing `tarfile` and `zipfile` modules and
the shared C99 owner and group lookup in `builtin_io.c`; no codec is duplicated.
The compiler shares one registry, the warnings filter and the audit hooks
between `shutil` and ordinary imports, and `$bind` reports the callee and
parameter name in keyword diagnostics. Explicit extraction filters and
`TarFile.extraction_filter` stay authoritative. Custom archive commands,
external compression binaries and Windows-only attributes remain unsupported.

## Tasks on explicit event loops

CPython 3.13.5 `Lib/asyncio/base_events.py`, `tasks.py` and `futures.py`
(PSF license) define the factory arguments, ready queue order and cancellation
semantics. Explicit loops reuse the selector, timer heap, context-aware
handles, coroutine send/throw driver and C99 Future storage. A task owns one
pending wakeup or ready callback. Sleep registers its timer on the active
loop and removes it on interruption. Blocking synchronization operations and
queues use that loop’s future factory, as in CPython `locks.py` and `queues.py`.
`wait` schedules both completion and timeout on the same loop. Explicit
`gather` adapts CPython 3.13.5 `Lib/asyncio/tasks.py` to the existing Future
adapter. It shares awaitable conversion and loop ownership checks with
`ensure_future`, `shield` and `as_completed`. If scheduling a coroutine on a
closed loop fails, `ensure_future` closes it. Each unique input contributes one completion and each occurrence
contributes a result. Already completed children are processed immediately.
A cancellation request goes to unfinished children before the aggregate
settles. Implicit tasks keep the existing C99 gather implementation. The running
loop is cleared on every exit, including callback failures, independently of
the policy’s default loop. Tasks created inside `asyncio.run()`
use the existing C99 scheduler. No other event library or host thread is
required. With `eager_start=True` on a running explicit loop the first task
step runs in its own context before construction returns. Nested steps restore
the parent task. A task that finishes in this step drops its coroutine from
`get_coro()`. Eager task factories forward the requested context and name to
the constructor. Eager execution on the implicit scheduler and executor
threads remain unsupported.

## Runner and loop shutdown

`Runner` follows CPython 3.13.5 `Lib/asyncio/runners.py` and
`Lib/asyncio/base_events.py` (PSF license). It reuses one loop and context,
cancels all remaining tasks before awaiting them together and reports errors
from task and generator cleanup through the loop's handler. Generator requests
share the existing single-use check and generator frame when driven by `send`
or the scheduler. The loop tracks generators from first iteration until
completion or shutdown. ZX retains references during this interval. The loop
records default executor shutdown even when it has no workers. There is no
Python process signal handler for Runner or automatic garbage collection hook.

## Application-provided executors

`library/concurrent/futures` adapts CPython 3.13.5
`Lib/concurrent/futures/_base.py` and `Lib/concurrent/futures/__init__.py`
(Brian Quinlan, [PSF license](LICENSE-CPython.txt)). The selector bridge
follows `Lib/asyncio/base_events.py` and `Lib/asyncio/futures.py`. The C99
asyncio Future queues callbacks on its loop, while executor futures invoke
callbacks immediately and distinguish cancellation from acknowledgement.
`wrap_future` uses `call_soon_threadsafe` and the loop's own future factory
so a submission that finishes inline still resumes its consumer on the loop.

Executor subclasses provide scheduling. Futures use the existing clock and
sleep functions for finite timeouts. The single Python interpreter cannot
wait indefinitely for work requiring another Python thread. Such a pending
read raises `NotImplementedError`. The default worker pool, thread and
process executors and cross-thread synchronization are unsupported.

# Live weak references and explicit finalizers

`library/_weakref.py` shares the Python adapter’s existing reference wrapper
with `weakref` and `_weakrefset`. CPython 3.13.5 `Objects/weakrefobject.c`
semantics were checked against the local interpreter for callback inspection,
equality, argument handling and cached hashing. `library/_weakrefset.py`
adapts `Lib/_weakrefset.py` under the [PSF license](LICENSE-CPython.txt),
using the existing set implementation. It keeps references in the set so
membership uses the target’s equality and hash. ZX has no weak collection
notifications, so references retain their targets, entries cannot disappear
during iteration, and reference counts and lists remain unsupported.

`library/weakref.py` uses the existing Python reference adapter and keeps the
callback and arguments on each handle. CPython 3.13.5 `Lib/weakref.py` under
[the PSF license](LICENSE-CPython.txt) and local comparisons establish when
`peek`, `detach`, recursive calls and exceptions consume the callback.
The current ZX reference wrapper retains its target. There is no collector
notification or interpreter exit dispatch, so only explicit invocation and
detachment are supported. The `atexit` flag records the user's preference.
