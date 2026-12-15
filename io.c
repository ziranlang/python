#include "py_common.h"
#include <zx.h>

/* StringIO cursors count Unicode characters. BytesIO uses the same cursor
 * and overwrite rules with individual bytes instead of characters. */
static Value units(Value value, int binary) {
  if (binary) {
    value = py_contiguous_bytes(value);
    if (!py_is_bytes(value)) {
      py_throw("TypeError", "a bytes-like object is required");
    }
    return py_to_array(value);
  }
  if (!zxv_is_string(value)) {
    py_throw("TypeError", "string argument expected");
  }
  Value out = zx_array();
  int count = 0;
  for (int i = 0; i < zx_length(value);) {
    int start = i;
    int high = (int)zx_char_code(value, i++);
    if (high >= 0xd800 && high < 0xdc00 && i < zx_length(value)) {
      int low = (int)zx_char_code(value, i);
      if (low >= 0xdc00 && low < 0xe000) {
        i++;
      }
    }
    zx_set(out, count++, zx_method(value, "slice", start, i));
  }
  return out;
}

static Value buffer(Value self) {
  if (zx_truth(zx_get(self, "closed"))) {
    py_throw("ValueError", "I/O operation on closed file");
  }
  return zx_get(self, "$data");
}

static double offset(Value v) {
  if (!zxv_is_number(v) || zx_number(v) != floor(zx_number(v))) {
    py_throw("TypeError", "an integer is required");
  }
  if (fabs(zx_number(v)) > 9007199254740991.0) {
    py_throw("OverflowError", "offset too large");
  }
  return zx_number(v);
}

static Value tell(Value self, Value args) {
  (void)args;
  buffer(self);
  return zx_get(self, "$pos");
}

static Value seek(Value self, Value args) {
  Value data = buffer(self);
  double delta = offset(zx_get(args, 0));
  double mode = zx_length(args) > 1 ? offset(zx_get(args, 1)) : 0;
  if (mode < 0 || mode > 2) {
    py_throw("ValueError", "invalid whence");
  }
  if (!mode && delta < 0) {
    py_throw("ValueError", "negative seek position");
  }
  if (mode && delta && !zx_truth(zx_get(self, "$binary"))) {
    py_throw("OSError", "nonzero relative seek on text stream");
  }
  double pos = delta + (mode == 2   ? zx_length(data)
                        : mode == 1 ? zx_number(zx_get(self, "$pos"))
                                    : 0);
  if (pos < 0) {
    pos = 0;
  }
  if (pos > 9007199254740991.0) {
    py_throw("OverflowError", "position too large");
  }
  zx_set(self, "$pos", pos);
  return zx(pos);
}

static Value value_of(Value self, Value data) {
  return zx_truth(zx_get(self, "$binary")) ? zxv_new_bytes(data)
                                           : zx_method(data, "join", "");
}

static Value getvalue(Value self, Value args) {
  (void)args;
  return value_of(self, buffer(self));
}

static Value read_part(Value self, Value args, int line) {
  Value data = buffer(self);
  Value size = zx_get(args, 0);
  double count = py_absent(size) ? -1 : offset(size);
  double pos = zx_number(zx_get(self, "$pos"));
  double end = zx_length(data);
  if (count >= 0 && pos + count < end) {
    end = pos + count;
  }
  if (line) {
    Value newline = zx_truth(zx_get(self, "$binary")) ? zx(10) : zx("\n");
    for (double i = pos; i < end; i++) {
      if (zx_equal(zx_get(data, i), newline)) {
        end = i + 1;
        break;
      }
    }
  }
  if (end <= pos) {
    return value_of(self, zx_array());
  }
  zx_set(self, "$pos", end);
  return value_of(self, zx_method(data, "slice", pos, end));
}

static Value read_stream(Value self, Value args) {
  return read_part(self, args, 0);
}

static Value readline_stream(Value self, Value args) {
  return read_part(self, args, 1);
}

static Value write_stream(Value self, Value args) {
  Value data = buffer(self);
  int binary = zx_truth(zx_get(self, "$binary"));
  Value input = units(zx_get(args, 0), binary);
  double pos = zx_number(zx_get(self, "$pos"));
  if (!zx_length(input)) {
    return zx(0);
  }
  if (pos + zx_length(input) > 2147483647) {
    py_throw("OverflowError", "stream is too large");
  }
  Value zero = binary ? zx(0) : zxv_char(0);
  for (double i = zx_length(data); i < pos; i++) {
    zx_set(data, i, zero);
  }
  for (int i = 0; i < zx_length(input); i++) {
    zx_set(data, pos + i, zx_get(input, i));
  }
  zx_set(self, "$pos", pos + zx_length(input));
  return zx(zx_length(input));
}

static Value truncate_stream(Value self, Value args) {
  Value data = buffer(self), size = zx_get(args, 0);
  double n = py_absent(size) ? zx_number(zx_get(self, "$pos")) : offset(size);
  if (n < 0) {
    py_throw("ValueError", "negative size value");
  }
  if (n < zx_length(data)) {
    zx_set(self, "$data", zx_method(data, "slice", 0, n));
  }
  return zx(n);
}

static Value close_stream(Value self, Value args) {
  (void)args;
  zx_set(self, "closed", zx_bool(1));
  zx_set(self, "$data", zx_null());
  return zx_null();
}

static Value enter_stream(Value self, Value args) {
  (void)args;
  buffer(self);
  return self;
}

static Value stream(Value binary, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value initial = py_arg(
      args, n, 0, kw, zx_truth(binary) ? "initial_bytes" : "initial_value", zx_null());
  if (n > 1 || (!py_absent(kw) && !py_absent(zx_get(kw, "newline")))) {
    py_throw("TypeError", "only default newline handling is supported");
  }
  Value data = py_absent(initial) ? zx_array() : units(initial, zx_truth(binary));
  Value self =
      zx_props("$data", data, "$binary", binary, "$pos", 0, "closed", zx_bool(0));
  zx_set(self, "getvalue", zxv_bind(getvalue, self));
  zx_set(self, "read", zxv_bind(read_stream, self));
  zx_set(self, "readline", zxv_bind(readline_stream, self));
  zx_set(self, "write", zxv_bind(write_stream, self));
  zx_set(self, "seek", zxv_bind(seek, self));
  zx_set(self, "tell", zxv_bind(tell, self));
  zx_set(self, "truncate", zxv_bind(truncate_stream, self));
  zx_set(self, "close", zxv_bind(close_stream, self));
  zx_set(self, "__enter__", zxv_bind(enter_stream, self));
  zx_set(self, "__exit__", zxv_bind(close_stream, self));
  return self;
}

static void zx_module_init(void) {
  zxv_export(
      "open", zxv_import("./builtin_io.c", "open"),
      "(file: string, mode?: string, buffering?: number, encoding?: string) => any");
  zxv_export("StringIO", zxv_bind(stream, zx_bool(0)),
             "(initial_value?: string) => any");
  zxv_export("BytesIO", zxv_bind(stream, zx_bool(1)),
             "(initial_bytes?: Uint8Array) => any");
  zxv_export("SEEK_SET", zx(0), "number");
  zxv_export("SEEK_CUR", zx(1), "number");
  zxv_export("SEEK_END", zx(2), "number");
}
