#include "py_slice.h"
#include <zx.h>

/* A view retains the exporter, including when it is sliced again. Only a
 * bytearray can resize, and only after every live view has been released. */
static int length(Value self) {
  if (zx_truth(zx_get(self, "$released"))) {
    py_throw_val("ValueError", zx_join("operation forbidden on released ",
                                       py_type_name(self), " object"));
  }
  return (int)zx_number(zx_get(self, "$count"));
}

/* $count and $start remain byte counts for buffer consumers. Only the first
 * dimension can be sliced, so all inner dimensions are packed into one row. */
static int item_width(Value self) {
  Value codec = zx_get(self, "$codec");
  return py_absent(codec) ? 1 : (int)zx_number(zx_get(codec, "size"));
}

static int row_width(Value self) {
  Value shape = zx_get(self, "$shape");
  int width = item_width(self);
  for (int i = 1; i < zx_length(shape); i++) {
    width *= (int)zx_number(zx_get(shape, i));
  }
  return width;
}

static int rows(Value self) {
  int n = length(self);
  Value shape = zx_get(self, "$shape");
  if (py_absent(shape)) {
    return n;
  }
  if (!zx_length(shape)) {
    py_throw("TypeError", "0-dim memory has no length");
  }
  return (int)zx_number(zx_get(shape, 0));
}

static Value size_of(Value self, Value args) {
  (void)args;
  return zx(rows(self));
}

static int contiguous(Value self) {
  Value shape = zx_get(self, "$shape");
  return !zx_length(shape) || (zx_length(shape) > 1 && !length(self)) ||
         zx_number(zx_get(shape, 0)) == 1 || zx_number(zx_get(self, "$stride")) == 1;
}

static int row_start(Value self, int index, int width) {
  return (int)(zx_number(zx_get(self, "$start")) +
               (double)index * width * zx_number(zx_get(self, "$stride")));
}

static int is_index(Value key) {
  return (zxv_is_number(key) && !py_is_float(key)) ||
         zx_equal(zxv_typeof(key), "boolean") ||
         (!py_absent(key) &&
          zx_equal(zxv_typeof(zx_get(key, "__index__")), "function"));
}

/* Index conversion can run arbitrary Python code, including resizing the
 * target. Resolve the key and value before consulting the current storage. */
enum { ARRAY_BYTE, ARRAY_KEY, ARRAY_SIZE };

static long long array_integer(Value value, int role) {
  if (zxv_is_number(value) && !py_is_float(value)) {
    return py_slice_integer(value);
  }
  Value original = value;
  if (!py_is_real(value) && !zx_equal(zxv_typeof(value), "bigint") && is_index(value)) {
    value = zxv_method0(value, "__index__");
    if ((!py_is_real(value) || py_is_float(value)) &&
        !zx_equal(zxv_typeof(value), "bigint")) {
      if (role == ARRAY_SIZE) {
        py_throw_val("TypeError", zx_join("cannot convert '", py_type_name(original),
                                          "' object to bytearray"));
      }
      py_throw_val("TypeError", zx_join("__index__ returned non-int (type ",
                                        py_type_name(value), ")"));
    }
  }
  if (zx_equal(zxv_typeof(value), "bigint")) {
    char *text = py_cstr(zxv_to_string(value), NULL);
    const char *digits = text + (text[0] == '-');
    const char *limit = text[0] == '-' ? "9223372036854775808" : "9223372036854775807";
    int overflow =
        strlen(digits) > 19 || (strlen(digits) == 19 && strcmp(digits, limit) > 0);
    long long n = overflow ? 0 : strtoll(text, NULL, 10);
    free(text);
    if (overflow) {
      if (role == ARRAY_BYTE) {
        py_throw("ValueError", "byte must be in range(0, 256)");
      }
      Value type =
          zx_equal(zxv_typeof(original), "bigint") ? zx("int") : py_type_name(original);
      py_throw_val(role == ARRAY_SIZE ? "OverflowError" : "IndexError",
                   zx_join("cannot fit '", type, "' into an index-sized integer"));
    }
    return n;
  }
  if (!py_is_real(value) || py_is_float(value)) {
    if (role == ARRAY_KEY) {
      py_throw_val("TypeError",
                   zx_join("bytearray indices must be integers or slices, not ",
                           py_type_name(value)));
    }
    py_throw_val("TypeError", zx_join("'", py_type_name(value),
                                      "' object cannot be interpreted as an integer"));
  }
  return py_slice_integer(value);
}

static Value checked_byte(Value value) {
  long long n = array_integer(value, ARRAY_BYTE);
  if (n < 0 || n > 255) {
    py_throw("ValueError", "byte must be in range(0, 256)");
  }
  return zx(n);
}

static int array_position(Value self, long long i) {
  int n = length(self);
  if (i < 0) {
    i += n;
  }
  if (i < 0 || i >= n) {
    py_throw("IndexError", "bytearray index out of range");
  }
  return (int)i;
}

static int view_position(Value self, Value key, int writing) {
  length(self);
  Value shape = zx_get(self, "$shape");
  int dims = zx_length(shape),
      tuple = zxv_is_array(key) && zx_truth(zx_get(key, "$tuple"));
  if (!dims) {
    if ((tuple && !zx_length(key)) || zx_equal(py_type_name(key), "ellipsis")) {
      return (int)zx_number(zx_get(self, "$start"));
    }
    py_throw("TypeError", "invalid indexing of 0-dim memory");
  }
  for (int i = 0; i < (tuple ? zx_length(key) : 1); i++) {
    if (!is_index(tuple ? zx_get(key, i) : key)) {
      py_throw("TypeError", "memoryview: invalid slice key");
    }
  }
  if (!tuple && dims > 1 && !writing) {
    py_throw("NotImplementedError", "multi-dimensional sub-views are not implemented");
  }
  if ((tuple ? zx_length(key) : 1) < dims) {
    py_throw("NotImplementedError", "sub-views are not implemented");
  }
  if (tuple && zx_length(key) > dims) {
    py_throw_val("TypeError",
                 zx_join("cannot index ", py_digits(dims), "-dimension view with ",
                         py_digits(zx_length(key)), "-element tuple"));
  }
  int at = 0, width = row_width(self);
  for (int i = 0; i < dims; i++) {
    int extent = (int)zx_number(zx_get(shape, i));
    long long index = py_slice_integer(tuple ? zx_get(key, i) : key);
    if (index < 0) {
      index += extent;
    }
    if (index < 0 || index >= extent) {
      py_throw_val("IndexError",
                   zx_join("index out of bounds on dimension ", py_digits(i + 1)));
    }
    if (i) {
      width /= extent;
    }
    at += i ? (int)index * width : row_start(self, (int)index, width);
  }
  return at;
}

static Value read_at(Value self, int at) {
  Value data = zx_get(self, "$data"), codec = zx_get(self, "$codec");
  if (py_absent(codec)) {
    return zx_get(data, at);
  }
  return zx_method(codec, "read", data, at);
}

static Value slice(Value self, Value args);

static Value slice_bounds(Value key) {
  return zx_list(zx_get(key, "start"), zx_get(key, "stop"), zx_get(key, "step"));
}

static Value read_item(Value self, Value args) {
  Value key = zx_get(args, 0);
  if (!py_absent(key) && zx_truth(zx_get(key, "$slice"))) {
    return slice(self, slice_bounds(key));
  }
  if (zx_truth(zx_get(self, "$view")) && !zx_length(zx_get(self, "$shape")) &&
      zx_equal(py_type_name(key), "ellipsis")) {
    length(self);
    return self;
  }
  int at = zx_truth(zx_get(self, "$view"))
               ? view_position(self, key, 0)
               : array_position(self, array_integer(key, ARRAY_KEY));
  return read_at(self, at);
}

static Value write_slice(Value self, Value key, Value source);
static Value write_array_slice(Value self, Value key, Value source);

static Value write_item(Value self, Value args) {
  length(self);
  if (zx_truth(zx_get(self, "$readonly"))) {
    py_throw("TypeError", "cannot modify read-only memory");
  }
  Value key = zx_get(args, 0);
  if (!py_absent(key) && zx_truth(zx_get(key, "$slice"))) {
    if (zx_truth(zx_get(self, "$view"))) {
      return write_slice(self, key, zx_get(args, 1));
    }
    return write_array_slice(self, key, zx_get(args, 1));
  }
  if (!zx_truth(zx_get(self, "$view"))) {
    long long index = array_integer(key, ARRAY_KEY);
    Value byte = checked_byte(zx_get(args, 1));
    int at = array_position(self, index);
    zx_set(zx_get(self, "$data"), at, byte);
    return zx_null();
  }
  int at = view_position(self, key, 1);
  Value data = zx_get(self, "$data"), codec = zx_get(self, "$codec"),
        value = zx_get(args, 1);
  if (py_absent(codec)) {
    if (!is_index(value)) {
      py_throw("TypeError", "memoryview: invalid type for format 'B'");
    }
    long long b = py_slice_integer(value);
    if (b < 0 || b > 255) {
      py_throw("ValueError", "memoryview: invalid value for format 'B'");
    }
    zx_set(data, at, zx(b));
  } else {
    Value item = zx_method(codec, "pack", value);
    for (int i = 0; i < zx_length(item); i++) {
      zx_set(data, at + i, zx_get(item, i));
    }
  }
  return zx_null();
}

static Value snapshot(Value self, Value args) {
  int n = length(self);
  Value data = zx_get(self, "$data");
  int width = zx_truth(zx_get(self, "$view")) ? row_width(self) : 1;
  Value shape = zx_get(self, "$shape");
  int fortran = 0;
  if (zx_length(args) && !py_absent(shape)) {
    Value kw;
    size_t count = py_split_args(args, &kw);
    Value order = py_arg(args, count, 0, kw, "order", zx("C"));
    if (!py_absent(order) && !zxv_is_string(order)) {
      py_throw_val("TypeError",
                   zx_join("tobytes() argument 'order' must be str or None, not ",
                           py_type_name(order)));
    }
    fortran = zx_equal(order, "F") && zx_length(shape) > 1;
    if (!py_absent(order) && !zx_equal(order, "F") && !zx_equal(order, "C") &&
        !zx_equal(order, "A")) {
      py_throw("ValueError", "order must be 'C', 'F' or 'A'");
    }
  }
  if (!fortran && zx_number(zx_get(self, "$stride")) == 1) {
    int start = (int)zx_number(zx_get(self, "$start"));
    /* Snapshot the backing storage, never alias a writable exporter. */
    if (!start && n == zx_length(data)) {
      return zxv_new_bytes(data);
    }
    if (zxv_is_array(data)) {
      return zxv_new_bytes(zxv_range(data, start, n));
    }
    return zx_method(data, "slice", start, start + n);
  }
  Value result = zxv_new_bytes(zx(n));
  int size = item_width(self);
  for (int i = 0; i < n; i += size) {
    int offset = i;
    if (fortran) {
      int index = i / size;
      offset = 0;
      for (int d = 0; d < zx_length(shape); d++) {
        int extent = (int)zx_number(zx_get(shape, d));
        offset = offset * extent + index % extent;
        index /= extent;
      }
      offset *= size;
    }
    int at = row_start(self, offset / width, width) + offset % width;
    for (int j = 0; j < size; j++) {
      zx_set(result, i + j, zx_get(data, at + j));
    }
  }
  return result;
}

static Value nested_list(Value self, Value shape, int dim, int at, int width) {
  if (dim == zx_length(shape)) {
    return read_at(self, at);
  }
  Value result = zx_array();
  int extent = (int)zx_number(zx_get(shape, dim));
  if (extent) {
    width /= extent;
  }
  for (int i = 0; i < extent; i++) {
    int start = dim ? at + i * width : row_start(self, i, width);
    zxv_append(result, nested_list(self, shape, dim + 1, start, width));
  }
  return result;
}

static Value as_list(Value self, Value args) {
  if (!zx_truth(zx_get(self, "$view"))) {
    return py_to_array(snapshot(self, args));
  }
  return nested_list(self, zx_get(self, "$shape"), 0,
                     (int)zx_number(zx_get(self, "$start")), length(self));
}

static Value iterate(Value self, Value args) {
  if (zx_truth(zx_get(self, "$view"))) {
    length(self);
    int dims = zx_length(zx_get(self, "$shape"));
    if (!dims) {
      py_throw("TypeError", "invalid indexing of 0-dim memory");
    }
    if (dims > 1) {
      py_throw("NotImplementedError",
               "multi-dimensional sub-views are not implemented");
    }
  }
  return as_list(self, args);
}

static Value grow(Value self, Value args) {
  Value byte = checked_byte(zx_get(args, 0));
  if (zx_truth(zx_get(self, "$exports"))) {
    py_throw("BufferError", "Existing exports of data: object cannot be re-sized");
  }
  int n = length(self);
  zx_set(zx_get(self, "$data"), n, byte);
  zx_set(self, "$count", n + 1);
  return zx_null();
}

/* Visit deleted positions in ascending order so strided deletion takes one
 * pass. A live memoryview pins the data even if it spans only part of it. */
static Value erase_range(Value self, long long next, long long step,
                         long long remaining) {
  if (!remaining) {
    return zx_null();
  }
  int n = length(self);
  if (remaining == 1) {
    step = 1;
  } else if (step < 0) {
    next += (remaining - 1) * step;
    step = -step;
  }
  if (zx_truth(zx_get(self, "$exports"))) {
    py_throw("BufferError", "Existing exports of data: object cannot be re-sized");
  }
  Value data = zx_get(self, "$data");
  if (step == 1) {
    /* A reversed contiguous slice has already been put in ascending order.
     * Avoid materializing the removed bytes when we keep only a short end. */
    if (remaining > n / 2 && (next == 0 || next + remaining == n)) {
      zx_set(self, "$data", zxv_range(data, next ? 0 : remaining, n - remaining));
    } else {
      zxv_splice(data, next, remaining, zx_undefined());
    }
    zx_set(self, "$count", n - remaining);
    return zx_null();
  }
  Value kept = zx_array();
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

static Value erase_bytes(Value self, Value args) {
  Value key = zx_get(args, 0);
  if (!py_absent(key) && zx_truth(zx_get(key, "$slice"))) {
    PySliceBounds bounds = py_slice_unpack(slice_bounds(key));
    ZxRange range = py_slice_adjust(bounds, length(self));
    return erase_range(self, range.first, range.step, range.count);
  }
  int index = array_position(self, array_integer(key, ARRAY_KEY));
  return erase_range(self, index, 1, 1);
}

/* Materialize the right hand side first. It may alias the target, and a
 * bad byte or an exception from an iterator must leave the target intact. */
static Value replacement_bytes(Value source) {
  if (py_is_bytes(source)) {
    return source;
  }
  if (!py_absent(source) && zx_truth(zx_get(source, "$buffer"))) {
    return snapshot(source, zx_array());
  }
  if (zxv_is_string(source) || is_index(source)) {
    py_throw("TypeError",
             "can assign only bytes, buffers, or iterables of ints in range(0, 256)");
  }
  if (py_absent(source) ||
      (!zxv_is_array(source) && !py_is_map(source) &&
       py_absent(zx_get(source, "__iter__")) && py_absent(zx_get(source, "next")) &&
       py_absent(zx_get(source, "forEach")) && py_absent(zx_get(source, "length")))) {
    py_throw_val("TypeError", zx_join("cannot convert '", py_type_name(source),
                                      "' object to bytearray"));
  }
  Value bytes = py_to_array(source);
  for (int i = 0; i < zx_length(bytes); i++) {
    zx_set(bytes, i, checked_byte(zx_get(bytes, i)));
  }
  return bytes;
}

static Value write_array_slice(Value self, Value key, Value source) {
  Value args = slice_bounds(key);
  PySliceBounds bounds = py_slice_unpack(args);
  Value bytes = replacement_bytes(source);
  /* CPython validates the key first and assigns again after converting the
   * source to a temporary bytearray. Only a distinct bytearray goes directly. */
  if (zx_equal(source, self) || !zx_truth(zx_get(source, "$buffer")) ||
      zx_truth(zx_get(source, "$view"))) {
    bounds = py_slice_unpack(args);
  }
  int n = length(self), count = zx_length(bytes);
  ZxRange range = py_slice_adjust(bounds, n);
  if (!count) {
    return erase_range(self, range.first, range.step, range.count);
  }
  Value data = zx_get(self, "$data");
  if (count == range.count) {
    /* Keep the same storage so every outstanding view sees the write. */
    for (int i = 0; i < count; i++) {
      zx_set(data, (int)(range.first + i * range.step), zx_get(bytes, i));
    }
    return zx_null();
  }
  if (range.step != 1) {
    py_throw_val("ValueError",
                 zx_join("attempt to assign bytes of size ", py_digits(count),
                         " to extended slice of size ", py_digits(range.count)));
  }
  if (zx_truth(zx_get(self, "$exports"))) {
    py_throw("BufferError", "Existing exports of data: object cannot be re-sized");
  }
  Value result = zxv_range(data, 0, range.first);
  for (int i = 0; i < count; i++) {
    zxv_append(result, zx_get(bytes, i));
  }
  for (int i = range.first + range.count; i < n; i++) {
    zxv_append(result, zx_get(data, i));
  }
  zx_set(self, "$data", result);
  zx_set(self, "$count", zx_length(result));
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

/* The Python binding supplies struct's native scalar codec. Keep it on the
 * view, alongside its shape, so aliases never depend on a parent's lifetime. */
static Value derived(Value self, int start, double stride, int count, int readonly,
                     Value shape, Value codec) {
  Value result = view(zx_get(self, "$owner"), start, stride, count,
                      readonly || zx_truth(zx_get(self, "$readonly")));
  zx_set(result, "$type", zx_get(self, "$type"));
  zx_set(result, "$shape", shape);
  zx_set(result, "$codec", codec);
  return result;
}

static Value view_format(Value self) {
  Value codec = zx_get(self, "$codec");
  return py_absent(codec) ? zx("B") : zx_get(codec, "format");
}

/* Native casts may spell the same scalar format with or without '@'. */
static int format_code(Value self) {
  Value format = view_format(self);
  return zx_char_code(format, zx_length(format) - 1);
}

static Value write_slice(Value self, Value key, Value source) {
  int dims = zx_length(zx_get(self, "$shape"));
  if (!dims) {
    py_throw("TypeError", "invalid indexing of 0-dim memory");
  }
  if (dims != 1) {
    py_throw("NotImplementedError",
             "memoryview slice assignments are currently restricted to ndim = 1");
  }
  Value bounds =
      zx_list(zx_get(key, "start"), zx_get(key, "stop"), zx_get(key, "step"));
  ZxRange range = py_slice_plan(bounds, rows(self));
  int width = item_width(self), n, code = 'B';
  if (py_is_bytes(source)) {
    n = zx_length(source);
  } else if (!py_absent(source) && zx_truth(zx_get(source, "$buffer"))) {
    n = length(source);
    if (zx_truth(zx_get(source, "$view"))) {
      code = zx_length(zx_get(source, "$shape")) == 1 ? format_code(source) : -1;
    }
  } else {
    py_throw_val("TypeError", zx_join("a bytes-like object is required, not '",
                                      py_type_name(source), "'"));
  }
  if (code != format_code(self) || n != range.count * width) {
    py_throw("ValueError",
             "memoryview assignment: lvalue and rvalue have different structures");
  }
  /* Reading through another view of the same exporter can overlap any of
   * the target rows, even when the two strides have opposite signs. */
  Value bytes = py_is_bytes(source) ? source : snapshot(source, zx_array());
  Value data = zx_get(self, "$data");
  for (int i = 0; i < range.count; i++) {
    int at = row_start(self, (int)(range.first + i * range.step), width);
    for (int j = 0; j < width; j++) {
      zx_set(data, at + j, zx_get(bytes, i * width + j));
    }
  }
  return zx_null();
}

static int byte_format(Value codec) {
  return py_absent(codec) ||
         strchr("bBc", (int)zx_number(zx_get(codec, "$code"))) != NULL;
}

static Value cast_shape(Value shape, int count) {
  if (zx_equal(shape, zx_undefined())) {
    return zx_list(count);
  }
  Value out = zx_array();
  int remaining = count;
  for (int i = 0; i < zx_length(shape); i++) {
    Value v = zx_get(shape, i);
    if (!zx_equal(zxv_typeof(v), "boolean") && (!zxv_is_number(v) || py_is_float(v))) {
      py_throw("TypeError", "memoryview.cast(): elements of shape must be integers");
    }
    double n = zx_number(v);
    if (n <= 0) {
      py_throw("ValueError",
               "memoryview.cast(): elements of shape must be integers > 0");
    }
    /* Divide instead of multiplying arbitrary extents into an index. */
    remaining = n > remaining || remaining % (int)n ? 0 : remaining / (int)n;
    zxv_append(out, zx(n));
  }
  if (remaining != 1) {
    py_throw("TypeError", "memoryview: product(shape) * itemsize != buffer size");
  }
  return out;
}

static Value cast_view(Value self, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value make = zx_get(args, 0), keys = py_absent(kw) ? zx_array() : zxv_keys(kw);
  int given = (int)n - 1 + (int)zx_length(keys);
  if (given > 2) {
    py_throw_val("TypeError", zx_join("cast() takes at most 2 arguments (",
                                      py_digits(given), " given)"));
  }
  Value fmt = py_arg(args, n, 1, kw, "format", zx_undefined());
  Value shape = py_arg(args, n, 2, kw, "shape", zx_undefined());
  if (zx_equal(fmt, zx_undefined())) {
    py_throw("TypeError", "cast() missing required argument 'format' (pos 1)");
  }
  for (int i = 0; i < zx_length(keys); i++) {
    Value key = zx_get(keys, i);
    if (!zx_equal(key, "format") && !zx_equal(key, "shape")) {
      py_throw_val("TypeError",
                   zx_join("cast() got an unexpected keyword argument '", key, "'"));
    }
    if (n > 1 && zx_equal(key, "format")) {
      py_throw("TypeError",
               "argument for cast() given by name ('format') and position (1)");
    }
  }
  if (!zxv_is_string(fmt)) {
    py_throw_val("TypeError", zx_join("cast() argument 'format' must be str, not ",
                                      py_absent(fmt) ? zx("None") : py_type_name(fmt)));
  }
  int bytes = length(self);
  if (!contiguous(self)) {
    py_throw("TypeError", "memoryview: casts are restricted to C-contiguous views");
  }
  int src_dims = zx_length(zx_get(self, "$shape")), dst_dims = 1;
  if (!zx_equal(shape, zx_undefined())) {
    if (!zxv_is_array(shape)) {
      py_throw("TypeError", "shape must be a list or a tuple");
    }
    dst_dims = zx_length(shape);
    if (dst_dims > 64) {
      py_throw("ValueError", "memoryview: number of dimensions must not exceed 64");
    }
  }
  if (!bytes && (src_dims != 1 || !zx_equal(shape, zx_undefined()))) {
    py_throw("TypeError",
             "memoryview: cannot cast view with zeros in shape or strides");
  }
  if (src_dims != 1 && dst_dims != 1) {
    py_throw("TypeError", "memoryview: cast must be 1D -> ND or ND -> 1D");
  }
  Value codec = zx_call(make, fmt);
  if (!byte_format(codec) && !byte_format(zx_get(self, "$codec"))) {
    py_throw("TypeError", "memoryview: cannot cast between two non-byte formats");
  }
  int width = (int)zx_number(zx_get(codec, "size"));
  if (width <= 0 || bytes % width) {
    py_throw("TypeError", "memoryview: length is not a multiple of itemsize");
  }
  Value layout = cast_shape(shape, bytes / width);
  return derived(self, (int)zx_number(zx_get(self, "$start")), 1, bytes, 0, layout,
                 codec);
}

static Value slice(Value self, Value args) {
  if (zx_truth(zx_get(self, "$view")) && !zx_length(zx_get(self, "$shape"))) {
    length(self);
    py_throw("TypeError", "invalid indexing of 0-dim memory");
  }
  PySliceBounds bounds = py_slice_unpack(args);
  ZxRange range = py_slice_adjust(bounds, rows(self));
  int lo = (int)range.first, count = (int)range.count;
  if (zx_truth(zx_get(self, "$view"))) {
    int width = row_width(self);
    Value shape = zx_get(self, "$shape"), layout = zx_list(count);
    for (int i = 1; i < zx_length(shape); i++) {
      zxv_append(layout, zx_get(shape, i));
    }
    return derived(self, count ? row_start(self, lo, width) : 0,
                   (double)range.step * zx_number(zx_get(self, "$stride")),
                   count * width, 0, layout, zx_get(self, "$codec"));
  }
  Value data = zx_get(self, "$data");
  Value out = range.step == 1 ? zxv_range(data, lo, count) : zxv_array();
  if (range.step != 1) {
    for (int i = 0; i < count; i++) {
      zx_set(out, i, zx_get(data, (int)(range.first + i * range.step)));
    }
  }
  Value part = wrap_array(out);
  zx_set(part, "$type", zx_get(self, "$type"));
  return part;
}

static Value buffer(Value data, int start, double stride, int n) {
  Value self = zx_props("$buffer", zx_bool(1), "$data", data, "$start", start,
                        "$stride", stride, "$count", n);
  zx_set(self, "__len__", zxv_bind(size_of, self));
  zx_set(self, "__iter__", zxv_bind(iterate, self));
  zx_set(self, "__getitem__", zxv_bind(read_item, self));
  zx_set(self, "__setitem__", zxv_bind(write_item, self));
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
  return derived(self, (int)zx_number(zx_get(self, "$start")),
                 zx_number(zx_get(self, "$stride")), count, readonly,
                 zx_get(self, "$shape"), zx_get(self, "$codec"));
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
    return view_format(self);
  }
  if (zx_equal(key, "itemsize")) {
    return zx(item_width(self));
  }
  if (zx_equal(key, "nbytes")) {
    return zx(count);
  }
  if (zx_equal(key, "suboffsets")) {
    return py_tuple_from_array(zx_array());
  }
  Value shape = zx_get(self, "$shape");
  int dims = zx_length(shape);
  if (zx_equal(key, "ndim")) {
    return zx(dims);
  }
  if (zx_equal(key, "shape")) {
    return py_tuple_from_array(shape);
  }
  if (zx_equal(key, "strides")) {
    Value strides = zx_array();
    double width = item_width(self);
    for (int i = dims - 1; i >= 0; i--) {
      zx_set(strides, i, i ? width : width * zx_number(zx_get(self, "$stride")));
      width *= zx_number(zx_get(shape, i));
    }
    return py_tuple_from_array(strides);
  }
  if (zx_equal(key, "f_contiguous")) {
    int axes = 0;
    for (int i = 0; i < dims; i++) {
      if (zx_number(zx_get(shape, i)) > 1) {
        axes++;
      }
    }
    if (axes > 1 && count) {
      return zx_bool(0);
    }
  }
  return zx_bool(contiguous(self));
}

static Value view(Value owner, int start, double stride, int n, int readonly) {
  int writable = zx_truth(zx_get(owner, "$buffer"));
  Value self = buffer(writable ? zx_get(owner, "$data") : owner, start, stride, n);
  if (writable) {
    zx_set(owner, "$exports", zx_number(zx_get(owner, "$exports")) + 1);
  }
  zx_set(self, "$owner", owner);
  zx_set(self, "$view", zx_bool(1));
  zx_set(self, "$shape", zx_list(n));
  zx_set(self, "$cast", zxv_bind(cast_view, self));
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
    /* The exporter may be a different type, for example PickleBuffer. */
    Value result = alias_view(object, 0);
    zx_set(result, "$type", zx_get(context, "type"));
    return result;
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
  if (zx_length(args) != 1 || zxv_is_string(object)) {
    py_throw("TypeError", "expected a byte count or iterable");
  }
  if (py_absent(object) || py_is_float(object)) {
    py_throw_val("TypeError", zx_join("cannot convert '", py_type_name(object),
                                      "' object to bytearray"));
  }
  if (is_index(object) || zx_equal(zxv_typeof(object), "bigint")) {
    long long n = array_integer(object, ARRAY_SIZE);
    if (n > 2147483647) {
      py_throw("MemoryError", "");
    }
    if (n < 0) {
      py_throw("ValueError", "negative count");
    }
    data = py_to_array(zxv_new_bytes(zx(n)));
  } else {
    if (zx_truth(zx_get(object, "$buffer"))) {
      object = snapshot(object, zx_array());
    }
    data = py_to_array(object);
    if (py_is_bytes(object)) {
      return wrap_array(data);
    }
    for (int i = 0; i < zx_length(data); i++) {
      zx_set(data, i, checked_byte(zx_get(data, i)));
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
