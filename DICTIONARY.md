# Python dictionary storage

The dictionary adapter uses Records `keymap.h` for ordered open-addressed
storage, cached insertion hashes, identity checks, collision probing and
reentrant lookup. Python owns rich comparison, reflected subclass priority,
truth conversion, errors, copy and merge policy, live views and iterators.
The frontend supplies its existing hash, representation and iteration helpers.

`create` receives those policy callbacks and returns the adapter object.
`adopt` connects that object to an existing generic Map. `mapping` returns the
same generic Map boundary, creating it from cached entries when necessary.
Python retains the raw Map identity so existing SDK modules and aliases share
mutations. Adapter operations observe foreign Map changes and hash newly seen
keys; they do not recompute insertion hashes for known entries. Changes made
entirely between observations, such as foreign deletion and reinsertion of the
same key, cannot reproduce every Python iterator mutation diagnostic.

Each adapter connected to a generic Map retains its protected synchronization
callback, just as it retains its other bound methods. The Map counts its
writes, and the adapter compares its entries with the Map only after somebody
else wrote it, so an access costs the same at every size. In a browser, a
borrowed method such as `Map.prototype.set.call(map, key, value)` is noticed
only when it changes the Map's size: replacing the value of an existing key
that way stays unseen until the next counted write.

The frontend routes dictionary literals, comprehensions, indexed reads and
writes, membership, deletion, saved methods, unions and mapping patterns through
this adapter. Its sequence read/write guards run only after Map dispatch. A
native Map guard must not bypass Python hash or equality callbacks.

The CPython 3.13.5 behavioral references are:

- [Dictionary operations](https://github.com/python/cpython/blob/v3.13.5/Objects/dictobject.c)
- [Literal compilation](https://github.com/python/cpython/blob/v3.13.5/Python/compile.c)

These upstream files use the PSF license. No implementation source is copied.
Records already owns stable ordered rows; extending that neutral C99 owner
avoids a second dictionary runtime. The adapter requires no native provider.

The reference fixtures exercise cached hashes, null values, retained key
identity, callback order, collisions, reentrant mutation, dense and sparse
copies, literal evaluation groups, live views and numeric key equality. Their
results cover those operations and hosts; they do not establish complete
CPython dictionary or foreign Map conformance. Primitive NaN identity and
arbitrary native Map mutation histories remain outside these comparisons.
