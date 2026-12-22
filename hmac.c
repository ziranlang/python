/* Python's keyed hash objects keep independent inner and outer digest states.
 * A digest reads a copy so callers can branch or update after inspecting it. */
#include "py_common.h"
#include <zx.h>

static Value construct(Value method) {
  if (zxv_is_string(method)) {
    return zx_call(zx_import("./hashlib.c", "create"), method);
  }
  if (zx_equal(zxv_typeof(method), "function")) {
    return zx_call(method);
  }
  return zx_method(method, "new");
}

static Value mac_object(Value ctx);

static Value mac_copy(Value ctx, Value args) {
  if (zx_length(args)) {
    py_throw("TypeError", "copy takes no arguments");
  }
  return mac_object(zx_props("inner", zx_method(zx_get(ctx, "inner"), "copy"), "outer",
                             zx_method(zx_get(ctx, "outer"), "copy"), "type",
                             zx_get(ctx, "type")));
}

static Value mac_update(Value ctx, Value args) {
  static const char *const fields[] = {"msg"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 1) {
    py_throw("TypeError", "expected one argument");
  }
  py_validate_keywords(kw, n, fields, 1);
  return zx_method(zx_get(ctx, "inner"), "update",
                   py_require_arg(args, n, 0, kw, "msg"));
}

static Value mac_finish(Value ctx, Value args) {
  if (zx_length(args)) {
    py_throw("TypeError", "digest takes no arguments");
  }
  Value pair = zx_get(ctx, "pair"), outer = zx_method(zx_get(pair, "outer"), "copy");
  zx_method(outer, "update", zx_method(zx_get(pair, "inner"), "digest"));
  return zx_truth(zx_get(ctx, "hex")) ? zx_method(outer, "hexdigest")
                                      : zx_method(outer, "digest");
}

static Value mac_object(Value ctx) {
  Value inner = zx_get(ctx, "inner");
  Value h =
      zx_props("$type", zx_get(ctx, "type"), "name",
               zx_join("hmac-", zx_get(inner, "name")), "digest_size",
               zx_get(inner, "digest_size"), "block_size", zx_get(inner, "block_size"));
  zx_set(h, "copy", zxv_bind(mac_copy, ctx));
  zx_set(h, "update", zxv_bind(mac_update, ctx));
  zx_set(h, "digest", zxv_bind(mac_finish, zx_props("pair", ctx, "hex", 0)));
  zx_set(h, "hexdigest", zxv_bind(mac_finish, zx_props("pair", ctx, "hex", 1)));
  return h;
}

static Value create_mac(Value spec, Value args) {
  static const char *const names[] = {"key", "msg", "digestmod"};
  static const char *const single[] = {"key", "msg", "digest"};
  int once = zx_truth(zx_get(spec, "once"));
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 3) {
    py_throw("TypeError", "too many positional arguments");
  }
  py_validate_keywords(kw, n, once ? single : names, 3);
  Value key = py_require_arg(args, n, 0, kw, "key");
  Value msg = once ? py_require_arg(args, n, 1, kw, "msg")
                   : py_arg(args, n, 1, kw, "msg", zx_null());
  Value method = once ? py_require_arg(args, n, 2, kw, "digest")
                      : py_arg(args, n, 2, kw, "digestmod", zx_null());
  if (!py_is_bytes(key)) {
    if (once || (!py_absent(key) && zx_truth(zx_get(key, "$buffer")) &&
                 !py_absent(zx_get(key, "append")))) {
      key = py_contiguous_bytes(key);
    }
    if (!py_is_bytes(key)) {
      const char *kind = zxv_is_string(key)   ? "str"
                         : zxv_is_array(key)  ? "list"
                         : zxv_is_number(key) ? "int"
                         : py_absent(key)     ? "NoneType"
                                              : "memoryview";
      py_throw_val("TypeError",
                   zx_join("key: expected bytes or bytearray, but got '", kind, "'"));
    }
  }
  if (!zx_truth(method)) {
    py_throw("TypeError", "Missing required argument 'digestmod'.");
  }
  Value inner = construct(method), outer = construct(method);
  double size = zx_number(zx_get(inner, "block_size"));
  if (!(size >= 16 && floor(size) == size && size <= 2147483647)) {
    py_throw("TypeError", "invalid hash block size");
  }
  if (zx_length(key) > size) {
    Value tmp = construct(method);
    zx_method(tmp, "update", key);
    key = zx_method(tmp, "digest");
  }
  Value pad = zxv_new_bytes(zx(size));
  for (unsigned i = 0; i < size; i++) {
    unsigned byte = i < zx_length(key) ? (unsigned)zx_number(zx_get(key, i)) : 0;
    zx_set(pad, i, byte ^ 0x36);
  }
  zx_method(inner, "update", pad);
  for (unsigned i = 0; i < size; i++) {
    zx_set(pad, i, (unsigned)zx_number(zx_get(pad, i)) ^ 0x36 ^ 0x5c);
  }
  zx_method(outer, "update", pad);
  if (once || !py_absent(msg)) {
    zx_method(inner, "update", msg);
  }
  Value h = mac_object(
      zx_props("inner", inner, "outer", outer, "type", zx_get(spec, "type")));
  return once ? zx_method(h, "digest") : h;
}

/* Examine every unit of both operands, even after a mismatch. */
static Value compare_digest(Value unused, Value args) {
  (void)unused;
  if (zx_length(args) != 2) {
    py_throw("TypeError", "expected two arguments");
  }
  Value a = zx_get(args, 0), b = zx_get(args, 1);
  int text = zxv_is_string(a) && zxv_is_string(b);
  if (!text) {
    a = py_contiguous_bytes(a);
    b = py_contiguous_bytes(b);
    if (!py_is_bytes(a) || !py_is_bytes(b)) {
      py_throw("TypeError", "expected two ASCII strings or two buffers");
    }
  }
  unsigned m = (unsigned)zx_length(a), n = (unsigned)zx_length(b);
  unsigned different = m ^ n, high = 0;
  for (unsigned i = 0; i < m || i < n; i++) {
    unsigned x = i >= m ? 0
                 : text ? (unsigned)zx_char_code(a, i)
                        : (unsigned)zx_number(zx_get(a, i));
    unsigned y = i >= n ? 0
                 : text ? (unsigned)zx_char_code(b, i)
                        : (unsigned)zx_number(zx_get(b, i));
    different |= x ^ y;
    high |= x | y;
  }
  if (text && high >= 128) {
    py_throw("TypeError",
             "comparing strings with non-ASCII characters is not supported");
  }
  return zx_bool(different == 0);
}

static Value no_mac(Value ctx, Value args) {
  (void)ctx;
  (void)args;
  py_throw("TypeError", "cannot create HMAC directly");
  return zx_null();
}

static void zx_module_init(void) {
  zxv_type_source(
      "export interface MacState { readonly name: string; readonly digest_size: "
      "number; readonly block_size: number; update(data: Uint8Array): void; "
      "digest(): Uint8Array; hexdigest(): string; copy(): MacState; }\n"
      "export declare const create: (key: Uint8Array, msg?: Uint8Array, "
      "digestmod?: string | (() => any)) => MacState;\n"
      "export declare const HMAC: (key: Uint8Array, msg?: Uint8Array, "
      "digestmod?: string | (() => any)) => MacState;\n"
      "export declare const digest: (key: Uint8Array, msg: Uint8Array, digest: "
      "string | (() => any)) => Uint8Array;\n"
      "export declare const compare_digest: (a: string | Uint8Array, b: string "
      "| Uint8Array) => boolean;\n"
      "export declare const trans_5C: Uint8Array;\n"
      "export declare const trans_36: Uint8Array;\n"
      "export declare const digest_size: null;\n"
      "export declare const _HMAC: any;\n"
      "export declare const _hmac_new: (key: Uint8Array, msg: Uint8Array, "
      "digestmod: string) => MacState;\n");
  Value spec = zx_object(), type = zxv_bind(create_mac, spec);
  zx_set(type, "__name__", "HMAC");
  zx_set(type, "blocksize", 64);
  zx_set(type, "__module__", "hmac");
  zx_set(spec, "type", type);
  Value low = zxv_bind(no_mac, zx_null());
  zx_set(low, "__name__", "HMAC");
  zx_set(low, "__module__", "_hashlib");
  zxv_export("create", zxv_bind(create_mac, spec));
  zxv_export("HMAC", type);
  zxv_export("digest", zxv_bind(create_mac, zx_props("once", 1)));
  zxv_export("compare_digest", zxv_bind(compare_digest, zx_null()));
  Value outer = zxv_new_bytes(zx(256)), inner = zxv_new_bytes(zx(256));
  for (unsigned i = 0; i < 256; i++) {
    zx_set(outer, i, i ^ 0x5c);
    zx_set(inner, i, i ^ 0x36);
  }
  zxv_export("trans_5C", outer);
  zxv_export("trans_36", inner);
  zxv_export("digest_size", zx_null());
  zxv_export("_HMAC", low);
  zxv_export("_hmac_new", zxv_bind(create_mac, zx_props("type", low)));
}
