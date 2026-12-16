/* Public exports share the compiler's exception classes and aliases. */
#include <zx.h>

static void zx_module_init(void) {
  Value registry = zx_import("./exception_registry.c", "registry");
  zxv_export("types", zx_get(registry, "types"), "Record<string, any>");
  zxv_export("matches", zx_get(registry, "matches"),
             "(error: any, type: any) => boolean");
}
