/* The fcntl, select and socket adapters supply the positional signature and defaults.
 */
static Value os_file_control(Value op, Value args) {
  return zx_call(OS_FS, "descriptor", op, args);
}

/* Normalize calls using the generated CPython positional and keyword rules. */
static Value os_descriptor(Value index, Value args) {
  const OsSignature *sig =
      &descriptor_signatures[(int)zx_number(py_numeric_payload(index))];
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > sig->positional) {
    py_throw("TypeError", "too many positional arguments");
  }
  int only = 0;
  while (only < sig->named && !sig->keys[only]) {
    only++;
  }
  py_validate_keywords(kw, n > only ? n - only : 0, sig->keys + only,
                       sig->named - only);
  Value fields = zx_array();
  int count = sig->named ? sig->named : sig->positional;
  for (int i = 0; i < count; i++) {
    const char *key = sig->named ? sig->keys[i] : NULL;
    Value field = i < sig->required ? py_require_arg(args, n, i, kw, key)
                                    : py_arg(args, n, i, kw, key, zx_undefined());
    zxv_append(fields, field);
  }
  Value op = zx(sig->name);
  if (zx_equal(op, "getxattr") || zx_equal(op, "setxattr") ||
      zx_equal(op, "listxattr") || zx_equal(op, "removexattr")) {
    Value path = zx_get(fields, 0);
    int list = zx_equal(op, "listxattr");
    if (!zxv_is_number(path)) {
      zx_set(fields, 0, list && py_absent(path) ? zx(".") : os_filename(path));
    }
    if (!list) {
      zx_set(fields, 1, os_filename(zx_get(fields, 1)));
    }
    return zx_call(OS_FS, "xattr", op, fields);
  }
  if (zx_equal(op, "open") || zx_equal(op, "access") || zx_equal(op, "memfd_create") ||
      (zx_equal(zx(sig->name), "truncate") && !zxv_is_number(zx_get(fields, 0)))) {
    zx_set(fields, 0, os_filename(zx_get(fields, 0)));
  }
  Value result = zx_call(OS_FS, "descriptor", sig->name, fields);
  if (zx_equal(op, "timerfd_gettime") || zx_equal(op, "timerfd_settime")) {
    return py_tuple_from_array(zx_list(py_float(index, zx_number(zx_get(result, 0))),
                                       py_float(index, zx_number(zx_get(result, 1)))));
  }
  return result;
}

/* The Python binding owns its float prototype. Typed imports keep primitive
 * numbers and never see a factory from a different module. */
static Value os_numeric(Value unused, Value args) {
  (void)unused;
  Value result = zx_object();
  for (size_t i = 0; i < sizeof descriptor_signatures / sizeof *descriptor_signatures;
       i++) {
    const char *name = descriptor_signatures[i].name;
    if (!strcmp(name, "timerfd_gettime") || !strcmp(name, "timerfd_settime")) {
      Value context = py_numeric_context(zx_get(args, 0), zx(i));
      zx_set(result, name, zxv_bind(os_descriptor, context));
    }
  }
  return result;
}
