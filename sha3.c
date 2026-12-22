/* Python object and argument semantics over the shared FIPS 202 core. */
#include "../crypto/sha3.h"
#include "py_common.h"
#include <zx.h>

static const char *const names[] = {"sha3_224", "sha3_256",  "sha3_384",
                                    "sha3_512", "shake_128", "shake_256"};
static const unsigned rates[] = {144, 136, 104, 72, 168, 136};
static const unsigned sizes[] = {28, 32, 48, 64, 0, 0};

static void load(Value ctx, ZxSha3 *s) {
  Value bytes = zx_get(ctx, "state");
  uint8_t *out = (uint8_t *)s;
  for (unsigned i = 0; i < sizeof *s; i++) {
    out[i] = (uint8_t)zx_number(zx_get(bytes, i));
  }
}

static void save(Value ctx, const ZxSha3 *s) {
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
  ZxSha3 state;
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
    zx_sha3_update(&state, block, n);
    offset += n;
  }
  save(ctx, &state);
  return zx_null();
}

static Value output(Value ctx, Value args, int hex) {
  unsigned kind = (unsigned)zx_number(zx_get(ctx, "kind"));
  size_t n = sizes[kind];
  if (kind < 4) {
    empty(args);
  } else {
    Value kw;
    if (py_split_args(args, &kw) != 1 || !py_absent(kw)) {
      py_throw("TypeError", "expected one length");
    }
    Value value = zx_get(args, 0);
    if (!zxv_is_number(value) || !isfinite(zx_number(value)) ||
        floor(zx_number(value)) != zx_number(value)) {
      py_throw("TypeError", "length must be an integer");
    }
    double length = zx_number(value);
    if (length < 0 || length > 4294967295.0) {
      py_throw("ValueError", "length is too large");
    }
    n = (size_t)length;
  }
  if (hex && n > (SIZE_MAX - 1) / 2) {
    py_throw("OverflowError", "digest is too large");
  }
  uint8_t *bytes = malloc(n ? n : 1);
  if (!bytes) {
    py_throw("MemoryError", "digest allocation failed");
  }
  ZxSha3 state;
  load(ctx, &state);
  zx_sha3_digest(&state, kind < 4 ? 0x06 : 0x1f, bytes, n);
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
  Value h = zx_props("$type", zx_get(ctx, "type"), "name", zxv_string(names[kind]),
                     "digest_size", sizes[kind], "block_size", rates[kind]);
  zx_set(h, "update", zxv_bind(update, ctx));
  zx_set(h, "digest", zxv_bind(digest, ctx));
  zx_set(h, "hexdigest", zxv_bind(hexdigest, ctx));
  zx_set(h, "copy", zxv_bind(copy_hash, ctx));
  zx_set(h, "__setattr__", zxv_bind(readonly, zx_null()));
  zx_set(h, "__delattr__", zx_get(h, "__setattr__"));
  return h;
}

static Value create(Value spec, Value args) {
  static const char *const fields[] = {"data", "usedforsecurity", "string"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 1) {
    py_throw("TypeError", "too many positional arguments");
  }
  py_validate_keywords(kw, n, fields, 3);
  Value data = py_arg(args, n, 0, kw, "data", zx_undefined());
  Value legacy = py_arg(args, n, 2, kw, "string", zx_undefined());
  if (!py_absent(legacy)) {
    if (!py_absent(data)) {
      py_throw("TypeError", "duplicate data argument");
    }
    data = legacy;
  }
  unsigned kind = (unsigned)zx_number(zx_get(spec, "kind"));
  ZxSha3 state;
  zx_sha3_init(&state, rates[kind]);
  Value ctx = zx_props("kind", kind, "type", zx_get(spec, "type"));
  save(ctx, &state);
  if (!zx_equal(data, zx_undefined())) {
    update(ctx, zx_list(data));
  }
  return hash_object(ctx);
}

static Value constructor(unsigned kind) {
  Value spec = zx_props("kind", kind), result = zxv_bind(create, spec);
  zx_set(result, "__name__", zxv_string(names[kind]));
  zx_set(result, "__module__", "_sha3");
  zx_set(spec, "type", result);
  return result;
}

static void zx_module_init(void) {
  zxv_type_source(
      "export interface Sha3Hash { readonly name: string; readonly digest_size: "
      "number; readonly block_size: number; update(data: Uint8Array): void; "
      "copy(): Sha3Hash; digest(length?: number): Uint8Array; "
      "hexdigest(length?: number): string; }\n"
      "export declare const sha3_224: (data?: Uint8Array) => Sha3Hash;\n"
      "export declare const sha3_256: (data?: Uint8Array) => Sha3Hash;\n"
      "export declare const sha3_384: (data?: Uint8Array) => Sha3Hash;\n"
      "export declare const sha3_512: (data?: Uint8Array) => Sha3Hash;\n"
      "export declare const shake_128: (data?: Uint8Array) => Sha3Hash;\n"
      "export declare const shake_256: (data?: Uint8Array) => Sha3Hash;\n");
  zxv_export("sha3_224", constructor(0));
  zxv_export("sha3_256", constructor(1));
  zxv_export("sha3_384", constructor(2));
  zxv_export("sha3_512", constructor(3));
  zxv_export("shake_128", constructor(4));
  zxv_export("shake_256", constructor(5));
}
