#include "py_common.h"
#include <zx.h>

static int nibble(unsigned char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

static Value convert_hex(Value decode, Value args) {
  Value data = zx_get(args, 0);
  size_t length;
  int unpack = zxv_truth(decode);
  data = py_contiguous_bytes(data);
  if (!py_is_bytes(data) && !(unpack && zxv_is_string(data))) {
    py_throw("TypeError", "expected binary data");
  }
  if (zx_length(args) != 1) {
    py_throw("TypeError", "expected one argument");
  }
  uint8_t *input = zxv_is_string(data) ? (uint8_t *)py_cstr(data, &length)
                                       : py_bytes_data(data, &length);
  if (unpack && length % 2) {
    free(input);
    py_throw("Error", "Odd-length string");
  }
  if (!unpack && length > SIZE_MAX / 2) {
    free(input);
    py_throw("OverflowError", "hexadecimal output too large");
  }
  size_t size = unpack ? length / 2 : length * 2;
  Value output = zxv_new_bytes(zxv_number(size));
  const char *hex = "0123456789abcdef";
  for (size_t i = 0; i < size; i++) {
    int byte;
    if (unpack) {
      int hi = nibble(input[2 * i]), lo = nibble(input[2 * i + 1]);
      if (hi < 0 || lo < 0) {
        free(input);
        py_throw("Error", "Non-hexadecimal digit found");
      }
      byte = hi * 16 + lo;
    } else {
      byte = hex[(input[i / 2] >> (i % 2 ? 0 : 4)) & 15];
    }
    zxv_set(output, zxv_number(i), zxv_number(byte));
  }
  free(input);
  return output;
}

static void zx_module_init(void) {
  Value encode = zxv_bind(convert_hex, zx_bool(0));
  Value decode = zxv_bind(convert_hex, zx_bool(1));
  zxv_export("hexlify", encode, "(data: Uint8Array) => Uint8Array");
  zxv_export("b2a_hex", encode, "(data: Uint8Array) => Uint8Array");
  zxv_export("unhexlify", decode, "(data: Uint8Array | string) => Uint8Array");
  zxv_export("a2b_hex", decode, "(data: Uint8Array | string) => Uint8Array");
  zxv_export("crc32", zxv_import("./zlib.c", "crc32"),
             "(data: Uint8Array, value?: number) => number");
}
