#include "py_slice.h"
#include <zx.h>

static Value slice_ctor(Value context, Value args) {
  (void)context;
  Value kw;
  size_t count = py_split_args(args, &kw);
  if (!py_absent(kw) && zx_length(zxv_keys(kw))) {
    py_throw("TypeError", "slice() takes no keyword arguments");
  }
  if (count < 1 || count > 3) {
    char message[96];
    snprintf(message, sizeof(message), "slice expected at %s %d argument%s, got %zu",
             count < 1 ? "least" : "most", count < 1 ? 1 : 3, count < 1 ? "" : "s",
             count);
    py_throw("TypeError", message);
  }
  return py_slice_new(count == 1 ? zx_null() : zx_get(args, 0),
                      zx_get(args, count == 1 ? 0 : 1),
                      count < 3 ? zx_null() : zx_get(args, 2));
}

static void zx_module_init(void) {
  zxv_type_source("export interface Slice { readonly start: any; readonly stop: any; "
                  "readonly step: any; indices(length: number | boolean | "
                  "{ __index__(): number }): [number, number, number]; } "
                  "export interface SliceConstructor { (stop: any): Slice; "
                  "(start: any, stop: any): Slice; "
                  "(start: any, stop: any, step: any): Slice; }");
  zxv_export("slice", zxv_bind(slice_ctor, zx_null()), "SliceConstructor");
}
