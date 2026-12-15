#include "py_common.h"
#include <zx.h>

static Value contains(Value names, Value args) {
  if (zx_length(args) != 1) {
    py_throw("TypeError", "expected one argument");
  }
  return zxv_method1(names, "includes", zx_get(args, 0));
}

static void zx_module_init(void) {
  Value hard =
      zx_list("False", "None", "True", "and", "as", "assert", "async", "await", "break",
              "class", "continue", "def", "del", "elif", "else", "except", "finally",
              "for", "from", "global", "if", "import", "in", "is", "lambda", "nonlocal",
              "not", "or", "pass", "raise", "return", "try", "while", "with", "yield");
  zxv_export("kwlist", zxv_method0(hard, "slice"), "string[]");
  zxv_export("iskeyword", zxv_bind(contains, hard), "(word: string) => boolean");
  Value soft = zx_list("_", "case", "match", "type");
  zxv_export("softkwlist", zxv_method0(soft, "slice"), "string[]");
  zxv_export("issoftkeyword", zxv_bind(contains, soft), "(word: string) => boolean");
}
