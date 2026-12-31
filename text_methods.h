#ifndef ZIRAN_PY_TEXT_METHODS_H
#define ZIRAN_PY_TEXT_METHODS_H

/* The methods that str and bytes share. A bytes value arrives as a text with one unit
 * per byte; BINARY then limits whitespace, digits and letters to ASCII. */

static long long whole(zx_value value) {
  int boolean = zxv_equal(zxv_typeof(value), zxv_string("boolean"));
  if (!boolean && (!zxv_is_number(value) || py_is_float(value))) {
    zx_value conversion =
        py_absent(value) ? zxv_undefined() : zxv_get(value, zxv_string("__index__"));
    if (!zxv_equal(zxv_typeof(conversion), zxv_string("function"))) {
      py_throw_val("TypeError",
                   zxv_join_items(zxv_list(zxv_string("'"), py_type_name(value),
                                           zxv_string("' object cannot be interpreted "
                                                      "as an integer")),
                                  zxv_string("")));
    }
  }
  return py_slice_integer(value);
}

/* The unit offset of PART inside FIRST..END, or -1. BACK finds the last one. */
static long long seek(zx_value text, zx_value part, long long first, long long end,
                      int back) {
  long long width = (long long)zxv_length(part), at = back ? end - width : first;
  while (at >= first && at + width <= end) {
    zx_value from = zxv_number((double)at);
    at = (long long)zxv_as_number(back ? zxv_method2(text, "lastIndexOf", part, from)
                                       : zxv_method2(text, "indexOf", part, from));
    if (at < first || at + width > end) {
      return -1;
    }
    if (boundary(text, at)) {
      return at;
    }
    at += back ? -1 : 1;
  }
  return -1;
}

static size_t points_before(zx_value text, size_t end) {
  size_t count = 0;
  for (size_t at = 0; at < end; count++) {
    py_string_point(text, &at);
  }
  return count;
}

static zx_value text_operand(zx_value value, const char *method, int number) {
  if (!zxv_is_string(value)) {
    zx_value name = py_absent(value) ? zxv_string("None") : py_type_name(value);
    py_throw_val("TypeError", zx_join(method, "() argument ", py_digits(number),
                                      " must be str, not ", name));
  }
  return input_text(value);
}

static void positional_named(zx_value method, size_t count, size_t least, size_t most,
                             zx_value kw) {
  if (!py_absent(kw) && zxv_length(zxv_keys(kw))) {
    py_throw_val("TypeError", zx_join("str.", method, "() takes no keyword arguments"));
  }
  if (count >= least && count <= most) {
    return;
  }
  zx_value given = py_digits((double)count);
  if (most == 0) {
    py_throw_val("TypeError",
                 zx_join("str.", method, "() takes no arguments (", given, " given)"));
  }
  if (least == 1 && most == 1) {
    py_throw_val("TypeError", zx_join("str.", method, "() takes exactly one argument (",
                                      given, " given)"));
  }
  size_t bound = count < least ? least : most;
  py_throw_val("TypeError",
               zx_join(method, " expected at ", count < least ? "least " : "most ",
                       py_digits((double)bound), " argument", bound == 1 ? "" : "s",
                       ", got ", given));
}

static void positional(const char *method, size_t count, size_t least, size_t most,
                       zx_value kw) {
  positional_named(zxv_string(method), count, least, most, kw);
}

enum { FIND, RFIND, INDEX, RINDEX, COUNT };

static zx_value locate(zx_value text, zx_value args, size_t count, zx_value kw,
                       int what, int binary) {
  static const char *const names[] = {"find", "rfind", "index", "rindex", "count"};
  positional(names[what], count, 1, 3, kw);
  zx_value part = text_operand(zxv_get(args, zxv_number(0)), names[what], 1);
  zx_value start = count > 1 ? zxv_get(args, zxv_number(1)) : zxv_null();
  zx_value stop = count > 2 ? zxv_get(args, zxv_number(2)) : zxv_null();
  long long first = 0, end = (long long)zxv_length(text);
  int inside = 1;
  if (!py_absent(start) || !py_absent(stop)) {
    /* Binary text has one unit per byte, including bytes above 127. */
    long long length = binary ? end : (long long)point_count(text);
    long long from = py_absent(start) ? 0 : py_slice_integer(start);
    long long to = py_absent(stop) ? length : py_slice_integer(stop);
    size_t low = (size_t)zx_range_bound(length, from, 0);
    size_t high = (size_t)zx_range_bound(length, to, 0);
    inside = from <= length && low <= high;
    if (inside) {
      first = binary ? (long long)low : (long long)unit_offset(text, low);
      end = binary ? (long long)high : (long long)unit_offset(text, high);
    }
  }
  if (what == COUNT) {
    double total = 0;
    if (inside && !zxv_length(part)) {
      total = binary ? (double)(end - first + 1)
                     : (double)(points_before(text, (size_t)end) -
                                points_before(text, (size_t)first) + 1);
    } else if (inside) {
      long long width = (long long)zxv_length(part);
      for (long long at = first; (at = seek(text, part, at, end, 0)) >= 0;
           at += width) {
        total++;
      }
    }
    return zxv_number(total);
  }
  int back = what == RFIND || what == RINDEX;
  long long at = inside ? seek(text, part, first, end, back) : -1;
  if (at < 0) {
    if (what == INDEX || what == RINDEX) {
      py_throw("ValueError", binary ? "subsection not found" : "substring not found");
    }
    return zxv_number(-1);
  }
  return zxv_number(binary ? (double)at : (double)points_before(text, (size_t)at));
}

static int blank(unsigned c, int binary) {
  return binary ? c == ' ' || (c >= 9 && c <= 13) : whitespace(c);
}

/* SIDE has bit 1 for the left end and bit 2 for the right end. */
static zx_value strip(zx_value text, zx_value args, size_t count, zx_value kw, int side,
                      int binary) {
  const char *name = side == 1 ? "lstrip" : side == 2 ? "rstrip" : "strip";
  positional(name, count, 0, 1, kw);
  zx_value chars = count ? zxv_get(args, zxv_number(0)) : zxv_null();
  if (!py_absent(chars) && !zxv_is_string(chars)) {
    py_throw_val("TypeError", zx_join(name, " arg must be None or str"));
  }
  chars = input_text(chars);
  int blanks = py_absent(chars);
  size_t first = 0, end = (size_t)zxv_length(text);
  /* A single unit below the surrogate range can never be part of another
   * character. This includes every possible byte in a binary strip. */
  if (!blanks && zxv_length(chars) == 1) {
    unsigned unit = (unsigned)zxv_char_code(chars, 0);
    if (unit < 0xd800) {
      while ((side & 1) && first < end && zxv_char_code(text, first) == unit) {
        first++;
      }
      while ((side & 2) && end > first && zxv_char_code(text, end - 1) == unit) {
        end--;
      }
      return span(text, first, end);
    }
  }
  while ((side & 1) && first < end) {
    size_t next = first;
    unsigned c = py_string_point(text, &next);
    if (!(blanks ? blank(c, binary) : contains(chars, c))) {
      break;
    }
    first = next;
  }
  while ((side & 2) && end > first) {
    size_t at = end - 1;
    while (at > first && !boundary(text, (long long)at)) {
      at--;
    }
    size_t next = at;
    unsigned c = py_string_point(text, &next);
    if (!(blanks ? blank(c, binary) : contains(chars, c))) {
      break;
    }
    end = at;
  }
  return span(text, first, end);
}

static zx_value rsplit(zx_value text, zx_value separator, long long maximum,
                       int binary) {
  zx_value parts = zxv_array();
  long long end = (long long)zxv_length(text);
  if (!py_absent(separator)) {
    long long width = (long long)zxv_length(separator), at;
    while (maximum && (at = seek(text, separator, 0, end, 1)) >= 0) {
      push(parts, span(text, (size_t)(at + width), (size_t)end));
      end = at;
      maximum--;
    }
    push(parts, span(text, 0, (size_t)end));
  } else {
    for (;;) {
      while (end && blank((unsigned)zxv_char_code(text, (double)(end - 1)), binary)) {
        end--;
      }
      if (!end) {
        break;
      }
      long long first = maximum ? end - 1 : 0;
      while (first &&
             !blank((unsigned)zxv_char_code(text, (double)(first - 1)), binary)) {
        first--;
      }
      push(parts, span(text, (size_t)first, (size_t)end));
      end = first;
      maximum--;
    }
  }
  return zxv_method0(parts, "reverse");
}

static zx_value partition(zx_value text, zx_value args, size_t count, zx_value kw,
                          int back) {
  positional(back ? "rpartition" : "partition", count, 1, 1, kw);
  zx_value separator = zxv_get(args, zxv_number(0));
  if (!zxv_is_string(separator)) {
    zx_value name =
        py_absent(separator) ? zxv_string("NoneType") : py_type_name(separator);
    py_throw_val("TypeError", zxv_concat(zxv_string("must be str, not "), name));
  }
  separator = input_text(separator);
  if (!zxv_length(separator)) {
    py_throw("ValueError", "empty separator");
  }
  size_t length = (size_t)zxv_length(text);
  long long at = seek(text, separator, 0, (long long)length, back);
  zx_value empty = zxv_string(""), result;
  if (at < 0) {
    result = back ? zxv_list(empty, empty, text) : zxv_list(text, empty, empty);
  } else {
    result = zxv_list(span(text, 0, (size_t)at), separator,
                      span(text, (size_t)at + (size_t)zxv_length(separator), length));
  }
  py_tuple_from_array(result);
  return result;
}

static zx_value remove_end(zx_value text, zx_value args, size_t count, zx_value kw,
                           int suffix) {
  const char *name = suffix ? "removesuffix" : "removeprefix";
  positional(name, count, 1, 1, kw);
  zx_value part = zxv_get(args, zxv_number(0));
  if (!zxv_is_string(part)) {
    zx_value type = py_absent(part) ? zxv_string("None") : py_type_name(part);
    py_throw_val("TypeError", zx_join(name, "() argument must be str, not ", type));
  }
  part = input_text(part);
  size_t length = (size_t)zxv_length(text), width = (size_t)zxv_length(part);
  size_t after, start = suffix ? length - width : 0;
  if (width > length || !boundary(text, (long long)start) ||
      !match(text, start, length, part, &after)) {
    return text;
  }
  return suffix ? span(text, 0, start) : span(text, width, length);
}

static zx_value padding(zx_value fill, long long count) {
  return count > 0 ? zxv_method1(fill, "repeat", zxv_number((double)count))
                   : zxv_string("");
}

/* SIDE is -1 for ljust, 1 for rjust and 0 for center. */
static zx_value justify(zx_value text, zx_value args, size_t count, zx_value kw,
                        int side, int binary) {
  const char *name = side < 0 ? "ljust" : side ? "rjust" : "center";
  positional(name, count, 1, 2, kw);
  long long width = whole(zxv_get(args, zxv_number(0)));
  zx_value fill = zxv_string(" ");
  if (count > 1) {
    fill = zxv_get(args, zxv_number(1));
    if (!zxv_is_string(fill)) {
      py_throw_val(
          "TypeError",
          zxv_concat(zxv_string("The fill character must be a unicode "
                                "character, not "),
                     py_absent(fill) ? zxv_string("NoneType") : py_type_name(fill)));
    }
    fill = input_text(fill);
    if (point_count(fill) != 1) {
      if (binary) {
        py_throw_val(
            "TypeError",
            zx_join(name,
                    "() argument 2 must be a byte string of length 1, not bytes"));
      }
      py_throw("TypeError", "The fill character must be exactly one character long");
    }
  }
  long long missing = width - (long long)point_count(text);
  if (missing <= 0) {
    return text;
  }
  long long left = side < 0 ? 0 : side ? missing : missing / 2 + (missing & width & 1);
  return zxv_concat(zxv_concat(padding(fill, left), text),
                    padding(fill, missing - left));
}

static zx_value zfill(zx_value text, zx_value args, size_t count, zx_value kw) {
  positional("zfill", count, 1, 1, kw);
  long long missing =
      whole(zxv_get(args, zxv_number(0))) - (long long)point_count(text);
  if (missing <= 0) {
    return text;
  }
  size_t length = (size_t)zxv_length(text);
  unsigned first = length ? (unsigned)zxv_char_code(text, 0) : 0;
  size_t sign = first == '+' || first == '-';
  return zxv_concat(zxv_concat(span(text, 0, sign), padding(zxv_string("0"), missing)),
                    span(text, sign, length));
}

static zx_value expandtabs(zx_value text, zx_value args, size_t count, zx_value kw) {
  static const char *const names[] = {"tabsize"};
  if (count > 1) {
    positional("expandtabs", count, 0, 1, zxv_null());
  }
  py_validate_keywords(kw, count, names, 1);
  long long size = whole(py_arg(args, count, 0, kw, "tabsize", zxv_number(8)));
  zx_value parts = zxv_array();
  size_t length = (size_t)zxv_length(text), first = 0;
  long long column = 0;
  for (size_t at = 0; at < length;) {
    size_t next = at;
    unsigned c = py_string_point(text, &next);
    if (c == '\t') {
      push(parts, span(text, first, at));
      if (size > 0) {
        long long wide = size - column % size;
        push(parts, padding(zxv_string(" "), wide));
        column += wide;
      }
      first = next;
    } else {
      column = c == '\n' || c == '\r' ? 0 : column + 1;
    }
    at = next;
  }
  push(parts, span(text, first, length));
  return zxv_join_items(parts, zxv_string(""));
}

/* Case and character classes of ASCII letters. Other units have neither. */
static int upper_letter(unsigned c) {
  return c >= 'A' && c <= 'Z';
}

static int lower_letter(unsigned c) {
  return c >= 'a' && c <= 'z';
}

static zx_value ascii_case(zx_value text, zx_value name) {
  int upper = zxv_equal(name, zxv_string("upper"));
  int title = zxv_equal(name, zxv_string("title"));
  int swap = zxv_equal(name, zxv_string("swapcase"));
  int capitalize = zxv_equal(name, zxv_string("capitalize"));
  zx_value out = zxv_string("");
  size_t length = (size_t)zxv_length(text), first = 0;
  int previous = 0;
  for (size_t i = 0; i < length; i++) {
    unsigned c = (unsigned)zxv_char_code(text, (double)i);
    int letter = upper_letter(c) || lower_letter(c);
    int raise =
        swap ? lower_letter(c) : upper || (title && !previous) || (capitalize && !i);
    if (letter && raise != upper_letter(c)) {
      out = zxv_concat(zxv_concat(out, span(text, first, i)), zxv_char(c ^ 32));
      first = i + 1;
    }
    previous = letter;
  }
  return zxv_concat(out, span(text, first, length));
}

static zx_value ascii_class(zx_value text, zx_value name) {
  size_t length = (size_t)zxv_length(text);
  if (zxv_equal(name, zxv_string("isascii"))) {
    for (size_t i = 0; i < length; i++) {
      if (zxv_char_code(text, (double)i) > 127) {
        return zxv_boolean(0);
      }
    }
    return zxv_boolean(1);
  }
  int alpha = zxv_equal(name, zxv_string("isalpha"));
  int alnum = zxv_equal(name, zxv_string("isalnum"));
  int digit = zxv_equal(name, zxv_string("isdigit"));
  int space = zxv_equal(name, zxv_string("isspace"));
  int upper = zxv_equal(name, zxv_string("isupper"));
  int lower = zxv_equal(name, zxv_string("islower"));
  int previous = 0, cased = 0;
  for (size_t i = 0; i < length; i++) {
    unsigned c = (unsigned)zxv_char_code(text, (double)i);
    int up = upper_letter(c), low = lower_letter(c), number = c >= '0' && c <= '9';
    if (alpha || alnum || digit || space) {
      if (!(space ? blank(c, 1)
                  : (!digit && (up || low)) || ((alnum || digit) && number))) {
        return zxv_boolean(0);
      }
      cased = 1;
      continue;
    }
    if (upper ? low : lower ? up : (up && previous) || (low && !previous)) {
      return zxv_boolean(0);
    }
    previous = up || low;
    cased |= previous;
  }
  return zxv_boolean(cased);
}

#endif
