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

static void append_int(Value out, uint32_t bits) {
  zxv_append(out, zx(bits & 255));
  zxv_append(out, zx((bits >> 8) & 255));
  zxv_append(out, zx((bits >> 16) & 255));
  zxv_append(out, zx((bits >> 24) & 255));
}

/* Counts and signed long digit lengths share a little-endian header. */
static Value write_header(Value out, Value args) {
  int tag = (int)zxv_char_code(zx_get(args, 0), 0);
  int flag = (int)zx_number(zx_get(args, 1));
  double n = zx_number(zx_get(args, 2));
  if (n < -2147483648.0 || n > 2147483647.0) {
    py_throw("ValueError", "object too large to marshal");
  }
  zxv_append(out, zx(tag | flag));
  append_int(out, (uint32_t)(int32_t)n);
  return zx_null();
}

/* Reserve a slot before descending into a container. Return -1 for a complete
 * record, otherwise the flag to combine with the recursive writer's tag. */
static Value start_record(Value state, Value args) {
  Value refs = zx_get(state, 0), out = zx_get(state, 1), item = zx_get(args, 0);
  /* Singleton records never participate in reference numbering. */
  if (!zxv_is_number(item)) {
    int tag = zxv_same(item, zx_null())          ? 'N'
              : zxv_same(item, zx_bool(1))       ? 'T'
              : zxv_same(item, zx_bool(0))       ? 'F'
              : zxv_same(item, zx_get(state, 3)) ? 'S'
              : zxv_same(item, zx_get(state, 4)) ? '.'
                                                 : 0;
    if (tag) {
      zxv_append(out, zx(tag));
      return zx(-1);
    }
  }
  int flag = py_absent(refs) ? 0 : 128;
  if (flag) {
    int index = remember(refs, item);
    if (index >= 0) {
      zxv_append(out, zx('r'));
      append_int(out, (uint32_t)index);
      return zx(-1);
    }
  }
  if (zxv_is_number(item)) {
    double n = zxv_as_number(item);
    if (n >= -2147483648.0 && n <= 2147483647.0 && !PY_NUMBER_IS_FLOAT(n)) {
      zxv_append(out, zx('i' | flag));
      append_int(out, (uint32_t)(int32_t)n);
      return zx(-1);
    }
    return zx(flag);
  }
  if (zxv_is_string(item)) {
    double length = zx_length(item);
    for (double i = 0; i < length; i++) {
      if (zxv_char_code(item, i) > 127) {
        return zx(flag);
      }
    }
    int ascii = zx_number(zx_get(state, 2)) >= 4;
    if (ascii && length < 256) {
      zxv_append(out, zx('z' | flag));
      zxv_append(out, zx(length));
    } else {
      zxv_append(out, zx((ascii ? 'a' : 'u') | flag));
      append_int(out, (uint32_t)length);
    }
    for (double i = 0; i < length; i++) {
      zxv_append(out, zx(zxv_char_code(item, i)));
    }
    return zx(-1);
  }
  return zx(flag);
}

/* Singletons never reserve reference slots. Stop before other objects so
 * the recursive writer can reserve their slots and visit their children. */
static Value write_items(Value state, Value args) {
  Value refs = zx_get(state, 0), out = zx_get(state, 1), items = zx_get(args, 0);
  double pos = zx_number(zx_get(args, 1)), length = zx_length(items);
  int tracked = !py_absent(refs);
  while (pos < length) {
    Value item = zx_get(items, pos);
    if (!zxv_is_number(item)) {
      if (zxv_same(item, zx_null())) {
        zxv_append(out, zx('N'));
      } else if (zxv_same(item, zx_bool(1))) {
        zxv_append(out, zx('T'));
      } else if (zxv_same(item, zx_bool(0))) {
        zxv_append(out, zx('F'));
      } else {
        break;
      }
      pos++;
      continue;
    }
    double n = zxv_as_number(item);
    if (n < -2147483648.0 || n > 2147483647.0 || PY_NUMBER_IS_FLOAT(n)) {
      break;
    }
    int index = tracked ? remember(refs, item) : -1;
    uint32_t bits = index >= 0 ? (uint32_t)index : (uint32_t)(int32_t)n;
    zxv_append(out, zx(index >= 0 ? 'r' : tracked ? ('i' | 128) : 'i'));
    zxv_append(out, zx(bits & 255));
    zxv_append(out, zx((bits >> 8) & 255));
    zxv_append(out, zx((bits >> 16) & 255));
    zxv_append(out, zx((bits >> 24) & 255));
    pos++;
  }
  return zx(pos);
}

/* Three base-32768 digits fit exactly in a numeric value. The Python
 * adapter owns shifts of wider integers and passes only the low 45 bits. */
static Value write_digits(Value unused, Value args) {
  (void)unused;
  Value out = zx_get(args, 0), part = zx_get(args, 1);
  int left = (int)zx_number(zx_get(args, 2));
  double bits = zxv_is_number(part) ? zx_number(part) : zx_number(zxv_digits(part, 10));
  for (int i = 0; i < 3 && i < left; i++) {
    double next = floor(bits / 32768);
    unsigned digit = (unsigned)(bits - next * 32768);
    zxv_append(out, zx(digit & 255));
    zxv_append(out, zx(digit >> 8));
    bits = next;
  }
  return zx_null();
}

/* The third cursor entry distinguishes file reads from loads(). A short
 * file read consumes the available bytes and has its own EOF diagnostic. */
static void short_read(Value cursor, double length) {
  if (zx_length(cursor) == 3) {
    zx_set(cursor, 1, length);
    py_throw("EOFError", "EOF read where not expected");
  }
  py_throw("EOFError", "marshal data too short");
}

/* Only an exact BytesIO with all original hooks can lend its backing store.
 * read(0) has already checked that the stream is open. */
static Value file_cursor(Value unused, Value args) {
  (void)unused;
  Value file = zx_get(args, 0), methods = zx_get(file, "$bufferMethods");
  if (py_absent(methods) || !zxv_same(zx_get(file, "readinto"), zx_get(methods, 0)) ||
      !zxv_same(zx_get(file, "read"), zx_get(methods, 1)) ||
      !zxv_same(zx_get(file, "seek"), zx_get(methods, 2)) ||
      !zxv_same(zx_get(file, "tell"), zx_get(methods, 3))) {
    return zx_null();
  }
  return zx_list(zx_get(file, "$data"), zx_get(file, "$pos"), file);
}

/* Writable exports use a growable array. The decoded value must own bytes
 * independent of subsequent writes through the stream or a live view. */
static Value slice_bytes(Value data, double start, double end) {
  if (zxv_is_array(data)) {
    return zxv_new_bytes(zxv_range(data, start, end - start));
  }
  return zx_method(data, "slice", start, end);
}

/* Check each digit before fetching the next pair. An invalid digit takes
 * precedence over truncation later in the same group. */
static Value read_digits(Value unused, Value args) {
  (void)unused;
  Value cursor = zx_get(args, 0), data = zx_get(cursor, 0);
  double at = zx_number(zx_get(cursor, 1)), length = zx_length(data);
  int left = (int)zx_number(zx_get(args, 1));
  double part = 0, weight = 1;
  for (int i = 0; i < 3 && i < left; i++, at += 2) {
    if (at + 2 > length) {
      short_read(cursor, length);
    }
    unsigned digit = (unsigned)zx_number(zx_get(data, at)) +
                     (unsigned)zx_number(zx_get(data, at + 1)) * 256;
    if (digit >= 32768) {
      zx_set(cursor, 1, at + 2);
      py_throw("ValueError", "bad marshal data (digit out of range in long)");
    }
    if (!digit && i + 1 == left) {
      zx_set(cursor, 1, at + 2);
      py_throw("ValueError", "bad marshal data (unnormalized long data)");
    }
    part += digit * weight;
    weight *= 32768;
  }
  zx_set(cursor, 1, at);
  return zx(part);
}

static Value writer(Value unused, Value args) {
  (void)unused;
  Value version = zx_get(args, 0), data = zx_array();
  int tracked = zx_number(version) >= 3;
  Value refs = tracked ? zxv_new_map(zx_array()) : zx_null();
  Value active = tracked ? zx_null() : zxv_new_set(zx_array());
  Value state = zx_list(refs, data, version, zx_get(args, 1), zx_get(args, 2));
  return zx_props("format", version, "data", data, "active", active, "start",
                  zxv_bind(start_record, state), "write_items",
                  zxv_bind(write_items, state), "header", zxv_bind(write_header, data));
}

static Value finish(Value unused, Value args) {
  (void)unused;
  return zxv_new_bytes(zx_get(args, 0));
}

/* Each operation owns its reference table and deferred tuple links. Keep
 * this private state independent of user class and descriptor dispatch. */
static Value reader(Value unused, Value args) {
  (void)unused;
  return zx_props("stream", zx_get(args, 0), "allow_code", zx_get(args, 1), "buffered",
                  zx_get(args, 2), "refs", zx_array(), "fixups", zx_array());
}

static Value take(Value unused, Value args) {
  (void)unused;
  Value cursor = zx_get(args, 0), data = zx_get(cursor, 0);
  double start = zx_number(zx_get(cursor, 1)), end = start + zx_number(zx_get(args, 1));
  double length = zx_length(data);
  if (end > length) {
    short_read(cursor, length);
  }
  zx_set(cursor, 1, end);
  return slice_bytes(data, start, end);
}

static Value read_byte(Value unused, Value args) {
  (void)unused;
  Value cursor = zx_get(args, 0), data = zx_get(cursor, 0);
  double at = zx_number(zx_get(cursor, 1));
  if (at >= zx_length(data)) {
    py_throw("EOFError", zx_truth(zx_get(args, 1)) ? "EOF read where object expected"
                                                   : "EOF read where not expected");
  }
  zx_set(cursor, 1, at + 1);
  return zx_get(data, at);
}

/* Bias the high octet to decode signed values without wide intermediates.
 * Expand at validated reads so a run needs no per-word call. */
#define WORD_AT(data, offset)                                                          \
  zx((((int)zx_number(zx_get(data, (offset) + 3)) ^ 128) - 128) * 16777216.0 +         \
     zx_number(zx_get(data, (offset) + 2)) * 65536 +                                   \
     zx_number(zx_get(data, (offset) + 1)) * 256 + zx_number(zx_get(data, (offset))))

static Value read_int(Value unused, Value args) {
  (void)unused;
  Value cursor = zx_get(args, 0), data = zx_get(cursor, 0);
  double at = zx_number(zx_get(cursor, 1));
  double length = zx_length(data);
  if (at + 4 > length) {
    short_read(cursor, length);
  }
  zx_set(cursor, 1, at + 4);
  return WORD_AT(data, at);
}

/* Streams supply the tag through their read hook. A private cursor can
 * also consume the complete payload of an integer or a byte string here.
 * Reserve other slots before recursion so back references see the parent. */
static Value next_record(Value unused, Value args) {
  (void)unused;
  Value reader = zx_get(args, 0), pending = zx_get(args, 1);
  int buffered = zx_length(args) == 2;
  Value cursor = zx_get(reader, "stream"), data = zx_undefined();
  double at = 0, length = 0;
  int code;
  if (buffered) {
    data = zx_get(cursor, 0);
    at = zx_number(zx_get(cursor, 1));
    length = zx_length(data);
    if (at >= length) {
      py_throw("EOFError", "EOF read where object expected");
    }
    code = (int)zx_number(zx_get(data, at));
    at++;
    zx_set(cursor, 1, at);
  } else {
    code = (int)zx_number(zx_get(args, 2));
  }
  int tag = code & 127;
  if (tag == 'N') {
    return zx_null();
  }
  if (tag == 'T' || tag == 'F') {
    return zx_bool(tag == 'T');
  }
  if (buffered && (tag == 'i' || tag == 's')) {
    if (at + 4 > length) {
      short_read(cursor, length);
    }
    Value value = WORD_AT(data, at);
    at += 4;
    if (tag == 's') {
      zx_set(cursor, 1, at);
      double size = zx_number(value);
      if (size < 0) {
        py_throw("ValueError", "bad marshal data (bytes object size out of range)");
      }
      if (at + size > length) {
        short_read(cursor, length);
      }
      value = slice_bytes(data, at, at + size);
      at += size;
    }
    zx_set(cursor, 1, at);
    if (code & 128) {
      zxv_append(zx_get(reader, "refs"), value);
    }
    return value;
  }
  Value slot = zx_null();
  if ((code & 128) && tag != '0' && tag != '.' && tag != 'S' && tag != 'r') {
    Value refs = zx_get(reader, "refs");
    slot = zx(zx_length(refs));
    zxv_append(refs, pending);
  }
  zx_set(reader, "tag", zxv_char(tag));
  zx_set(reader, "slot", slot);
  return pending;
}

/* Leave a partial record, unresolved reference or nested object at its tag.
 * The recursive reader owns diagnostics and fixups for unfinished tuples. */
static Value read_items(Value unused, Value args) {
  (void)unused;
  Value reader = zx_get(args, 0), values = zx_get(args, 1), pending = zx_get(args, 3);
  Value cursor = zx_get(reader, "stream"), data = zx_get(cursor, 0),
        refs = zx_get(reader, "refs");
  size_t length = (size_t)zx_length(data), at = (size_t)zx_number(zx_get(cursor, 1));
  size_t count = (size_t)zx_length(values), total = (size_t)zx_number(zx_get(args, 2));
  while (count < total && at < length) {
    int code = (int)zx_number(zx_get(data, at)), tag = code & 127;
    Value item;
    if (tag == 'i' || tag == 'r') {
      if (length - at < 5) {
        break;
      }
      item = WORD_AT(data, at + 1);
      if (tag == 'r') {
        double index = zx_number(item);
        if (index < 0 || index >= zx_length(refs)) {
          break;
        }
        item = zx_get(refs, index);
        if (zxv_same(item, pending)) {
          break;
        }
      } else if (code & 128) {
        zxv_append(refs, item);
      }
      at += 5;
    } else if (tag == 'N' || tag == 'T' || tag == 'F') {
      item = tag == 'N' ? zx_null() : zx_bool(tag == 'T');
      at++;
    } else {
      break;
    }
    zxv_append(values, item);
    count++;
  }
  zx_set(cursor, 1, at);
  return zx(count);
}

#undef WORD_AT

static void zx_module_init(void) {
  zxv_export("read_digits", zxv_bind(read_digits, zx_undefined()));
  zxv_export("write_digits", zxv_bind(write_digits, zx_undefined()));
  zxv_export("next_record", zxv_bind(next_record, zx_undefined()));
  zxv_export("file_cursor", zxv_bind(file_cursor, zx_undefined()));
  zxv_export("reader", zxv_bind(reader, zx_undefined()));
  zxv_export("finish", zxv_bind(finish, zx_undefined()));
  zxv_export("writer", zxv_bind(writer, zx_undefined()));
  zxv_export("take", zxv_bind(take, zx_undefined()));
  zxv_export("read_byte", zxv_bind(read_byte, zx_undefined()));
  zxv_export("read_int", zxv_bind(read_int, zx_undefined()));
  zxv_export("read_items", zxv_bind(read_items, zx_undefined()));
}
