#ifndef ZIRAN_PY_CASE_H
#define ZIRAN_PY_CASE_H

#include <ziran_value.h>

/* str.upper() and str.lower(): Unicode default case conversion from the
 * shared text core. Include this only where a module converts case, so other
 * images do not carry the case tables. */
static zx_value py_upper(zx_value text) {
  return zxv_call1(zxv_import("ziran/text/casing.c", "uppercase"), text);
}

static zx_value py_lower(zx_value text) {
  return zxv_call1(zxv_import("ziran/text/casing.c", "lowercase"), text);
}

#endif
