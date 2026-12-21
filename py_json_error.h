#ifndef ZIRAN_PY_JSON_ERROR_H
#define ZIRAN_PY_JSON_ERROR_H

#include "py_args.h"
#include <math.h>
#include <stdio.h>
#include "../json/scan.h"
#include <zx.h>

/* CPython json.decoder.JSONDecodeError counts Unicode characters. Its line
 * search uses a slice ending at pos, while colno retains the supplied pos. */
static Value py_json_error(Value message, Value doc, Value position) {
  if (!zxv_is_string(doc) ||
      (!zxv_is_number(position) && !zx_equal(zxv_typeof(position), "boolean")) ||
      !isfinite(zx_number(position)) ||
      floor(zx_number(position)) != zx_number(position)) {
    py_throw("TypeError", "expected a string document and integer position");
  }
  double pos = zx_number(position), length = 0;
  for (double at = 0; at < zx_length(doc); at++, length++) {
    double c = zx_char_code(doc, at);
    if (c >= 55296 && c <= 56319 && at + 1 < zx_length(doc)) {
      double next = zx_char_code(doc, at + 1);
      if (next >= 56320 && next <= 57343) {
        at++;
      }
    }
  }
  double end = pos < 0 ? fmax(0, length + pos) : fmin(length, pos);
  double line = 1, last = -1, index = 0;
  for (double at = 0; index < end; at++, index++) {
    double c = zx_char_code(doc, at);
    if (c == 10) {
      line++;
      last = index;
    }
    if (c >= 55296 && c <= 56319 && at + 1 < zx_length(doc)) {
      double next = zx_char_code(doc, at + 1);
      if (next >= 56320 && next <= 57343) {
        at++;
      }
    }
  }
  char where[96];
  snprintf(where, sizeof where, ": line %.0f column %.0f (char %.0f)", line, pos - last,
           pos);
  Value description = zx_join(message, where);
  return zx_props("kind", "JSONDecodeError", "message", description, "args",
                  py_tuple_from_array(zx_list(description)), "msg", message, "doc", doc,
                  "pos", position, "lineno", line, "colno", pos - last);
}

static Value py_json_diagnostic(Value doc, ZxJsonDiagnostic diagnostic) {
  /* CPython requires one more character after the four Unicode digits. The
   * neutral scanner has already validated them, but reports the missing quote
   * at EOF. An odd backslash run distinguishes an escape from literal text. */
  double length = zx_length(doc);
  if (diagnostic.code == ZX_JSON_STRING_END && length >= 6 &&
      zx_char_code(doc, length - 5) == 'u') {
    int slashes = 0;
    for (double at = length - 6;
         at > diagnostic.offset && zx_char_code(doc, at) == '\\'; at--) {
      slashes++;
    }
    if (slashes % 2) {
      diagnostic = zx_json_scan_error(ZX_JSON_UNICODE_ESCAPE, length - 5);
    }
  }
  Value message = zx("Expecting value");
  switch (diagnostic.code) {
  case ZX_JSON_KEY:
    message = zx("Expecting property name enclosed in double quotes");
    break;
  case ZX_JSON_COLON:
    message = zx("Expecting ':' delimiter");
    break;
  case ZX_JSON_COMMA:
    message = zx("Expecting ',' delimiter");
    break;
  case ZX_JSON_TRAILING_OBJECT_COMMA:
    message = zx("Illegal trailing comma before end of object");
    break;
  case ZX_JSON_TRAILING_ARRAY_COMMA:
    message = zx("Illegal trailing comma before end of array");
    break;
  case ZX_JSON_EXTRA:
    message = zx("Extra data");
    break;
  case ZX_JSON_STRING_END:
    message = zx("Unterminated string starting at");
    break;
  case ZX_JSON_CONTROL:
    message = zx("Invalid control character at");
    break;
  case ZX_JSON_ESCAPE:
    message = zx("Invalid \\escape");
    break;
  case ZX_JSON_UNICODE_ESCAPE:
    message = zx("Invalid \\uXXXX escape");
    break;
  case ZX_JSON_DEPTH:
    py_throw("RecursionError", "JSON nesting exceeds the portable decoder limit");
    break;
  default:
    break;
  }
  if (diagnostic.offset == 0 && zx_length(doc) && zx_char_code(doc, 0) == 65279) {
    message = zx("Unexpected UTF-8 BOM (decode using utf-8-sig)");
  }
  double pos = 0;
  for (double at = 0; at < diagnostic.offset; at++, pos++) {
    double c = zx_char_code(doc, at);
    if (c >= 55296 && c <= 56319 && at + 1 < diagnostic.offset) {
      double next = zx_char_code(doc, at + 1);
      if (next >= 56320 && next <= 57343) {
        at++;
      }
    }
  }
  return py_json_error(message, doc, zx(pos));
}

#endif
