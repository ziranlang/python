/* Normalize calls using the generated CPython positional and keyword rules. */
static Value os_descriptor(Value index, Value args) {
  const OsSignature *sig = &descriptor_signatures[(int)zx_number(index)];
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > sig->positional) {
    py_throw("TypeError", "too many positional arguments");
  }
  py_validate_keywords(kw, n, sig->keys, sig->named);
  Value fields = zx_array();
  int count = sig->named ? sig->named : sig->positional;
  for (int i = 0; i < count; i++) {
    const char *key = sig->named ? sig->keys[i] : NULL;
    Value field = i < sig->required ? py_require_arg(args, n, i, kw, key)
                                    : py_arg(args, n, i, kw, key, zx_undefined());
    zxv_append(fields, field);
  }
  if (zx_equal(zx(sig->name), "open") || zx_equal(zx(sig->name), "access") ||
      (zx_equal(zx(sig->name), "truncate") && !zxv_is_number(zx_get(fields, 0)))) {
    zx_set(fields, 0, os_filename(zx_get(fields, 0)));
  }
  return zx_call(OS_FS, "descriptor", sig->name, fields);
}
