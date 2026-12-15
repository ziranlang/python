#include <ziran_value.h>

static void zx_module_init(void) {
  zxv_export("Empty", zxv_import("./queue.c", "Empty"), "(...args: any[]) => any");
  zxv_export("SimpleQueue", zxv_import("./queue.c", "SimpleQueue"), "() => any");
}
