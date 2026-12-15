#ifndef ZIRAN_PY_PATH_PROTOCOL_H
#define ZIRAN_PY_PATH_PROTOCOL_H

#include "py_common.h"
#include <zx.h>

static Value path_text(Value path) {
  if (zxv_is_string(path)) {
    return path;
  }
  if (!py_absent(path)) {
    Value raw = zx_get(path, "_raw");
    if (zxv_is_string(raw)) {
      return raw;
    }
    if (!py_absent(zx_get(path, "__fspath__"))) {
      Value text = zx_method(path, "__fspath__");
      if (zxv_is_string(text)) {
        return text;
      }
    }
  }
  py_throw("TypeError", "expected a string or path-like object");
  return zx_undefined();
}

#endif
