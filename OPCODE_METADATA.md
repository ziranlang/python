# Python opcode metadata

`opcode_metadata.c` exposes the five CPython 3.13.5 `_opcode_metadata` exports:
three mutable maps and the `HAVE_ARGUMENT` and `MIN_INSTRUMENTED_OPCODE`
constants. Specialization families contain mutable lists. Maps and lists keep
the release's insertion order and shared references within a module instance.
These describe CPython bytecodes; they do not execute bytecode or decode ZX
images.

The adapter initializes the existing ZX Map and array containers. Python uses
`dictionary.c` and Records cached key storage for its map operations. The same
C99 exports are available to every frontend and require no host provider.

The data is copied from
[CPython 3.13.5 `Lib/_opcode_metadata.py`](https://github.com/python/cpython/blob/v3.13.5/Lib/_opcode_metadata.py)
under PSF License Version 2. `opcode-metadata-source.json` records the upstream
source and license hashes and all table sizes; `LICENSE-CPython.txt` retains
the license. The C99 adapter is new BSD-3-Clause code. This extends the existing
Python metadata package, reusing its containers rather than embedding a Python
interpreter or creating another opcode runtime.

Use `generate_metadata.py --source-dir LIB` and the SDK formatter to regenerate
the headers from the hash-verified CPython 3.13.5 sources. `--check` verifies
the generated C tokens after formatting. No upstream Python executes in an
application.

The reference fixture enumerates every table entry, relates every specialization
to its base opcode, classifies argument/instrumented values and checks mutation,
replacement, deletion, reinsertion and shared list references. The six frontend
examples exercise the typed exports independently. These establish this
release's data and listed behavior, not arbitrary CPython versions or bytecode
execution compatibility.

`opcode.c` implements the `_opcode` introspection operations over the same
release: validity and argument/constant/name/jump/free/local/exception flags,
stack effects, intrinsic descriptions and binary operation descriptions. The
stack calculation reuses CPython's generated popped/pushed formulas and
specialized-opcode exclusions, including pseudo instructions and their jump
branches. It preserves the release's signed 32-bit operand narrowing. Python's
argument validation and integer index conversions stay in this adapter.

`generate_opcode.py --source-dir DIR` extracts those formulas and tables from
the hash-verified upstream C sources listed in `opcode-behavior-source.json`.
`--check` compares C tokens after formatting. The generated header is PSF-licensed;
the adapter uses the existing BSD-3-Clause module license. No host provider or
CPython bytecode executor is added. The reference fixture exercises all opcode
numbers around the valid range, every public base opcode across operands and
jump branches, specialized opcode rejection, integer boundaries and fresh
descriptor lists. Six independent frontend examples call the same C99 entry.

`library/opcode.py` builds the public `opcode` name and classification lists
from these two adapters. It preserves unassigned slots, map order, and the
shared `hasjump` and `hasjrel` list. The public fixture compares the names,
flags and both jump branches for every mapped code against CPython 3.13.5.

These checks do not cover private inline cache layouts, `dis`, CPython code
objects or `get_executor`. Specialization statistics are unavailable on the
reference build without `Py_STATS`.
