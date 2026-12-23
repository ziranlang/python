#include "py_common.h"
#include <ziran_value.h>

static zx_value write_error(zx_value text) {
  text = zxv_to_string(text);
  char *bytes = py_cstr(text, NULL);
  fputs(bytes, stderr);
  free(bytes);
  return zxv_number(zxv_length(text));
}

static zx_value write_output(zx_value text) {
  char *bytes = py_cstr(text, NULL);
  fputs(bytes, stdout);
  fflush(stdout);
  free(bytes);
  return zxv_null();
}

static zx_value leave(zx_value status) {
  exit((int)zxv_as_number(status));
  return zxv_null();
}

/* Handlers and other calls from outside run after the program's own code. */
static zx_value describe(zx_value function) {
  zxv_error_text(function);
  return zxv_null();
}

static void zx_module_init(void) {
  zxv_export("write_error", zxv_callback(write_error));
  zxv_export("write_output", zxv_callback(write_output));
  zxv_export("describe", zxv_callback(describe));
  zxv_export("exit", zxv_callback(leave));
}
