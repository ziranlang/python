# Python slice values

The public `slices` entry exports the C99 implementation used by Python's
`slice` builtin and NumPy's `s_` and `index_exp` helpers. C99, TypeScript,
JavaScript, Lua, Python and Java call this same entry. The adapter retains
Python's bounds and errors; integer range planning uses `ziran/math/range.h`.

## Contract

| Call | Stored `start`, `stop`, `step` |
| --- | --- |
| `slice(stop)` | `None`, `stop`, `None` |
| `slice(start, stop)` | `start`, `stop`, `None` |
| `slice(start, stop, step)` | the three supplied values |

Construction accepts arbitrary bound values, preserves object identity and
does not call a bound's `__index__` method. `start`, `stop` and `step` are
read-only. The `indices` method is also read-only, and instances do not accept
new attributes. There is no keyword constructor form.

`value.indices(length)` returns the `(start, stop, step)` integer tuple for
indexing a sequence of the supplied nonnegative length. It converts the length
and supplied bounds through `__index__` when present, handles omitted bounds,
clips bounds to the sequence and supports reverse and non-unit strides.
Conversion happens when `indices` is called, rather than during construction.

```ts
import { slice } from "./slices.c";

const selection = slice(1, 7, 2);
// selection.start === 1; selection.stop === 7; selection.step === 2
const bounds = selection.indices(8); // [1, 7, 2], with tuple identity
const reverse = slice(null, null, -1).indices(4); // [3, -1, -1]
```

The generated six-language example is
`examples/python-libs/entries/builtins_slices/` in the SDK. Its observable
operations are maintained in `examples/python-libs/cases.py`.

## Errors and current limits

The constructor rejects zero or more than three arguments and nonempty keyword
arguments with `TypeError`. `indices` requires exactly one positional argument
and rejects keywords. A negative length or zero step raises `ValueError`.
Unsupported bound types raise `TypeError`. Attribute mutation raises
`AttributeError`.

This entry does not establish Python's complete slice type semantics.
`type`, `repr`, equality, hashing and every invalid `__index__` return diagnostic
remain unverified. ZX currently loses the distinction between an integral float
and an integer, so `1.0` is accepted where CPython rejects it. Arbitrary precision
indices are incomplete: lengths at or above 2^63 raise an explicit
`OverflowError`, and the shared sequence planner clips large bounds to its
signed 64-bit range. Lua `nil` also shares an undefined value representation;
constructor arity for an explicit trailing `nil` is not established.

## Research and verification

The PSF-licensed CPython `Objects/sliceobject.c` was consulted for semantics.
Its CPython object and C API dependencies prevent direct portable reuse. No
upstream source was copied. The existing BSD-3-Clause Python conversion helpers
and Math range primitive supply the portable implementation.

Coordinator checks measured 65 constructor/indices observations, two slice
assignments and 27 attribute observations against CPython on ZX, the portable
runner, native Linux and actual Chromium. A separate C99 formatter comparison
covered 20 observations on those targets, including the argument counts in
slice errors. NumPy consumer checks measured 50 Python
observations and 20 equivalent index-expression probes across all six portable
frontends. The generated slice entry also passes its ten operations and nine
assertions on all six portable frontends. The complete generated matrix passes
all 72 Python entries on six frontends, including this slice entry, plus six
72-entry aggregate programs. These are local checks; SDK research records contain
the command receipts and input hashes. These results do not establish full
Requests, NumPy or Python compatibility.
