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
