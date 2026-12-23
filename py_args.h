#ifndef ZIRAN_PY_ARGS_H
#define ZIRAN_PY_ARGS_H

/* Argument validation and exceptions do not require buffers or iteration. */
#include <math.h>
#include <stddef.h>
#include "py_values.h"

static void py_throw_values(zx_value kind, zx_value message) {
  zx_value args = zxv_array();
  zxv_set(args, zxv_number(0), message);
  py_tuple_from_array(args);
  zxv_throw(zxv_record("kind", kind, "message", message, "args", args));
}

static void py_throw(const char *kind, const char *message) {
  py_throw_values(zxv_string(kind), zxv_string(message));
}

static void py_throw_val(const char *kind, zx_value message) {
  py_throw_values(zxv_string(kind), message);
}

/* The decimal digits of a whole number, for a message. */
static zx_value py_digits(double value) {
  char text[24];
  size_t at = sizeof text;
  int negative = value < 0;
  value = negative ? -value : value;
  text[--at] = 0;
  do {
    double rest = floor(value / 10);
    text[--at] = (char)('0' + (int)(value - rest * 10));
    value = rest;
  } while (value > 0 && at > 1);
  if (negative) {
    text[--at] = '-';
  }
  return zxv_string(text + at);
}

static size_t py_split_args(zx_value args, zx_value *kw_out) {
  size_t n = (size_t)zxv_length(args);
  *kw_out = zxv_undefined();
  while (n > 0 &&
         zxv_equal(zxv_get(args, zxv_number((double)(n - 1))), zxv_undefined())) {
    n--;
  }
  if (n > 0) {
    zx_value last = zxv_get(args, zxv_number((double)(n - 1)));
    if (!py_absent(last) && zxv_equal(zxv_typeof(last), zxv_string("object"))) {
      zx_value kw = zxv_get(last, zxv_string("$keywords"));
      if (!py_absent(kw)) {
        *kw_out = kw;
        n--;
      }
    }
  }
  return n;
}

static zx_value py_arg(zx_value args, size_t n, size_t index, zx_value kw,
                       const char *name, zx_value fallback) {
  if (index < n) {
    zx_value v = zxv_get(args, zxv_number((double)index));
    if (!zxv_equal(v, zxv_undefined())) {
      return v;
    }
  }
  if (!py_absent(kw) && name) {
    zx_value v = zxv_get(kw, zxv_string(name));
    if (!zxv_equal(v, zxv_undefined())) {
      return v;
    }
  }
  return fallback;
}

static zx_value py_require_arg(zx_value args, size_t n, size_t index, zx_value kw,
                               const char *name) {
  zx_value v = py_arg(args, n, index, kw, name, zxv_undefined());
  if (zxv_equal(v, zxv_undefined())) {
    py_throw("TypeError", name ? name : "missing required argument");
  }
  return v;
}

/* Python keyword names are part of each function's public contract. Validate
 * before extracting values so misspellings and duplicate arguments are errors. */
static void py_validate_keywords(zx_value kw, size_t positional,
                                 const char *const *names, size_t count) {
  if (py_absent(kw)) {
    return;
  }
  zx_value keys = zxv_keys(kw);
  for (size_t i = 0; i < (size_t)zxv_length(keys); i++) {
    zx_value key = zxv_get(keys, zxv_number((double)i));
    size_t index = 0;
    while (index < count && !zxv_equal(key, zxv_string(names[index]))) {
      index++;
    }
    if (index == count) {
      py_throw("TypeError", "unexpected keyword argument");
    }
    if (index < positional) {
      py_throw("TypeError", "multiple values for argument");
    }
  }
}

#endif
