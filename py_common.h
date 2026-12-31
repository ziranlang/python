#ifndef ZIRAN_PY_COMMON_H
#define ZIRAN_PY_COMMON_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "py_args.h"
#include "py_numeric.h"

static char *py_strdup(const char *s) {
  size_t len = strlen(s);
  char *out = (char *)malloc(len + 1);
  if (!out) {
    py_throw("RuntimeError", "out of memory");
  }
  memcpy(out, s, len + 1);
  return out;
}

/* Python owns code-point boundaries. Storage is UTF-16, accessed
 * only through the value API; no language policy is delegated to the runner. */
static inline unsigned py_string_point(zx_value text, size_t *at) {
  unsigned first = (unsigned)zxv_char_code(text, (double)(*at)++);
  if (first >= 0xd800 && first <= 0xdbff && *at < (size_t)zxv_length(text)) {
    unsigned second = (unsigned)zxv_char_code(text, (double)*at);
    /* Each explicit high surrogate carries its own terminator. It can
     * never pair with a low surrogate introduced by a later concatenation. */
    if (second == 0xffff) {
      (*at)++;
      return first;
    }
    if (second >= 0xdc00 && second <= 0xdfff) {
      (*at)++;
      return 0x10000 + ((first - 0xd800) << 10) + second - 0xdc00;
    }
  }
  return first;
}

static inline zx_value py_string_character(unsigned cp) {
  if (cp >= 0x10000) {
    unsigned n = cp - 0x10000;
    return zxv_concat(zxv_char(0xd800 + (n >> 10)), zxv_char(0xdc00 + (n & 1023)));
  }
  if (cp >= 0xd800 && cp <= 0xdbff) {
    return zxv_concat(zxv_char(cp), zxv_char(0xffff));
  }
  return zxv_char(cp);
}

static inline zx_value py_string_characters(zx_value text) {
  zx_value out = zxv_array();
  size_t idx = 0, units = (size_t)zxv_length(text);
  for (size_t at = 0; at < units;) {
    unsigned cp = py_string_point(text, &at);
    zxv_set(out, zxv_number((double)idx++), py_string_character(cp));
  }
  return out;
}

/* Decode a ZX UTF-16 string to a heap-allocated NUL-terminated UTF-8 buffer. */
static char *py_cstr(zx_value value, size_t *out_len) {
  zx_value s = zxv_is_string(value) ? value : zxv_to_string(value);
  size_t units = (size_t)zxv_length(s);
  char *buf = (char *)malloc(units * 4 + 1);
  if (!buf) {
    py_throw("RuntimeError", "out of memory");
  }
  size_t pos = 0;
  for (size_t i = 0; i < units;) {
    unsigned cp = (unsigned)zxv_char_code(s, (double)i);
    if (cp >= 0xd800 && cp <= 0xdbff) {
      cp = py_string_point(s, &i);
    } else {
      i++;
    }
    if (cp < 0x80) {
      buf[pos++] = (char)cp;
    } else if (cp < 0x800) {
      buf[pos++] = (char)(0xc0 | (cp >> 6));
      buf[pos++] = (char)(0x80 | (cp & 0x3f));
    } else if (cp < 0x10000) {
      buf[pos++] = (char)(0xe0 | (cp >> 12));
      buf[pos++] = (char)(0x80 | ((cp >> 6) & 0x3f));
      buf[pos++] = (char)(0x80 | (cp & 0x3f));
    } else {
      buf[pos++] = (char)(0xf0 | (cp >> 18));
      buf[pos++] = (char)(0x80 | ((cp >> 12) & 0x3f));
      buf[pos++] = (char)(0x80 | ((cp >> 6) & 0x3f));
      buf[pos++] = (char)(0x80 | (cp & 0x3f));
    }
  }
  buf[pos] = 0;
  if (out_len) {
    *out_len = pos;
  }
  return buf;
}

/* Decodes UTF-8, replacing each malformed sequence with one U+FFFD. Every
 * byte yields at most one code unit, so LEN units always suffice. */
static zx_value py_str_n(const char *text, size_t len) {
  unsigned short *units = (unsigned short *)malloc((len ? len : 1) * sizeof *units);
  if (!units) {
    py_throw("MemoryError", "out of memory");
  }
  size_t count = 0;
  const unsigned char *at = (const unsigned char *)text;
  const unsigned char *end = at + len;
  while (at < end) {
    unsigned first = *at++;
    unsigned code = first;
    unsigned rem = 0, min = 0;
    if (first >= 0xc2 && first <= 0xdf) {
      code = first & 31;
      rem = 1;
      min = 0x80;
    } else if (first >= 0xe0 && first <= 0xef) {
      code = first & 15;
      rem = 2;
      min = 0x800;
    } else if (first >= 0xf0 && first <= 0xf4) {
      code = first & 7;
      rem = 3;
      min = 0x10000;
    } else if (first >= 0x80) {
      code = 0xfffd;
    }
    while (rem && at < end && *at >= 0x80 && *at <= 0xbf) {
      code = code * 64 + (*at++ & 63);
      rem--;
    }
    if (rem || code < min || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) {
      code = 0xfffd;
    }
    if (code > 0xffff) {
      code -= 0x10000;
      units[count++] = (unsigned short)(0xd800 + code / 1024);
      code = 0xdc00 + code % 1024;
    }
    units[count++] = (unsigned short)code;
  }
  zx_value result = zxv_units_from(units, (unsigned)count);
  free(units);
  return result;
}

static int py_is_bytes(zx_value v) {
  return !py_absent(v) && !zxv_is_array(v) && !zxv_is_string(v) &&
         zxv_equal(zxv_typeof(zxv_get(v, zxv_string("byteLength"))),
                   zxv_string("number"));
}

/* Python codecs require a contiguous buffer, unlike bytes(view) which
 * materializes strided and reversed views in iteration order. */
static zx_value py_contiguous_bytes(zx_value v) {
  if (!py_absent(v) && zxv_truth(zxv_get(v, zxv_string("$buffer")))) {
    if (zxv_as_number(zxv_get(v, zxv_string("$stride"))) != 1 &&
        !zxv_truth(zxv_get(v, zxv_string("c_contiguous")))) {
      py_throw("BufferError", "memoryview must be contiguous");
    }
    return zxv_method0(v, "$bytes");
  }
  return v;
}

static uint8_t *py_bytes_data(zx_value v, size_t *out_len) {
  v = py_contiguous_bytes(v);
  if (py_is_bytes(v) || zxv_is_array(v)) {
    size_t len = (size_t)zxv_length(v);
    uint8_t *buf = (uint8_t *)malloc(len ? len : 1);
    if (!buf) {
      py_throw("RuntimeError", "out of memory");
    }
    for (size_t i = 0; i < len; i++) {
      double x = zxv_as_number(zxv_get(v, zxv_number((double)i)));
      buf[i] = (uint8_t)((int)x & 0xff);
    }
    *out_len = len;
    return buf;
  }
  py_throw("TypeError", "a bytes-like object is required");
}

static zx_value py_make_bytes(const uint8_t *data, size_t len) {
  zx_value out = zxv_new_bytes(zxv_number((double)len));
  for (size_t i = 0; i < len; i++) {
    zxv_set(out, zxv_number((double)i), zxv_number((double)data[i]));
  }
  return out;
}

static int py_is_map(zx_value v) {
  return !py_absent(v) && zxv_equal(zxv_typeof(v), zxv_string("object")) &&
         zxv_equal(zxv_typeof(zxv_get(v, zxv_string("get"))), zxv_string("function")) &&
         zxv_equal(zxv_typeof(zxv_get(v, zxv_string("has"))), zxv_string("function")) &&
         zxv_equal(zxv_typeof(zxv_get(v, zxv_string("size"))), zxv_string("number"));
}

/* Python truth at a C API boundary, shared by decoder options and callbacks.
 * In particular, NaN is true and empty containers are false. */
static zx_value py_type_name(zx_value value) {
  if (py_absent(value)) {
    return zxv_string("NoneType");
  }
  if (zxv_equal(zxv_typeof(value), zxv_string("boolean"))) {
    return zxv_string("bool");
  }
  if (zxv_is_number(value)) {
    return zxv_string(!py_is_float(value) ? "int" : "float");
  }
  if (zxv_is_string(value)) {
    return zxv_string("str");
  }
  zx_value type = zxv_get(value, zxv_string("$type"));
  if (!py_absent(type)) {
    zx_value name = zxv_get(type, zxv_string("__name__"));
    if (zxv_is_string(name)) {
      return name;
    }
  }
  if (py_is_bytes(value)) {
    return zxv_string("bytes");
  }
  if (zxv_is_array(value)) {
    return zxv_truth(zxv_get(value, zxv_string("$tuple"))) ? zxv_string("tuple")
                                                           : zxv_string("list");
  }
  return py_is_map(value) ? zxv_string("dict") : zxv_string("object");
}

/* readinto() requires writable storage, even for a zero-length read. */
static void py_check_readinto(zx_value dest, zx_value method, int raw) {
  if (py_absent(dest) || !zxv_truth(zxv_get(dest, zxv_string("$buffer"))) ||
      zxv_truth(zxv_get(dest, zxv_string("$released"))) ||
      zxv_truth(zxv_get(dest, zxv_string("$readonly"))) ||
      (zxv_as_number(zxv_get(dest, zxv_string("$count"))) > 1 &&
       zxv_as_number(zxv_get(dest, zxv_string("$stride"))) != 1)) {
    zx_value name = py_absent(dest) ? zxv_string("None") : py_type_name(dest);
    zx_value prefix =
        zxv_concat(method, zxv_string(raw ? "() argument 1" : "() argument"));
    py_throw_val(
        "TypeError",
        zxv_concat(prefix,
                   zxv_concat(zxv_string(" must be read-write bytes-like object, not "),
                              name)));
  }
}

static int py_truth(zx_value value) {
  if (py_is_real(value)) {
    return zxv_as_number(value) != 0;
  }
  if (!zxv_truth(value)) {
    return 0;
  }
  zx_value method = zxv_get(value, zxv_string("__bool__"));
  if (zxv_equal(zxv_typeof(method), zxv_string("function"))) {
    zx_value result = zxv_method0(value, "__bool__");
    if (!zxv_equal(zxv_typeof(result), zxv_string("boolean"))) {
      py_throw_val("TypeError",
                   zxv_concat(zxv_string("__bool__ should return bool, returned "),
                              py_type_name(result)));
    }
    return zxv_truth(result);
  }
  if (zxv_is_array(value) || py_is_bytes(value)) {
    return zxv_length(value) != 0;
  }
  method = zxv_get(value, zxv_string("__len__"));
  if (zxv_equal(zxv_typeof(method), zxv_string("function"))) {
    zx_value size = zxv_method0(value, "__len__");
    if (!zxv_is_number(size) && !zxv_equal(zxv_typeof(size), zxv_string("boolean"))) {
      zx_value index =
          py_absent(size) ? zxv_undefined() : zxv_get(size, zxv_string("__index__"));
      if (zxv_equal(zxv_typeof(index), zxv_string("function"))) {
        size = zxv_method0(size, "__index__");
      }
    }
    double number = zxv_as_number(size);
    if ((!zxv_is_number(size) && !zxv_equal(zxv_typeof(size), zxv_string("boolean"))) ||
        !isfinite(number) || floor(number) != number) {
      py_throw_val(
          "TypeError",
          zxv_concat(zxv_concat(zxv_string("'"), py_type_name(size)),
                     zxv_string("' object cannot be interpreted as an integer")));
    }
    if (number < 0) {
      py_throw("ValueError", "__len__() should return >= 0");
    }
    if (number >= 9223372036854775808.0) {
      py_throw("OverflowError", "cannot fit 'int' into an index-sized integer");
    }
    return number != 0;
  }
  zx_value size = zxv_get(value, zxv_string("size"));
  if (zxv_is_number(size) && zxv_equal(zxv_typeof(zxv_get(value, zxv_string("has"))),
                                       zxv_string("function"))) {
    return zxv_as_number(size) != 0;
  }
  if (zxv_equal(zxv_typeof(value), zxv_string("object")) &&
      py_absent(zxv_get(value, zxv_string("$type"))) &&
      py_absent(zxv_get(value, zxv_string("kind"))) &&
      py_absent(zxv_get(value, zxv_string("__str__"))) &&
      py_absent(zxv_get(value, zxv_string("length")))) {
    return zxv_length(zxv_keys(value)) != 0;
  }
  return 1;
}

static zx_value py_collect_push(zx_value arr, zx_value args) {
  zx_value val = zxv_get(args, zxv_number(0));
  zxv_set(arr, zxv_number(zxv_length(arr)), val);
  return zxv_undefined();
}

/* Materialize any iterable (Array, range, Set, Map keys, generator, string,
 * Uint8Array). */
static zx_value py_to_array(zx_value it) {
  if (zxv_is_array(it)) {
    size_t len = (size_t)zxv_length(it);
    zx_value out = zxv_array();
    for (size_t i = 0; i < len; i++) {
      zxv_set(out, zxv_number((double)i), zxv_get(it, zxv_number((double)i)));
    }
    return out;
  }
  if (py_is_bytes(it)) {
    size_t len = (size_t)zxv_length(it);
    zx_value out = zxv_array();
    for (size_t i = 0; i < len; i++) {
      zxv_set(out, zxv_number((double)i), zxv_get(it, zxv_number((double)i)));
    }
    return out;
  }
  if (zxv_is_string(it)) {
    return py_string_characters(it);
  }
  if (!py_absent(it) && zxv_equal(zxv_typeof(zxv_get(it, zxv_string("__iter__"))),
                                  zxv_string("function"))) {
    it = zxv_method0(it, "__iter__");
  }
  if (!py_absent(it) &&
      zxv_equal(zxv_typeof(zxv_get(it, zxv_string("next"))), zxv_string("function"))) {
    zx_value out = zxv_array();
    size_t idx = 0;
    for (;;) {
      zx_value step = zxv_method0(it, "next");
      if (zxv_truth(zxv_get(step, zxv_string("done")))) {
        break;
      }
      zxv_set(out, zxv_number((double)idx++), zxv_get(step, zxv_string("value")));
    }
    return out;
  }
  if (py_is_map(it)) {
    zx_value keys_it = zxv_method0(it, "keys");
    zx_value out = zxv_array();
    size_t idx = 0;
    for (;;) {
      zx_value step = zxv_method0(keys_it, "next");
      if (zxv_truth(zxv_get(step, zxv_string("done")))) {
        break;
      }
      zxv_set(out, zxv_number((double)idx++), zxv_get(step, zxv_string("value")));
    }
    return out;
  }
  if (!py_absent(it) && zxv_equal(zxv_typeof(zxv_get(it, zxv_string("forEach"))),
                                  zxv_string("function"))) {
    zx_value out = zxv_array();
    zxv_method1(it, "forEach", zxv_bind(py_collect_push, out));
    return out;
  }
  if (!py_absent(it) &&
      zxv_equal(zxv_typeof(zxv_get(it, zxv_string("length"))), zxv_string("number"))) {
    size_t len = (size_t)zxv_as_number(zxv_get(it, zxv_string("length")));
    zx_value has_get = zxv_get(it, zxv_string("__getitem__"));
    int use_get = zxv_equal(zxv_typeof(has_get), zxv_string("function"));
    zx_value out = zxv_array();
    for (size_t i = 0; i < len; i++) {
      zx_value val = use_get ? zxv_method1(it, "__getitem__", zxv_number((double)i))
                             : zxv_get(it, zxv_number((double)i));
      zxv_set(out, zxv_number((double)i), val);
    }
    return out;
  }
  py_throw("TypeError", "object is not iterable");
}

static zx_value py_map_entries(zx_value m) {
  if (py_is_map(m)) {
    return py_to_array(zxv_method0(m, "entries"));
  }
  zx_value keys = zxv_keys(m);
  size_t len = (size_t)zxv_length(keys);
  zx_value out = zxv_array();
  for (size_t i = 0; i < len; i++) {
    zx_value k = zxv_get(keys, zxv_number((double)i));
    zxv_set(out, zxv_number((double)i), zxv_list(k, zxv_get(m, k)));
  }
  return out;
}

#endif
