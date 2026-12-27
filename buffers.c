#include "py_slice.h"
#include <zx.h>

/* A view retains the exporter, including when it is sliced again. Only a
 * bytearray can resize, and only after every live view has been released. */
static int integer(Value value) {
  double n = zx_number(value);
  if (!zxv_is_number(value) || n != floor(n) || fabs(n) > 2147483647) {
    py_throw("TypeError", "expected an integer");
  }
  return (int)n;
}

static Value checked_byte(Value value) {
  int n = integer(value);
  if (n < 0 || n > 255) {
    py_throw("ValueError", "byte must be in range(0, 256)");
  }
  return value;
}

static int length(Value self) {
  if (zx_truth(zx_get(self, "$released"))) {
    py_throw("ValueError", "operation forbidden on released memoryview object");
  }
  return (int)zx_number(zx_get(self, "$count"));
}

static Value size_of(Value self, Value args) {
  (void)args;
  return zx(length(self));
}

static int position(Value self, int index) {
  int n = length(self);
  if (index < 0) {
    index += n;
  }
  if (index < 0 || index >= n) {
    py_throw("IndexError", "byte index out of range");
  }
  return (int)(zx_number(zx_get(self, "$start")) +
               index * zx_number(zx_get(self, "$stride")));
}

static Value read_byte(Value self, Value args) {
  return zx_get(zx_get(self, "$data"), position(self, integer(zx_get(args, 0))));
}

static Value write_byte(Value self, Value args) {
  int at = position(self, integer(zx_get(args, 0)));
  if (zx_truth(zx_get(self, "$readonly"))) {
    py_throw("TypeError", "cannot modify read-only memory");
  }
  zx_set(zx_get(self, "$data"), at, checked_byte(zx_get(args, 1)));
  return zx_null();
}

static Value snapshot(Value self, Value args) {
  (void)args;
  int n = length(self);
  Value data = zx_get(self, "$data"), result = zxv_new_bytes(zx(n));
  for (int i = 0; i < n; i++) {
    zx_set(result, i, zx_get(data, position(self, i)));
  }
  return result;
}

static Value as_list(Value self, Value args) {
  return py_to_array(snapshot(self, args));
}

static Value grow(Value self, Value args) {
  if (zx_truth(zx_get(self, "$exports"))) {
    py_throw("BufferError", "cannot resize an exported bytearray");
  }
  int n = length(self);
  zx_set(zx_get(self, "$data"), n, checked_byte(zx_get(args, 0)));
  zx_set(self, "$count", n + 1);
  return zx_null();
}

/* Visit deleted positions in ascending order so strided deletion takes one
 * pass. A live memoryview pins the data even if it spans only part of it. */
static Value erase_bytes(Value self, Value args) {
  Value key = zx_get(args, 0);
  int n = length(self);
  long long next, step = 1, remaining = 1;
  if (!py_absent(key) && zx_truth(zx_get(key, "$slice"))) {
    Value bounds =
        zx_list(zx_get(key, "start"), zx_get(key, "stop"), zx_get(key, "step"));
    ZxRange range = py_slice_plan(bounds, n);
    remaining = range.count;
    if (!remaining) {
      return zx_null();
    }
    next = range.first;
    if (remaining > 1) {
      step = range.step;
      if (step < 0) {
        next += (remaining - 1) * step;
        step = -step;
      }
    }
  } else {
    if (py_absent(key) ||
        ((!zxv_is_number(key) || py_is_float(key)) &&
         !zx_equal(zxv_typeof(key), "boolean") &&
         !zx_equal(zxv_typeof(zx_get(key, "__index__")), "function"))) {
      py_throw_val("TypeError",
                   zx_join("bytearray indices must be integers or slices, not ",
                           py_type_name(key)));
    }
    next = py_slice_integer(key);
    if (next < 0) {
      next += n;
    }
    if (next < 0 || next >= n) {
      py_throw("IndexError", "bytearray index out of range");
    }
  }
  if (zx_truth(zx_get(self, "$exports"))) {
    py_throw("BufferError", "Existing exports of data: object cannot be re-sized");
  }
  Value data = zx_get(self, "$data"), kept = zx_array();
  for (int i = 0; i < n; i++) {
    if (remaining && i == next) {
      remaining--;
      if (remaining) {
        next += step;
      }
    } else {
      zxv_append(kept, zx_get(data, i));
    }
  }
  zx_set(self, "$data", kept);
  zx_set(self, "$count", zx_length(kept));
  return zx_null();
}

static Value enter(Value self, Value args) {
  (void)args;
  length(self);
  return self;
}

static Value release(Value self, Value args) {
  (void)args;
  if (!zx_truth(zx_get(self, "$released"))) {
    Value owner = zx_get(self, "$owner");
    if (zx_truth(zx_get(owner, "$buffer"))) {
      zx_set(owner, "$exports", zx_number(zx_get(owner, "$exports")) - 1);
    }
    zx_set(self, "$released", zx_bool(1));
    zx_set(self, "$data", zx_null());
    zx_set(self, "$owner", zx_null());
  }
  return zx_null();
}

static Value view(Value owner, int start, double stride, int n, int readonly);
static Value wrap_array(Value data);

static Value slice(Value self, Value args) {
  ZxRange range = py_slice_plan(args, length(self));
  int lo = (int)range.first, count = (int)range.count;
  if (zx_truth(zx_get(self, "$view"))) {
    Value part = view(zx_get(self, "$owner"), count ? position(self, lo) : 0,
                      (double)range.step * zx_number(zx_get(self, "$stride")), count,
                      zx_truth(zx_get(self, "$readonly")));
    zx_set(part, "$type", zx_get(self, "$type"));
    return part;
  }
  Value out = zxv_array();
  for (int i = 0; i < count; i++) {
    zx_set(out, i, zx_get(zx_get(self, "$data"), (int)(range.first + i * range.step)));
  }
  Value part = wrap_array(out);
  zx_set(part, "$type", zx_get(self, "$type"));
  return part;
}

static Value buffer(Value data, int start, double stride, int n) {
  Value self = zx_props("$buffer", zx_bool(1), "$data", data, "$start", start,
                        "$stride", stride, "$count", n);
  zx_set(self, "__len__", zxv_bind(size_of, self));
  zx_set(self, "__iter__", zxv_bind(as_list, self));
  zx_set(self, "__getitem__", zxv_bind(read_byte, self));
  zx_set(self, "__setitem__", zxv_bind(write_byte, self));
  zx_set(self, "__getslice__", zxv_bind(slice, self));
  zx_set(self, "$bytes", zxv_bind(snapshot, self));
  return self;
}

static Value wrap_array(Value data) {
  Value self = buffer(data, 0, 1, zx_length(data));
  zx_set(self, "$exports", 0);
  zx_set(self, "append", zxv_bind(grow, self));
  zx_set(self, "__delitem__", zxv_bind(erase_bytes, self));
  return self;
}

/* Reuse the exporter's storage and the slice planner. Even an empty view
 * exposes its actual stride, and a read-only alias still pins a bytearray. */
static Value alias_view(Value self, int readonly) {
  int count = length(self);
  Value alias = view(zx_get(self, "$owner"), zx_number(zx_get(self, "$start")),
                     zx_number(zx_get(self, "$stride")), count,
                     readonly || zx_truth(zx_get(self, "$readonly")));
  zx_set(alias, "$type", zx_get(self, "$type"));
  return alias;
}

static Value to_readonly(Value self, Value args) {
  Value keywords;
  size_t n = py_split_args(args, &keywords);
  if (!py_absent(keywords) && zx_length(zxv_keys(keywords))) {
    py_throw("TypeError", "memoryview.toreadonly() takes no keyword arguments");
  }
  if (n) {
    py_throw_val("TypeError", zx_join("memoryview.toreadonly() takes no arguments (",
                                      py_digits(n), " given)"));
  }
  return alias_view(self, 1);
}

static Value view_attribute(Value context, Value args) {
  (void)args;
  Value self = zx_get(context, 0), key = zx_get(context, 1);
  int count = length(self);
  if (zx_equal(key, "obj")) {
    return zx_get(self, "$owner");
  }
  if (zx_equal(key, "readonly")) {
    return zx_get(self, "$readonly");
  }
  if (zx_equal(key, "format")) {
    return zx("B");
  }
  if (zx_equal(key, "itemsize") || zx_equal(key, "ndim")) {
    return zx(1);
  }
  if (zx_equal(key, "nbytes")) {
    return zx(count);
  }
  if (zx_equal(key, "shape")) {
    return py_tuple_from_array(zx_list(count));
  }
  if (zx_equal(key, "suboffsets")) {
    return py_tuple_from_array(zxv_array());
  }
  Value stride = zx_get(self, "$stride");
  if (zx_equal(key, "strides")) {
    return py_tuple_from_array(zx_list(stride));
  }
  /* C and Fortran order coincide for a one-dimensional byte view. */
  return zx_bool(count == 1 || zx_number(stride) == 1);
}

static Value view(Value owner, int start, double stride, int n, int readonly) {
  int writable = zx_truth(zx_get(owner, "$buffer"));
  Value self = buffer(writable ? zx_get(owner, "$data") : owner, start, stride, n);
  if (writable) {
    zx_set(owner, "$exports", zx_number(zx_get(owner, "$exports")) + 1);
  }
  zx_set(self, "$owner", owner);
  zx_set(self, "$view", zx_bool(1));
  zx_set(self, "$readonly", zx_bool(readonly || !writable));
  const char *fields[] = {"obj",        "readonly",   "format",       "itemsize",
                          "ndim",       "nbytes",     "shape",        "strides",
                          "suboffsets", "contiguous", "c_contiguous", "f_contiguous"};
  for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
    Value key = zx(fields[i]);
    zxv_define_property(self, key,
                        zx_props("get", zxv_bind(view_attribute, zx_list(self, key))));
  }
  zx_set(self, "toreadonly", zxv_bind(to_readonly, self));
  zx_set(self, "tolist", zxv_bind(as_list, self));
  zx_set(self, "tobytes", zxv_bind(snapshot, self));
  zx_set(self, "release", zxv_bind(release, self));
  zx_set(self, "__enter__", zxv_bind(enter, self));
  zx_set(self, "__exit__", zxv_bind(release, self));
  return self;
}

static Value make_view(Value context, Value args) {
  Value object = zx_get(args, 0);
  if (zx_length(args) != 1 || py_absent(object)) {
    py_throw("TypeError", "expected a buffer");
  }
  if (zx_truth(zx_get(object, "$view"))) {
    return alias_view(object, 0);
  }
  int writable = zx_truth(zx_get(object, "$buffer"));
  if (!writable && !py_is_bytes(object)) {
    py_throw("TypeError", "expected a bytes-like object");
  }
  Value result =
      view(object, 0, 1, writable ? length(object) : zx_length(object), !writable);
  zx_set(result, "$type", zx_get(context, "type"));
  return result;
}

static Value make_array(Value unused, Value args) {
  (void)unused;
  Value object = zx_get(args, 0), data = zxv_array();
  if (!zx_length(args)) {
    return wrap_array(data);
  }
  if (zx_length(args) != 1 || py_absent(object) || zxv_is_string(object)) {
    py_throw("TypeError", "expected a byte count or iterable");
  }
  if (zxv_is_number(object)) {
    int n = integer(object);
    if (n < 0) {
      py_throw("ValueError", "negative count");
    }
    data = py_to_array(zxv_new_bytes(zx(n)));
  } else {
    data = zx_truth(zx_get(object, "$buffer")) ? as_list(object, args)
                                               : py_to_array(object);
    for (int i = 0; i < zx_length(data); i++) {
      checked_byte(zx_get(data, i));
    }
  }
  return wrap_array(data);
}

static void zx_module_init(void) {
  zxv_export("bytearray", zxv_bind(make_array, zx_null()));
  /* Views returned by other modules share the built-in constructor identity. */
  Value context = zx_object(), type = zxv_bind(make_view, context);
  zx_set(context, "type", type);
  zx_set(type, "__name__", "memoryview");
  zxv_export("memoryview", type);
}
