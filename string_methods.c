#include "text_points.h"

static size_t unit_offset(zx_value text, size_t count) {
  size_t at = 0;
  while (count--) {
    py_string_point(text, &at);
  }
  return at;
}

static zx_value span(zx_value text, size_t first, size_t end) {
  return first == 0 && end == (size_t)zxv_length(text)
             ? text
             : zxv_units(text, (double)first, (double)(end - first));
}

static int whitespace(unsigned c) {
  return (c >= 9 && c <= 13) || (c >= 0x1c && c <= 0x20) || c == 0x85 || c == 0xa0 ||
         c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 ||
         c == 0x202f || c == 0x205f || c == 0x3000;
}

static int contains(zx_value chars, unsigned c) {
  if (py_absent(chars)) {
    return whitespace(c);
  }
  size_t length = (size_t)zxv_length(chars);
  for (size_t at = 0; at < length;) {
    if (py_string_point(chars, &at) == c) {
      return 1;
    }
  }
  return 0;
}

/* The match starts and ends at code-point boundaries, including lone
 * surrogates. A surrogate half never matches inside a supplementary point. */
static int match(zx_value text, size_t at, size_t end, zx_value part, size_t *after) {
  size_t length = (size_t)zxv_length(part);
  for (size_t i = 0; i < length;) {
    if (at == end || py_string_point(text, &at) != py_string_point(part, &i) ||
        at > end) {
      return 0;
    }
  }
  *after = at;
  return 1;
}

static void push(zx_value list, zx_value value) {
  zxv_set(list, zxv_number(zxv_length(list)), value);
}

#include "text_methods.h"

/* Both split and replace consume non-overlapping, complete Python strings.
 * seek skips matches inside a surrogate pair or its escape marker. */
static zx_value split_literal(zx_value text, zx_value separator, long long maximum) {
  zx_value parts = zxv_array();
  long long first = 0, end = (long long)zxv_length(text);
  long long width = (long long)zxv_length(separator), at;
  while (maximum && (at = seek(text, separator, first, end, 0)) >= 0) {
    push(parts, span(text, (size_t)first, (size_t)at));
    first = at + width;
    if (maximum > 0) {
      maximum--;
    }
  }
  push(parts, span(text, (size_t)first, (size_t)end));
  return parts;
}

static zx_value split(zx_value text, zx_value args, size_t count, zx_value kw, int back,
                      int binary) {
  static const char *const names[] = {"sep", "maxsplit"};
  if (count > 2) {
    py_throw_val("TypeError",
                 zx_join(back ? "rsplit" : "split", "() takes at most 2 arguments (",
                         py_digits((double)count), " given)"));
  }
  py_validate_keywords(kw, count, names, 2);
  zx_value separator = py_arg(args, count, 0, kw, "sep", zxv_null());
  zx_value limit = py_arg(args, count, 1, kw, "maxsplit", zxv_number(-1));
  long long maximum = py_slice_integer(limit);
  if (!py_absent(separator) && !zxv_is_string(separator)) {
    py_throw_val("TypeError", zxv_concat(zxv_string("must be str or None, not "),
                                         py_type_name(separator)));
  }
  separator = input_text(separator);
  if (!py_absent(separator) && !zxv_length(separator)) {
    py_throw("ValueError", "empty separator");
  }
  if (back) {
    return rsplit(text, separator, maximum, binary);
  }
  if (!py_absent(separator)) {
    return split_literal(text, separator, maximum);
  }
  zx_value result = zxv_array();
  size_t length = (size_t)zxv_length(text), at = 0;
  while (at < length) {
    size_t next = at;
    if (blank(py_string_point(text, &next), binary)) {
      at = next;
      continue;
    }
    size_t first = at;
    if (maximum == 0) {
      push(result, span(text, first, length));
      return result;
    }
    do {
      at = next;
      if (at == length) {
        break;
      }
      next = at;
    } while (!blank(py_string_point(text, &next), binary));
    push(result, span(text, first, at));
    if (maximum > 0) {
      maximum--;
    }
  }
  return result;
}

/* Match replacement sites on the same boundaries as split. An empty needle
 * visits each gap once, including the gap after the last code point. */
static zx_value replace(zx_value text, zx_value args, size_t count, zx_value kw) {
  static const char *const names[] = {"count"};
  if (count < 2 || count > 3) {
    py_throw("TypeError", "replace expects two or three arguments");
  }
  py_validate_keywords(kw, count - 2, names, 1);
  zx_value old = zxv_get(args, zxv_number(0)),
           replacement = zxv_get(args, zxv_number(1));
  if (!zxv_is_string(old) || !zxv_is_string(replacement)) {
    py_throw("TypeError", "replace requires strings");
  }
  old = input_text(old);
  replacement = input_text(replacement);
  long long limit =
      py_slice_integer(py_arg(args, count, 2, kw, "count", zxv_number(-1)));
  if (zxv_length(old)) {
    zx_value parts = split_literal(text, old, limit);
    return zxv_length(parts) == 1 ? text : zxv_join_items(parts, replacement);
  }
  zx_value pieces = zxv_array();
  size_t length = (size_t)zxv_length(text), first = 0, at = 0;
  while (limit != 0) {
    push(pieces, span(text, first, at));
    first = at;
    if (at == length) {
      break;
    }
    if (limit > 0) {
      limit--;
    }
    py_string_point(text, &at);
  }
  push(pieces, span(text, first, length));
  return zxv_join_items(pieces, replacement);
}

/* FIRST and END are unit offsets at Python character boundaries. An
 * unbounded match need only inspect the requested end of the receiver. */
static int endpoint(zx_value text, zx_value part, const char *name, size_t first,
                    size_t end, int suffix, int tuple) {
  if (!zxv_is_string(part)) {
    zx_value type = py_type_name(part);
    if (tuple) {
      py_throw_val("TypeError",
                   zx_join("tuple for ", name, " must only contain str, not ", type));
    }
    py_throw_val("TypeError",
                 zx_join(name, " first arg must be str or a tuple of str, not ", type));
  }
  if (end < first) {
    return 0;
  }
  part = input_text(part);
  size_t at = first, after;
  if (suffix) {
    at = end;
    for (size_t i = 0; i < (size_t)zxv_length(part);) {
      if (at == first) {
        return 0;
      }
      py_string_point(part, &i);
      at--;
      if (!boundary(text, (long long)at)) {
        at--;
      }
    }
  }
  return match(text, at, end, part, &after);
}

static zx_value affix(zx_value text, zx_value args, size_t count, zx_value kw,
                      int suffix) {
  const char *name = suffix ? "endswith" : "startswith";
  positional(name, count, 1, 3, kw);
  zx_value part = zxv_get(args, zxv_number(0));
  size_t first = 0, end = (size_t)zxv_length(text);
  if (count > 1) {
    zx_value start = zxv_get(args, zxv_number(1));
    zx_value stop = count > 2 ? zxv_get(args, zxv_number(2)) : zxv_null();
    long long length = (long long)point_count(text);
    long long raw_start = py_absent(start) ? 0 : py_slice_integer(start);
    long long raw_stop = py_absent(stop) ? length : py_slice_integer(stop);
    /* Starting beyond the end cannot match even an empty candidate. */
    first = raw_start > length
                ? end + 1
                : unit_offset(text, (size_t)zx_range_bound(length, raw_start, 0));
    if (raw_stop < length) {
      end = unit_offset(text, (size_t)zx_range_bound(length, raw_stop, 0));
    }
  }
  if (zxv_is_array(part) && zxv_truth(zxv_get(part, zxv_string("$tuple")))) {
    for (size_t i = 0; i < (size_t)zxv_length(part); i++) {
      zx_value entry = zxv_get(part, zxv_number((double)i));
      if (endpoint(text, entry, name, first, end, suffix, 1)) {
        return zxv_boolean(1);
      }
    }
    return zxv_boolean(0);
  }
  return zxv_boolean(endpoint(text, part, name, first, end, suffix, 0));
}

static zx_value method(zx_value context, zx_value args) {
  (void)context;
  zx_value text = input_text(zxv_get(args, zxv_number(0)));
  zx_value name = zxv_get(args, zxv_number(1));
  zx_value operands = zxv_get(args, zxv_number(2)), kw;
  if (!zxv_is_string(text) || !zxv_is_array(operands)) {
    py_throw("TypeError", "string method requires str and arguments");
  }
  size_t count = py_split_args(operands, &kw);
  int binary = zxv_truth(zxv_get(args, zxv_number(3)));
#define NAMED(literal) zxv_equal(name, zxv_string(literal))
  if (NAMED("replace")) {
    return replace(text, operands, count, kw);
  }
  if (NAMED("strip") || NAMED("lstrip") || NAMED("rstrip")) {
    int side = NAMED("strip") ? 3 : NAMED("lstrip") ? 1 : 2;
    return strip(text, operands, count, kw, side, binary);
  }
  if (NAMED("split") || NAMED("rsplit")) {
    return split(text, operands, count, kw, NAMED("rsplit"), binary);
  }
  if (NAMED("startswith") || NAMED("endswith")) {
    return affix(text, operands, count, kw, NAMED("endswith"));
  }
  static const char *const searches[] = {"find", "rfind", "index", "rindex", "count"};
  for (int what = FIND; what <= COUNT; what++) {
    if (NAMED(searches[what])) {
      return locate(text, operands, count, kw, what, binary);
    }
  }
  if (NAMED("partition") || NAMED("rpartition")) {
    return partition(text, operands, count, kw, NAMED("rpartition"));
  }
  if (NAMED("removeprefix") || NAMED("removesuffix")) {
    return remove_end(text, operands, count, kw, NAMED("removesuffix"));
  }
  if (NAMED("ljust") || NAMED("rjust") || NAMED("center")) {
    int side = NAMED("ljust") ? -1 : NAMED("rjust");
    return justify(text, operands, count, kw, side, binary);
  }
  if (NAMED("zfill")) {
    return zfill(text, operands, count, kw);
  }
  if (NAMED("expandtabs")) {
    return expandtabs(text, operands, count, kw);
  }
  positional_named(name, count, 0, 0, kw);
  return zxv_char_code(name, 0) == 'i' ? ascii_class(text, name)
                                       : ascii_case(text, name);
#undef NAMED
}

static void zx_module_init(void) {
  zxv_export("character", zxv_bind(character, zxv_null()));
  zxv_export("ordinal", zxv_bind(ordinal, zxv_null()));
  zxv_export("characters", zxv_bind(characters, zxv_null()));
  zxv_export("scalarAt", zxv_bind(scalar_at, zxv_null()));
  zxv_export("scalarLength", zxv_bind(scalar_length, zxv_null()));
  zxv_export("compare", zxv_bind(compare, zxv_null()));
  zxv_export("method", zxv_bind(method, zxv_null()));
}
