/* CPython 3.13 exception families. Keep class identity stable within a ZX
   module, including the IOError and EnvironmentError aliases. */
#include "py_common.h"
#include <zx.h>

/* Only the json module makes these errors. It brings the function for it, so that no
 * other program carries a JSON scanner. */
static Value json_decode_error;
static int json_decode_error_known;

/* A program that reads tracebacks sees every error when it is made. */
static Value watcher;
static int watched;

static Value construct(Value name, Value args);
static int matches(Value types, Value obj, Value target);

static Value group_method(Value context, Value args);

static void bind_group(Value types, Value group) {
  const char *methods[] = {"derive", "split", "subgroup"};
  for (unsigned i = 0; i < sizeof(methods) / sizeof(methods[0]); i++) {
    zx_set(group, methods[i],
           zxv_bind(group_method, zx_list(types, group, methods[i])));
  }
}

/* BaseExceptionGroup narrows to ExceptionGroup only when every member is
 * ordinary. The same rule applies independently to each partition. */
static Value construct_group(Value types, Value args) {
  Value members = zx_get(args, 1);
  if (zx_length(args) != 2) {
    py_throw_val("TypeError",
                 zx_join("BaseExceptionGroup.__new__() takes exactly 2 arguments (",
                         py_digits(zx_length(args)), " given)"));
  }
  if (!zxv_is_string(zx_get(args, 0))) {
    py_throw_val("TypeError",
                 zx_join("BaseExceptionGroup.__new__() argument 1 must be str, not ",
                         py_type_name(zx_get(args, 0))));
  }
  if (!zxv_is_array(members)) {
    py_throw("TypeError", "second argument (exceptions) must be a sequence");
  }
  if (!zx_length(members)) {
    py_throw("ValueError", "second argument (exceptions) must be a non-empty sequence");
  }
  int ordinary = 1;
  for (unsigned i = 0; i < zx_length(members); i++) {
    Value member = zx_get(members, i);
    if (py_absent(member) || zx_equal(zxv_typeof(member), "function") ||
        !matches(types, member, zx_get(types, "BaseException"))) {
      py_throw_val("ValueError",
                   zx_join("Item ", py_digits(i),
                           " of second argument (exceptions) is not an exception"));
    }
    if (!matches(types, member, zx_get(types, "Exception"))) {
      ordinary = 0;
    }
  }
  Value result =
      construct(zx(ordinary ? "ExceptionGroup" : "BaseExceptionGroup"), args);
  bind_group(types, result);
  return result;
}

static Value construct_regular_group(Value types, Value args) {
  Value result = construct_group(types, args);
  if (zx_equal(zx_get(result, "kind"), "BaseExceptionGroup")) {
    py_throw("TypeError", "Cannot nest BaseExceptions in an ExceptionGroup");
  }
  return result;
}

static Value group_part(Value group, Value items) {
  if (!zx_length(items)) {
    return zx_null();
  }
  Value part = zx_method(group, "derive", items);
  zx_set(part, "__cause__", zx_get(group, "__cause__"));
  zx_set(part, "__context__", zx_get(group, "__context__"));
  zx_set(part, "__traceback__", zx_get(group, "__traceback__"));
  zx_set(part, "__suppress_context__", zx_bool(1));
  Value notes = zx_get(group, "__notes__");
  if (zxv_is_array(notes)) {
    zx_set(part, "__notes__", zxv_range(notes, 0, zx_length(notes)));
  }
  return part;
}

/* Test each group before its children. A match preserves that entire subtree
 * and a predicate must run at most once per node, including during split. */
static Value partition_group(Value types, Value item, Value condition, int predicate,
                             int split) {
  int selected = predicate ? zx_truth(zxv_call1(condition, item))
                           : matches(types, item, condition);
  if (selected) {
    return zx_list(item, zx_null());
  }
  if (!zx_truth(zx_get(item, "$group"))) {
    return zx_list(zx_null(), item);
  }
  Value yes = zxv_array(), no = zxv_array(), members = zx_get(item, "exceptions");
  for (unsigned i = 0; i < zx_length(members); i++) {
    Value pair =
        partition_group(types, zx_get(members, i), condition, predicate, split);
    if (!py_absent(zx_get(pair, 0))) {
      zxv_append(yes, zx_get(pair, 0));
    }
    if (split && !py_absent(zx_get(pair, 1))) {
      zxv_append(no, zx_get(pair, 1));
    }
  }
  Value selected_group = group_part(item, yes);
  return zx_list(selected_group, group_part(item, no));
}

static Value group_method(Value context, Value args) {
  Value types = zx_get(context, 0), group = zx_get(context, 1),
        method = zx_get(context, 2);
  if (zx_length(args) != 1) {
    py_throw_val("TypeError", zx_join("BaseExceptionGroup.", method,
                                      "() takes exactly one argument (",
                                      py_digits(zx_length(args)), " given)"));
  }
  Value condition = zx_get(args, 0);
  if (zx_equal(method, "derive")) {
    return construct_group(types, zx_list(zx_get(group, "message"), condition));
  }
  int predicate = zx_equal(zxv_typeof(condition), "function") &&
                  (zx_truth(zx_get(condition, "$function")) ||
                   py_absent(zx_get(condition, "__name__")));
  if (!predicate) {
    Value classes = !py_absent(condition) && zx_truth(zx_get(condition, "$tuple"))
                        ? condition
                        : zx_list(condition);
    for (unsigned i = 0; i < zx_length(classes); i++) {
      Value cls = zx_get(classes, i);
      if (!zx_equal(zxv_typeof(cls), "function") ||
          !matches(types, cls, zx_get(types, "BaseException"))) {
        py_throw("TypeError", "expected an exception type, a tuple of exception types, "
                              "or a callable (other than a class)");
      }
    }
  }
  int split = zx_equal(method, "split");
  Value pair = partition_group(types, group, condition, predicate, split);
  return split ? py_tuple_from_array(pair) : zx_get(pair, 0);
}

/* OSError and the errors that Python derives from it. */
static int system_error(Value name) {
  static const char *const names[] = {
      "OSError",           "FileNotFoundError",      "FileExistsError",
      "PermissionError",   "IsADirectoryError",      "NotADirectoryError",
      "TimeoutError",      "ConnectionError",        "BrokenPipeError",
      "InterruptedError",  "ConnectionRefusedError", "ConnectionResetError",
      "BlockingIOError",   "ConnectionAbortedError", "ChildProcessError",
      "ProcessLookupError"};
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    if (zx_equal(name, names[i])) {
      return 1;
    }
  }
  return 0;
}

/* OSError quotes each filename separately. A bytes path may contain arbitrary
 * non-UTF-8 data, so never run it through the filesystem decoder here. */
static Value error_filename(Value path) {
  int bytes = py_is_bytes(path), single = 0, double_quote = 0;
  if (!bytes && !zxv_is_string(path)) {
    return zxv_to_string(path);
  }
  size_t n = (size_t)zx_length(path);
  for (size_t i = 0; i < n; i++) {
    unsigned c = bytes ? zx_number(zx_get(path, i)) : zx_char_code(path, i);
    single |= c == '\'';
    double_quote |= c == '"';
  }
  unsigned quote = single && !double_quote ? '"' : '\'';
  Value parts = zx_list(bytes ? "b" : "", zxv_char(quote));
  for (size_t i = 0; i < n;) {
    unsigned c = bytes ? zx_number(zx_get(path, i++)) : py_string_point(path, &i);
    if (c == quote || c == '\\') {
      zxv_append(parts, zx_join("\\", zxv_char(c)));
    } else if (c == '\t' || c == '\n' || c == '\r') {
      zxv_append(parts, zx(c == '\t' ? "\\t" : c == '\n' ? "\\n" : "\\r"));
    } else if (c < 32 ||
               (c >= 127 &&
                (bytes ||
                 !zx_truth(zx_call(zxv_import("./printable.c", "printable"), c))))) {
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

static Value system_error_text(Value error, Value args) {
  (void)args;
  Value file = zx_get(error, "filename"), other = zx_get(error, "filename2");
  Value text = zx_join("[Errno ", zxv_to_string(zx_get(error, "errno")), "] ",
                       zxv_to_string(zx_get(error, "strerror")));
  if (py_absent(file)) {
    return text;
  }
  text = zx_join(text, ": ", error_filename(file));
  return py_absent(other) ? text : zx_join(text, " -> ", error_filename(other));
}

/* OSError(errno, text) makes the class that stands for the number, or NULL. */
static const char *numbered_error(double number) {
  static const struct {
    int number;
    const char *name;
  } known[] = {{1, "PermissionError"},        {2, "FileNotFoundError"},
               {3, "ProcessLookupError"},     {4, "InterruptedError"},
               {10, "ChildProcessError"},     {11, "BlockingIOError"},
               {13, "PermissionError"},       {17, "FileExistsError"},
               {20, "NotADirectoryError"},    {21, "IsADirectoryError"},
               {32, "BrokenPipeError"},       {103, "ConnectionAbortedError"},
               {104, "ConnectionResetError"}, {108, "BrokenPipeError"},
               {110, "TimeoutError"},         {111, "ConnectionRefusedError"},
               {114, "BlockingIOError"},      {115, "BlockingIOError"}};

  for (size_t i = 0; i < sizeof known / sizeof *known; i++) {
    if (known[i].number == number) {
      return known[i].name;
    }
  }
  return NULL;
}

/* Names and import paths are keyword-only. They never enter BaseException.args. */
static void named_error(Value result, Value family, Value keywords) {
  int attribute = zx_equal(family, "AttributeError");
  int imported = zx_equal(family, "ImportError");
  if (!py_absent(keywords)) {
    Value keys = zxv_keys(keywords);
    for (unsigned i = 0; i < zx_length(keys); i++) {
      Value key = zx_get(keys, i);
      if (!zx_equal(key, "name") && !(attribute && zx_equal(key, "obj")) &&
          !(imported && (zx_equal(key, "path") || zx_equal(key, "name_from")))) {
        py_throw_val(
            "TypeError",
            zx_join(family, "() got an unexpected keyword argument '", key, "'"));
      }
    }
  }
  Value args = zx_get(result, "args");
  zx_set(result, "name", py_arg(args, 0, 0, keywords, "name", zx_null()));
  if (attribute) {
    zx_set(result, "obj", py_arg(args, 0, 0, keywords, "obj", zx_null()));
  }
  if (imported) {
    zx_set(result, "msg", zx_length(args) == 1 ? zx_get(args, 0) : zx_null());
    zx_set(result, "path", py_arg(args, 0, 0, keywords, "path", zx_null()));
    zx_set(result, "name_from", py_arg(args, 0, 0, keywords, "name_from", zx_null()));
  }
}

static Value syntax_error_text(Value error, Value args) {
  (void)args;
  Value message = zx_get(error, "msg"), filename = zx_get(error, "filename");
  Value line = zx_get(error, "lineno");
  Value text = py_absent(message) ? zx("None") : zxv_to_string(message);
  int file = zxv_is_string(filename),
      number = zxv_is_number(line) && !py_is_float(line);
  if (!file && !number) {
    return text;
  }
  Value location = zx("");
  if (file) {
    int start = (int)zx_length(filename);
    while (start && zxv_char_code(filename, start - 1) != '/') {
      start--;
    }
    location = zx_method(filename, "slice", start);
  }
  if (number) {
    location = zx_join(location, file ? ", line " : "line ", zxv_to_string(line));
  }
  return zx_join(text, " (", location, ")");
}

static void syntax_error(Value result, Value args) {
  Value details = zxv_array();
  if (zx_length(args) == 2) {
    Value source = zx_get(args, 1);
    if (py_absent(source) || zxv_is_number(source)) {
      py_throw_val("TypeError",
                   zx_join("'", py_type_name(source), "' object is not iterable"));
    }
    details = py_to_array(source);
    int count = (int)zx_length(details);
    if (count < 4 || count > 6) {
      py_throw_val("TypeError",
                   zx_join("function takes at ", count < 4 ? "least 4" : "most 6",
                           " arguments (", py_digits(count), " given)"));
    }
    if (count == 5) {
      py_throw("TypeError", "end_offset must be provided when end_lineno is provided");
    }
  }
  const char *fields[] = {"filename", "lineno",     "offset",
                          "text",     "end_lineno", "end_offset"};
  for (unsigned i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
    zx_set(result, fields[i], i < zx_length(details) ? zx_get(details, i) : zx_null());
  }
  zx_set(result, "print_file_and_line", zx_null());
  zx_set(result, "msg", zx_length(args) ? zx_get(args, 0) : zx_null());
  zx_set(result, "__str__", zxv_bind(syntax_error_text, result));
}

/* CPython formats single offending code points with a fixed-width escape.
 * The positions index Python characters, not the underlying UTF-16 units. */
static Value unicode_error_text(Value error, Value args) {
  (void)args;
  int decode = zx_equal(zx_get(error, "kind"), "UnicodeDecodeError");
  Value encoding = zx_get(error, "encoding"), object = zx_get(error, "object");
  double start = zx_number(zx_get(error, "start")),
         end = zx_number(zx_get(error, "end"));
  Value text = py_absent(encoding) ? zx("can't translate ")
                                   : zx_join("'", encoding, "' codec can't ",
                                             decode ? "decode " : "encode ");
  int single = start >= 0 && end == start + 1 && start < zx_length(object);
  unsigned point = 0;
  if (single && decode) {
    point = (unsigned)zx_number(zx_get(object, start));
  } else if (single) {
    size_t at = 0;
    for (unsigned i = 0; i <= start; i++) {
      if (at >= zx_length(object)) {
        single = 0;
        break;
      }
      point = py_string_point(object, &at);
    }
  }
  if (single) {
    char hex[9];
    int width = point <= 255 ? 2 : point <= 65535 ? 4 : 8;
    hex[width] = 0;
    for (int i = width; i > 0; i--) {
      hex[i - 1] = "0123456789abcdef"[point & 15];
      point >>= 4;
    }
    Value detail = decode ? zx_join("byte 0x", hex)
                          : zx_join("character '\\",
                                    width == 2   ? "x"
                                    : width == 4 ? "u"
                                                 : "U",
                                    hex, "'");
    text = zx_join(text, detail, " in position ", py_digits(start));
  } else {
    text = zx_join(text, decode ? "bytes" : "characters", " in position ",
                   py_digits(start), "-", py_digits(end - 1));
  }
  return zx_join(text, ": ", zx_get(error, "reason"));
}

static Value error_string_arg(Value args, int index) {
  Value value = zx_get(args, index);
  if (!zxv_is_string(value)) {
    py_throw_val("TypeError",
                 zx_join("argument ", py_digits(index + 1), " must be str, not ",
                         py_absent(value) ? zx("None") : py_type_name(value)));
  }
  return value;
}

static Value error_position(Value value) {
  if (!py_absent(value) &&
      zx_equal(zxv_typeof(zx_get(value, "__index__")), "function")) {
    value = zx_method(value, "__index__");
  }
  if (zx_equal(zxv_typeof(value), "boolean")) {
    return zx(zx_truth(value) ? 1 : 0);
  }
  if (!zxv_is_number(value) || py_is_float(value)) {
    py_throw_val("TypeError", zx_join("'", py_type_name(value),
                                      "' object cannot be interpreted as an integer"));
  }
  return value;
}

static void unicode_error(Value result, Value name, Value args) {
  int object_index = zx_equal(name, "UnicodeTranslateError") ? 0 : 1;
  int required = object_index + 4;
  if (zx_length(args) != required) {
    py_throw_val("TypeError",
                 zx_join("function takes exactly ", py_digits(required), " arguments (",
                         py_digits(zx_length(args)), " given)"));
  }
  zx_set(result, "encoding", object_index ? error_string_arg(args, 0) : zx_null());
  Value object = zx_get(args, object_index);
  if (zx_equal(name, "UnicodeDecodeError")) {
    if (!py_absent(object) && zx_truth(zx_get(object, "$buffer"))) {
      object = zx_method(object, "$bytes");
    }
    if (!py_is_bytes(object)) {
      py_throw_val("TypeError", zx_join("a bytes-like object is required, not '",
                                        py_type_name(object), "'"));
    }
  } else {
    object = error_string_arg(args, object_index);
  }
  zx_set(result, "object", object);
  zx_set(result, "start", error_position(zx_get(args, object_index + 1)));
  zx_set(result, "end", error_position(zx_get(args, object_index + 2)));
  zx_set(result, "reason", error_string_arg(args, object_index + 3));
  zx_set(result, "__str__", zxv_bind(unicode_error_text, result));
}

/* BlockingIOError takes a write count in the filename position for numeric
 * arguments. Keep the original arguments even when __index__ converts it. */
static int write_count(Value error, Value value) {
  if (py_absent(value)) {
    return 0;
  }
  if (!py_is_real(value) && !zx_equal(zxv_typeof(value), "bigint")) {
    if (!zx_equal(zxv_typeof(zx_get(value, "__index__")), "function")) {
      return 0;
    }
    value = zxv_method0(value, "__index__");
    if (py_is_float(value) ||
        (!zxv_is_number(value) && !zx_equal(zxv_typeof(value), "boolean") &&
         !zx_equal(zxv_typeof(value), "bigint"))) {
      py_throw_val("TypeError", zx_join("__index__ returned non-int (type ",
                                        py_type_name(value), ")"));
    }
  }
  if (py_is_float(value)) {
    py_throw("TypeError", "'float' object cannot be interpreted as an integer");
  }
  if (zx_equal(zxv_typeof(value), "bigint")) {
    char *text = py_cstr(zxv_to_string(value), NULL);
    const char *digits = text + (text[0] == '-');
    const char *limit = text[0] == '-' ? "9223372036854775808" : "9223372036854775807";
    int overflow =
        strlen(digits) > 19 || (strlen(digits) == 19 && strcmp(digits, limit) > 0);
    free(text);
    if (overflow) {
      py_throw("ValueError", "cannot fit 'int' into an index-sized integer");
    }
  } else {
    value = zx(zx_number(value));
  }
  if (!zx_equal(value, -1)) {
    zx_set(error, "characters_written", value);
  }
  return 1;
}

static Value construct(Value name, Value args) {
  Value family = zx_null(), keywords = zxv_undefined();
  if (zx_equal(name, "NameError") || zx_equal(name, "UnboundLocalError")) {
    family = zx("NameError");
  } else if (zx_equal(name, "AttributeError")) {
    family = name;
  } else if (zx_equal(name, "ImportError") || zx_equal(name, "ModuleNotFoundError")) {
    family = zx("ImportError");
  }
  int syntax = zx_equal(name, "SyntaxError") || zx_equal(name, "IndentationError") ||
               zx_equal(name, "TabError");
  int unicode = zx_equal(name, "UnicodeDecodeError") ||
                zx_equal(name, "UnicodeEncodeError") ||
                zx_equal(name, "UnicodeTranslateError");
  int n = syntax || unicode || !py_absent(family) ? (int)py_split_args(args, &keywords)
                                                  : (int)zx_length(args);
  if ((syntax || unicode) && !py_absent(keywords) && zx_length(zxv_keys(keywords))) {
    py_throw_val("TypeError", zx_join(name, "() takes no keyword arguments"));
  }
  Value values = py_tuple_from_array(zxv_range(args, 0, n));
  if (n > 1 && n < 6 && zx_equal(name, "OSError") && zxv_is_number(zx_get(args, 0))) {
    const char *known = numbered_error(zx_number(zx_get(args, 0)));
    name = known ? zx(known) : name;
  }
  Value message = n ? zx_get(values, 0) : zx("");
  Value result = zx_props("kind", name, "message", message, "args", values);
  if (json_decode_error_known && zx_equal(name, "JSONDecodeError")) {
    result = zxv_invoke_values(json_decode_error, args);
  }
  zx_set(result, "__cause__", zx_null());
  zx_set(result, "__context__", zx_null());
  zx_set(result, "__suppress_context__", zx_bool(0));
  zx_set(result, "__traceback__", zx_null());
  if (!py_absent(family)) {
    named_error(result, family, keywords);
  }
  if (syntax) {
    syntax_error(result, values);
  }
  if (unicode) {
    unicode_error(result, name, values);
  }
  if (system_error(name)) {
    int whole = n > 1 && n < 6;
    zx_set(result, "errno", whole ? message : zx_null());
    zx_set(result, "strerror", whole ? zx_get(values, 1) : zx_null());
    Value file = whole && n > 2 ? zx_get(values, 2) : zx_null();
    if (zx_equal(name, "BlockingIOError") && write_count(result, file)) {
      file = zx_null();
    }
    zx_set(result, "filename", file);
    zx_set(result, "filename2",
           !py_absent(file) && n > 4 ? zx_get(values, 4) : zx_null());
    if (whole) {
      if (!py_absent(file)) {
        zx_set(result, "args", py_tuple_from_array(zxv_range(args, 0, 2)));
      }
      zx_set(result, "__str__", zxv_bind(system_error_text, result));
    }
  }
  if (zx_equal(name, "StopIteration")) {
    zx_set(result, "value", n ? message : zx_null());
  }
  if (zx_equal(name, "SystemExit")) {
    zx_set(result, "code", n > 1 ? values : n ? message : zx_null());
  }
  if (zx_equal(name, "ExceptionGroup") || zx_equal(name, "BaseExceptionGroup")) {
    Value members = zx_get(args, 1);
    if (n != 2 || !zxv_is_array(members) || !zx_length(members)) {
      zxv_throw(zx_props("kind", "ValueError", "message",
                         "expected a non-empty exception sequence"));
    }
    zx_set(result, "$group", zx_bool(1));
    zx_set(result, "exceptions",
           py_tuple_from_array(zxv_range(members, 0, zxv_length(members))));
  }
  if (watched) {
    zxv_call1(watcher, result);
  }
  return result;
}

/* Class allocation initializes BaseException state before a user __init__.
 * The bound initializer also supports super().__init__ on the same instance. */
static Value initialize_exception(Value context, Value args) {
  Value self = zx_get(context, "self");
  Value initial = construct(zx_get(context, "name"), args);
  Value keys = zxv_keys(initial);
  for (unsigned i = 0; i < zx_length(keys); i++) {
    Value key = zx_get(keys, i);
    if (zx_equal(key, "args") || zx_equal(key, "message") || zx_equal(key, "value") ||
        zx_equal(key, "code") || zx_equal(key, "exceptions")) {
      zx_set(self, key, zx_get(initial, key));
    }
  }
  return zx_null();
}

static Value setup_exception(Value types, Value args) {
  Value self = zx_get(args, 0), values = zx_get(args, 1);
  Value type = zx_get(self, "$type");
  while (!py_absent(type) && !zx_equal(zx_get(types, zx_get(type, "kind")), type)) {
    type = zx_get(type, "__base__");
  }
  Value name = zx_get(type, "kind");
  if (!zxv_is_array(values)) {
    values = zx_array();
  }
  Value initial = construct(name, values), keys = zxv_keys(initial);
  for (unsigned i = 0; i < zx_length(keys); i++) {
    Value key = zx_get(keys, i);
    zx_set(self, key, zx_get(initial, key));
  }
  if (zx_truth(zx_get(self, "$group"))) {
    bind_group(types, self);
  }
  zx_set(self, "__init__",
         zxv_bind(initialize_exception, zx_props("self", self, "name", name)));
  return zx_null();
}

static void define_exception(Value types, Value name, Value base, Value setup) {
  Value type;
  if (zx_equal(name, "BaseExceptionGroup")) {
    type = zxv_bind(construct_group, types);
  } else if (zx_equal(name, "ExceptionGroup")) {
    type = zxv_bind(construct_regular_group, types);
  } else {
    type = zxv_bind(construct, name);
  }
  zx_set(type, "kind", name);
  zx_set(type, "__name__", name);
  zx_set(type, "$setup", setup);
  Value parent = zx_truth(base) ? zx_get(types, base) : zx_null();
  zx_set(type, "__base__", parent);
  /* This private table is emitted in dependency order: a named base is
   * already defined, and only BaseException has no base. */
  if (zx_truth(base)) {
    Value bases = zx_list(parent);
    if (zx_equal(name, "ExceptionGroup")) {
      zxv_append(bases, zx_get(types, "Exception"));
    }
    zx_set(type, "__bases__", py_tuple_from_array(bases));
  }
  zx_set(types, name, type);
}

/* Follow class identities, including secondary bases. A shared ancestor in a
   diamond (or a cycle in user-supplied metadata) only needs one visit. */
static int derives_from(Value type, Value target) {
  if (zx_equal(type, target)) {
    return 1;
  }
  Value queue = zx_list(type);
  for (unsigned i = 0; i < zx_length(queue); i++) {
    Value current = zx_get(queue, i), bases = zx_get(current, "__bases__");
    int multiple = zxv_is_array(bases);
    unsigned count = multiple ? (unsigned)zx_length(bases) : 1;
    for (unsigned j = 0; j < count; j++) {
      Value base = multiple ? zx_get(bases, j) : zx_get(current, "__base__");
      if (zx_equal(base, target)) {
        return 1;
      }
      if (!py_absent(base) && zxv_index(queue, base, 0) < 0) {
        zxv_append(queue, base);
      }
    }
  }
  return 0;
}

static int matches(Value types, Value obj, Value target) {
  if (zxv_is_array(target)) {
    for (int i = 0; i < zx_length(target); i++) {
      if (matches(types, obj, zx_get(target, i))) {
        return 1;
      }
    }
    return 0;
  }
  Value kind = zx_get(obj, "kind");
  if (py_absent(target)) {
    return 0;
  }
  Value wanted = zx_get(target, "kind");
  Value type = zx_equal(zxv_typeof(obj), "function") ? obj : zx_get(obj, "$type");
  if (py_absent(type) && !py_absent(kind)) {
    type = zx_get(types, kind);
  }
  if (!py_absent(type) &&
      (!py_absent(zx_get(type, "__bases__")) || !py_absent(zx_get(type, "__base__")) ||
       zx_equal(type, zx_get(types, "BaseException")))) {
    return derives_from(type, target);
  }
  if (py_absent(kind) || py_absent(wanted)) {
    return 0;
  }
  /* Some C libraries still throw a bare kind and message, with no class. */
  return (py_absent(type) ? zx_equal(wanted, kind) : zx_equal(type, target)) ||
         zx_equal(target, zx_get(types, "Exception")) ||
         zx_equal(target, zx_get(types, "BaseException"));
}

/* The language helpers reference exceptions in cold error paths. Keep one
   set of classes per module and build it only when a caller needs a type. */
static Value exception_types(Value cache, Value args) {
  (void)args;
  Value ready = zx_get(cache, "types");
  if (!py_absent(ready)) {
    return ready;
  }
  Value types = zx_object();
  Value setup = zxv_bind(setup_exception, types);
  define_exception(types, zx("BaseException"), zx_null(), setup);
  define_exception(types, zx("BaseExceptionGroup"), zx("BaseException"), setup);
  define_exception(types, zx("Exception"), zx("BaseException"), setup);
  define_exception(types, zx("GeneratorExit"), zx("BaseException"), setup);
  define_exception(types, zx("KeyboardInterrupt"), zx("BaseException"), setup);
  define_exception(types, zx("SystemExit"), zx("BaseException"), setup);
  define_exception(types, zx("ArithmeticError"), zx("Exception"), setup);
  define_exception(types, zx("AssertionError"), zx("Exception"), setup);
  define_exception(types, zx("AttributeError"), zx("Exception"), setup);
  define_exception(types, zx("BufferError"), zx("Exception"), setup);
  define_exception(types, zx("EOFError"), zx("Exception"), setup);
  define_exception(types, zx("ImportError"), zx("Exception"), setup);
  define_exception(types, zx("LookupError"), zx("Exception"), setup);
  define_exception(types, zx("MemoryError"), zx("Exception"), setup);
  define_exception(types, zx("NameError"), zx("Exception"), setup);
  define_exception(types, zx("OSError"), zx("Exception"), setup);
  define_exception(types, zx("ReferenceError"), zx("Exception"), setup);
  define_exception(types, zx("RuntimeError"), zx("Exception"), setup);
  define_exception(types, zx("StopAsyncIteration"), zx("Exception"), setup);
  define_exception(types, zx("StopIteration"), zx("Exception"), setup);
  define_exception(types, zx("SyntaxError"), zx("Exception"), setup);
  define_exception(types, zx("SystemError"), zx("Exception"), setup);
  define_exception(types, zx("TypeError"), zx("Exception"), setup);
  define_exception(types, zx("ValueError"), zx("Exception"), setup);
  define_exception(types, zx("JSONDecodeError"), zx("ValueError"), setup);
  define_exception(types, zx("Warning"), zx("Exception"), setup);
  define_exception(types, zx("BlockingIOError"), zx("OSError"), setup);
  define_exception(types, zx("BytesWarning"), zx("Warning"), setup);
  define_exception(types, zx("ChildProcessError"), zx("OSError"), setup);
  define_exception(types, zx("ConnectionError"), zx("OSError"), setup);
  define_exception(types, zx("DeprecationWarning"), zx("Warning"), setup);
  define_exception(types, zx("EncodingWarning"), zx("Warning"), setup);
  define_exception(types, zx("ExceptionGroup"), zx("BaseExceptionGroup"), setup);
  define_exception(types, zx("FileExistsError"), zx("OSError"), setup);
  define_exception(types, zx("FileNotFoundError"), zx("OSError"), setup);
  define_exception(types, zx("FloatingPointError"), zx("ArithmeticError"), setup);
  define_exception(types, zx("FutureWarning"), zx("Warning"), setup);
  define_exception(types, zx("ImportWarning"), zx("Warning"), setup);
  define_exception(types, zx("IndentationError"), zx("SyntaxError"), setup);
  define_exception(types, zx("IndexError"), zx("LookupError"), setup);
  define_exception(types, zx("InterruptedError"), zx("OSError"), setup);
  define_exception(types, zx("IsADirectoryError"), zx("OSError"), setup);
  define_exception(types, zx("KeyError"), zx("LookupError"), setup);
  define_exception(types, zx("ModuleNotFoundError"), zx("ImportError"), setup);
  define_exception(types, zx("NotADirectoryError"), zx("OSError"), setup);
  define_exception(types, zx("NotImplementedError"), zx("RuntimeError"), setup);
  define_exception(types, zx("OverflowError"), zx("ArithmeticError"), setup);
  define_exception(types, zx("PendingDeprecationWarning"), zx("Warning"), setup);
  define_exception(types, zx("PermissionError"), zx("OSError"), setup);
  define_exception(types, zx("ProcessLookupError"), zx("OSError"), setup);
  define_exception(types, zx("PythonFinalizationError"), zx("RuntimeError"), setup);
  define_exception(types, zx("RecursionError"), zx("RuntimeError"), setup);
  define_exception(types, zx("ResourceWarning"), zx("Warning"), setup);
  define_exception(types, zx("RuntimeWarning"), zx("Warning"), setup);
  define_exception(types, zx("SyntaxWarning"), zx("Warning"), setup);
  define_exception(types, zx("TimeoutError"), zx("OSError"), setup);
  define_exception(types, zx("UnboundLocalError"), zx("NameError"), setup);
  define_exception(types, zx("UnicodeError"), zx("ValueError"), setup);
  define_exception(types, zx("UnicodeWarning"), zx("Warning"), setup);
  define_exception(types, zx("UserWarning"), zx("Warning"), setup);
  define_exception(types, zx("ZeroDivisionError"), zx("ArithmeticError"), setup);
  define_exception(types, zx("BrokenPipeError"), zx("ConnectionError"), setup);
  define_exception(types, zx("ConnectionAbortedError"), zx("ConnectionError"), setup);
  define_exception(types, zx("ConnectionRefusedError"), zx("ConnectionError"), setup);
  define_exception(types, zx("ConnectionResetError"), zx("ConnectionError"), setup);
  define_exception(types, zx("TabError"), zx("IndentationError"), setup);
  define_exception(types, zx("UnicodeDecodeError"), zx("UnicodeError"), setup);
  define_exception(types, zx("UnicodeEncodeError"), zx("UnicodeError"), setup);
  define_exception(types, zx("UnicodeTranslateError"), zx("UnicodeError"), setup);
  /* asyncio exports these; they aren't names of their own in Python. */
  define_exception(types, zx("CancelledError"), zx("BaseException"), setup);
  define_exception(types, zx("InvalidStateError"), zx("Exception"), setup);
  zx_set(types, "EnvironmentError", zx_get(types, "OSError"));
  zx_set(types, "IOError", zx_get(types, "OSError"));
  zx_set(cache, "types", types);
  return types;
}

static Value check_type(Value cache, Value args) {
  Value obj = zx_get(args, 0);
  return zx_bool(!py_absent(obj) &&
                 matches(exception_types(cache, args), obj, zx_get(args, 1)));
}

static Value use_json(Value context, Value args) {
  (void)context;
  json_decode_error = zx_get(args, 0);
  json_decode_error_known = 1;
  return zx_null();
}

static Value watch(Value context, Value args) {
  (void)context;
  watcher = zx_get(args, 0);
  watched = 1;
  return zx_null();
}

static void zx_module_init(void) {
  Value cache = zx_object();
  Value registry =
      zx_props("matches", zxv_bind(check_type, cache), "use_json",
               zxv_bind(use_json, zx_null()), "watch", zxv_bind(watch, zx_null()));
  zxv_define_property(registry, zx("types"),
                      zx_props("get", zxv_bind(exception_types, cache)));
  zxv_export("registry", registry);
}
