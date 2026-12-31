#ifndef ZIRAN_PY_SLICE_H
#define ZIRAN_PY_SLICE_H

#include "../math/range.h"
#include "py_common.h"

/* Convert each supplied bound once. Keep conversion and exceptions here so
 * the math core works with integers alone. */
static inline long long py_slice_integer(zx_value value) {
  if (!zxv_is_number(value) || py_is_float(value)) {
    zx_value conversion = zxv_get(value, zxv_string("__index__"));
    if (zxv_equal(zxv_typeof(conversion), zxv_string("function"))) {
      value = zxv_method0(value, "__index__");
    }
    if (zxv_equal(zxv_typeof(value), zxv_string("boolean"))) {
      return zxv_truth(value) ? 1 : 0;
    }
  }
  if (!zxv_is_number(value) || py_is_float(value)) {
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

typedef struct {
  int has_start, has_stop;
  long long first, end, step;
} PySliceBounds;

static inline PySliceBounds py_slice_unpack(zx_value args) {
  zx_value stride = zxv_get(args, zxv_number(2));
  long long step = py_absent(stride) ? 1 : py_slice_integer(stride);
  if (!step) {
    py_throw("ValueError", "slice step cannot be zero");
  }
  zx_value start = zxv_get(args, zxv_number(0)), stop = zxv_get(args, zxv_number(1));
  int has_start = !py_absent(start), has_stop = !py_absent(stop);
  long long first = has_start ? py_slice_integer(start) : 0;
  long long end = has_stop ? py_slice_integer(stop) : 0;
  PySliceBounds bounds = {has_start, has_stop, first, end, step};
  return bounds;
}

/* A bound's __index__ may change the length of a mutable sequence. */
static inline ZxRange py_slice_adjust(PySliceBounds bounds, long long length) {
  ZxRange range;
  if (!zx_range_plan(length, bounds.has_start, bounds.first, bounds.has_stop,
                     bounds.end, bounds.step, &range)) {
    py_throw("ValueError", "length should not be negative");
  }
  return range;
}

static inline ZxRange py_slice_plan(zx_value args, long long length) {
  return py_slice_adjust(py_slice_unpack(args), length);
}

/* Slice construction retains bounds verbatim. Conversion belongs to indices,
 * so a caller can use a slice as an indexing expression without evaluating an
 * arbitrary bound's __index__ method. */
static zx_value py_slice_field(zx_value value, zx_value args) {
  (void)args;
  return value;
}

static zx_value py_slice_readonly(zx_value context, zx_value args) {
  (void)context;
  (void)args;
  py_throw("AttributeError", "readonly attribute");
  return zxv_null();
}

static zx_value py_slice_indices_readonly(zx_value context, zx_value args) {
  (void)context;
  (void)args;
  py_throw("AttributeError", "'slice' object attribute 'indices' is read-only");
  return zxv_null();
}

static zx_value py_slice_mutation(zx_value context, zx_value args) {
  (void)context;
  zx_value name = zxv_get(args, zxv_number(0));
  if (zxv_equal(name, zxv_string("start")) || zxv_equal(name, zxv_string("stop")) ||
      zxv_equal(name, zxv_string("step"))) {
    return py_slice_readonly(zxv_null(), args);
  }
  if (zxv_equal(name, zxv_string("indices"))) {
    return py_slice_indices_readonly(zxv_null(), args);
  }
  py_throw_val("AttributeError",
               zxv_join_items(
                   zxv_list(zxv_string("'slice' object has no attribute '"), name,
                            zxv_string("' and no __dict__ for setting new attributes")),
                   zxv_string("")));
  return zxv_null();
}

static zx_value py_slice_indices(zx_value bounds, zx_value args) {
  zx_value kw;
  size_t count = py_split_args(args, &kw);
  if (!py_absent(kw) && zxv_length(zxv_keys(kw))) {
    py_throw("TypeError", "slice.indices() takes no keyword arguments");
  }
  if (count != 1) {
    zx_value given = zxv_concat(py_digits((double)count), zxv_string(" given)"));
    py_throw_val(
        "TypeError",
        zxv_concat(zxv_string("slice.indices() takes exactly one argument ("), given));
  }
  zx_value length = zxv_get(args, zxv_number(0));
  if (!zxv_is_number(length) && !zxv_equal(zxv_typeof(length), zxv_string("boolean"))) {
    zx_value conversion = zxv_get(length, zxv_string("__index__"));
    if (zxv_equal(zxv_typeof(conversion), zxv_string("function"))) {
      length = zxv_method0(length, "__index__");
    }
  }
  double number = zxv_as_number(length);
  if ((!zxv_is_number(length) &&
       !zxv_equal(zxv_typeof(length), zxv_string("boolean"))) ||
      !isfinite(number) || floor(number) != number) {
    py_throw_val(
        "TypeError",
        zxv_join_items(
            zxv_list(zxv_string("'"), py_type_name(length),
                     zxv_string("' object cannot be interpreted as an integer")),
            zxv_string("")));
  }
  if (number < 0) {
    py_throw("ValueError", "length should not be negative");
  }
  if (number >= 9223372036854775808.0) {
    py_throw("OverflowError", "slice length exceeds the supported index range");
  }
  ZxRange range = py_slice_plan(bounds, (long long)number);
  return py_tuple_from_array(zxv_list(zxv_number((double)range.first),
                                      zxv_number((double)range.stop),
                                      zxv_number((double)range.step)));
}

static inline zx_value py_slice_new(zx_value start, zx_value stop, zx_value step) {
  zx_value bounds = zxv_list(py_absent(start) ? zxv_null() : start,
                             py_absent(stop) ? zxv_null() : stop,
                             py_absent(step) ? zxv_null() : step);
  zx_value object = zxv_record("$slice", zxv_boolean(1));
  const char *fields[] = {"start", "stop", "step"};
  for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
    zxv_define_property(
        object, zxv_string(fields[i]),
        zxv_record("get",
                   zxv_bind(py_slice_field, zxv_get(bounds, zxv_number((double)i))),
                   "set", zxv_bind(py_slice_readonly, zxv_null())));
  }
  zxv_define_property(
      object, zxv_string("indices"),
      zxv_record("get", zxv_bind(py_slice_field, zxv_bind(py_slice_indices, bounds)),
                 "set", zxv_bind(py_slice_indices_readonly, zxv_null())));
  zxv_set(object, zxv_string("__setattr__"), zxv_bind(py_slice_mutation, zxv_null()));
  zxv_set(object, zxv_string("__delattr__"), zxv_bind(py_slice_mutation, zxv_null()));
  return object;
}

#endif
