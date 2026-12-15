/* The portable codec implementations also back ziran/zip's zlib entry. */
#include "py_common.h"
#include <zx.h>
#define ZIRAN_ZIP_API static
#include "../zip/codecs.c"
#include "../zip/deflate.c"

static int option_int(Value value) {
  double number = zx_number(value);
  if (!zxv_is_number(value) || !(number >= -2147483648.0 && number <= 2147483647.0) ||
      floor(number) != number) {
    py_throw("TypeError", "integer option required");
  }
  return (int)number;
}

static Value transform(Value mode, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value data = py_require_arg(args, n, 0, kw, "data");
  int gzip = zx_number(mode) >= 2;
  int unpack = (int)zx_number(mode) & 1;
  ZcFormat format = gzip ? ZC_GZIP : ZC_ZLIB;
  data = py_contiguous_bytes(data);
  if (!py_is_bytes(data)) {
    py_throw("TypeError", "a bytes-like object is required");
  }
  int level = -1;
  if (!unpack) {
    level = option_int(
        py_arg(args, n, 1, kw, gzip ? "compresslevel" : "level", zx(gzip ? 9 : -1)));
    if (level < -1 || level > 9) {
      py_throw("error", "Bad compression level");
    }
  }
  if (!gzip) {
    int bits = option_int(py_arg(args, n, unpack ? 1 : 2, kw, "wbits", zx(15)));
    if (bits == -15) {
      format = ZC_DEFLATE;
    } else if (bits == 31) {
      format = ZC_GZIP;
    } else if (unpack && bits == 47) {
      format = zx_length(data) && zx_number(zx_get(data, 0)) == 31 ? ZC_GZIP : ZC_ZLIB;
    } else if (bits != 15 && !(unpack && bits == 0)) {
      py_throw("error", "unsupported window size");
    }
    if (unpack && option_int(py_arg(args, n, 2, kw, "bufsize", zx(16384))) < 0) {
      py_throw("ValueError", "bufsize must be non-negative");
    }
  }
  unsigned mtime = 0;
  if (gzip && !unpack) {
    Value stamp = py_arg(args, n, 2, kw, "mtime", zx_null());
    double seconds = py_absent(stamp) ? zxv_now() / 1000.0 : zx_number(stamp);
    if (!(seconds >= 0 && seconds < 4294967296.0)) {
      py_throw("OverflowError", "mtime out of range");
    }
    mtime = (unsigned)seconds;
  }
  size_t size, length = 0;
  uint8_t *input = py_bytes_data(data, &size);
  uint8_t *output = unpack ? zc_decompress(format, input, size, UINT32_MAX, &length)
                           : zc_compress(format, input, size, level, &length);
  free(input);
  if (!output) {
    if (!unpack) {
      py_throw("MemoryError", "compression failed");
    }
    py_throw(gzip ? "BadGzipFile" : "error", "invalid compressed data");
  }
  if (gzip && !unpack) {
    write32(output + 4, mtime);
    output[8] = level == 9 ? 2 : level == 1 ? 4 : 0;
  }
  Value bytes = py_make_bytes(output, length);
  free(output);
  return bytes;
}
