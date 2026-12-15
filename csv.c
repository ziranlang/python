/* Read one logical CSV record at a time. Keep line boundaries supplied by the
   caller, including embedded CR/LF in quoted fields. */
#include "py_common.h"
#include <zx.h>

static Value read_row(Value state, Value args) {
  (void)args;
  Value lines = zx_get(state, "lines"), delimiter = zx_get(state, "delimiter");
  int quoted = 0, start = 1, consumed = 0;
  Value record = zx("");
  do {
    int index = (int)zx_number(zx_get(state, "line_num"));
    Value line;
    if (zxv_is_array(lines)) {
      if (index >= zx_length(lines)) {
        break;
      }
      line = zx_get(lines, index);
    } else {
      Value step = zxv_method0(lines, "next");
      if (zxv_truth(zx_get(step, "done"))) {
        break;
      }
      line = zx_get(step, "value");
    }
    if (!zxv_is_string(line)) {
      py_throw("Error", "iterator should return strings");
    }
    zx_set(state, "line_num", index + 1);
    consumed = 1;
    record = zxv_concat(record, line);
    for (int i = 0; i < zx_length(line); i++) {
      int c = (int)zxv_char_code(line, i);
      if (quoted) {
        if (c == '"') {
          if (i + 1 < zx_length(line) && zxv_char_code(line, i + 1) == '"') {
            i++;
          } else {
            quoted = 0;
          }
        }
      } else {
        if (start && c == '"') {
          quoted = 1;
        }
        start = c == zxv_char_code(delimiter, 0);
      }
    }
  } while (quoted);
  if (!consumed) {
    return zx_props("done", zx_bool(1));
  }
  Value row = zx_array();
  if (zx_length(record) && !zx_equal(record, "\r") && !zx_equal(record, "\n") &&
      !zx_equal(record, "\r\n")) {
    Value rows =
        zxv_call2(zxv_import("../csv/csv.c", "zx_csv_parse"), record, delimiter);
    if (zx_length(rows) != 1) {
      py_throw("Error", "new-line character seen in unquoted field");
    }
    row = zx_get(rows, 0);
  }
  return zx_props("done", zx_bool(0), "value", row);
}

static Value reader(Value context, Value args) {
  (void)context;
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value lines = py_require_arg(args, n, 0, kw, NULL);
  Value dialect = py_arg(args, n, 1, kw, "dialect", zx("excel"));
  if (!zx_equal(dialect, "excel") && !zx_equal(dialect, "excel-tab") &&
      !zx_equal(dialect, "unix")) {
    py_throw("Error", "unknown dialect");
  }
  Value delimiter = py_arg(args, n, 2, kw, "delimiter",
                           zx_equal(dialect, "excel-tab") ? zx("\t") : zx(","));
  if (!zxv_is_string(delimiter) || zx_length(delimiter) != 1) {
    py_throw("TypeError", "delimiter must be a 1-character string");
  }
  if (py_absent(lines)) {
    py_throw("TypeError", "expected iterable");
  }
  if (!zxv_is_array(lines) && py_absent(zx_get(lines, "next"))) {
    lines = py_to_array(lines);
  }
  Value state = zx_props("lines", lines, "delimiter", delimiter, "line_num", zx(0));
  zx_set(state, "next", zxv_bind(read_row, state));
  return state;
}

static void zx_module_init(void) {
  zxv_export("reader", zxv_bind(reader, zx_null()),
             "(lines: Iterable<string>, dialect?: string) => Iterator<string[]>");
}
