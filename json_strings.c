#include "py_common.h"
#include <zx.h>

static void push(Value parts, Value piece) {
  zx_set(parts, zx_length(parts), piece);
}

/* JSON escapes encode UTF-16 units, including the two halves of a supplementary
 * character. Preserve unescaped runs as slices of the original string. */
static Value encode(Value ascii, Value args) {
  Value kw, text = zx_get(args, 0);
  if (py_split_args(args, &kw) != 1 || !py_absent(kw) || !zxv_is_string(text)) {
    py_throw("TypeError", "expected one string");
  }
  Value parts = zx_list("\"");
  int start = 0;
  for (int i = 0; i < zx_length(text); i++) {
    int c = (int)zx_char_code(text, i);
    if (c >= 32 && c != '"' && c != '\\' && (!zx_truth(ascii) || c < 127)) {
      continue;
    }
    if (i != start) {
      push(parts, zx_method(text, "slice", start, i));
    }
    const char *short_escape = c == '"'    ? "\\\""
                               : c == '\\' ? "\\\\"
                               : c == '\b' ? "\\b"
                               : c == '\f' ? "\\f"
                               : c == '\n' ? "\\n"
                               : c == '\r' ? "\\r"
                               : c == '\t' ? "\\t"
                                           : NULL;
    if (short_escape) {
      push(parts, zx(short_escape));
    } else {
      const char *hex = "0123456789abcdef";
      char escaped[] = "\\u0000";
      for (int j = 0; j < 4; j++) {
        escaped[5 - j] = hex[(c >> (4 * j)) & 15];
      }
      push(parts, zxv_string(escaped));
    }
    start = i + 1;
  }
  if (start < zx_length(text)) {
    push(parts, zx_method(text, "slice", start));
  }
  push(parts, zx("\""));
  return zx_method(parts, "join", "");
}

static void decode_error(Value text, Value chars, int pos, const char *message) {
  int line = 1, column = pos < 0 ? 0 : 1;
  for (int i = 0; i < pos; i++) {
    if (zx_equal(zx_get(chars, i), "\n")) {
      line++;
      column = 1;
    } else {
      column++;
    }
  }
  Value description = zx_join(message, ": line ", zx_text(line), " column ",
                              zx_text(column), " (char ", zx_text(pos), ")");
  Value error =
      zx_props("kind", "JSONDecodeError", "message", description, "msg", message, "doc",
               text, "pos", pos, "lineno", line, "colno", column);
  zx_set(error, "args", py_tuple_from_array(zx_list(description)));
  zxv_throw(error);
}

static int hex_digit(Value ch) {
  int c = (int)zx_char_code(ch, 0);
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  return -1;
}

static int strict_mode(Value flag) {
  if (!zx_truth(flag)) {
    return 0;
  }
  if (zxv_is_array(flag) || py_is_bytes(flag)) {
    return zx_length(flag) != 0;
  }
  if (zx_equal(zxv_typeof(zx_get(flag, "__bool__")), "function")) {
    return zx_truth(zx_method(flag, "__bool__"));
  }
  if (zx_equal(zxv_typeof(zx_get(flag, "__len__")), "function")) {
    return zx_truth(zx_method(flag, "__len__"));
  }
  if (zxv_is_number(zx_get(flag, "size")) &&
      zx_equal(zxv_typeof(zx_get(flag, "has")), "function")) {
    return zx_truth(zx_get(flag, "size"));
  }
  return 1;
}

/* The public cursor and errors use Python character indexes, even when an
 * earlier character takes more than one UTF-16 unit in the ZX string. */
static Value scan(Value unused, Value args) {
  (void)unused;
  Value kw;
  size_t count = py_split_args(args, &kw);
  Value text = zx_get(args, 0), end = zx_get(args, 1);
  if (count < 2 || count > 3 || !py_absent(kw) || !zxv_is_string(text) ||
      !zxv_is_number(end) || floor(zx_number(end)) != zx_number(end)) {
    py_throw("TypeError", "expected a string and an integer offset");
  }
  Value chars = py_to_array(text), parts = zx_array();
  int size = zx_length(chars);
  if (zx_number(end) < 0 || zx_number(end) > size) {
    py_throw("ValueError", "end is out of bounds");
  }
  int first = (int)zx_number(end), strict = count == 2 || strict_mode(zx_get(args, 2));
  for (int i = first; i < size; i++) {
    Value ch = zx_get(chars, i);
    if (zx_equal(ch, "\"")) {
      return py_tuple_from_array(zx_list(zx_method(parts, "join", ""), i + 1));
    }
    if (!zx_equal(ch, "\\")) {
      if (strict && zx_char_code(ch, 0) < 32) {
        decode_error(text, chars, i, "Invalid control character at");
      }
      push(parts, ch);
      continue;
    }
    if (++i == size) {
      break;
    }
    int escape = (int)zx_char_code(zx_get(chars, i), 0);
    if (escape == 'u') {
      int code = 0;
      for (int j = 1; j <= 4; j++) {
        int digit = i + 4 < size - 1 ? hex_digit(zx_get(chars, i + j)) : -1;
        if (digit < 0) {
          decode_error(text, chars, i, "Invalid \\uXXXX escape");
        }
        code = code * 16 + digit;
      }
      push(parts, zxv_char(code));
      i += 4;
    } else {
      int value = escape == 'b'                                      ? '\b'
                  : escape == 'f'                                    ? '\f'
                  : escape == 'n'                                    ? '\n'
                  : escape == 'r'                                    ? '\r'
                  : escape == 't'                                    ? '\t'
                  : escape == '/' || escape == '\\' || escape == '"' ? escape
                                                                     : -1;
      if (value < 0) {
        decode_error(text, chars, i - 1, "Invalid \\escape");
      }
      push(parts, zxv_char(value));
    }
  }
  decode_error(text, chars, first - 1, "Unterminated string starting at");
  return zx_undefined();
}

static void zx_module_init(void) {
  zxv_export("encode_basestring", zxv_bind(encode, zx_bool(0)),
             "(text: string) => string");
  zxv_export("encode_basestring_ascii", zxv_bind(encode, zx_bool(1)),
             "(text: string) => string");
  zxv_export("scanstring", zxv_bind(scan, zx_null()),
             "(text: string, end: number, strict?: boolean) => [string, number]");
}
