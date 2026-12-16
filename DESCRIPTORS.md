# Descriptor constructors

This C99 entry owns `property`, `staticmethod` and `classmethod` constructor
values. Python class lowering uses the same descriptor marker for constructors
and decorators and binds assigned Python functions to each instance. Assigned builtin functions
remain unbound. The regression
fixture `class_callable_assignment.py` compares actual CPython class behavior;
the six frontend examples consume constructor values and accessor copies.

Property values retain `fget`, `fset`, `fdel` and `__doc__`. Calling `getter`,
`setter` or `deleter` creates a new descriptor without changing the original.
Method wrappers retain `__func__`, `__wrapped__` and function metadata. Property
getter/setter invocation and static/class binding use the frontend's shared
descriptor protocol.

Reuse decision: existing Python frontend binding machinery and shared `py_args.h`
argument validation are reused. No host service or separate interpreter is used.
The CPython 3.13 descriptor implementation was checked as the behavior reference:
https://github.com/python/cpython/blob/v3.13.5/Objects/descrobject.c and
https://github.com/python/cpython/blob/v3.13.5/Objects/funcobject.c (PSF license).
No CPython implementation code is copied into this BSD-licensed entry.

These focused fixtures establish the operations they exercise. They do not
establish full custom-descriptor or metaclass conformance.
