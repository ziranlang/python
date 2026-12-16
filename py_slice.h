#ifndef ZIRAN_PY_SLICE_H
#define ZIRAN_PY_SLICE_H

#include "../math/range.h"
#include "py_common.h"

/* Convert each supplied bound once. Keep conversion and exceptions here so
 * the math core works with integers alone. */
static inline long long py_slice_integer(zx_value value) {
  if (!zxv_is_number(value)) {
    zx_value conversion = zxv_get(value, zxv_string("__index__"));
    if (zxv_equal(zxv_typeof(conversion), zxv_string("function"))) {
      value = zxv_call0(conversion);
    }
    if (zxv_equal(zxv_typeof(value), zxv_string("boolean"))) {
      return zxv_truth(value) ? 1 : 0;
    }
  }
  if (!zxv_is_number(value)) {
    py_throw("TypeError",
             "slice indices must be integers or None or have an __index__ method");
  }
  double number = zxv_as_number(value);
  if (!isfinite(number) || floor(number) != number) {
    py_throw("TypeError",
             "slice indices must be integers or None or have an __index__ method");
  }
  if (number >= 9223372036854775808.0) {
    return 9223372036854775807LL;
  }
  if (number <= -9223372036854775808.0) {
    return -9223372036854775807LL - 1;
  }
  return (long long)number;
}

static inline ZxRange py_slice_plan(zx_value args, long long length) {
  zx_value stride = zxv_get(args, zxv_number(2));
  long long step = py_absent(stride) ? 1 : py_slice_integer(stride);
  if (!step) {
    py_throw("ValueError", "slice step cannot be zero");
  }
  zx_value start = zxv_get(args, zxv_number(0)), stop = zxv_get(args, zxv_number(1));
  int has_start = !py_absent(start), has_stop = !py_absent(stop);
  long long first = has_start ? py_slice_integer(start) : 0;
  long long end = has_stop ? py_slice_integer(stop) : 0;
  ZxRange range;
  if (!zx_range_plan(length, has_start, first, has_stop, end, step, &range)) {
    py_throw("ValueError", "length should not be negative");
  }
  return range;
}

#endif
