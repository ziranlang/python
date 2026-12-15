#include "py_common.h"
#include <zx.h>

static void push(Value list, Value item) {
  zx_set(list, zx_length(list), item);
}

static Value character(Value string, int index) {
  return zxv_method2(string, "slice", zx(index), zx(index + 1));
}

static int whitespace(unsigned ch) {
  return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

static Value quote_value(Value text) {
  if (!zx_truth(text)) {
    return zx("''");
  }
  if (!zxv_is_string(text)) {
    py_throw("TypeError", "expected string or bytes-like object");
  }
  int safe = 1;
  for (int i = 0; i < zx_length(text); i++) {
    unsigned ch = (unsigned)zx_char_code(text, i);
    if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
          (ch >= '0' && ch <= '9') || ch == '_' || ch == '@' || ch == '%' ||
          ch == '+' || ch == '=' || ch == ':' || ch == ',' || ch == '.' || ch == '/' ||
          ch == '-')) {
      safe = 0;
      break;
    }
  }
  if (safe) {
    return text;
  }
  Value parts = zx_list("'");
  for (int i = 0; i < zx_length(text); i++) {
    push(parts, zx_char_code(text, i) == '\'' ? zx("'\"'\"'") : character(text, i));
  }
  push(parts, zx("'"));
  return zxv_method1(parts, "join", zx(""));
}

static Value quoted(Value context, Value args) {
  (void)context;
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"s"};
  py_validate_keywords(kw, n, names, 1);
  if (n > 1) {
    py_throw("TypeError", "quote expects one argument");
  }
  return quote_value(py_require_arg(args, n, 0, kw, "s"));
}

static Value joined(Value context, Value args) {
  (void)context;
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"split_command"};
  py_validate_keywords(kw, n, names, 1);
  if (n > 1) {
    py_throw("TypeError", "join expects one argument");
  }
  Value input = py_require_arg(args, n, 0, kw, "split_command");
  Value items = py_to_array(input), parts = zxv_array();
  for (int i = 0; i < zx_length(items); i++) {
    push(parts, quote_value(zx_get(items, i)));
  }
  return zxv_method1(parts, "join", zx(" "));
}

static Value split(Value context, Value args) {
  (void)context;
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"s", "comments", "posix"};
  py_validate_keywords(kw, n, names, 3);
  if (n > 3) {
    py_throw("TypeError", "split expects at most three arguments");
  }
  Value text = py_require_arg(args, n, 0, kw, "s");
  if (zxv_equal(text, zx_null())) {
    py_throw("ValueError", "s argument must not be None");
  }
  if (!zxv_is_string(text)) {
    /* A stream's read method supplies the same character input as StringIO. */
    text = zxv_method0(text, "read");
    if (!zxv_is_string(text)) {
      py_throw("TypeError", "read must return a string");
    }
  }
  int comments = zx_truth(py_arg(args, n, 1, kw, "comments", zx_bool(0)));
  int posix = zx_truth(py_arg(args, n, 2, kw, "posix", zx_bool(1)));
  Value result = zxv_array(), token = zxv_array();
  unsigned state = ' ', escaped = ' ';
  int has_quote = 0;
  for (int at = 0;; at++) {
    int eof = at >= zx_length(text);
    unsigned ch = eof ? 0 : (unsigned)zx_char_code(text, at);
    if (state == '\'' || state == '"') {
      has_quote = 1;
      if (eof) {
        py_throw("ValueError", "No closing quotation");
      }
      if (ch == state) {
        if (!posix) {
          push(token, character(text, at));
          push(result, zxv_method1(token, "join", zx("")));
          token = zxv_array();
          has_quote = 0;
          state = ' ';
        } else {
          state = 'a';
        }
      } else if (posix && ch == '\\' && state == '"') {
        escaped = state;
        state = '\\';
      } else {
        push(token, character(text, at));
      }
      continue;
    }
    if (state == '\\') {
      if (eof) {
        py_throw("ValueError", "No escaped character");
      }
      if (escaped == '"' && ch != '\\' && ch != '"') {
        push(token, zx("\\"));
      }
      push(token, character(text, at));
      state = escaped;
      continue;
    }
    if (eof || whitespace(ch)) {
      if (zx_length(token) || (posix && has_quote)) {
        push(result, zxv_method1(token, "join", zx("")));
      }
      token = zxv_array();
      has_quote = 0;
      state = ' ';
      if (eof) {
        return result;
      }
      continue;
    }
    if (comments && ch == '#') {
      while (at < zx_length(text) && zx_char_code(text, at) != '\n') {
        at++;
      }
      if (posix && state == 'a') {
        if (zx_length(token) || has_quote) {
          push(result, zxv_method1(token, "join", zx("")));
        }
        token = zxv_array();
        has_quote = 0;
        state = ' ';
      }
      continue;
    }
    if (posix && ch == '\\') {
      escaped = 'a';
      state = '\\';
    } else if ((ch == '\'' || ch == '"') && (posix || state == ' ')) {
      state = ch;
      if (!posix) {
        push(token, character(text, at));
      }
    } else {
      push(token, character(text, at));
      state = 'a';
    }
  }
}

static void zx_module_init(void) {
  zxv_export("split", zxv_bind(split, zx_null()),
             "(s: any, comments?: boolean, posix?: boolean) => string[]");
  zxv_export("quote", zxv_bind(quoted, zx_null()), "(s: string) => string");
  zxv_export("join", zxv_bind(joined, zx_null()), "(split_command: any) => string");
}
