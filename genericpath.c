#include "py_common.h"
#include <zx.h>

static Value commonprefix(Value unused, Value args) {
  (void)unused;
  if (zx_length(args) != 1) {
    py_throw("TypeError", "expected one sequence");
  }
  Value items = py_to_array(zx_get(args, 0));
  if (!zx_length(items)) {
    return zx("");
  }
  Value first = zx_get(items, 0);
  int n = zx_length(first);
  for (int i = 1; i < zx_length(items); i++) {
    Value current = zx_get(items, i);
    if (zxv_is_string(first) != zxv_is_string(current)) {
      py_throw("TypeError", "cannot mix path types");
    }
    int end = zx_length(current);
    if (n > end) {
      n = end;
    }
    for (int j = 0; j < n; j++) {
      if (!zxv_equal(zx_get(first, j), zx_get(current, j))) {
        n = j;
        break;
      }
    }
  }
  return zxv_method2(first, "slice", zx(0), zx(n));
}

static void zx_module_init(void) {
  zxv_export("commonprefix", zxv_bind(commonprefix, zx_null()),
             "(paths: string[]) => string");
}
