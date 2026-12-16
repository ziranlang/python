#ifndef ZIRAN_PY_VALUES_H
#define ZIRAN_PY_VALUES_H
#include <ziran_value.h>

static int py_absent(zx_value v) {
  return zxv_equal(v, zxv_undefined()) || zxv_equal(v, zxv_null());
}

static zx_value py_tuple_from_array(zx_value arr) {
  zxv_set(arr, zxv_string("$tuple"), zxv_boolean(1));
  return arr;
}

#endif
