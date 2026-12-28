#ifndef ZIRAN_PY_LITERAL_H
#define ZIRAN_PY_LITERAL_H

#include "py_common.h"
#include <stdio.h>
#include <zx.h>

/* Filenames and matched groups can contain arbitrary bytes. Quote bytes
 * directly, without a filesystem or Unicode decoding step. */
static Value py_quote_literal(Value value, Value printable) {
  int bytes = py_is_bytes(value), single = 0, double_quote = 0;
  if (!bytes && !zxv_is_string(value)) {
    return zxv_to_string(value);
  }
  size_t n = (size_t)zx_length(value);
  for (size_t i = 0; i < n; i++) {
    unsigned c = bytes ? zx_number(zx_get(value, i)) : zx_char_code(value, i);
    single |= c == '\'';
    double_quote |= c == '"';
  }
  unsigned quote = single && !double_quote ? '"' : '\'';
  Value parts = zx_list(bytes ? "b" : "", zxv_char(quote));
  for (size_t i = 0; i < n;) {
    unsigned c = bytes ? zx_number(zx_get(value, i++)) : py_string_point(value, &i);
    if (c == quote || c == '\\') {
      zxv_append(parts, zx_join("\\", zxv_char(c)));
    } else if (c == '\t' || c == '\n' || c == '\r') {
      zxv_append(parts, zx(c == '\t' ? "\\t" : c == '\n' ? "\\n" : "\\r"));
    } else if (c < 32 || (c >= 127 && (bytes || !zx_truth(zx_call(printable, c))))) {
      char buf[11];
      snprintf(buf, sizeof buf,
               c < 256     ? "\\x%02x"
               : c < 65536 ? "\\u%04x"
                           : "\\U%08x",
               c);
      zxv_append(parts, zx(buf));
    } else {
      zxv_append(parts, py_string_character(c));
    }
  }
  zxv_append(parts, zxv_char(quote));
  return zxv_join_items(parts, zx(""));
}

#endif
