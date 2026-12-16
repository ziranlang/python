# Python MIME types

`mimetypes.c` supplies the Python 3.13.5 MIME database interface over
`ziran/http:mime.h`. The HTTP core owns suffix splitting, alias expansion,
encoding lookup, ordered registration and MIME text tokenization. It starts
with empty caller-owned tables. Python owns the standard/common layers,
default data, URL and data-URL policy, path-like conversion, keyword handling
and module initialization. URL splitting and Unicode classification reuse
`ziran/text`; no HTTP resolver or URI implementation is copied.

Each `MimeTypes` instance has independent forward and inverse maps. Replacing
a forward mapping retains its earlier inverse association, and extension
queries return independent lists. Aliases can shorten a path, append several
suffixes or introduce slashes. Finite chains have no fixed depth limit;
cyclic resolution raises an error.

The default tables are copied from CPython 3.13.5 `Lib/mimetypes.py`, under
PSF License Version 2. `mimetypes-source.json` records the inspected source
hash and all four table sizes. `LICENSE-CPython.txt` retains its license.
The adapter and shared resolver are new BSD-3-Clause C99. The local compiler's
fixed MIME tables cannot represent mutable databases, ordered reverse history,
encoding aliases or Python strict/common selection. The reuse review for the
shared core is in `ziran/http:MIME.md`.

The frontend attaches its Python module namespace through `_attach`, allowing
reassignment of `knownfiles` and publication of initialized maps. Other
frontends can attach an explicit namespace before using module-level functions;
independent instances do not require that private hook. `guess_file_type`
accepts `strict` as a keyword-only argument, represented by the shared keyword
record convention at the C99 boundary.

Initialization reads the declared files through the filesystem provider.
`read`, `readfp` and `read_mime_types` perform real reads; no database is
silently substituted when a read fails. Deterministic differential checks set
`knownfiles = []` explicitly in both implementations before loading test data.
Registry loading has only the CPython behavior for hosts without `winreg`;
Windows registry integration remains unverified.

Reference validation compares actual query, mutation, inverse-history, Unicode,
URL, alias-chain and stream results with CPython 3.13.5. The shared HTTP entry
also has independent strict C99 tests and six frontend clients. These checks
do not establish complete Python conformance or other-host registry support.
