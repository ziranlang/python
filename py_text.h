#ifndef ZIRAN_PY_TEXT_H
#define ZIRAN_PY_TEXT_H

#include "py_common.h"
#include <stdio.h>
#include <zx.h>

/* Python str policy over the shared text helpers in ziran_value.h. Positions
 * are UTF-16 code units and the runner applies no language rules. */

/* Filenames and matched groups can contain arbitrary bytes. Quote bytes
 * directly, without a filesystem or Unicode decoding step. */
static Value py_literal_repr(Value value) {
  int bytes = py_is_bytes(value), single = 0, double_quote = 0;
  if (!bytes && !zxv_is_string(value)) {
    return zxv_to_string(value);
  }
  size_t n = (size_t)zx_length(value);
  for (size_t i = 0; i < n; i++) {
    unsigned c = bytes ? zx_number(zx_get(value, i)) : zx_char_code(value, i);
    single |= c == '\'';
    double_quote |= c == '"';
  }
  unsigned quote = single && !double_quote ? '"' : '\'';
  Value parts = zx_list(bytes ? "b" : "", zxv_char(quote));
  for (size_t i = 0; i < n;) {
    unsigned c = bytes ? zx_number(zx_get(value, i++)) : py_string_point(value, &i);
    if (c == quote || c == '\\') {
      zxv_append(parts, zx_join("\\", zxv_char(c)));
    } else if (c == '\t' || c == '\n' || c == '\r') {
      zxv_append(parts, zx(c == '\t' ? "\\t" : c == '\n' ? "\\n" : "\\r"));
    } else if (c < 32 ||
               (c >= 127 &&
                (bytes ||
                 !zx_truth(zx_call(zxv_import("ziran/python/printable.c", "printable"),
                                   c))))) {
      char buf[11];
      snprintf(buf, sizeof buf,
               c < 256     ? "\\x%02x"
               : c < 65536 ? "\\u%04x"
                           : "\\U%08x",
               c);
      zxv_append(parts, zx(buf));
    } else {
      zxv_append(parts, py_string_character(c));
    }
  }
  zxv_append(parts, zxv_char(quote));
  return zxv_join_items(parts, zx(""));
}

/* str.join: every item must be a str. */
static zx_value py_join(zx_value separator, zx_value items) {
  size_t count = (size_t)zxv_length(items);
  for (size_t i = 0; i < count; i++) {
    if (!zxv_is_string(zxv_get(items, zxv_number((double)i)))) {
      char message[64];
      snprintf(message, sizeof message, "sequence item %.0f: expected str instance",
               (double)i);
      py_throw("TypeError", message);
    }
  }
  return zxv_join_items(items, separator);
}

/* ', '.join(map(str, items)): strings join as they are, and other items
 * take the explicit text conversion first. */
static zx_value py_join_str(zx_value separator, zx_value items) {
  size_t count = (size_t)zxv_length(items);
  zx_value texts = zxv_array();
  for (size_t i = 0; i < count; i++) {
    zx_value item = zxv_get(items, zxv_number((double)i));
    zxv_append(texts, zxv_is_string(item) ? item : zxv_to_string(item));
  }
  return zxv_join_items(texts, separator);
}

/* str.split(sep) for an explicit separator, without a split limit. */
static zx_value py_split(zx_value text, zx_value separator) {
  if (!zxv_length(separator)) {
    py_throw("ValueError", "empty separator");
  }
  return zxv_split(text, separator);
}

/* str.replace(old, new): every occurrence. An empty OLD inserts NEW before
 * every code point and at the end. */
static zx_value py_replace(zx_value text, zx_value old, zx_value replacement) {
  if (zxv_length(old)) {
    return zxv_replace_all(text, old, replacement);
  }
  zx_value parts = zxv_list(zxv_string(""));
  size_t length = (size_t)zxv_length(text);
  for (size_t at = 0; at < length;) {
    size_t from = at;
    py_string_point(text, &at);
    zxv_append(parts, zxv_units(text, (double)from, (double)(at - from)));
  }
  zxv_append(parts, zxv_string(""));
  return zxv_join_items(parts, replacement);
}

/* str.isspace for one code unit: Unicode White_Space plus the C0 separators
 * Python counts as whitespace. */
static int py_space_unit(unsigned unit) {
  return (unit >= 9 && unit <= 13) || (unit >= 0x1c && unit <= 0x20) || unit == 0x85 ||
         unit == 0xa0 || unit == 0x1680 || (unit >= 0x2000 && unit <= 0x200a) ||
         unit == 0x2028 || unit == 0x2029 || unit == 0x202f || unit == 0x205f ||
         unit == 0x3000;
}

/* str.strip() without arguments. */
static zx_value py_strip(zx_value text) {
  double end = zxv_length(text), start = 0;
  while (start < end && py_space_unit((unsigned)zxv_char_code(text, start))) {
    start++;
  }
  while (end > start && py_space_unit((unsigned)zxv_char_code(text, end - 1))) {
    end--;
  }
  return zxv_units(text, start, end - start);
}

/* str.lstrip() without arguments. */
static zx_value py_lstrip(zx_value text) {
  double end = zxv_length(text), start = 0;
  while (start < end && py_space_unit((unsigned)zxv_char_code(text, start))) {
    start++;
  }
  return zxv_units(text, start, end - start);
}

/* list.copy() */
static zx_value py_list_copy(zx_value items) {
  return zxv_range(items, 0, zxv_length(items));
}

/* list.pop() and list.pop(0): the removed item, or undefined when empty. */
static zx_value py_list_pop(zx_value items) {
  return zxv_get(zxv_splice(items, zxv_length(items) - 1, 1, zxv_undefined()),
                 zxv_number(0));
}

static zx_value py_list_shift(zx_value items) {
  return zxv_get(zxv_splice(items, 0, 1, zxv_undefined()), zxv_number(0));
}

/* list.insert(at, value) for an index already inside the list's bounds. */
static void py_list_insert(zx_value items, double at, zx_value value) {
  zxv_splice(items, at, 0, zxv_list(value));
}

/* list.reverse() */
static void py_list_reverse(zx_value items) {
  for (double i = 0, j = zxv_length(items) - 1; i < j; i++, j--) {
    zx_value first = zxv_get(items, zxv_number(i));
    zxv_set(items, zxv_number(i), zxv_get(items, zxv_number(j)));
    zxv_set(items, zxv_number(j), first);
  }
}

static zx_value py_list_step(zx_value state, zx_value args) {
  (void)args;
  zx_value items = zxv_get(state, zxv_number(0));
  double at = zxv_as_number(zxv_get(state, zxv_number(1)));
  if (at >= zxv_length(items)) {
    return zxv_record("done", zxv_boolean(1), "value", zxv_undefined());
  }
  zxv_set(state, zxv_number(1), zxv_number(at + 1));
  return zxv_record("done", zxv_boolean(0), "value", zxv_get(items, zxv_number(at)));
}

static zx_value py_iterator_self(zx_value self, zx_value args) {
  (void)args;
  return self;
}

/* iter(list): a live iterator that reads the list's current length on each
 * step, with the next/__iter__ protocol of the Python adapters. */
static zx_value py_list_iterator(zx_value items) {
  zx_value iterator =
      zxv_record("next", zxv_bind(py_list_step, zxv_list(items, zxv_number(0))));
  zxv_set(iterator, zxv_string("__iter__"), zxv_bind(py_iterator_self, iterator));
  return iterator;
}

/* seq[:count] for a str or a list. */
static zx_value py_head(zx_value sequence, double count) {
  return zxv_is_string(sequence) ? zxv_units(sequence, 0, count)
                                 : zxv_range(sequence, 0, count);
}

/* first + second for two lists, as a new list. */
static zx_value py_list_concat(zx_value first, zx_value second) {
  zx_value joined = py_list_copy(first);
  zxv_splice(joined, zxv_length(joined), 0, second);
  return joined;
}

/* A Python int or float as repr() and %r print it: an integer without a
 * fraction, a float in the shortest digits that read back as the same double. */
static zx_value py_number_repr(zx_value number) {
  if (py_is_float(number)) {
    return zxv_call1(zxv_import("ziran/python/floats.c", "repr"),
                     zxv_number(zxv_as_number(number)));
  }
  char text[352];
  snprintf(text, sizeof text, "%.0f", zxv_as_number(number));
  return zxv_string(text);
}

#endif
