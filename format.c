#include "../math/digits.h"
#include "py_common.h"

/* Python's format specifications for str, int and float, shared by format(),
 * f-strings, str.format and the % operator. Digits are exact at every
 * precision and never pass through the host's printf or its locale. */
typedef struct {
  unsigned fill, type;
  char align, sign;
  int zero, alternate, separator;
  /* -1 when absent. */
  int width, precision;
} Spec;

static void fail(const char *kind, const char *before, unsigned code,
                 const char *after) {
  zx_value message = zxv_concat(zxv_string(before), py_string_character(code));
  py_throw_val(kind, zxv_concat(message, zxv_string(after)));
}

static zx_value repeated(unsigned code, long long count) {
  return count > 0 ? zxv_method1(py_string_character(code), "repeat", zxv_number(count))
                   : zxv_string("");
}

/* Decimal number at *AT, or -1 when there is none. */
static int amount(zx_value text, size_t *at) {
  long long value = -1;
  for (; *at < (size_t)zxv_length(text); ++*at) {
    unsigned c = (unsigned)zxv_char_code(text, (double)*at);
    if (c < '0' || c > '9') {
      break;
    }
    value = (value < 0 ? 0 : value) * 10 + (c - '0');
    if (value > 2147483647) {
      py_throw("ValueError", "Too many decimal digits in format string");
    }
  }
  return (int)value;
}

static int alignment(unsigned c) {
  return c == '<' || c == '>' || c == '=' || c == '^';
}

static Spec parse_spec(zx_value text, const char *name) {
  Spec spec = {.fill = ' ', .width = -1, .precision = -1};
  size_t size = (size_t)zxv_length(text), at = 0, next = 0;
#define PEEK (at < size ? (unsigned)zxv_char_code(text, (double)at) : 0)
  int filled = 0;
  if (size) {
    unsigned first = py_string_point(text, &next);
    if (next < size && alignment((unsigned)zxv_char_code(text, (double)next))) {
      spec.fill = first;
      filled = 1;
      at = next;
    }
  }
  if (alignment(PEEK)) {
    spec.align = (char)PEEK;
    at++;
  }
  if (PEEK == '+' || PEEK == '-' || PEEK == ' ') {
    spec.sign = (char)PEEK;
    at++;
  }
  if (PEEK == 'z') {
    spec.zero = 1;
    at++;
  }
  if (PEEK == '#') {
    spec.alternate = 1;
    at++;
  }
  if (!filled && PEEK == '0') {
    spec.fill = '0';
    if (!spec.align) {
      spec.align = strcmp(name, "str") ? '=' : 0;
    }
    at++;
  }
  spec.width = amount(text, &at);
  if (PEEK == ',') {
    spec.separator = ',';
    at++;
  }
  if (PEEK == '_') {
    if (spec.separator) {
      py_throw("ValueError", "Cannot specify both ',' and '_'.");
    }
    spec.separator = '_';
    at++;
  }
  if (PEEK == ',') {
    py_throw("ValueError", spec.separator == '_' ? "Cannot specify both ',' and '_'."
                                                 : "Cannot specify ',' with ','.");
  }
  if (PEEK == '.') {
    at++;
    spec.precision = amount(text, &at);
    if (spec.precision < 0) {
      py_throw("ValueError", "Format specifier missing precision");
    }
  }
#undef PEEK
  if (at < size) {
    spec.type = py_string_point(text, &at);
  }
  if (at < size) {
    zx_value message = zxv_concat(zxv_string("Invalid format specifier '"), text);
    message = zxv_concat(message, zxv_string("' for object of type '"));
    message = zxv_concat(message, zxv_string(name));
    py_throw_val("ValueError", zxv_concat(message, zxv_string("'")));
  }
  if (spec.separator && spec.type && !strchr("deEfFgG%", (int)spec.type) &&
      !(spec.separator == '_' && strchr("boxX", (int)spec.type))) {
    fail("ValueError",
         spec.separator == ',' ? "Cannot specify ',' with '"
                               : "Cannot specify '_' with '",
         spec.type, "'.");
  }
  return spec;
}

static void unknown(unsigned type, const char *name) {
  char after[64];
  snprintf(after, sizeof after, "' for object of type '%s'", name);
  fail("ValueError", "Unknown format code '", type, after);
}

static zx_value padded(zx_value before, zx_value body, long long size, const Spec *spec,
                       int align) {
  long long pad = spec->width - size;
  if (pad <= 0) {
    return zxv_concat(before, body);
  }
  if (align == '=') {
    return zxv_concat(before, zxv_concat(repeated(spec->fill, pad), body));
  }
  long long left = align == '<' ? 0 : align == '^' ? pad / 2 : pad;
  body = zxv_concat(zxv_concat(before, body), repeated(spec->fill, pad - left));
  return zxv_concat(repeated(spec->fill, left), body);
}

/* A number is its sign and prefix, the digits before the point, which take the
 * separators and the zero padding, and everything after them. */
static zx_value number(const char *prefix, const char *lead, size_t count,
                       const char *rest, const Spec *spec, int group) {
  size_t outside = strlen(prefix) + strlen(rest);
  long long least = 0;
  if (count && spec->fill == '0' && spec->align == '=') {
    least = spec->width - (long long)outside;
  }
  size_t limit = 2 * (count + (least > 0 ? (size_t)least : 0)) + 2;
  char *digits = (char *)malloc(limit + strlen(rest) + 1);
  if (!digits) {
    py_throw("RuntimeError", "out of memory");
  }
  size_t at = limit, left = count;
  strcpy(digits + limit, rest);
  for (int in_group = 0; left || least > 0; in_group++) {
    if (spec->separator && in_group == group) {
      digits[--at] = (char)spec->separator;
      in_group = 0;
      least--;
    }
    digits[--at] = left ? lead[--left] : '0';
    least--;
  }
  zx_value body = zxv_string(digits + at);
  long long size = (long long)(limit - at + outside);
  free(digits);
  return padded(zxv_string(prefix), body, size, spec, spec->align ? spec->align : '>');
}

static const char *sign_text(const Spec *spec, int negative) {
  return negative ? "-" : spec->sign == '+' ? "+" : spec->sign == ' ' ? " " : "";
}

static zx_value format_float(double value, const Spec *spec, const char *name) {
  unsigned type = spec->type;
  if (type && !strchr("eEfFgGn%", (int)type)) {
    unknown(type, name);
  }
  int upper = type == 'E' || type == 'F' || type == 'G', negative = signbit(value);
  const char *tail = type == '%' ? "%" : "";
  if (type == '%') {
    value *= 100;
  }
  if (!isfinite(value)) {
    char rest[8];
    snprintf(rest, sizeof rest, "%s%s",
             isnan(value) ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf"), tail);
    return number(sign_text(spec, negative && !isnan(value)), "", 0, rest, spec, 3);
  }
  int fixed = type == 'f' || type == 'F' || type == '%';
  int scientific = type == 'e' || type == 'E';
  int shortest = !type && spec->precision < 0;
  int precision = spec->precision < 0 ? 6 : spec->precision;
  char digits[ZIRAN_EXACT_DIGITS];
  int count = 0, point = 1;
  if (value != 0) {
    double size = fabs(value);
    if (shortest) {
      count = ziran_shortest_digits(size, digits, &point);
    } else {
      count = ziran_exact_digits(size, digits, &point);
      int keep = fixed        ? point + precision
                 : scientific ? precision + 1
                 : precision  ? precision
                              : 1;
      count = ziran_round_digits(digits, count, keep, &point);
    }
  }
  if (!count) {
    point = 1;
    negative = negative && !spec->zero;
  }
  int figures = shortest ? (count ? count : 1) : precision ? precision : 1;
  if (!fixed && !scientific) {
    scientific = point <= -4 || point > (shortest ? 16 : figures - !type);
    precision = spec->alternate ? figures : count;
    precision -= scientific ? 1 : point;
    if (precision <= 0) {
      precision = !type && !scientific;
    }
  }
  /* digits[i] stands i - shift places after the point. */
  int shift = scientific ? 1 : point, whole = shift > 0 ? shift : 1;
  char *text = (char *)malloc((size_t)whole + (size_t)precision + 16);
  if (!text) {
    py_throw("RuntimeError", "out of memory");
  }
  char *lead = text, *rest = text + whole, *end = rest;
  for (int i = 0; i < whole; i++) {
    lead[i] = shift > 0 && i < count ? digits[i] : '0';
  }
  if (precision || spec->alternate) {
    *end++ = '.';
  }
  for (int i = shift; i < shift + precision; i++) {
    *end++ = i >= 0 && i < count ? digits[i] : '0';
  }
  if (scientific) {
    int exponent = point - 1;
    end += snprintf(end, 12, "%c%c%02d", upper ? 'E' : 'e', exponent < 0 ? '-' : '+',
                    exponent < 0 ? -exponent : exponent);
  }
  strcpy(end, tail);
  zx_value result =
      number(sign_text(spec, negative), lead, (size_t)whole, rest, spec, 3);
  free(text);
  return result;
}

/* The digits of an int, without its sign. */
static char *integer_digits(zx_value value, unsigned type, int *negative) {
  int radix = type == 'b' ? 2 : type == 'o' ? 8 : type == 'x' || type == 'X' ? 16 : 10;
  size_t size;
  char *text = py_cstr(zxv_method1(value, "toString", zxv_number(radix)), &size);
  *negative = text[0] == '-';
  if (*negative) {
    memmove(text, text + 1, size);
  }
  for (char *c = text; type == 'X' && *c; c++) {
    *c = *c >= 'a' ? (char)(*c - 32) : *c;
  }
  return text;
}

static zx_value character_text(double code) {
  if (!(code >= 0 && code <= 0x10ffff)) {
    py_throw("OverflowError", "%c arg not in range(0x110000)");
  }
  return py_string_character((unsigned)code);
}

static zx_value format_integer(zx_value value, const Spec *spec, const char *name) {
  unsigned type = spec->type;
  if (type && !strchr("bcdnoxX", (int)type)) {
    unknown(type, name);
  }
  if (spec->precision >= 0) {
    py_throw("ValueError", "Precision not allowed in integer format specifier");
  }
  if (spec->zero) {
    py_throw("ValueError",
             "Negative zero coercion (z) not allowed in integer format specifier");
  }
  if (type == 'c') {
    if (spec->sign) {
      py_throw("ValueError", "Sign not allowed with integer format specifier 'c'");
    }
    if (spec->alternate) {
      py_throw("ValueError",
               "Alternate form (#) not allowed with integer format specifier 'c'");
    }
    /* Seven digits reach past the last code point. */
    int below;
    char *code = integer_digits(value, 'd', &below);
    zx_value text = character_text(below || strlen(code) > 7 ? -1 : atof(code));
    free(code);
    return padded(zxv_string(""), text, 1, spec, spec->align ? spec->align : '>');
  }
  int negative;
  char *digits = integer_digits(value, type, &negative);
  char prefix[4];
  int radix = type && strchr("boxX", (int)type) != NULL;
  snprintf(prefix, sizeof prefix, "%s", sign_text(spec, negative));
  if (radix && spec->alternate) {
    size_t at = strlen(prefix);
    prefix[at] = '0';
    prefix[at + 1] = (char)type;
    prefix[at + 2] = 0;
  }
  zx_value result = number(prefix, digits, strlen(digits), "", spec, radix ? 4 : 3);
  free(digits);
  return result;
}

/* The first PRECISION characters of TEXT, padded to the width. */
static zx_value aligned_text(zx_value text, const Spec *spec, int align) {
  size_t at = 0, length = (size_t)zxv_length(text);
  long long count = 0;
  while (at < length && (spec->precision < 0 || count < spec->precision)) {
    py_string_point(text, &at);
    count++;
  }
  if (at < length) {
    text = zxv_method2(text, "slice", zxv_number(0), zxv_number((double)at));
  }
  return padded(zxv_string(""), text, count, spec, align);
}

static zx_value format_text(zx_value text, const Spec *spec) {
  if (spec->type && spec->type != 's') {
    unknown(spec->type, "str");
  }
  if (spec->sign) {
    py_throw("ValueError", spec->sign == ' '
                               ? "Space not allowed in string format specifier"
                               : "Sign not allowed in string format specifier");
  }
  if (spec->zero) {
    py_throw("ValueError",
             "Negative zero coercion (z) not allowed in string format specifier");
  }
  if (spec->alternate) {
    py_throw("ValueError", "Alternate form (#) not allowed in string format specifier");
  }
  if (spec->align == '=') {
    py_throw("ValueError", "'=' alignment not allowed in string format specifier");
  }
  if (spec->separator) {
    fail("ValueError", "Cannot specify '", (unsigned)spec->separator, "' with 's'.");
  }
  return aligned_text(text, spec, spec->align ? spec->align : '<');
}

/* format(value, spec, type name). An int arrives as a number when the
 * specification asks for a float. */
static zx_value format(zx_value context, zx_value args) {
  (void)context;
  zx_value value = zxv_get(args, zxv_number(0));
  char *name = py_cstr(zxv_get(args, zxv_number(2)), NULL);
  Spec spec = parse_spec(zxv_get(args, zxv_number(1)), name);
  zx_value result;
  if (!strcmp(name, "str")) {
    result = format_text(value, &spec);
  } else if (!strcmp(name, "float") ||
             (spec.type && strchr("eEfFgG%", (int)spec.type))) {
    result = format_float(zxv_as_number(value), &spec, name);
  } else {
    result = format_integer(value, &spec, name);
  }
  free(name);
  return result;
}

/* One step through a % format from the unit [at], which is character [index]:
 * [text before it, at, index, conversion, key, flags, width, precision].
 * A width or precision of -2 is a '*' and -1 is absent; the conversion is ''
 * at the end of the format and '%%' for a plain percent sign. */
static zx_value percent_step(zx_value context, zx_value args) {
  (void)context;
  zx_value text = zxv_get(args, zxv_number(0));
  size_t at = (size_t)zxv_as_number(zxv_get(args, zxv_number(1)));
  double index = zxv_as_number(zxv_get(args, zxv_number(2)));
  size_t size = (size_t)zxv_length(text), start = at;
#define UNIT (at < size ? (unsigned)zxv_char_code(text, (double)at) : 0)
#define SPAN(from, to)                                                                 \
  zxv_method2(text, "slice", zxv_number((double)(from)), zxv_number((double)(to)))
  while (at < size && UNIT != '%') {
    py_string_point(text, &at);
    index++;
  }
  zx_value literal = SPAN(start, at), key = zxv_null();
  if (at == size) {
    return zxv_list(literal, zxv_number((double)at), zxv_number(index), zxv_string(""));
  }
  start = at++;
  if (UNIT == '(') {
    size_t from = ++at;
    int depth = 1;
    while (at < size && depth) {
      depth += UNIT == '(' ? 1 : UNIT == ')' ? -1 : 0;
      at++;
    }
    if (depth) {
      py_throw("ValueError", "incomplete format key");
    }
    key = SPAN(from, at - 1);
  }
  if (UNIT == '%' && at == start + 1) {
    return zxv_list(literal, zxv_number((double)at + 1), zxv_number(index + 2),
                    zxv_string("%%"), key, zxv_string(""), zxv_number(-1),
                    zxv_number(-1));
  }
  size_t flags = at;
  while (UNIT && strchr("-+ #0", (int)UNIT)) {
    at++;
  }
  zx_value flag_text = SPAN(flags, at);
  int sizes[2] = {-1, -1};
  for (int i = 0; i < 2; i++) {
    if (i) {
      if (UNIT != '.') {
        break;
      }
      at++;
    }
    if (UNIT == '*') {
      sizes[i] = -2;
      at++;
    } else {
      sizes[i] = amount(text, &at);
      if (i && sizes[i] < 0) {
        sizes[i] = 0;
      }
    }
  }
  if (UNIT == 'h' || UNIT == 'l' || UNIT == 'L') {
    at++;
  }
  if (at >= size) {
    py_throw("ValueError", "incomplete format");
  }
  for (size_t i = start; i < at;) {
    py_string_point(text, &i);
    index++;
  }
  zx_value conversion = py_string_character(py_string_point(text, &at));
#undef UNIT
#undef SPAN
  return zxv_list(literal, zxv_number((double)at), zxv_number(index + 1), conversion,
                  key, flag_text, zxv_number(sizes[0]), zxv_number(sizes[1]));
}

/* One % conversion: (value, conversion, flags, width, precision). The value is
 * already the text, the int or the float that the conversion takes. */
static zx_value percent_format(zx_value context, zx_value args) {
  (void)context;
  zx_value value = zxv_get(args, zxv_number(0));
  char *flags = py_cstr(zxv_get(args, zxv_number(2)), NULL);
  Spec spec = {.fill = ' ',
               .type = (unsigned)zxv_char_code(zxv_get(args, zxv_number(1)), 0),
               .align = strchr(flags, '-') ? '<' : '>',
               .sign = strchr(flags, '+')   ? '+'
                       : strchr(flags, ' ') ? ' '
                                            : 0,
               .alternate = strchr(flags, '#') != NULL,
               .width = (int)zxv_as_number(zxv_get(args, zxv_number(3))),
               .precision = (int)zxv_as_number(zxv_get(args, zxv_number(4)))};
  if (spec.align == '>' && strchr(flags, '0')) {
    spec.fill = '0';
    spec.align = '=';
  }
  free(flags);
  if (spec.type == 's' || spec.type == 'c') {
    spec.fill = ' ';
    return aligned_text(value, &spec, spec.align == '<' ? '<' : '>');
  }
  if (strchr("eEfFgG", (int)spec.type)) {
    return format_float(zxv_as_number(value), &spec, "float");
  }
  int negative;
  char *digits = integer_digits(value, spec.type, &negative);
  size_t count = strlen(digits);
  size_t zeros = spec.precision > (int)count ? (size_t)spec.precision - count : 0;
  char *lead = (char *)malloc(zeros + count + 1);
  if (!lead) {
    py_throw("RuntimeError", "out of memory");
  }
  memset(lead, '0', zeros);
  strcpy(lead + zeros, digits);
  char prefix[4];
  snprintf(prefix, sizeof prefix, "%s", sign_text(&spec, negative));
  if (spec.alternate && spec.type != 'd') {
    size_t at = strlen(prefix);
    prefix[at] = '0';
    prefix[at + 1] = (char)spec.type;
    prefix[at + 2] = 0;
  }
  zx_value result = number(prefix, lead, zeros + count, "", &spec, 3);
  free(digits);
  free(lead);
  return result;
}

static void zx_module_init(void) {
  zxv_export("format", zxv_bind(format, zxv_null()));
  zxv_export("percentStep", zxv_bind(percent_step, zxv_null()));
  zxv_export("percentFormat", zxv_bind(percent_format, zxv_null()));
}
