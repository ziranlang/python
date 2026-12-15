#include "py_common.h"
#include <zx.h>

static unsigned codepoint(Value character) {
  if (zxv_is_number(character)) {
    return (unsigned)zx_number(character);
  }
  unsigned first = (unsigned)zx_char_code(character, 0);
  if (first >= 0xd800 && first <= 0xdbff && zx_length(character) == 2) {
    return 0x10000 + (first - 0xd800) * 1024 + (unsigned)zx_char_code(character, 1) -
           0xdc00;
  }
  return first;
}

static void append(Value array, Value value) {
  zx_set(array, zx_length(array), value);
}

/* A closing bracket in the first position is a literal member. */
static int class_end(Value pattern, int start) {
  int n = (int)zx_length(pattern), at = start;
  if (at < n && codepoint(zx_get(pattern, at)) == '!') {
    at++;
  }
  if (at < n && codepoint(zx_get(pattern, at)) == ']') {
    at++;
  }
  while (at < n && codepoint(zx_get(pattern, at)) != ']') {
    at++;
  }
  return at < n ? at : -1;
}

static int in_class(Value pattern, int start, int end, unsigned character) {
  int negate = codepoint(zx_get(pattern, start)) == '!';
  start += negate;
  int found = 0;
  while (start < end) {
    unsigned low = codepoint(zx_get(pattern, start++));
    if (start + 1 < end && codepoint(zx_get(pattern, start)) == '-') {
      unsigned high = codepoint(zx_get(pattern, start + 1));
      start += 2;
      found |= low <= character && character <= high;
    } else {
      found |= low == character;
    }
  }
  return negate ? !found : found;
}

static int matches(Value name, Value pattern) {
  Value text = py_to_array(name), pat = py_to_array(pattern);
  int at = 0, p = 0, star = -1, retry = 0;
  int n = (int)zx_length(text), length = (int)zx_length(pat);
  while (at < n) {
    unsigned character = codepoint(zx_get(text, at));
    unsigned token = p < length ? codepoint(zx_get(pat, p)) : 0;
    if (p < length && token == '*') {
      star = ++p;
      retry = at;
      continue;
    }
    int end = token == '[' ? class_end(pat, p + 1) : -1;
    if (p < length && (token == '?' || (end >= 0 ? in_class(pat, p + 1, end, character)
                                                 : token == character))) {
      at++;
      p = end >= 0 ? end + 1 : p + 1;
    } else if (star >= 0) {
      p = star;
      at = ++retry;
    } else {
      return 0;
    }
  }
  while (p < length && codepoint(zx_get(pat, p)) == '*') {
    p++;
  }
  return p == length;
}

static void require_pattern(Value name, Value pattern) {
  if ((!zxv_is_string(name) && !py_is_bytes(name)) ||
      (!zxv_is_string(pattern) && !py_is_bytes(pattern)) ||
      py_is_bytes(name) != py_is_bytes(pattern)) {
    py_throw("TypeError", "filename and pattern must both be strings or bytes");
  }
}

static Value match(Value context, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"name", "pat"};
  py_validate_keywords(kw, n, names, 2);
  Value name = py_require_arg(args, n, 0, kw, "name");
  Value pattern = py_require_arg(args, n, 1, kw, "pat");
  if (n > 2) {
    py_throw("TypeError", "expected filename and pattern");
  }
  require_pattern(name, pattern);
#ifdef _WIN32
  if (zx_truth(context)) {
    name = zxv_method0(name, "toLowerCase");
    pattern = zxv_method0(pattern, "toLowerCase");
    name = zxv_method2(name, "replaceAll", zx("/"), zx("\\"));
    pattern = zxv_method2(pattern, "replaceAll", zx("/"), zx("\\"));
  }
#else
  (void)context;
#endif
  return zx_bool(matches(name, pattern));
}

static Value filter_names(Value context, Value args) {
  (void)context;
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *parameters[] = {"names", "pat"};
  py_validate_keywords(kw, n, parameters, 2);
  Value names = py_to_array(py_require_arg(args, n, 0, kw, "names"));
  Value pattern = py_require_arg(args, n, 1, kw, "pat"), out = zx_array();
  if (n > 2) {
    py_throw("TypeError", "expected names and pattern");
  }
  for (int at = 0; at < zx_length(names); at++) {
    Value name = zx_get(names, at);
    if (zx_truth(match(zx_bool(1), zx_list(name, pattern)))) {
      append(out, name);
    }
  }
  return out;
}

static Value escaped(Value character, int in_set) {
  unsigned cp = codepoint(character);
  const char *special = in_set ? "\\&~|-" : "()[]{}?*+-|^$\\.&~# \t\n\r\v\f";
  return cp && cp < 128 && strchr(special, (int)cp) ? zx_join("\\", character)
                                                    : character;
}

static Value translated_class(Value chars, int start, int end) {
  int negate = codepoint(zx_get(chars, start)) == '!';
  start += negate;
  Value parts = zx_array();
  while (start < end) {
    Value low = zx_get(chars, start++);
    if (start + 1 < end && codepoint(zx_get(chars, start)) == '-') {
      Value high = zx_get(chars, start + 1);
      start += 2;
      if (codepoint(low) <= codepoint(high)) {
        append(parts, escaped(low, 1));
        append(parts, zx("-"));
        append(parts, escaped(high, 1));
      }
    } else {
      append(parts, escaped(low, 1));
    }
  }
  if (!zx_length(parts)) {
    return zx(negate ? "." : "(?!)");
  }
  Value body = zxv_method1(parts, "join", zx(""));
  unsigned first = (unsigned)zx_char_code(body, 0);
  if (!negate && (first == '^' || first == '[')) {
    body = zx_join("\\", body);
  }
  return zx_join("[", negate ? "^" : "", body, "]");
}

static Value translate(Value context, Value args) {
  (void)context;
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *names[] = {"pat"};
  py_validate_keywords(kw, n, names, 1);
  Value pattern = py_require_arg(args, n, 0, kw, "pat");
  if (n > 1 || !zxv_is_string(pattern)) {
    py_throw("TypeError", "translate expects a string pattern");
  }
  Value chars = py_to_array(pattern), tokens = zx_array();
  for (int at = 0; at < zx_length(chars); at++) {
    Value character = zx_get(chars, at);
    unsigned cp = codepoint(character);
    if (cp == '*') {
      if (!zx_length(tokens) || !py_absent(zx_get(tokens, zx_length(tokens) - 1))) {
        append(tokens, zx_null());
      }
    } else if (cp == '?') {
      append(tokens, zx("."));
    } else {
      int end = cp == '[' ? class_end(chars, at + 1) : -1;
      append(tokens,
             end >= 0 ? translated_class(chars, at + 1, end) : escaped(character, 0));
      if (end >= 0) {
        at = end;
      }
    }
  }
  Value out = zx_list("(?s:");
  int at = 0, count = (int)zx_length(tokens);
  while (at < count) {
    if (!py_absent(zx_get(tokens, at))) {
      append(out, zx_get(tokens, at++));
      continue;
    }
    int end = ++at;
    while (end < count && !py_absent(zx_get(tokens, end))) {
      end++;
    }
    append(out, zx(end < count ? "(?>.*?" : ".*"));
    while (at < end) {
      append(out, zx_get(tokens, at++));
    }
    if (end < count) {
      append(out, zx(")"));
    }
  }
  append(out, zx(")\\Z"));
  return zxv_method1(out, "join", zx(""));
}

static void zx_module_init(void) {
  zxv_export("fnmatch", zxv_bind(match, zx_bool(1)),
             "(name: any, pat: any) => boolean");
  zxv_export("fnmatchcase", zxv_bind(match, zx_bool(0)),
             "(name: any, pat: any) => boolean");
  zxv_export("filter", zxv_bind(filter_names, zx_null()),
             "(names: any, pat: any) => any[]");
  zxv_export("translate", zxv_bind(translate, zx_null()), "(pat: string) => string");
}
