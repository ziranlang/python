/* CPython 3.13 exception families. Keep class identity stable within a ZX
   module, including the IOError and EnvironmentError aliases. */
#include "py_values.h"
#include "py_json_error.h"
#include <zx.h>

static Value construct(Value name, Value args) {
  Value values = py_tuple_from_array(zxv_method0(args, "slice"));
  int n = (int)zx_length(values);
  Value message = n ? zx_get(values, 0) : zx("");
  Value result = zx_props("kind", name, "message", message, "args", values);
  if (zx_equal(name, "JSONDecodeError")) {
    Value kw;
    size_t count = py_split_args(args, &kw);
    const char *names[] = {"msg", "doc", "pos"};
    if (count > 3) {
      py_throw("TypeError", "JSONDecodeError takes three arguments");
    }
    py_validate_keywords(kw, count, names, 3);
    result = py_json_error(py_require_arg(args, count, 0, kw, "msg"),
                           py_require_arg(args, count, 1, kw, "doc"),
                           py_require_arg(args, count, 2, kw, "pos"));
  }
  zx_set(result, "__cause__", zx_null());
  zx_set(result, "__context__", zx_null());
  zx_set(result, "__suppress_context__", zx_bool(0));
  zx_set(result, "__traceback__", zx_null());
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
    zx_set(result, "exceptions", py_tuple_from_array(zxv_method0(members, "slice")));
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

static Value setup_exception(Value name, Value args) {
  Value self = zx_get(args, 0), values = zx_get(args, 1);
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

static void define_exception(Value types, Value name, Value base) {
  Value type = zxv_bind(construct, name);
  zx_set(type, "kind", name);
  zx_set(type, "__name__", name);
  zx_set(type, "$setup", zxv_bind(setup_exception, name));
  Value parent = zx_truth(base) ? zx_get(types, base) : zx_null();
  zx_set(type, "__base__", parent);
  if (!py_absent(parent)) {
    Value bases = zx_list(parent);
    if (zx_equal(name, "ExceptionGroup")) {
      zx_method(bases, "push", zx_get(types, "Exception"));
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
      if (!py_absent(base) && !zx_truth(zx_method(queue, "includes", base))) {
        zx_method(queue, "push", base);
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
  define_exception(types, zx("BaseException"), zx_null());
  define_exception(types, zx("BaseExceptionGroup"), zx("BaseException"));
  define_exception(types, zx("Exception"), zx("BaseException"));
  define_exception(types, zx("GeneratorExit"), zx("BaseException"));
  define_exception(types, zx("KeyboardInterrupt"), zx("BaseException"));
  define_exception(types, zx("SystemExit"), zx("BaseException"));
  define_exception(types, zx("ArithmeticError"), zx("Exception"));
  define_exception(types, zx("AssertionError"), zx("Exception"));
  define_exception(types, zx("AttributeError"), zx("Exception"));
  define_exception(types, zx("BufferError"), zx("Exception"));
  define_exception(types, zx("EOFError"), zx("Exception"));
  define_exception(types, zx("ImportError"), zx("Exception"));
  define_exception(types, zx("LookupError"), zx("Exception"));
  define_exception(types, zx("MemoryError"), zx("Exception"));
  define_exception(types, zx("NameError"), zx("Exception"));
  define_exception(types, zx("OSError"), zx("Exception"));
  define_exception(types, zx("ReferenceError"), zx("Exception"));
  define_exception(types, zx("RuntimeError"), zx("Exception"));
  define_exception(types, zx("StopAsyncIteration"), zx("Exception"));
  define_exception(types, zx("StopIteration"), zx("Exception"));
  define_exception(types, zx("SyntaxError"), zx("Exception"));
  define_exception(types, zx("SystemError"), zx("Exception"));
  define_exception(types, zx("TypeError"), zx("Exception"));
  define_exception(types, zx("ValueError"), zx("Exception"));
  define_exception(types, zx("JSONDecodeError"), zx("ValueError"));
  define_exception(types, zx("Warning"), zx("Exception"));
  define_exception(types, zx("BlockingIOError"), zx("OSError"));
  define_exception(types, zx("BytesWarning"), zx("Warning"));
  define_exception(types, zx("ChildProcessError"), zx("OSError"));
  define_exception(types, zx("ConnectionError"), zx("OSError"));
  define_exception(types, zx("DeprecationWarning"), zx("Warning"));
  define_exception(types, zx("EncodingWarning"), zx("Warning"));
  define_exception(types, zx("ExceptionGroup"), zx("BaseExceptionGroup"));
  define_exception(types, zx("FileExistsError"), zx("OSError"));
  define_exception(types, zx("FileNotFoundError"), zx("OSError"));
  define_exception(types, zx("FloatingPointError"), zx("ArithmeticError"));
  define_exception(types, zx("FutureWarning"), zx("Warning"));
  define_exception(types, zx("ImportWarning"), zx("Warning"));
  define_exception(types, zx("IndentationError"), zx("SyntaxError"));
  define_exception(types, zx("IndexError"), zx("LookupError"));
  define_exception(types, zx("InterruptedError"), zx("OSError"));
  define_exception(types, zx("IsADirectoryError"), zx("OSError"));
  define_exception(types, zx("KeyError"), zx("LookupError"));
  define_exception(types, zx("ModuleNotFoundError"), zx("ImportError"));
  define_exception(types, zx("NotADirectoryError"), zx("OSError"));
  define_exception(types, zx("NotImplementedError"), zx("RuntimeError"));
  define_exception(types, zx("OverflowError"), zx("ArithmeticError"));
  define_exception(types, zx("PendingDeprecationWarning"), zx("Warning"));
  define_exception(types, zx("PermissionError"), zx("OSError"));
  define_exception(types, zx("ProcessLookupError"), zx("OSError"));
  define_exception(types, zx("PythonFinalizationError"), zx("RuntimeError"));
  define_exception(types, zx("RecursionError"), zx("RuntimeError"));
  define_exception(types, zx("ResourceWarning"), zx("Warning"));
  define_exception(types, zx("RuntimeWarning"), zx("Warning"));
  define_exception(types, zx("SyntaxWarning"), zx("Warning"));
  define_exception(types, zx("TimeoutError"), zx("OSError"));
  define_exception(types, zx("UnboundLocalError"), zx("NameError"));
  define_exception(types, zx("UnicodeError"), zx("ValueError"));
  define_exception(types, zx("UnicodeWarning"), zx("Warning"));
  define_exception(types, zx("UserWarning"), zx("Warning"));
  define_exception(types, zx("ZeroDivisionError"), zx("ArithmeticError"));
  define_exception(types, zx("BrokenPipeError"), zx("ConnectionError"));
  define_exception(types, zx("ConnectionAbortedError"), zx("ConnectionError"));
  define_exception(types, zx("ConnectionRefusedError"), zx("ConnectionError"));
  define_exception(types, zx("ConnectionResetError"), zx("ConnectionError"));
  define_exception(types, zx("TabError"), zx("IndentationError"));
  define_exception(types, zx("UnicodeDecodeError"), zx("UnicodeError"));
  define_exception(types, zx("UnicodeEncodeError"), zx("UnicodeError"));
  define_exception(types, zx("UnicodeTranslateError"), zx("UnicodeError"));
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

static Value json_error(Value context, Value args) {
  (void)context;
  Value doc = zx_get(args, 0);
  return py_json_diagnostic(doc, zx_json_scan(doc));
}

static void zx_module_init(void) {
  Value cache = zx_object();
  Value registry = zx_props("matches", zxv_bind(check_type, cache), "json_error",
                            zxv_bind(json_error, zx_null()));
  zxv_define_property(registry, zx("types"),
                      zx_props("get", zxv_bind(exception_types, cache)));
  zxv_export("registry", registry, "Record<string, any>");
}
