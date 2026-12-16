/* Python object and argument semantics over the shared BLAKE2 core. */
#include "../crypto/blake2.h"
#include "py_common.h"
#include <zx.h>

static const char *const names[] = {"blake2b", "blake2s"};

static void load(Value ctx, ZxBlake2 *s) {
  Value bytes = zx_get(ctx, "state");
  uint8_t *out = (uint8_t *)s;
  for (unsigned i = 0; i < sizeof *s; i++) {
    out[i] = (uint8_t)zx_number(zx_get(bytes, i));
  }
}

static void save(Value ctx, const ZxBlake2 *s) {
  zx_set(ctx, "state", py_make_bytes((const uint8_t *)s, sizeof *s));
}

static void empty(Value args) {
  Value kw;
  if (py_split_args(args, &kw) || !py_absent(kw)) {
    py_throw("TypeError", "expected no arguments");
  }
}

static Value update(Value ctx, Value args) {
  Value kw;
  if (py_split_args(args, &kw) != 1 || !py_absent(kw)) {
    py_throw("TypeError", "expected one buffer");
  }
  Value data = py_contiguous_bytes(zx_get(args, 0));
  if (zxv_is_string(data)) {
    py_throw("TypeError", "Strings must be encoded before hashing");
  }
  if (!py_is_bytes(data)) {
    py_throw("TypeError", "object supporting the buffer API required");
  }
  ZxBlake2 state;
  load(ctx, &state);
  uint8_t block[256];
  unsigned length = (unsigned)zx_length(data);
  for (unsigned offset = 0; offset < length;) {
    unsigned n = length - offset;
    if (n > sizeof block) {
      n = sizeof block;
    }
    for (unsigned i = 0; i < n; i++) {
      block[i] = (uint8_t)zx_number(zx_get(data, offset + i));
    }
    zx_blake2_update(&state, block, n);
    offset += n;
  }
  save(ctx, &state);
  return zx_null();
}

static Value output(Value ctx, Value args, int hex) {
  unsigned kind = (unsigned)zx_number(zx_get(ctx, "kind"));
  (void)kind;
  empty(args);
  ZxBlake2 state;
  load(ctx, &state);
  size_t n = state.length;
  if (hex && n > (SIZE_MAX - 1) / 2) {
    py_throw("OverflowError", "digest is too large");
  }
  uint8_t *bytes = malloc(n ? n : 1);
  if (!bytes) {
    py_throw("MemoryError", "digest allocation failed");
  }
  zx_blake2_digest(&state, bytes);
  Value result;
  if (hex) {
    char *text = malloc(2 * n + 1);
    if (!text) {
      free(bytes);
      py_throw("MemoryError", "digest allocation failed");
    }
    const char *digits = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
      text[2 * i] = digits[bytes[i] >> 4];
      text[2 * i + 1] = digits[bytes[i] & 15];
    }
    text[2 * n] = 0;
    result = zxv_string(text);
    free(text);
  } else {
    result = py_make_bytes(bytes, n);
  }
  free(bytes);
  return result;
}

static Value digest(Value ctx, Value args) {
  return output(ctx, args, 0);
}

static Value hexdigest(Value ctx, Value args) {
  return output(ctx, args, 1);
}

static Value hash_object(Value ctx);

static Value copy_hash(Value ctx, Value args) {
  empty(args);
  return hash_object(zx_props("kind", zx_get(ctx, "kind"), "type", zx_get(ctx, "type"),
                              "state", zx_get(ctx, "state")));
}

static Value readonly(Value ctx, Value args) {
  (void)ctx;
  (void)args;
  py_throw("AttributeError", "readonly attribute");
  return zx_null();
}

static Value hash_object(Value ctx) {
  unsigned kind = (unsigned)zx_number(zx_get(ctx, "kind"));
  ZxBlake2 state;
  load(ctx, &state);
  Value h = zx_props("$type", zx_get(ctx, "type"), "name", zxv_string(names[kind]),
                     "digest_size", state.length, "block_size", kind ? 64 : 128);
  zx_set(h, "update", zxv_bind(update, ctx));
  zx_set(h, "digest", zxv_bind(digest, ctx));
  zx_set(h, "hexdigest", zxv_bind(hexdigest, ctx));
  zx_set(h, "copy", zxv_bind(copy_hash, ctx));
  zx_set(h, "__setattr__", zxv_bind(readonly, zx_null()));
  zx_set(h, "__delattr__", zx_get(h, "__setattr__"));
  return h;
}

static double integer(Value value) {
  if (!zxv_is_number(value) && !zx_equal(zxv_typeof(value), "boolean")) {
    Value method = py_absent(value) ? zx_undefined() : zx_get(value, "__index__");
    if (!zx_equal(zxv_typeof(method), "function")) {
      py_throw("TypeError", "object cannot be interpreted as an integer");
    }
    value = zxv_call0(method);
  }
  double n = zx_number(value);
  if ((!zxv_is_number(value) && !zx_equal(zxv_typeof(value), "boolean")) ||
      !isfinite(n) || floor(n) != n) {
    py_throw("TypeError", "object cannot be interpreted as an integer");
  }
  return n;
}

static double parameter(Value kw, const char *name, double fallback, double minimum,
                        double maximum, int overflow) {
  Value value = py_arg(zx_array(), 0, 0, kw, name, zxv_number(fallback));
  double n = integer(value);
  if (!overflow && (n < -2147483648.0 || n > 2147483647.0)) {
    py_throw("OverflowError", "integer does not fit in a C int");
  }
  if (n < minimum || n > maximum) {
    py_throw(overflow && n > maximum ? "OverflowError" : "ValueError",
             "parameter out of range");
  }
  return n;
}

static Value buffer(Value value) {
  Value data = py_contiguous_bytes(value);
  if (!py_is_bytes(data)) {
    py_throw("TypeError", "object supporting the buffer API required");
  }
  return data;
}

static void little(uint8_t *out, double value, unsigned length) {
  for (unsigned i = 0; i < length; i++) {
    out[i] = (uint8_t)fmod(value, 256);
    value = floor(value / 256);
  }
}

static Value create(Value spec, Value args) {
  static const char *const fields[] = {"data",
                                       "digest_size",
                                       "key",
                                       "salt",
                                       "person",
                                       "fanout",
                                       "depth",
                                       "leaf_size",
                                       "node_offset",
                                       "node_depth",
                                       "inner_size",
                                       "last_node",
                                       "usedforsecurity",
                                       "string"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 1) {
    py_throw("TypeError", "too many positional arguments");
  }
  py_validate_keywords(kw, n, fields, 14);
  unsigned small = (unsigned)zx_number(zx_get(spec, "kind"));
  unsigned maximum = small ? 32 : 64, salt_size = small ? 8 : 16;
  Value data = py_arg(args, n, 0, kw, "data", zx_undefined());
  Value legacy = py_arg(args, n, 1, kw, "string", zx_undefined());
  if (!zx_equal(legacy, zx_undefined())) {
    if (!zx_equal(data, zx_undefined())) {
      py_throw("TypeError", "duplicate data argument");
    }
    data = legacy;
  }
  Value key = buffer(py_arg(args, n, 1, kw, "key", py_make_bytes(NULL, 0)));
  Value salt = buffer(py_arg(args, n, 1, kw, "salt", py_make_bytes(NULL, 0)));
  Value person = buffer(py_arg(args, n, 1, kw, "person", py_make_bytes(NULL, 0)));
  if (zx_length(key) > maximum || zx_length(salt) > salt_size ||
      zx_length(person) > salt_size) {
    py_throw("ValueError", "key, salt or personalization is too long");
  }
  uint8_t parameters[64] = {0}, key_bytes[64] = {0};
  parameters[0] = (uint8_t)parameter(kw, "digest_size", maximum, 1, maximum, 0);
  parameters[1] = (uint8_t)zx_length(key);
  parameters[2] = (uint8_t)parameter(kw, "fanout", 1, 0, 255, 0);
  parameters[3] = (uint8_t)parameter(kw, "depth", 1, 1, 255, 0);
  little(parameters + 4, parameter(kw, "leaf_size", 0, 0, 4294967295.0, 1), 4);
  double offset = parameter(kw, "node_offset", 0, 0,
                            small ? 281474976710655.0 : 18446744073709549568.0, 1);
  little(parameters + 8, offset, small ? 6 : 8);
  parameters[small ? 14 : 16] = (uint8_t)parameter(kw, "node_depth", 0, 0, 255, 0);
  parameters[small ? 15 : 17] = (uint8_t)parameter(kw, "inner_size", 0, 0, maximum, 0);
  for (unsigned i = 0; i < zx_length(key); i++) {
    key_bytes[i] = (uint8_t)zx_number(zx_get(key, i));
  }
  for (unsigned i = 0; i < zx_length(salt); i++) {
    parameters[(small ? 16 : 32) + i] = (uint8_t)zx_number(zx_get(salt, i));
  }
  for (unsigned i = 0; i < zx_length(person); i++) {
    parameters[(small ? 24 : 48) + i] = (uint8_t)zx_number(zx_get(person, i));
  }
  unsigned last = zx_truth(py_arg(args, n, 1, kw, "last_node", zx_bool(0)));
  ZxBlake2 state;
  zx_blake2_init(&state, small, parameters, key_bytes, last);
  zx_blake2_clear(key_bytes, sizeof key_bytes);
  Value ctx = zx_props("kind", small, "type", zx_get(spec, "type"));
  save(ctx, &state);
  if (!zx_equal(data, zx_undefined())) {
    update(ctx, zx_list(data));
  }
  return hash_object(ctx);
}

static Value constructor(unsigned kind) {
  Value spec = zx_props("kind", kind), result = zxv_bind(create, spec);
  zx_set(result, "__name__", zxv_string(names[kind]));
  zx_set(result, "__module__", "_blake2");
  zx_set(result, "SALT_SIZE", kind ? 8 : 16);
  zx_set(result, "PERSON_SIZE", kind ? 8 : 16);
  zx_set(result, "MAX_KEY_SIZE", kind ? 32 : 64);
  zx_set(result, "MAX_DIGEST_SIZE", kind ? 32 : 64);
  zx_set(spec, "type", result);
  return result;
}

static void zx_module_init(void) {
  zxv_type_source("export interface Blake2Hash { readonly name: string; readonly "
                  "digest_size: number; readonly block_size: number; "
                  "update(data: Uint8Array): void; copy(): Blake2Hash; "
                  "digest(): Uint8Array; hexdigest(): string; }");
  zxv_export("blake2b", constructor(0), "(data?: Uint8Array) => Blake2Hash");
  zxv_export("blake2s", constructor(1), "(data?: Uint8Array) => Blake2Hash");
  zxv_export("BLAKE2B_SALT_SIZE", zxv_number(16), "number");
  zxv_export("BLAKE2B_PERSON_SIZE", zxv_number(16), "number");
  zxv_export("BLAKE2B_MAX_KEY_SIZE", zxv_number(64), "number");
  zxv_export("BLAKE2B_MAX_DIGEST_SIZE", zxv_number(64), "number");
  zxv_export("BLAKE2S_SALT_SIZE", zxv_number(8), "number");
  zxv_export("BLAKE2S_PERSON_SIZE", zxv_number(8), "number");
  zxv_export("BLAKE2S_MAX_KEY_SIZE", zxv_number(32), "number");
  zxv_export("BLAKE2S_MAX_DIGEST_SIZE", zxv_number(32), "number");
}
