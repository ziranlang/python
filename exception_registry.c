/* CPython 3.13 exception families. Keep class identity stable within a ZX
   module, including the IOError and EnvironmentError aliases. */
#include "py_values.h"
#include "py_args.h"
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

/* A group of ordinary exceptions is itself one. */
static int ordinary(Value types, Value members) {
  for (int i = 0; zxv_is_array(members) && i < zx_length(members); i++) {
    if (!matches(types, zx_get(members, i), zx_get(types, "Exception"))) {
      return 0;
    }
  }
  return 1;
}

static Value construct_group(Value types, Value args) {
  return construct(
      zx(ordinary(types, zx_get(args, 1)) ? "ExceptionGroup" : "BaseExceptionGroup"),
      args);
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

static Value system_error_text(Value error, Value args) {
  (void)args;
  Value file = zx_get(error, "filename"), other = zx_get(error, "filename2");
  Value text = zx_join("[Errno ", zxv_to_string(zx_get(error, "errno")), "] ",
                       zxv_to_string(zx_get(error, "strerror")));
  if (!zxv_is_string(file)) {
    return text;
  }
  text = zx_join(text, ": '", file, "'");
  return zxv_is_string(other) ? zx_join(text, " -> '", other, "'") : text;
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

static Value construct(Value name, Value args) {
  Value values = py_tuple_from_array(zxv_range(args, 0, zxv_length(args)));
  int n = (int)zx_length(values);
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
  if (system_error(name)) {
    int whole = n > 1 && n < 6;
    zx_set(result, "errno", whole ? message : zx_null());
    zx_set(result, "strerror", whole ? zx_get(values, 1) : zx_null());
    zx_set(result, "filename", whole && n > 2 ? zx_get(values, 2) : zx_null());
    if (whole) {
      zx_set(result, "filename2", n > 4 ? zx_get(values, 4) : zx_null());
      zx_set(result, "args", py_tuple_from_array(zxv_range(args, 0, 2)));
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
  zx_set(self, "__init__",
         zxv_bind(initialize_exception, zx_props("self", self, "name", name)));
  return zx_null();
}

static void define_exception(Value types, Value name, Value base, Value setup) {
  Value type = zx_equal(name, "BaseExceptionGroup") ? zxv_bind(construct_group, types)
                                                    : zxv_bind(construct, name);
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
