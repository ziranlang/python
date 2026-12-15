#include "py_compression.h"

static void zx_module_init(void) {
  zxv_export(
      "compress", zxv_bind(transform, zx(2)),
      "(data: Uint8Array, compresslevel?: number, mtime?: number) => Uint8Array");
  zxv_export("decompress", zxv_bind(transform, zx(3)),
             "(data: Uint8Array) => Uint8Array");
}
