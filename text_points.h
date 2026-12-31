#ifndef ZIRAN_PY_TEXT_POINTS_H
#define ZIRAN_PY_TEXT_POINTS_H

/* Texts as Python counts them: by code point. */
#include "py_slice.h"
#include <zx.h>

/* ZX byte strings carry UTF-8. Normalize only strings at the API boundary,
 * leaving optional values, tuples and receiver objects untouched. */
static zx_value input_text(zx_value value) {
  return zxv_is_string(value) ? zxv_to_string(value) : value;
}

static size_t point_count(zx_value text) {
  size_t count = 0, length = (size_t)zxv_length(text);
  for (size_t at = 0; at < length; count++) {
    py_string_point(text, &at);
  }
  return count;
}

static zx_value character(zx_value context, zx_value args) {
  (void)context;
  long long cp = py_slice_integer(zxv_get(args, zxv_number(0)));
  if (cp < 0 || cp > 0x10ffff) {
    py_throw("ValueError", "chr() arg not in range(0x110000)");
  }
  return py_string_character((unsigned)cp);
}

static zx_value ordinal(zx_value context, zx_value args) {
  (void)context;
  zx_value text = input_text(zxv_get(args, zxv_number(0)));
  size_t at = 0;
  if (zxv_is_string(text) && zxv_length(text)) {
    unsigned cp = py_string_point(text, &at);
    if (at == (size_t)zxv_length(text)) {
      return zxv_number((double)cp);
    }
    py_throw_val("TypeError",
                 zx_join("ord() expected a character, but string of length ",
                         zxv_to_string(zx((double)point_count(text))), " found"));
  }
  py_throw("TypeError", "ord() expected a character");
  return zxv_null();
}

static zx_value characters(zx_value context, zx_value args) {
  (void)context;
  zx_value text = input_text(zxv_get(args, zxv_number(0)));
  if (!zxv_is_string(text)) {
    py_throw("TypeError", "characters expects a string");
  }
  return py_string_characters(text);
}

/* A low surrogate that ends a pair isn't the start of a code point, nor is the mark
 * that py_string_character puts behind a high one. */
static int boundary(zx_value text, long long at) {
  if (at <= 0 || at >= (long long)zxv_length(text)) {
    return 1;
  }
  unsigned c = (unsigned)zxv_char_code(text, (double)at);
  if ((c < 0xdc00 || c > 0xdfff) && c != 0xffff) {
    return 1;
  }
  c = (unsigned)zxv_char_code(text, (double)(at - 1));
  return c < 0xd800 || c > 0xdbff;
}

/* Walk from the indexed end without building a character array. */
static zx_value scalar_at(zx_value context, zx_value args) {
  (void)context;
  zx_value text = input_text(zxv_get(args, zxv_number(0)));
  if (!zxv_is_string(text)) {
    py_throw("TypeError", "scalarAt expects a string");
  }
  long long index = py_slice_integer(zxv_get(args, zxv_number(1)));
  size_t length = (size_t)zxv_length(text), at = 0;
  if (index < 0) {
    at = length;
    while (at && index < 0) {
      at--;
      if (!boundary(text, (long long)at)) {
        at--;
      }
      index++;
    }
  } else {
    while (at < length && index > 0) {
      py_string_point(text, &at);
      index--;
    }
  }
  if (index || at == length) {
    py_throw("IndexError", "string index out of range");
  }
  return py_string_character(py_string_point(text, &at));
}

static zx_value scalar_length(zx_value context, zx_value args) {
  (void)context;
  zx_value text = input_text(zxv_get(args, zxv_number(0)));
  if (!zxv_is_string(text)) {
    py_throw("TypeError", "scalarLength expects a string");
  }
  return zxv_number((double)point_count(text));
}

static zx_value compare(zx_value context, zx_value args) {
  (void)context;
  zx_value a = zxv_get(args, zxv_number(0)), b = zxv_get(args, zxv_number(1));
  if (!zxv_is_string(a) || !zxv_is_string(b)) {
    py_throw("TypeError", "compare expects two strings");
  }
  a = input_text(a);
  b = input_text(b);
  size_t m = (size_t)zxv_length(a), n = (size_t)zxv_length(b);
  size_t i = 0, j = 0;
  while (i < m && j < n) {
    unsigned x = py_string_point(a, &i), y = py_string_point(b, &j);
    if (x != y) {
      return zxv_number(x < y ? -1 : 1);
    }
  }
  return zxv_number(i < m ? 1 : j < n ? -1 : 0);
}

#endif
