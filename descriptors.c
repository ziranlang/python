/* Python descriptor constructors; class/instance binding is language syntax
 * handled by the frontend's shared descriptor protocol. */
#include <zx.h>
#include "py_args.h"

static Value property_value(Value get, Value set, Value del, Value doc);

static Value change_accessor(Value context, Value args) {
  Value self = zx_get(context, "self"), kind = zx_get(context, "kind");
  if (!zx_equal(zx_length(args), 1)) {
    py_throw("TypeError", "accessor requires one argument");
  }
  Value fn = zx_get(args, 0);
  return property_value(zx_equal(kind, 0) ? fn : zx_get(self, "fget"),
                        zx_equal(kind, 1) ? fn : zx_get(self, "fset"),
                        zx_equal(kind, 2) ? fn : zx_get(self, "fdel"),
                        zx_get(self, "__doc__"));
}

static Value property_value(Value get, Value set, Value del, Value doc) {
  Value self = zx_props("$descriptor", zx("property"), "fget", get, "fset", set, "fdel",
                        del, "__doc__", doc);
  zx_set(self, "getter",
         zxv_bind(change_accessor, zx_props("self", self, "kind", zx(0))));
  zx_set(self, "setter",
         zxv_bind(change_accessor, zx_props("self", self, "kind", zx(1))));
  zx_set(self, "deleter",
         zxv_bind(change_accessor, zx_props("self", self, "kind", zx(2))));
  return self;
}

static Value property_ctor(Value context, Value args) {
  (void)context;
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"fget", "fset", "fdel", "doc"};
  if (n > 4) {
    py_throw("TypeError", "property expected at most 4 arguments");
  }
  py_validate_keywords(kw, n, names, 4);
  Value get = py_arg(args, n, 0, kw, "fget", zx_null());
  Value doc = py_arg(args, n, 3, kw, "doc", zx_null());
  if (py_absent(doc) && !py_absent(get)) {
    Value inherited = zx_get(get, "__doc__");
    if (!py_absent(inherited)) {
      doc = inherited;
    }
  }
  return property_value(get, py_arg(args, n, 1, kw, "fset", zx_null()),
                        py_arg(args, n, 2, kw, "fdel", zx_null()), doc);
}

static Value forward(Value fn, Value args) {
  return zxv_call(fn, args);
}

static Value method_ctor(Value kind, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n != 1 || (!py_absent(kw) && zx_length(zxv_keys(kw)))) {
    py_throw("TypeError", "method descriptor requires one argument");
  }
  Value fn = zx_get(args, 0), result = zxv_bind(forward, fn);
  zx_set(result, "$descriptor", kind);
  zx_set(result, "__func__", fn);
  zx_set(result, "__wrapped__", fn);
  const char *names[] = {"__name__", "__qualname__",    "__module__",
                         "__doc__",  "__annotations__", "__type_params__"};
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    Value value = zx_get(fn, names[i]);
    if (!zx_equal(value, zx_undefined())) {
      zx_set(result, names[i], value);
    }
  }
  return result;
}

static void zx_module_init(void) {
  zxv_export("property", zxv_bind(property_ctor, zx_null()), "(...args:any[])=>any");
  zxv_export("staticmethod", zxv_bind(method_ctor, zx("static")),
             "(function_:any)=>any");
  zxv_export("classmethod", zxv_bind(method_ctor, zx("class")), "(function_:any)=>any");
}
