#include "py_common.h"
#include <zx.h>

static Value escape_html(Value context, Value args) {
  (void)context;
  Value kw;
  size_t count = py_split_args(args, &kw);
  Value text = py_require_arg(args, count, 0, kw, "s");
  int quote = zx_truth(py_arg(args, count, 1, kw, "quote", zx_bool(1)));
  if (!zxv_is_string(text) || count > 2) {
    py_throw("TypeError", "expected HTML string and optional quote flag");
  }
  size_t n = 0;
  char *src = py_cstr(text, &n);
  char *out = n <= (SIZE_MAX - 1) / 6 ? malloc(n * 6 + 1) : NULL;
  if (!out) {
    free(src);
    py_throw("MemoryError", "HTML string too long");
  }
  size_t used = 0;
  for (size_t i = 0; i < n; i++) {
    const char *entity = NULL;
    switch (src[i]) {
    case '&':
      entity = "&amp;";
      break;
    case '<':
      entity = "&lt;";
      break;
    case '>':
      entity = "&gt;";
      break;
    case '"':
      if (quote) {
        entity = "&quot;";
      }
      break;
    case '\'':
      if (quote) {
        entity = "&#x27;";
      }
      break;
    }
    if (entity) {
      size_t len = strlen(entity);
      memcpy(out + used, entity, len);
      used += len;
    } else {
      out[used++] = src[i];
    }
  }
  out[used] = 0;
  Value result = py_str_n(out, used);
  free(src);
  free(out);
  return result;
}

static void zx_module_init(void) {
  zxv_export("escape", zxv_bind(escape_html, zx_null()),
             "(s: string, quote?: boolean) => string");
}
