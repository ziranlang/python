/* Private fixed-width records for library/marshal.py. The generic reader
 * owns recursion, pending immutable slots, stream calls and diagnostics. */
#include "py_common.h"
#include <zx.h>

/* Keep each original alive and assign slots in wire order. The map keys use
 * ZX identity, like Python's id table, without invoking Python hash or eq. */
static int remember(Value refs, Value item) {
  Value index = zx_method(refs, "get", item);
  if (!py_absent(index)) {
    return (int)zx_number(index);
  }
  zx_method(refs, "set", item, zx_get(refs, "size"));
  return -1;
}

static Value reference(Value refs, Value args) {
  return zx(remember(refs, zx_get(args, 0)));
}

/* Stop at the first non-word. Its children may reserve additional reference
 * slots before the next word is written. Bound the temporary byte string. */
static Value write_words(Value refs, Value args) {
  Value items = zx_get(args, 0);
  double start = zx_number(zx_get(args, 1));
  size_t count = 0;
  double length = zx_length(items);
  while (count < 4096 && start + count < length) {
    Value item = zx_get(items, start + count);
    if (!zxv_is_number(item) || py_is_float(item) || zx_number(item) < -2147483648.0 ||
        zx_number(item) > 2147483647.0) {
      break;
    }
    count++;
  }
  Value out = zxv_new_bytes(zx(count * 5));
  int tracked = !py_absent(refs);
  for (size_t i = 0; i < count; i++) {
    Value item = zx_get(items, start + i);
    int index = tracked ? remember(refs, item) : -1;
    uint32_t bits = index >= 0 ? (uint32_t)index : (uint32_t)(int32_t)zx_number(item);
    size_t at = i * 5;
    zx_set(out, at, index >= 0 ? 'r' : tracked ? ('i' | 128) : 'i');
    zx_set(out, at + 1, bits & 255);
    zx_set(out, at + 2, (bits >> 8) & 255);
    zx_set(out, at + 3, (bits >> 16) & 255);
    zx_set(out, at + 4, (bits >> 24) & 255);
  }
  return out;
}

static Value writer(Value unused, Value args) {
  (void)unused;
  Value refs = zx_truth(zx_get(args, 0)) ? zxv_new_map(zx_array()) : zx_null();
  return zx_props("reference", zxv_bind(reference, refs), "words",
                  zxv_bind(write_words, refs));
}

/* Consume complete signed little-endian words only. A short record or any
 * other tag remains available to the scalar decoder at its original offset. */
static Value read_words(Value unused, Value args) {
  (void)unused;
  Value data = zx_get(args, 0), values = zx_get(args, 1), refs = zx_get(args, 2);
  size_t length = (size_t)zx_length(data), at = 0;
  while (at + 5 <= length) {
    int tag = (int)zx_number(zx_get(data, at));
    if ((tag & 127) != 'i') {
      break;
    }
    double high = zx_number(zx_get(data, at + 4));
    if (high >= 128) {
      high -= 256;
    }
    Value item =
        zx(high * 16777216 + zx_number(zx_get(data, at + 3)) * 65536 +
           zx_number(zx_get(data, at + 2)) * 256 + zx_number(zx_get(data, at + 1)));
    zxv_append(values, item);
    if (tag & 128) {
      zxv_append(refs, item);
    }
    at += 5;
  }
  return zx(at / 5);
}

static void zx_module_init(void) {
  zxv_export("writer", zxv_bind(writer, zx_undefined()));
  zxv_export("read_words", zxv_bind(read_words, zx_undefined()));
}
