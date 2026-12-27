#ifndef ZIRAN_PY_WARNINGS_H
#define ZIRAN_PY_WARNINGS_H

#include "py_values.h"

/* The Python entry point installs its warning filters on the shared exception
 * registry. A C99 API invoked outside a Python program has no Python caller. */
static void py_deprecated(const char *message) {
  zx_value registry = zxv_import("ziran/python/exception_registry.c", "registry");
  zx_value warn = zxv_get(registry, zxv_string("$deprecated"));
  if (!py_absent(warn)) {
    zxv_call1(warn, zxv_string(message));
  }
}

#endif
