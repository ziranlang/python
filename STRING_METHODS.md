# Python string methods

`string_methods.c` implements `strip`, `split`, `replace`, `find`, `startswith` and
`endswith` for the Python frontend. It owns Python whitespace, keyword and
integer-index validation, code-point offsets, optional bounds and tuple
prefix/suffix matching. The frontend resolves custom receivers before calling
this module. Lowercase and uppercase use the shared Unicode text casing module.

The implementation accesses UTF-16 storage through the value API. It never
delegates Python string semantics to runner methods. Lone surrogates remain
distinct from supplementary characters. Substrings use balanced concatenation
with logarithmic recursion depth. For an extracted range of `n` UTF-16 units,
this takes O(n) value operations and O(n log n) copied units on flat-string
runners. Whole-string and empty results avoid that construction.

## Python string representation

The frontend quotes each explicit U+D800 through U+DBFF code point with a
following U+FFFF before the JSON transport expands supplementary characters.
`chr` uses the same rule. A high surrogate followed by a low unit denotes one
supplementary character. A high surrogate followed by U+FFFF denotes only the
high surrogate. All other units, including U+FFFF itself, stand alone. Thus a
literal high surrogate followed by a literal U+FFFF has two U+FFFF units.
Every token is complete, so joining and repeating strings preserves boundaries
without rescanning. Ordinary Unicode scalar text retains its UTF-16 encoding.

`character` and `ordinal` implement the string cases of `chr` and `ord`.
`characters` returns one encoded string per Python character. Both modules export
the same code-point helpers so a program that needs `string_methods.c` can omit
`strings.c`. `scalarAt` walks from the start for nonnegative indices and from the end for
negative indices, without allocating an array. `scalarLength` counts characters
without allocation and `compare` orders their numeric values.
The method inputs and results use this same representation in all frontends.
Other frontends passing explicit surrogate code points must quote high units
as above. The encoding is private to Python values, independent of ZX01.

The reference is CPython 3.13.5 (PSF license), particularly the separate
code points in `Objects/unicodeobject.c` and the behavior exercised by the
SDK's CPython differential suite. This adapter uses the BSD-3-Clause Python
argument and slice helpers, the shared math range core and the text module's
Unicode casing tables. A UTF-16 iterator alone cannot recover boundaries
lost in JSON. No CPython runtime, allocator or platform Unicode library is
required by the saved image.
