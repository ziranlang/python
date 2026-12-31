#ifndef ZIRAN_PY_NUMERIC_H
#define ZIRAN_PY_NUMERIC_H

#include "py_values.h"
#include <math.h>

/* Use on a local double after checking the ZX value kind. Integer-valued
 * Python floats are boxed, except negative zero, which retains its sign. */
#define PY_NUMBER_IS_FLOAT(n)                                                          \
  (!isfinite(n) || floor(n) != (n) || ((n) == 0 && signbit(n)))

static int py_is_float(zx_value value) {
  if (zxv_is_number(value)) {
    double number = zxv_as_number(value);
    return PY_NUMBER_IS_FLOAT(number);
  }
  if (!zxv_equal(zxv_typeof(value), zxv_string("object")) ||
      zxv_equal(value, zxv_null())) {
    return 0;
  }
  if (zxv_equal(zxv_get(value, zxv_string("$python_float")), zxv_boolean(1))) {
    return 1;
  }
  zx_value type = zxv_get(value, zxv_string("$type"));
  return !zxv_equal(type, zxv_undefined()) && !zxv_equal(type, zxv_null()) &&
         zxv_equal(zxv_get(type, zxv_string("__name__")), zxv_string("float"));
}

static int py_is_real(zx_value value) {
  if (zxv_is_number(value)) {
    return 1;
  }
  /* zxv_typeof materializes its result. Reuse it across the two checks. */
  zx_value kind = zxv_typeof(value);
  if (zxv_equal(kind, zxv_string("boolean"))) {
    return 1;
  }
  if (!zxv_equal(kind, zxv_string("object")) || zxv_equal(value, zxv_null())) {
    return 0;
  }
  /* Ordinary Python float boxes carry this marker, including through their
   * immutable shared prototype. Avoid a second interpreted helper entry. */
  return zxv_equal(zxv_get(value, zxv_string("$python_float")), zxv_boolean(1)) ||
         py_is_float(value);
}

/* A representation belongs to a binding or a constructed Python object, never
 * to shared module state. Ordinary typed bindings use primitive ZX numbers. */
static zx_value py_numeric_factory(zx_value context) {
  if (py_absent(context) || !zxv_equal(zxv_typeof(context), zxv_string("object"))) {
    return zxv_undefined();
  }
  return zxv_get(context, zxv_string("$float"));
}

static zx_value py_numeric_context(zx_value factory, zx_value payload) {
  return zxv_record("$float", factory, "$value", payload);
}

static zx_value py_numeric_payload(zx_value context) {
  return py_absent(py_numeric_factory(context))
             ? context
             : zxv_get(context, zxv_string("$value"));
}

static zx_value py_float(zx_value context, double number) {
  /* Float-producing operations already carry their binding context. Avoid
   * entering two generic helper functions for every scalar result. */
  if (!zxv_equal(zxv_typeof(context), zxv_string("object")) ||
      zxv_equal(context, zxv_null())) {
    return zxv_number(number);
  }
  zx_value factory = zxv_get(context, zxv_string("$float"));
  if (zxv_equal(factory, zxv_undefined()) || zxv_equal(factory, zxv_null())) {
    return zxv_number(number);
  }
  return zxv_call1(factory, zxv_number(number));
}

#endif
