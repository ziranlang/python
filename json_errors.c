/* The error of Python's json module, with the place where the text went wrong. */
#include "py_json_error.h"

/* JSONDecodeError(msg, doc, pos) */
static Value decode_error(Value context, Value args) {
  (void)context;
  Value kw;
  size_t count = py_split_args(args, &kw);
  const char *names[] = {"msg", "doc", "pos"};
  if (count > 3) {
    py_throw("TypeError", "JSONDecodeError takes three arguments");
  }
  py_validate_keywords(kw, count, names, 3);
  return py_json_error(py_require_arg(args, count, 0, kw, "msg"),
                       py_require_arg(args, count, 1, kw, "doc"),
                       py_require_arg(args, count, 2, kw, "pos"));
}

/* Only diagnostics need a second scan. Keep offsets in UTF-16 units while
 * accounting for Python's extra numeric literals and optional raw controls.
 * The original document supplies line numbers and Unicode positions. */
static Value diagnostic_text(Value doc, int loose) {
  Value parts = zx_array();
  int quoted = 0;
  double start = 0, length = zx_length(doc);
  for (double at = 0; at < length;) {
    double c = zx_json_scan_unit(doc, at, length), first = at;
    const char *replacement = NULL;
    if (c == '"') {
      quoted = !quoted;
      at++;
    } else if (quoted && c == '\\') {
      at += 2;
    } else if (quoted && loose && c < 32) {
      replacement = " ";
      at++;
    } else if (!quoted && zx_json_scan_literal(doc, length, &at, "NaN")) {
      replacement = "[] ";
    } else if (!quoted && zx_json_scan_literal(doc, length, &at, "Infinity")) {
      replacement = "[]      ";
    } else if (!quoted && zx_json_scan_literal(doc, length, &at, "-Infinity")) {
      replacement = "[]       ";
    } else {
      at++;
    }
    if (replacement) {
      zx_set(parts, zx_length(parts), zxv_units(doc, start, first - start));
      zx_set(parts, zx_length(parts), zx(replacement));
      start = at;
    }
  }
  if (!start) {
    return doc;
  }
  zx_set(parts, zx_length(parts), zxv_units_after(doc, start));
  return zxv_join_items(parts, zx(""));
}

static Value explain(Value context, Value args) {
  (void)context;
  Value doc = zx_get(args, 0);
  Value text = diagnostic_text(doc, zx_truth(zx_get(args, 1)));
  return py_json_diagnostic(doc, zx_json_scan(text));
}

/* raw_decode stops before the first trailing byte, including whitespace.
 * Find the value boundary without invoking any user hooks. The existing JSON
 * reader validates the bounded input and invokes hooks exactly once. */
static Value raw_prefix(Value context, Value args) {
  (void)context;
  Value text = zx_get(args, 0);
  if (!zxv_is_string(text)) {
    py_throw("TypeError", "expected a string");
  }
  double end = 0, length = zx_length(text);
  double first = zx_json_scan_unit(text, 0, length);
  if (first == '[' || first == '{' || first == '"') {
    int depth = 0;
    do {
      double c = zx_json_scan_unit(text, end, length);
      if (c == '"') {
        ZxJsonDiagnostic d = zx_json_scan_string_options(text, length, &end, 1);
        if (d.code != ZX_JSON_OK) {
          return text;
        }
      } else {
        end++;
        if (c == '[' || c == '{') {
          depth++;
        } else if (c == ']' || c == '}') {
          depth--;
        }
      }
    } while (depth && end < length);
  } else if (!zx_json_scan_number(text, length, &end)) {
    const char *names[] = {"true", "false", "null", "NaN", "Infinity", "-Infinity"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
      if (zx_json_scan_literal(text, length, &end, names[i])) {
        break;
      }
    }
  }
  return zxv_units(text, 0, end);
}

static void zx_module_init(void) {
  zxv_export("raw_prefix", zxv_bind(raw_prefix, zx_null()));
  zxv_export("decode_error", zxv_bind(decode_error, zx_null()));
  zxv_export("explain", zxv_bind(explain, zx_null()));
}
