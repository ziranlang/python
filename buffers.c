#include "py_common.h"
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
    py_throw("ValueError", "operation on released memoryview");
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
  if (zx_truth(zx_get(self, "readonly"))) {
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

static Value enter(Value self, Value args) {
  (void)args;
  length(self);
  return self;
}

static Value release(Value self, Value args) {
  (void)args;
  if (!zx_truth(zx_get(self, "$released"))) {
    Value owner = zx_get(self, "obj");
    if (zx_truth(zx_get(owner, "$buffer"))) {
      zx_set(owner, "$exports", zx_number(zx_get(owner, "$exports")) - 1);
    }
    zx_set(self, "$released", zx_bool(1));
    zx_set(self, "$data", zx_null());
    zx_set(self, "obj", zx_null());
  }
  return zx_null();
}

static Value view(Value owner, int start, double stride, int n);
static Value wrap_array(Value data);

static int endpoint(Value input, int initial, int n, int reverse) {
  if (py_absent(input)) {
    return initial;
  }
  int index = integer(input);
  if (index < 0) {
    index += n;
  }
  if (index < 0) {
    return reverse ? -1 : 0;
  }
  if (index >= n) {
    return reverse ? n - 1 : n;
  }
  return index;
}

static Value slice(Value self, Value args) {
  int n = length(self);
  Value step = zx_get(args, 2);
  int stride = py_absent(step) ? 1 : integer(step);
  if (!stride) {
    py_throw("ValueError", "slice step cannot be zero");
  }
  int reverse = stride < 0;
  int lo = endpoint(zx_get(args, 0), reverse ? n - 1 : 0, n, reverse);
  int hi = endpoint(zx_get(args, 1), reverse ? -1 : n, n, reverse);
  int span = reverse ? lo - hi : hi - lo;
  int count = span > 0 ? 1 + (span - 1) / abs(stride) : 0;
  if (zx_truth(zx_get(self, "$view"))) {
    Value part =
        view(zx_get(self, "obj"), count ? position(self, lo) : 0,
             count > 1 ? stride * zx_number(zx_get(self, "$stride")) : 1, count);
    zx_set(part, "$type", zx_get(self, "$type"));
    return part;
  }
  Value out = zxv_array();
  for (int i = 0; i < count; i++) {
    zx_set(out, i, zx_get(zx_get(self, "$data"), lo + i * stride));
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
  return self;
}

static Value view(Value owner, int start, double stride, int n) {
  int writable = zx_truth(zx_get(owner, "$buffer"));
  Value self = buffer(writable ? zx_get(owner, "$data") : owner, start, stride, n);
  if (writable) {
    zx_set(owner, "$exports", zx_number(zx_get(owner, "$exports")) + 1);
  }
  zx_set(self, "obj", owner);
  zx_set(self, "$view", zx_bool(1));
  zx_set(self, "readonly", zx_bool(!writable));
  zx_set(self, "nbytes", n);
  zx_set(self, "itemsize", 1);
  zx_set(self, "format", "B");
  zx_set(self, "tolist", zxv_bind(as_list, self));
  zx_set(self, "tobytes", zxv_bind(snapshot, self));
  zx_set(self, "release", zxv_bind(release, self));
  zx_set(self, "__enter__", zxv_bind(enter, self));
  zx_set(self, "__exit__", zxv_bind(release, self));
  return self;
}

static Value make_view(Value unused, Value args) {
  (void)unused;
  Value object = zx_get(args, 0);
  if (zx_length(args) != 1 || py_absent(object)) {
    py_throw("TypeError", "expected a buffer");
  }
  if (zx_truth(zx_get(object, "$view"))) {
    return view(zx_get(object, "obj"), zx_number(zx_get(object, "$start")),
                zx_number(zx_get(object, "$stride")), length(object));
  }
  if (zx_truth(zx_get(object, "$buffer"))) {
    return view(object, 0, 1, length(object));
  }
  if (!py_is_bytes(object)) {
    py_throw("TypeError", "expected a bytes-like object");
  }
  return view(object, 0, 1, zx_length(object));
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
  zxv_export("bytearray", zxv_bind(make_array, zx_null()), "(source?: any) => any");
  zxv_export("memoryview", zxv_bind(make_view, zx_null()), "(source: any) => any");
}
