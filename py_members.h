#ifndef ZIRAN_PY_MEMBERS_H
#define ZIRAN_PY_MEMBERS_H

#include "py_common.h"
#include <zx.h>

/* Python's C-backed objects bind methods on construction. Access via the
 * class instead passes the instance explicitly, including on saved calls. */
static Value py_member_receiver(Value member, Value args) {
  Value self = zx_get(args, 0), owner = zx_get(member, "__objclass__");
  Value name = zx_get(member, "__name__"), type = zx_get(owner, "__name__");
  if (!zx_length(args)) {
    py_throw_val("TypeError",
                 zx_join("unbound method ", type, ".", name, "() needs an argument"));
  }
  Value actual = py_absent(self) ? zx_null() : zx_get(self, "$type");
  while (!py_absent(actual) && !zx_equal(actual, owner)) {
    actual = zx_get(actual, "__base__");
  }
  if (py_absent(actual)) {
    type = zx_join(zx_get(owner, "__module__"), ".", type);
    py_throw_val("TypeError", zx_join("descriptor '", name, "' for '", type,
                                      "' objects doesn't apply to a '",
                                      py_type_name(self), "' object"));
  }
  return self;
}

static Value py_explicit_method(Value member, Value args) {
  Value self = py_member_receiver(member, args);
  return zxv_call(zxv_get(self, zx_get(member, "__name__")),
                  zxv_range(args, 1, zx_length(args) - 1));
}

static Value py_explicit_field(Value member, Value args) {
  if (!zx_length(args)) {
    py_throw("TypeError", " expected at least 1 argument, got 0");
  }
  if (zx_length(args) > 2) {
    py_throw_val("TypeError", zx_join(" expected at most 2 arguments, got ",
                                      zx_text(zx(zx_length(args)))));
  }
  if (zx_equal(zx_get(args, 0), zx_null())) {
    if (py_absent(zx_get(args, 1))) {
      py_throw("TypeError", "__get__(None, None) is invalid");
    }
    return member;
  }
  Value self = py_member_receiver(member, args);
  return zxv_get(self, zx_get(member, "__name__"));
}

static void py_class_members(Value owner, const char *const *methods,
                             const char *const *fields) {
  for (; *methods; ++methods) {
    Value member = zx_props("__objclass__", owner, "__name__", *methods);
    zx_set(owner, *methods, zxv_bind(py_explicit_method, member));
  }
  for (; *fields; ++fields) {
    Value member = zx_props("__objclass__", owner, "__name__", *fields);
    zx_set(member, "__get__", zxv_bind(py_explicit_field, member));
    zx_set(owner, *fields, member);
  }
}

#endif
