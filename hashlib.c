/* Streaming Python hashes. The C99 crypto module owns the block functions.
 * A bound context stores only chaining words and the last partial block.
 * Finalization operates on a local snapshot, including for repeated digest(). */
#include "../crypto/digest32.h"
#include "../crypto/sha512.h"
#include "py_common.h"
#include "py_case.h"
#include <zx.h>

static const char *const names[] = {"sha1",   "sha256", "sha512",
                                    "sha224", "sha384", "md5"};
static const unsigned lengths[] = {20, 32, 64, 28, 48, 16};
static const uint64_t initial384[] = {
    UINT64_C(0xcbbb9d5dc1059ed8), UINT64_C(0x629a292a367cd507),
    UINT64_C(0x9159015a3070dd17), UINT64_C(0x152fecd8f70e5939),
    UINT64_C(0x67332667ffc00b31), UINT64_C(0x8eb44a8768581511),
    UINT64_C(0xdb0c2e0d64f98fa7), UINT64_C(0x47b5481dbefa4fa4)};

static unsigned block_size(ZxCryptoHash kind) {
  return kind == ZX_CRYPTO_SHA384 || kind == ZX_CRYPTO_SHA512 ? 128 : 64;
}

static ZxCryptoHash algorithm(Value ctx) {
  return (ZxCryptoHash)zx_number(zx_get(ctx, "kind"));
}

static void load_bytes(Value data, uint8_t *dest, unsigned n) {
  for (unsigned i = 0; i < n; i++) {
    dest[i] = (uint8_t)zx_number(zx_get(data, i));
  }
}

static Value update(Value ctx, Value args) {
  if (zx_length(args) != 1) {
    py_throw("TypeError", "expected one buffer");
  }
  Value data = py_contiguous_bytes(zx_get(args, 0));
  if (zxv_is_string(data)) {
    py_throw("TypeError", "Strings must be encoded before hashing");
  }
  if (!py_is_bytes(data)) {
    py_throw("TypeError", "object supporting the buffer API required");
  }
  ZxCryptoHash kind = algorithm(ctx);
  unsigned block = block_size(kind), n = (unsigned)zx_length(data);
  Value pending = zx_get(ctx, "tail"), words = zx_get(ctx, "words");
  unsigned used = (unsigned)zx_length(pending);
  uint8_t tail[128];
  uint32_t narrow[8];
  uint64_t wide[8];
  uint8_t *state = block == 64 ? (uint8_t *)narrow : (uint8_t *)wide;
  load_bytes(words, state, block / 2);
  load_bytes(pending, tail, used);
  for (unsigned i = 0; i < n; i++) {
    tail[used++] = (uint8_t)zx_number(zx_get(data, i));
    if (used == block) {
      if (block == 64) {
        zx_digest32_block(kind, narrow, tail);
      } else {
        zx_sha512_compress(wide, tail);
      }
      used = 0;
    }
  }
  // Replace immutable snapshots so that copies can safely share them.
  zx_set(ctx, "words", py_make_bytes(state, block / 2));
  zx_set(ctx, "tail", py_make_bytes(tail, used));
  zx_set(ctx, "length", zx_number(zx_get(ctx, "length")) + n);
  return zx_null();
}

static void finish(Value ctx, uint8_t *out) {
  ZxCryptoHash kind = algorithm(ctx);
  Value pending = zx_get(ctx, "tail"), words = zx_get(ctx, "words");
  uint64_t length = (uint64_t)zx_number(zx_get(ctx, "length"));
  unsigned used = (unsigned)zx_length(pending);
  uint8_t tail[128] = {0};
  load_bytes(pending, tail, used);
  if (block_size(kind) == 64) {
    uint32_t state[8];
    load_bytes(words, (uint8_t *)state, 32);
    zx_digest32_finish(kind, state, tail, used, length);
    for (unsigned i = 0; i < lengths[kind]; i++) {
      unsigned pos = kind == ZX_CRYPTO_MD5 ? i % 4 : 3 - i % 4;
      out[i] = (uint8_t)(state[i / 4] >> (pos * 8));
    }
  } else {
    uint64_t state[8];
    load_bytes(words, (uint8_t *)state, 64);
    tail[used++] = 128;
    if (used > 112) {
      zx_sha512_compress(state, tail);
      memset(tail, 0, 128);
    }
    tail[119] = (uint8_t)(length >> 61);
    for (unsigned i = 0; i < 8; i++) {
      tail[127 - i] = (uint8_t)((length << 3) >> (8 * i));
    }
    zx_sha512_compress(state, tail);
    for (unsigned i = 0; i < lengths[kind]; i++) {
      out[i] = (uint8_t)(state[i / 8] >> (56 - 8 * (i % 8)));
    }
  }
}

static void check_empty(Value args) {
  if (zx_length(args)) {
    py_throw("TypeError", "expected no arguments");
  }
}

static Value digest(Value ctx, Value args) {
  check_empty(args);
  uint8_t bytes[64];
  finish(ctx, bytes);
  return py_make_bytes(bytes, lengths[algorithm(ctx)]);
}

static Value hexdigest(Value ctx, Value args) {
  check_empty(args);
  uint8_t bytes[64];
  finish(ctx, bytes);
  const char *digits = "0123456789abcdef";
  char text[129];
  unsigned size = lengths[algorithm(ctx)];
  for (unsigned i = 0; i < size; i++) {
    text[2 * i] = digits[bytes[i] >> 4];
    text[2 * i + 1] = digits[bytes[i] & 15];
  }
  text[2 * size] = 0;
  return zxv_string(text);
}

static Value readonly(Value ctx, Value args) {
  (void)ctx;
  (void)args;
  py_throw("AttributeError", "readonly attribute");
  return zx_null();
}

static Value hash_object(Value ctx);

static Value copy_hash(Value ctx, Value args) {
  check_empty(args);
  return hash_object(zx_props("type", zx_get(ctx, "type"), "kind", zx_get(ctx, "kind"),
                              "length", zx_get(ctx, "length"), "words",
                              zx_get(ctx, "words"), "tail", zx_get(ctx, "tail")));
}

static Value hash_object(Value ctx) {
  ZxCryptoHash kind = algorithm(ctx);
  Value h = zx_props("$type", zx_get(ctx, "type"), "name", zxv_string(names[kind]),
                     "digest_size", lengths[kind], "block_size", block_size(kind));
  zx_set(h, "__setattr__", zxv_bind(readonly, zx_null()));
  zx_set(h, "__delattr__", zx_get(h, "__setattr__"));
  zx_set(h, "update", zxv_bind(update, ctx));
  zx_set(h, "copy", zxv_bind(copy_hash, ctx));
  zx_set(h, "digest", zxv_bind(digest, ctx));
  zx_set(h, "hexdigest", zxv_bind(hexdigest, ctx));
  return h;
}

static Value start_hash(ZxCryptoHash kind, Value type, Value data) {
  Value words;
  if (block_size(kind) == 64) {
    uint32_t state[8] = {0};
    zx_digest32_init(kind, state);
    words = py_make_bytes((const uint8_t *)state, 32);
  } else {
    const uint64_t *iv = kind == ZX_CRYPTO_SHA384 ? initial384 : zx_sha512_initial;
    words = py_make_bytes((const uint8_t *)iv, 64);
  }
  Value ctx = zx_props("type", type, "kind", kind, "length", 0, "words", words, "tail",
                       zxv_new_bytes(zx(0)));
  if (!zx_equal(data, zx_undefined())) {
    update(ctx, zx_list(data));
  }
  return hash_object(ctx);
}

static ZxCryptoHash lookup(Value name, Value error) {
  if (!zxv_is_string(name)) {
    py_throw("TypeError", "name must be a string");
  }
  Value lowered = py_lower(name);
  for (unsigned i = 0; i < sizeof names / sizeof *names; i++) {
    if (zx_equal(lowered, names[i]) ||
        (i != ZX_CRYPTO_MD5 && zx_equal(lowered, zx_join("sha-", names[i] + 3)))) {
      return (ZxCryptoHash)i;
    }
  }
  if (!py_absent(error)) {
    zxv_throw(zx_call(error, "[digital envelope routines] unsupported"));
  }
  py_throw_val("ValueError", zx_join("unsupported hash type ", name));
  return (ZxCryptoHash)-1;
}

/* hashlib.new accepts the exact public spelling or a provider alias. Keep
 * BLAKE2 options on the public constructors, just as CPython does. */
static Value extended_hash(Value constructors, Value name, Value args, size_t n,
                           Value kw) {
  if (py_absent(constructors) || !zxv_is_string(name)) {
    return zx_undefined();
  }
  static const char *const aliases[][3] = {{"blake2b", "blake2b512", "blake2b-512"},
                                           {"blake2s", "blake2s256", "blake2s-256"},
                                           {"sha3_224", "sha3-224", NULL},
                                           {"sha3_256", "sha3-256", NULL},
                                           {"sha3_384", "sha3-384", NULL},
                                           {"sha3_512", "sha3-512", NULL},
                                           {"shake_128", "shake-128", "shake128"},
                                           {"shake_256", "shake-256", "shake256"}};
  Value lower = py_lower(name);
  for (size_t i = 0; i < sizeof aliases / sizeof *aliases; i++) {
    int direct = zx_equal(name, aliases[i][0]);
    if (!direct && !zx_equal(lower, aliases[i][1]) &&
        (!aliases[i][2] || !zx_equal(lower, aliases[i][2]))) {
      continue;
    }
    Value forwarded = zx_array();
    if (n > 1) {
      zxv_append(forwarded, zx_get(args, 1));
    }
    if (!py_absent(kw)) {
      if (!direct) {
        static const char *const fields[] = {"name", "data", "usedforsecurity"};
        py_validate_keywords(kw, n, fields, 3);
      }
      Value keys = zxv_keys(kw), options = zx_object();
      for (size_t k = 0; k < (size_t)zx_length(keys); k++) {
        Value key = zx_get(keys, k);
        if (!zx_equal(key, "name")) {
          zx_set(options, key, zx_get(kw, key));
        } else if (n) {
          py_throw("TypeError", "multiple values for argument 'name'");
        }
      }
      zxv_append(forwarded, zx_props("$keywords", options));
    }
    return zxv_call(zx_get(constructors, aliases[i][0]), forwarded);
  }
  return zx_undefined();
}

static Value make_hash(Value spec, Value args) {
  static const char *const fields[] = {"name", "data", "usedforsecurity", "string"};
  Value kw, kind = zx_get(spec, "algorithm");
  size_t n = py_split_args(args, &kw), offset = py_absent(kind) ? 1 : 0;
  if (n > offset + 1) {
    py_throw("TypeError", "too many positional arguments");
  }
  if (offset) {
    Value name = py_require_arg(args, n, 0, kw, "name");
    Value result = extended_hash(zx_get(spec, "constructors"), name, args, n, kw);
    if (!zx_equal(result, zx_undefined())) {
      return result;
    }
  }
  py_validate_keywords(kw, n, fields + 1 - offset, 3 + offset);
  ZxCryptoHash which =
      offset ? lookup(py_require_arg(args, n, 0, kw, "name"), zx_get(spec, "error"))
             : (ZxCryptoHash)zx_number(kind);
  Value data = py_arg(args, n, offset, kw, "data", zx_undefined());
  Value legacy = py_arg(args, n, offset + 2, kw, "string", zx_undefined());
  if (!zx_equal(legacy, zx_undefined())) {
    if (!zx_equal(data, zx_undefined())) {
      py_throw("TypeError", "duplicate data argument");
    }
    data = legacy;
  }
  return start_hash(which, zx_get(spec, "type"), data);
}

static Value file_digest(Value create, Value args) {
  static const char *const keywords[] = {"_bufsize"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n != 2) {
    py_throw("TypeError", "file_digest expects a file and a digest");
  }
  py_validate_keywords(kw, 0, keywords, 1);
  Value file = zx_get(args, 0), kind = zx_get(args, 1);
  Value hash = zxv_is_string(kind) ? zx_call(create, kind) : zx_call(kind);
  // BytesIO exposes all its bytes independently of the current cursor.
  if (!py_absent(zx_get(file, "getbuffer")) || zx_truth(zx_get(file, "$binary"))) {
    Value data = zx_truth(zx_get(file, "$binary")) ? zx_method(file, "getvalue")
                                                   : zx_method(file, "getbuffer");
    zx_method(hash, "update", data);
    return hash;
  }
  int regular = !py_absent(zx_get(file, "$handle")) &&
                zxv_find(zx_get(file, "mode"), zx("b"), 0) >= 0;
  if ((!regular && py_absent(zx_get(file, "readinto"))) ||
      py_absent(zx_get(file, "readable")) || !zx_truth(zx_method(file, "readable"))) {
    py_throw("ValueError", "not a file-like object in binary reading mode.");
  }
  Value size = py_arg(args, n, 2, kw, "_bufsize", zx(262144));
  if (!zxv_is_number(size) || floor(zx_number(size)) != zx_number(size)) {
    py_throw("TypeError", "expected an integer");
  }
  if (zx_number(size) < 0) {
    py_throw("ValueError", "negative count");
  }
  Value buf =
      regular ? zx_null() : zx_call(zx_import("./buffers.c", "bytearray"), size);
  for (;;) {
    Value data;
    if (regular) {
      data = zx_method(file, "read", size);
      if (!zx_length(data)) {
        break;
      }
    } else {
      Value used = zx_method(file, "readinto", buf);
      if (py_absent(used)) {
        py_throw("BlockingIOError", "I/O operation would block.");
      }
      if (!zx_truth(used)) {
        break;
      }
      data = zx_method(zx_method(buf, "$bytes"), "slice", 0, used);
    }
    zx_method(hash, "update", data);
  }
  return hash;
}

static Value no_instances(Value ctx, Value args) {
  (void)ctx;
  (void)args;
  py_throw("TypeError", "cannot create hash type directly");
  return zx_null();
}

static Value opaque(const char *module, const char *name) {
  Value type = zxv_bind(no_instances, zx_null());
  zx_set(type, "__module__", module);
  zx_set(type, "__name__", name);
  return type;
}

static Value unsupported(Value type, Value args) {
  return zx_props("kind", "UnsupportedDigestmodError", "$type", zx_get(type, "class"),
                  "args", py_tuple_from_array(args), "message", zx_get(args, 0));
}

static Value constructor(Value type, unsigned i, Value module, Value name) {
  Value f = zxv_bind(make_hash, zx_props("type", type, "algorithm", i));
  zx_set(f, "__module__", module);
  zx_set(f, "__name__", name);
  return f;
}

static void zx_module_init(void) {
  zxv_type_source(
      "export interface HashState { readonly name: string; readonly "
      "digest_size: number; readonly block_size: number; update(data: "
      "Uint8Array): void; digest(): Uint8Array; hexdigest(): string; copy(): "
      "HashState; }\n"
      "export declare const create: (name: string, data?: Uint8Array) => "
      "HashState;\n"
      "export declare const file_digest: (file: any, digest: string | (() => "
      "HashState)) => HashState;\n"
      "export declare const algorithms_available: Set<string>;\n"
      "export declare const algorithms_guaranteed: Set<string>;\n"
      "export declare const md5: (data?: Uint8Array) => HashState;\n"
      "export declare const sha1: (data?: Uint8Array) => HashState;\n"
      "export declare const sha224: (data?: Uint8Array) => HashState;\n"
      "export declare const sha256: (data?: Uint8Array) => HashState;\n"
      "export declare const sha384: (data?: Uint8Array) => HashState;\n"
      "export declare const sha512: (data?: Uint8Array) => HashState;\n"
      "export interface ShakeState { readonly name: string; readonly digest_size: "
      "number; readonly block_size: number; update(data: Uint8Array): void; "
      "digest(length: number): Uint8Array; hexdigest(length: number): string; copy(): "
      "ShakeState; }\n"
      "export declare const blake2b: (data?: Uint8Array) => HashState;\n"
      "export declare const blake2s: (data?: Uint8Array) => HashState;\n"
      "export declare const sha3_224: (data?: Uint8Array) => HashState;\n"
      "export declare const sha3_256: (data?: Uint8Array) => HashState;\n"
      "export declare const sha3_384: (data?: Uint8Array) => HashState;\n"
      "export declare const sha3_512: (data?: Uint8Array) => HashState;\n"
      "export declare const shake_128: (data?: Uint8Array) => ShakeState;\n"
      "export declare const shake_256: (data?: Uint8Array) => ShakeState;\n"
      "export declare const _hashlib: Record<string, any>;\n"
      "export declare const _md5: Record<string, any>;\n"
      "export declare const _sha1: Record<string, any>;\n"
      "export declare const _sha2: Record<string, any>;\n");
  Value type = opaque("_hashlib", "HASH"), ctx = zx_object(),
        error = zxv_bind(unsupported, ctx);
  zx_set(ctx, "class", error);
  zx_set(error, "kind", "UnsupportedDigestmodError");
  zx_set(error, "__name__", "UnsupportedDigestmodError");
  zx_set(error, "__module__", "_hashlib");
  Value registry = zx_import("./exception_registry.c", "registry");
  zx_set(error, "__base__", zx_get(zx_get(registry, "types"), "ValueError"));
  Value constructors = zx_object();
  Value create =
      zxv_bind(make_hash, zx_props("type", type, "constructors", constructors));
  Value low =
      zx_props("__name__", "_hashlib", "HASH", type, "UnsupportedDigestmodError", error,
               "new", zxv_bind(make_hash, zx_props("type", type, "error", error)));
  Value md5 = zx_props("__name__", "_md5"), sha1 = zx_props("__name__", "_sha1"),
        sha2 = zx_props("__name__", "_sha2");
  Value algorithms = zx_array();
  static const char *const classes[] = {"SHA1Type",   "SHA256Type", "SHA512Type",
                                        "SHA224Type", "SHA384Type", "MD5Type"};
  for (unsigned i = 0; i < sizeof names / sizeof *names; i++) {
    Value name = zxv_string(names[i]), full = zx_join("openssl_", name);
    zxv_append(algorithms, name);
    zx_set(low, full, constructor(type, i, zx("_hashlib"), full));
    Value m = i == ZX_CRYPTO_MD5 ? md5 : i == ZX_CRYPTO_SHA1 ? sha1 : sha2;
    const char *label = i == ZX_CRYPTO_MD5    ? "_md5"
                        : i == ZX_CRYPTO_SHA1 ? "_sha1"
                                              : "_sha2";
    Value cls = opaque(label, i == ZX_CRYPTO_MD5 || i == ZX_CRYPTO_SHA1 ? names[i]
                                                                        : classes[i]);
    zx_set(m, classes[i], cls);
    zx_set(m, name, constructor(cls, i, zxv_string(label), name));
  }
  zx_set(constructors, "blake2b", zxv_import("./blake2.c", "blake2b"));
  zx_set(constructors, "blake2s", zxv_import("./blake2.c", "blake2s"));
  zx_set(constructors, "sha3_224", zxv_import("./sha3.c", "sha3_224"));
  zx_set(constructors, "sha3_256", zxv_import("./sha3.c", "sha3_256"));
  zx_set(constructors, "sha3_384", zxv_import("./sha3.c", "sha3_384"));
  zx_set(constructors, "sha3_512", zxv_import("./sha3.c", "sha3_512"));
  zx_set(constructors, "shake_128", zxv_import("./sha3.c", "shake_128"));
  zx_set(constructors, "shake_256", zxv_import("./sha3.c", "shake_256"));
  Value extra = zxv_keys(constructors);
  for (size_t i = 0; i < (size_t)zx_length(extra); i++) {
    zxv_append(algorithms, zx_get(extra, i));
  }
  zxv_export("blake2b", zx_get(constructors, "blake2b"));
  zxv_export("blake2s", zx_get(constructors, "blake2s"));
  zxv_export("sha3_224", zx_get(constructors, "sha3_224"));
  zxv_export("sha3_256", zx_get(constructors, "sha3_256"));
  zxv_export("sha3_384", zx_get(constructors, "sha3_384"));
  zxv_export("sha3_512", zx_get(constructors, "sha3_512"));
  zxv_export("shake_128", zx_get(constructors, "shake_128"));
  zxv_export("shake_256", zx_get(constructors, "shake_256"));
  zxv_export("create", create);
  zxv_export("file_digest", zxv_bind(file_digest, create));
  zxv_export("algorithms_available", zxv_new_set(algorithms));
  zxv_export("algorithms_guaranteed", zxv_new_set(algorithms));
  zxv_export("md5", zx_get(low, "openssl_md5"));
  zxv_export("sha1", zx_get(low, "openssl_sha1"));
  zxv_export("sha224", zx_get(low, "openssl_sha224"));
  zxv_export("sha256", zx_get(low, "openssl_sha256"));
  zxv_export("sha384", zx_get(low, "openssl_sha384"));
  zxv_export("sha512", zx_get(low, "openssl_sha512"));
  zxv_export("_hashlib", low);
  zxv_export("_md5", md5);
  zxv_export("_sha1", sha1);
  zxv_export("_sha2", sha2);
}
