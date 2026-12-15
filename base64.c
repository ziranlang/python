#include "py_common.h"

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
  const char *alpha = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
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
      int v = (c >= 'A' && c <= 'Z')   ? (c - 'A')
              : (c >= '2' && c <= '7') ? (c - '2' + 26)
                                       : -1;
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

static void zx_module_init(void) {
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
