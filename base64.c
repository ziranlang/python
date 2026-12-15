#include "py_common.h"
#include <zx.h>

static zx_value b64_encode_impl(zx_value args, int urlsafe) {
  size_t len = 0;
  uint8_t *in = py_bytes_data(zxv_get(args, zxv_number(0)), &len);
  const char *alpha =
      urlsafe ? "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
              : "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t out_len = ((len + 2) / 3) * 4;
  uint8_t *out = (uint8_t *)malloc(out_len ? out_len : 1);
  size_t pos = 0;
  for (size_t i = 0; i < len; i += 3) {
    uint32_t v = ((uint32_t)in[i]) << 16;
    if (i + 1 < len) {
      v |= ((uint32_t)in[i + 1]) << 8;
    }
    if (i + 2 < len) {
      v |= (uint32_t)in[i + 2];
    }
    out[pos++] = (uint8_t)alpha[(v >> 18) & 63];
    out[pos++] = (uint8_t)alpha[(v >> 12) & 63];
    out[pos++] = (i + 1 < len) ? (uint8_t)alpha[(v >> 6) & 63] : '=';
    out[pos++] = (i + 2 < len) ? (uint8_t)alpha[v & 63] : '=';
  }
  zx_value res = py_make_bytes(out, pos);
  free(in);
  free(out);
  return res;
}

static int b64_val(unsigned char c, int urlsafe) {
  if (c >= 'A' && c <= 'Z') {
    return c - 'A';
  }
  if (c >= 'a' && c <= 'z') {
    return c - 'a' + 26;
  }
  if (c >= '0' && c <= '9') {
    return c - '0' + 52;
  }
  if (urlsafe) {
    if (c == '-') {
      return 62;
    }
    if (c == '_') {
      return 63;
    }
  } else {
    if (c == '+') {
      return 62;
    }
    if (c == '/') {
      return 63;
    }
  }
  return -1;
}

static zx_value b64_decode_impl(zx_value args, int urlsafe) {
  zx_value src_val = zxv_get(args, zxv_number(0));
  size_t len = 0;
  uint8_t *in = zxv_is_string(src_val) ? (uint8_t *)py_cstr(src_val, &len)
                                       : py_bytes_data(src_val, &len);
  uint8_t *out = (uint8_t *)malloc(len + 1);
  size_t pos = 0;
  int buf[4];
  int bi = 0, pad = 0;
  for (size_t i = 0; i < len; i++) {
    unsigned char c = in[i];
    if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
      continue;
    }
    if (c == '=') {
      buf[bi++] = 0;
      pad++;
    } else {
      int v = b64_val(c, urlsafe);
      if (v < 0) {
        free(in);
        free(out);
        py_throw("ValueError", "Invalid base64 character");
      }
      buf[bi++] = v;
    }
    if (bi == 4) {
      uint32_t w = ((uint32_t)buf[0] << 18) | ((uint32_t)buf[1] << 12) |
                   ((uint32_t)buf[2] << 6) | (uint32_t)buf[3];
      out[pos++] = (uint8_t)((w >> 16) & 0xff);
      if (pad < 2) {
        out[pos++] = (uint8_t)((w >> 8) & 0xff);
      }
      if (pad < 1) {
        out[pos++] = (uint8_t)(w & 0xff);
      }
      bi = 0;
      pad = 0;
    }
  }
  zx_value res = py_make_bytes(out, pos);
  free(in);
  free(out);
  return res;
}

static zx_value py_b64encode(zx_value ctx, zx_value args) {
  (void)ctx;
  return b64_encode_impl(args, 0);
}

static zx_value py_b64decode(zx_value ctx, zx_value args) {
  (void)ctx;
  return b64_decode_impl(args, 0);
}

static zx_value py_urlsafe_b64encode(zx_value ctx, zx_value args) {
  (void)ctx;
  return b64_encode_impl(args, 1);
}

static zx_value py_urlsafe_b64decode(zx_value ctx, zx_value args) {
  (void)ctx;
  return b64_decode_impl(args, 1);
}

static zx_value py_b16encode(zx_value ctx, zx_value args) {
  (void)ctx;
  size_t len = 0;
  uint8_t *in = py_bytes_data(zxv_get(args, zxv_number(0)), &len);
  const char *hex = "0123456789ABCDEF";
  uint8_t *out = (uint8_t *)malloc(len * 2 + 1);
  for (size_t i = 0; i < len; i++) {
    out[i * 2] = (uint8_t)hex[in[i] >> 4];
    out[i * 2 + 1] = (uint8_t)hex[in[i] & 0xf];
  }
  zx_value res = py_make_bytes(out, len * 2);
  free(in);
  free(out);
  return res;
}

static int hex_nibble(unsigned char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  return -1;
}

static zx_value py_b16decode(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value src_val = zxv_get(args, zxv_number(0));
  size_t len = 0;
  uint8_t *in = zxv_is_string(src_val) ? (uint8_t *)py_cstr(src_val, &len)
                                       : py_bytes_data(src_val, &len);
  if (len % 2 != 0) {
    free(in);
    py_throw("ValueError", "Odd-length string");
  }
  uint8_t *out = (uint8_t *)malloc(len / 2 + 1);
  for (size_t i = 0; i < len; i += 2) {
    int hi = hex_nibble(in[i]), lo = hex_nibble(in[i + 1]);
    if (hi < 0 || lo < 0) {
      free(in);
      free(out);
      py_throw("ValueError", "Non-hexadecimal digit found");
    }
    out[i / 2] = (uint8_t)((hi << 4) | lo);
  }
  zx_value res = py_make_bytes(out, len / 2);
  free(in);
  free(out);
  return res;
}

static zx_value py_b32encode(zx_value ctx, zx_value args) {
  (void)ctx;
  size_t len = 0;
  uint8_t *in = py_bytes_data(zxv_get(args, zxv_number(0)), &len);
  const char *alpha = zx_truth(ctx) ? "0123456789ABCDEFGHIJKLMNOPQRSTUV"
                                    : "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
  size_t out_len = ((len + 4) / 5) * 8;
  uint8_t *out = (uint8_t *)malloc(out_len ? out_len : 1);
  size_t pos = 0;
  for (size_t i = 0; i < len; i += 5) {
    uint64_t b0 = in[i];
    uint64_t b1 = (i + 1 < len) ? in[i + 1] : 0;
    uint64_t b2 = (i + 2 < len) ? in[i + 2] : 0;
    uint64_t b3 = (i + 3 < len) ? in[i + 3] : 0;
    uint64_t b4 = (i + 4 < len) ? in[i + 4] : 0;
    uint64_t w = (b0 << 32) | (b1 << 24) | (b2 << 16) | (b3 << 8) | b4;
    size_t rem = len - i;
    int chars = rem == 1 ? 2 : rem == 2 ? 4 : rem == 3 ? 5 : rem == 4 ? 7 : 8;
    for (int j = 0; j < 8; j++) {
      out[pos++] = j < chars ? (uint8_t)alpha[(w >> (35 - j * 5)) & 31] : '=';
    }
  }
  zx_value res = py_make_bytes(out, pos);
  free(in);
  free(out);
  return res;
}

static zx_value py_b32decode(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value src_val = zxv_get(args, zxv_number(0));
  size_t len = 0;
  uint8_t *in = zxv_is_string(src_val) ? (uint8_t *)py_cstr(src_val, &len)
                                       : py_bytes_data(src_val, &len);
  uint8_t *out = (uint8_t *)malloc(len + 1);
  size_t pos = 0, bi = 0, pad = 0;
  uint64_t w = 0;
  for (size_t i = 0; i < len; i++) {
    unsigned char c = in[i];
    if (c == '=') {
      w <<= 5;
      bi++;
      pad++;
    } else {
      const char *alpha = zx_truth(ctx) ? "0123456789ABCDEFGHIJKLMNOPQRSTUV"
                                        : "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
      const char *digit = c ? strchr(alpha, c) : NULL;
      int v = digit ? (int)(digit - alpha) : -1;
      if (v < 0) {
        free(in);
        free(out);
        py_throw("ValueError", "Non-base32 digit found");
      }
      w = (w << 5) | (uint64_t)v;
      bi++;
    }
    if (bi == 8) {
      int nbytes = pad == 6 ? 1 : pad == 4 ? 2 : pad == 3 ? 3 : pad == 1 ? 4 : 5;
      for (int j = 0; j < nbytes; j++) {
        out[pos++] = (uint8_t)((w >> (32 - j * 8)) & 0xff);
      }
      w = 0;
      bi = 0;
      pad = 0;
    }
  }
  zx_value res = py_make_bytes(out, pos);
  free(in);
  free(out);
  return res;
}

/* ASCII85, RFC 1924 and Z85 use the same big-endian 32-bit groups. */
static const char *alphabet85(int kind) {
  if (kind == 1) {
    return "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz!#$%&()*+-;<="
           ">?@^_`{|}~";
  }
  if (kind == 2) {
    return "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-:+=^!/"
           "*?&<>()[]{}@%$#";
  }
  return NULL;
}

static Value encode85(Value mode, Value args) {
  int kind = (int)zx_number(mode);
  const char *alphabet = alphabet85(kind);
  size_t n;
  uint8_t *src = py_bytes_data(zx_get(args, 0), &n);
  uint8_t *dst = malloc((n / 4 + 1) * 5);
  size_t used = 0;
  for (size_t i = 0; i < n; i += 4) {
    size_t count = n - i < 4 ? n - i : 4;
    uint32_t word = 0;
    for (size_t j = 0; j < 4; j++) {
      word = (word << 8) | (j < count ? src[i + j] : 0);
    }
    if (!kind && !word && count == 4) {
      dst[used++] = 'z';
      continue;
    }
    for (int j = 4; j >= 0; j--) {
      unsigned digit = word % 85;
      dst[used + j] = alphabet ? alphabet[digit] : '!' + digit;
      word /= 85;
    }
    used += count + 1;
  }
  Value result = py_make_bytes(dst, used);
  free(src);
  free(dst);
  return result;
}

static Value decode85(Value mode, Value args) {
  int kind = (int)zx_number(mode);
  const char *alphabet = alphabet85(kind);
  Value input = zx_get(args, 0);
  size_t n;
  uint8_t *src =
      zxv_is_string(input) ? (uint8_t *)py_cstr(input, &n) : py_bytes_data(input, &n);
  uint8_t *dst = malloc(n * 4 + 4);
  size_t used = 0;
  double word = 0;
  int count = 0;
  for (size_t i = 0; i <= n; i++) {
    if (i == n && !count) {
      break;
    }
    if (i < n) {
      int c = src[i];
      if (!kind && c && strchr(" \t\n\r\v", c)) {
        continue;
      }
      if (!kind && c == 'z' && !count) {
        memset(dst + used, 0, 4);
        used += 4;
        continue;
      }
      const char *digit = alphabet && c ? strchr(alphabet, c) : NULL;
      int value = alphabet ? (digit ? (int)(digit - alphabet) : -1) : c - '!';
      if (value < 0 || value >= 85) {
        free(src);
        free(dst);
        py_throw("ValueError", "invalid base85 digit");
      }
      word = word * 85 + value;
      if (++count < 5) {
        continue;
      }
    }
    for (int j = count; j < 5; j++) {
      word = word * 85 + 84;
    }
    if (word > 4294967295.0) {
      free(src);
      free(dst);
      py_throw("ValueError", "base85 overflow");
    }
    uint32_t bits = (uint32_t)word;
    for (int j = 0; j < count - 1; j++) {
      dst[used++] = (uint8_t)(bits >> (24 - 8 * j));
    }
    count = 0;
    word = 0;
  }
  Value result = py_make_bytes(dst, used);
  free(src);
  free(dst);
  return result;
}

static Value encode_lines(Value ctx, Value args) {
  (void)ctx;
  Value encoded = b64_encode_impl(args, 0);
  size_t n = (size_t)zx_length(encoded), used = 0;
  Value out = zxv_new_bytes(zx(n + (n + 75) / 76));
  for (size_t i = 0; i < n; i++) {
    zx_set(out, used++, zx_get(encoded, i));
    if (i + 1 == n || i % 76 == 75) {
      zx_set(out, used++, 10);
    }
  }
  return out;
}

static Value convert_stream(Value encode, Value args) {
  Value input = zx_get(args, 0), output = zx_get(args, 1);
  for (;;) {
    Value block =
        zx_truth(encode) ? zx_method(input, "read", 57) : zx_method(input, "readline");
    if (!zx_length(block)) {
      break;
    }
    Value converted = zx_truth(encode) ? encode_lines(zx_undefined(), zx_list(block))
                                       : b64_decode_impl(zx_list(block), 0);
    zx_method(output, "write", converted);
  }
  return zx_null();
}

static void zx_module_init(void) {
  zxv_export("encodebytes", zxv_bind(encode_lines, zx_undefined()),
             "(input: Uint8Array) => Uint8Array");
  zxv_export("decodebytes", zxv_bind(py_b64decode, zx_undefined()),
             "(input: Uint8Array) => Uint8Array");
  zxv_export("encode", zxv_bind(convert_stream, zx_bool(1)),
             "(input: any, output: any) => void");
  zxv_export("decode", zxv_bind(convert_stream, zx_bool(0)),
             "(input: any, output: any) => void");
  zxv_export("b32hexencode", zxv_bind(py_b32encode, zx_bool(1)),
             "(s: Uint8Array) => Uint8Array");
  zxv_export("b32hexdecode", zxv_bind(py_b32decode, zx_bool(1)),
             "(s: any) => Uint8Array");
  zxv_export("a85encode", zxv_bind(encode85, zx(0)), "(s: Uint8Array) => Uint8Array");
  zxv_export("a85decode", zxv_bind(decode85, zx(0)), "(s: any) => Uint8Array");
  zxv_export("b85encode", zxv_bind(encode85, zx(1)), "(s: Uint8Array) => Uint8Array");
  zxv_export("b85decode", zxv_bind(decode85, zx(1)), "(s: any) => Uint8Array");
  zxv_export("z85encode", zxv_bind(encode85, zx(2)), "(s: Uint8Array) => Uint8Array");
  zxv_export("z85decode", zxv_bind(decode85, zx(2)), "(s: any) => Uint8Array");

  zxv_export("b64encode", zxv_bind(py_b64encode, zxv_undefined()),
             "(s: Uint8Array) => Uint8Array");
  zxv_export("b64decode", zxv_bind(py_b64decode, zxv_undefined()),
             "(s: any) => Uint8Array");
  zxv_export("standard_b64encode", zxv_bind(py_b64encode, zxv_undefined()),
             "(s: Uint8Array) => Uint8Array");
  zxv_export("standard_b64decode", zxv_bind(py_b64decode, zxv_undefined()),
             "(s: any) => Uint8Array");
  zxv_export("urlsafe_b64encode", zxv_bind(py_urlsafe_b64encode, zxv_undefined()),
             "(s: Uint8Array) => Uint8Array");
  zxv_export("urlsafe_b64decode", zxv_bind(py_urlsafe_b64decode, zxv_undefined()),
             "(s: any) => Uint8Array");
  zxv_export("b16encode", zxv_bind(py_b16encode, zxv_undefined()),
             "(s: Uint8Array) => Uint8Array");
  zxv_export("b16decode", zxv_bind(py_b16decode, zxv_undefined()),
             "(s: any) => Uint8Array");
  zxv_export("b32encode", zxv_bind(py_b32encode, zxv_undefined()),
             "(s: Uint8Array) => Uint8Array");
  zxv_export("b32decode", zxv_bind(py_b32decode, zxv_undefined()),
             "(s: any) => Uint8Array");
}
