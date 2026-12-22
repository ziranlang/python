#include <zx.h>

/* The boundary between Python and packages in other languages, once a program
 * has one. Code that never meets such a package only reads an empty field. */
static void zx_module_init(void) {
  zxv_export("state", zxv_record("api", zxv_undefined()));
}
