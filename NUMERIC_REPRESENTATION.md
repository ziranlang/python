# Python numeric bindings

Python distinguishes integer values and float objects even when both hold an integral numeric payload. Explicit float construction and float-producing operations use the existing ZX boxed Number representation, with a private immutable prototype carrying the Python type marker. Number.prototype is not changed. Each runtime module owns its prototype. Repeated runtime conversions create distinct objects, float(existing_float) preserves its object, and signed zero and NaN retain their payloads. The parser reuses equal float literal constants within one compilation unit, comparing signed-zero bits separately. Constant folding across expressions is not implemented by this table.

Shared C99 libraries keep ordinary typed exports numeric. A library's private _python_numeric(factory) produces bound export views for the calling Python binding. The bound factory travels with constructed objects and callbacks; shared mutable module state never stores the factory. Two Python bindings and two runtimes can coexist with C99/TypeScript consumers. py_numeric.h owns representation checks and result construction, while algorithms stay in their existing statistics, datetime, struct and other owning modules.

Dictionary and set adapters continue to use the shared C99 dictionary. Equal bool, integer and float keys coalesce while preserving the first key. NaNs keep object-specific hashes and distinct held NaNs remain distinct keys. These changes do not alter ZX Value layout or introduce another numeric runtime.

The prototype's metadata descriptors are non-writable and non-configurable. Preventing extensions completes its frozen state. Fresh Number wrappers have no own properties, so preventing extensions also makes the instance frozen without enumerating descriptors on every arithmetic result. Cross-frontend checks cover Object.isFrozen, unchanged descriptor flags, valueOf, no instance properties, signed zero, NaN and Number.prototype isolation. The Python binding retains the existing Object builtins as private function references, so calls use direct positional arguments instead of the JavaScript frontend's temporary method argument arrays. This changes neither the Number wrapper nor its prototype and descriptor operations.

This does not establish complete float compatibility. Constant folding, float subclass behavior, unary-plus identity, several signed-zero arithmetic cases, remaining C99 float-producing APIs, JSON parsing of integral float tokens, and complex component identity remain gaps. Coverage inventory totals do not change for an internal representation correction. Keep historical aggregate failures and untested APIs visible.

## Special functions and sums of products

`special_math.c` calls the SDK's portable C99 `erf`, `erfc`, `tgamma`,
`lgamma` and `fma` functions. They use the same math header on native and
web targets. The wrapper leaves argument conversion, Python exceptions and
float construction to the Python frontend. The reference checks use CPython
3.13.5, including both sides of negative integer gamma poles, cancellation,
signed zero and subnormal rounding. The special function comparisons at
12 significant digits do not establish bitwise equality with system libm.

For `sumprod`, the frontend advances the iterators together and applies
Python operators to arbitrary objects and integers. `floatProducts` uses
`ziran/math/sum.h` to accumulate finite floating products and their fused
residuals. Each call owns its accumulator so nested iterators are independent.
The C99 math and summation code already ships under the SDK's BSD license.
No external numeric runtime or new dependency is needed.
