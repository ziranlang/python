#ifndef ZIRAN_PY_INDEX_H
#define ZIRAN_PY_INDEX_H

#include "py_equal.h"
#include <math.h>
#include <zx.h>

/* An ordered store of a C package: "_keys" and "_vals" run in parallel. Once it has
 * more than a few keys, "_index" maps the code of each key to a serial number, and
 * "_serials" holds these numbers, which rise along the keys. Removing a key therefore
 * leaves the index of all others valid. "_opaque" counts the keys without a code, such
 * as Decimal or an object with __eq__, which have to be compared one by one. */
enum { PY_STORE_SCAN = 8 };

static void py_check_hashable(Value key) {
  if (zxv_is_string(key) || zxv_is_number(key) || py_absent(key)) {
    return;
  }
  Value hash = zx_get(key, "__hash__");
  if (zxv_is_array(key) && zx_truth(zx_get(key, "$tuple"))) {
    for (int i = 0; i < zx_length(key); i++) {
      py_check_hashable(zx_get(key, i));
    }
  } else if (zxv_is_array(key) || py_is_map(key) || py_is_set(key) ||
             zx_truth(zx_get(key, "$buffer")) || zx_equal(hash, zx_null()) ||
             (py_absent(hash) && !py_absent(zx_get(key, "__eq__")) &&
              py_absent(zx_get(key, "_fields")))) {
    py_throw_val("TypeError",
                 zx_join("unhashable type: '",
                         py_is_set(key) ? zx("set") : py_type_name(key), "'"));
  }
}

/* A string or number that only equal keys share, or undefined. */
static Value py_key_code(Value key) {
  if (zxv_is_string(key)) {
    return zx_length(key) && zxv_char_code(key, 0) == 1 ? zx_join("\1s", key) : key;
  }
  if (py_absent(key)) {
    return zx_equal(key, zx_null()) ? zx("\1n") : zx_undefined();
  }
  if (py_is_real(key)) {
    double number = zxv_as_number(key);
    return fabs(number) <= 9007199254740991.0 &&
                   zx_equal(zxv_typeof(key), "bigint") == 0
               ? zx(number)
               : zx_undefined();
  }
  if (!zxv_is_array(key) || !zx_truth(zx_get(key, "$tuple"))) {
    return zx_undefined();
  }
  Value code = zx("\1t");
  for (int i = 0; i < zx_length(key); i++) {
    Value item = py_key_code(zx_get(key, i));
    if (zx_equal(item, zx_undefined())) {
      return item;
    }
    code = zxv_is_string(item)
               ? zx_join(code, zxv_to_string(zx(zx_length(item))), ":", item)
               : zx_join(code, "n", zxv_to_string(item), ";");
  }
  return code;
}

static void py_store_reset(Value store, Value keys, Value values) {
  zx_set(store, "_keys", keys);
  zx_set(store, "_vals", values);
  zx_set(store, "_index", zx_undefined());
}

static void py_store_note(Value store, Value key, double serial) {
  Value code = py_key_code(key);
  if (zx_equal(code, zx_undefined())) {
    zx_set(store, "_opaque", zx_number(zx_get(store, "_opaque")) + 1);
  } else {
    zx_method(zx_get(store, "_index"), "set", code, zx(serial));
  }
}

static int py_store_position(Value serials, double serial) {
  int low = 0, high = (int)zx_length(serials) - 1;
  double guess = serial - zx_number(zx_get(serials, 0));
  if (guess <= high && zx_number(zx_get(serials, (int)guess)) == serial) {
    return (int)guess;
  }
  while (low < high) {
    int middle = (low + high) / 2;
    if (zx_number(zx_get(serials, middle)) < serial) {
      low = middle + 1;
    } else {
      high = middle;
    }
  }
  return low;
}

/* The position of KEY in the store, or -1. */
static int py_store_find(Value store, Value key) {
  Value keys = zx_get(store, "_keys"), code = py_key_code(key);
  int count = (int)zx_length(keys), opaque = zx_equal(code, zx_undefined());
  if (opaque) {
    py_check_hashable(key);
  }
  if (py_absent(zx_get(store, "_index"))) {
    if (count <= PY_STORE_SCAN) {
      return py_index(keys, key, 0, count);
    }
    Value serials = zx_array();
    zx_set(store, "_index", zxv_new_map(zx_array()));
    zx_set(store, "_opaque", 0);
    for (int i = 0; i < count; i++) {
      zxv_append(serials, zx(i));
      py_store_note(store, zx_get(keys, i), i);
    }
    zx_set(store, "_serials", serials);
  }
  if (!opaque) {
    Value serial = zx_method(zx_get(store, "_index"), "get", code);
    if (!py_absent(serial)) {
      return py_store_position(zx_get(store, "_serials"), zx_number(serial));
    }
    if (zx_number(zx_get(store, "_opaque")) == 0) {
      return -1;
    }
  }
  return py_index(keys, key, 0, count);
}

static void py_store_remove(Value store, int at) {
  Value keys = zx_get(store, "_keys");
  if (!py_absent(zx_get(store, "_index"))) {
    Value code = py_key_code(zx_get(keys, at));
    if (zx_equal(code, zx_undefined())) {
      zx_set(store, "_opaque", zx_number(zx_get(store, "_opaque")) - 1);
    } else {
      zx_method(zx_get(store, "_index"), "delete", code);
    }
    zxv_splice(zx_get(store, "_serials"), at, 1, zx_undefined());
  }
  zxv_splice(keys, at, 1, zx_undefined());
  zxv_splice(zx_get(store, "_vals"), at, 1, zx_undefined());
}

/* Adds a key that the store doesn't have, at its end or its front. */
static void py_store_add(Value store, Value key, Value value, int front) {
  Value keys = zx_get(store, "_keys"), values = zx_get(store, "_vals");
  if (!py_absent(zx_get(store, "_index"))) {
    Value serials = zx_get(store, "_serials");
    int count = (int)zx_length(serials);
    double serial = !count  ? 0
                    : front ? zx_number(zx_get(serials, 0)) - 1
                            : zx_number(zx_get(serials, count - 1)) + 1;
    py_store_note(store, key, serial);
    zxv_splice(serials, front ? 0 : count, 0, zx_list(serial));
  }
  if (front) {
    zxv_splice(keys, 0, 0, zx_list(key));
    zxv_splice(values, 0, 0, zx_list(value));
  } else {
    zxv_append(keys, key);
    zxv_append(values, value);
  }
}

#endif
