#ifndef ZIRAN_PY_OS_ENCODING_H
#define ZIRAN_PY_OS_ENCODING_H
#include "py_common.h"
#include "../text/ziran_text.h"
#include <zx.h>

/* Linux uses UTF-8 with surrogateescape on this Python target. An invalid
 * octet maps to its own low surrogate, including incomplete final sequences. */
static Value os_decode_path(const char *path, size_t n) {
  const unsigned char *bytes = (const unsigned char *)path;
  size_t count = 0;
  if (n > SIZE_MAX / sizeof(unsigned short)) {
    py_throw("OverflowError", "filename is too long");
  }
  unsigned short *out = malloc((n ? n : 1) * sizeof *out);
  if (!out) {
    py_throw("MemoryError", "filename is too long");
  }
  for (size_t at = 0; at < n;) {
    unsigned code;
    if (zx_text_utf8_next(bytes, n, &at, &code) != ZX_TEXT_OK) {
      code = 0xdc00 + bytes[at++];
    }
    if (code > 0xffff) {
      out[count++] = zx_text_high_unit(code);
      code = zx_text_low_unit(code);
    }
    out[count++] = (unsigned short)code;
  }
  Value result = zxv_units_from(out, (unsigned)count);
  free(out);
  return result;
}

static Value os_decode(Value value) {
  if (zxv_is_string(value)) {
    return value;
  }
  size_t n;
  unsigned char *bytes = py_bytes_data(value, &n);
  Value result = os_decode_path((const char *)bytes, n);
  free(bytes);
  return result;
}

static char *os_encode_path(Value value, size_t *length) {
  size_t n = (size_t)zx_length(value), count = 0;
  if (n > (SIZE_MAX - 1) / 3) {
    py_throw("OverflowError", "filename is too long");
  }
  char *out = malloc(3 * n + 1);
  if (!out) {
    py_throw("MemoryError", "filename is too long");
  }
  for (size_t at = 0; at < n;) {
    unsigned code = py_string_point(value, &at);
    if (code >= 0xdc80 && code <= 0xdcff) {
      out[count++] = (char)(code - 0xdc00);
    } else if (code >= 0xd800 && code <= 0xdfff) {
      free(out);
      py_throw("UnicodeEncodeError", "surrogates not allowed");
    } else {
      zx_text_utf8_put(code, out, 3 * n, &count);
    }
  }
  out[count] = 0;
  *length = count;
  return out;
}

static Value os_encode(Value value) {
  if (py_is_bytes(value)) {
    return value;
  }
  size_t count;
  char *out = os_encode_path(value, &count);
  Value result = py_make_bytes((const uint8_t *)out, count);
  free(out);
  return result;
}

#endif
