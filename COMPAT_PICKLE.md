# Python pickle name metadata

`compat_pickle.c` exposes the eight CPython 3.13.5 `_compat_pickle` tables and
exception tuples. They translate Python 2 module and class names to Python 3
names and retain the upstream reverse-map exceptions and insertion order.
This metadata entry does not add pickle opcodes or object-loading behavior.

The adapter initializes mutable maps with the existing ZX Map interface.
Python lookups and mutations use `dictionary.c` and Records cached key storage;
tuple keys and exception tuples use the shared `py_tuple_from_array` helper.
Other frontends receive the same map and array values through typed exports.
No host provider or additional container implementation is needed.

The release data is copied from
[CPython 3.13.5 `Lib/_compat_pickle.py`](https://github.com/python/cpython/blob/v3.13.5/Lib/_compat_pickle.py)
under PSF License Version 2. `compat-pickle-source.json` records its exact hash
and table counts; `LICENSE-CPython.txt` retains the upstream license. The C99
adapter is new BSD-3-Clause code. Existing Python pickle support already owns
serialization, so this extends the same compatibility package with its name
metadata rather than adding another serializer.

Regenerate both metadata headers using `generate_metadata.py --source-dir LIB`,
where `LIB` is CPython 3.13.5's `Lib` directory, then apply the SDK formatter.
The generator verifies both source hashes before evaluating their table
construction at development time. `--check` compares all generated C tokens,
including string literals and order, while permitting source formatting.

The reference fixture enumerates all four maps and four tuples, checks tuple-key
lookup and replacement, missing keys, deletion and asymmetric reverse mappings.
Independent six-frontend examples exercise the C99 exports. These checks cover
this release's metadata and listed operations; they do not establish complete
pickle compatibility or Python object-loading support.
