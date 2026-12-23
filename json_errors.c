/* The error of Python's json module, with the place where the text went wrong. */
#include "py_json_error.h"

/* JSONDecodeError(msg, doc, pos) */
static Value decode_error(Value context, Value args) {
  (void)context;
  Value kw;
  size_t count = py_split_args(args, &kw);
  const char *names[] = {"msg", "doc", "pos"};
  if (count > 3) {
    py_throw("TypeError", "JSONDecodeError takes three arguments");
  }
  py_validate_keywords(kw, count, names, 3);
  return py_json_error(py_require_arg(args, count, 0, kw, "msg"),
                       py_require_arg(args, count, 1, kw, "doc"),
                       py_require_arg(args, count, 2, kw, "pos"));
}

/* The error for a text that is no JSON. */
static Value explain(Value context, Value args) {
  (void)context;
  Value doc = zx_get(args, 0);
  return py_json_diagnostic(doc, zx_json_scan(doc));
}

static void zx_module_init(void) {
  zxv_export("decode_error", zxv_bind(decode_error, zx_null()));
  zxv_export("explain", zxv_bind(explain, zx_null()));
}
