#include <ziran_value.h>

/* _pyio.StringIO is a UTF-8 TextIOWrapper with byte-oriented seek cookies.
 * Only BytesIO shares the native io implementation's positioning semantics. */
static void zx_module_init(void) {
  zxv_export(
      "open", zxv_import("./builtin_io.c", "open"),
      "(file: string, mode?: string, buffering?: number, encoding?: string) => any");
  zxv_export("BytesIO", zxv_import("./io.c", "BytesIO"),
             "(initial_bytes?: Uint8Array) => any");
  zxv_export("SEEK_SET", zxv_import("./io.c", "SEEK_SET"), "number");
  zxv_export("SEEK_CUR", zxv_import("./io.c", "SEEK_CUR"), "number");
  zxv_export("SEEK_END", zxv_import("./io.c", "SEEK_END"), "number");
}
