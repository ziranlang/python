#ifndef ZIRAN_PY_EQUAL_H
#define ZIRAN_PY_EQUAL_H

#include "py_common.h"

/* Python's == for the elements and keys of C packages, with identity first as in
 * CPython's containers. Python floats are objects, so comparing their identity
 * would keep 2.0 and another 2.0 apart. */
static int py_equal(zx_value left, zx_value right);

/* The first match in ITEMS from START to before STOP, or -1. */
static int py_index(zx_value items, zx_value wanted, int start, int stop) {
  int text = zxv_is_string(wanted), number = zxv_is_number(wanted);
  for (int i = start; i < stop; i++) {
    zx_value item = zxv_get(items, zxv_number(i));
    if (zxv_equal(item, wanted) ||
        (!(text && zxv_is_string(item)) && !(number && zxv_is_number(item)) &&
         py_equal(item, wanted))) {
      return i;
    }
  }
  return -1;
}

static int py_is_function(zx_value value) {
  return zxv_equal(zxv_typeof(value), zxv_string("function"));
}

static int py_is_set(zx_value value) {
  return !py_is_map(value) && zxv_is_number(zxv_get(value, zxv_string("size"))) &&
         py_is_function(zxv_get(value, zxv_string("has")));
}

static int py_equal_all(zx_value left, zx_value right) {
  int count = (int)zxv_length(left);
  if (count != (int)zxv_length(right)) {
    return 0;
  }
  for (int i = 0; i < count; i++) {
    if (!py_equal(zxv_get(left, zxv_number(i)), zxv_get(right, zxv_number(i)))) {
      return 0;
    }
  }
  return 1;
}

/* A tuple never equals a list. */
static int py_equal_elements(zx_value left, zx_value right) {
  return zxv_truth(zxv_get(left, zxv_string("$tuple"))) ==
             zxv_truth(zxv_get(right, zxv_string("$tuple"))) &&
         py_equal_all(left, right);
}

/* The key of MAP equal to KEY, or KEY itself when there is none. */
static zx_value py_map_key(zx_value map, zx_value key) {
  if (zxv_is_string(key) || zxv_truth(zxv_method1(map, "has", key))) {
    return key;
  }
  zx_value keys = py_to_array(zxv_method0(map, "keys"));
  int at = py_index(keys, key, 0, (int)zxv_length(keys));
  return at < 0 ? key : zxv_get(keys, zxv_number(at));
}

/* Dictionaries and sets by content, whatever the order. */
static int py_equal_contents(zx_value left, zx_value right, int maps) {
  zx_value own = maps ? py_map_entries(left) : py_to_array(left);
  zx_value other = maps ? py_map_entries(right) : py_to_array(right);
  int count = (int)zxv_length(own);
  if (count != (int)zxv_length(other)) {
    return 0;
  }
  for (int i = 0; i < count; i++) {
    zx_value entry = zxv_get(own, zxv_number(i));
    int at = maps ? -1 : py_index(other, entry, 0, count);
    for (int j = 0; maps && j < count && at < 0; j++) {
      if (py_equal(zxv_get(entry, zxv_number(0)),
                   zxv_get(zxv_get(other, zxv_number(j)), zxv_number(0)))) {
        at = j;
      }
    }
    if (at < 0 ||
        (maps && !py_equal(zxv_get(entry, zxv_number(1)),
                           zxv_get(zxv_get(other, zxv_number(at)), zxv_number(1))))) {
      return 0;
    }
  }
  return 1;
}

static int py_is_bigint(zx_value value) {
  return zxv_equal(zxv_typeof(value), zxv_string("bigint"));
}

static int py_is_subtype(zx_value child, zx_value parent) {
  if (py_absent(child) || py_absent(parent)) {
    return 0;
  }
  if (zxv_equal(child, parent)) {
    return 1;
  }
  zx_value bases = zxv_get(child, zxv_string("__bases__"));
  if (!zxv_is_array(bases)) {
    zx_value base = zxv_get(child, zxv_string("__base__"));
    return !zxv_equal(base, child) && py_is_subtype(base, parent);
  }
  for (int i = 0; i < (int)zxv_length(bases); i++) {
    if (py_is_subtype(zxv_get(bases, zxv_number(i)), parent)) {
      return 1;
    }
  }
  return 0;
}

/* What __eq__ of VALUE answers, or -1 when it has none or returns NotImplemented. */
static int py_ask_equal(zx_value value, zx_value other) {
  if (!py_is_function(zxv_get(value, zxv_string("__eq__")))) {
    return -1;
  }
  zx_value answer = zxv_method1(value, "__eq__", other);
  return zxv_equal(py_type_name(answer), zxv_string("NotImplementedType"))
             ? -1
             : py_truth(answer);
}

static int py_equal(zx_value left, zx_value right) {
  if (zxv_equal(left, right)) {
    return 1;
  }
  if (py_absent(left) || py_absent(right) ||
      (zxv_is_string(left) && zxv_is_string(right))) {
    return 0;
  }
  int real = py_is_real(left), other_real = py_is_real(right);
  if (real && other_real) {
    return zxv_as_number(left) == zxv_as_number(right);
  }
  /* Large integers compare exactly, without rounding them to a double. */
  if ((real || py_is_bigint(left)) && (other_real || py_is_bigint(right))) {
    zx_value a = real ? zxv_number(zxv_as_number(left)) : left;
    zx_value b = other_real ? zxv_number(zxv_as_number(right)) : right;
    return zxv_less_equal(a, b) && zxv_less_equal(b, a);
  }
  if (zxv_is_array(left) && zxv_is_array(right)) {
    return py_equal_elements(left, right);
  }
  zx_value own = zxv_get(left, zxv_string("__eq__"));
  zx_value other = zxv_get(right, zxv_string("__eq__"));
  zx_value type = zxv_get(left, zxv_string("$type"));
  zx_value other_type = zxv_get(right, zxv_string("$type"));
  /* A subclass on the right answers first. */
  int reflected = !zxv_equal(type, other_type) && py_is_subtype(other_type, type);
  int answer = reflected ? py_ask_equal(right, left) : -1;
  if (answer < 0) {
    answer = py_ask_equal(left, right);
  }
  if (answer < 0 && !reflected) {
    answer = py_ask_equal(right, left);
  }
  if (answer >= 0) {
    return answer;
  }
  if (py_is_function(own) || py_is_function(other)) {
    return 0;
  }
  if (py_is_bytes(left) && py_is_bytes(right)) {
    size_t length, other_length;
    uint8_t *data = py_bytes_data(left, &length);
    uint8_t *other_data = py_bytes_data(right, &other_length);
    int same = length == other_length && !memcmp(data, other_data, length);
    free(data);
    free(other_data);
    return same;
  }
  int maps = py_is_map(left);
  if (maps != py_is_map(right) || (!maps && (!py_is_set(left) || !py_is_set(right)))) {
    return 0;
  }
  return py_equal_contents(left, right, maps);
}

#endif
