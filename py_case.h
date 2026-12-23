#ifndef ZIRAN_PY_CASE_H
#define ZIRAN_PY_CASE_H

#include <ziran_value.h>

/* str.upper() and str.lower(): Unicode default case conversion from the
 * core, which has the tables. */
static zx_value py_upper(zx_value text) {
  return zxv_method0(text, "toUpperCase");
}

static zx_value py_lower(zx_value text) {
  return zxv_method0(text, "toLowerCase");
}

#endif
