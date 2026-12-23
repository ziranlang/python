#include <zx.h>

/* The calls that run now, the innermost first, each as [name, file, line, first line].
 * Only code with source lines counts, so the support functions stay out. */
static Value calls(void) {
  Value list = zx_array();
  for (double level = 0;; level++) {
    Value frame = zxv_frame_at(level, zx_undefined());
    if (!zxv_is_array(frame)) {
      return list;
    }
    Value line = zx_get(frame, 1);
    if (zxv_is_number(line) && zx_number(line) > 0) {
      Value info = zxv_function_info(zx_get(frame, 0));
      zxv_append(list,
                 zx_list(zx_get(info, 6), zx_get(info, 0), line, zx_get(info, 1)));
    }
  }
}

static void zx_module_init(void) {
  zxv_export("calls", zxv_callback(calls));
}
