/* CPython 3.13 exception families. Keep class identity stable within a ZX
   module, including the IOError and EnvironmentError aliases. */
#include "py_common.h"
#include <zx.h>

static Value construct(Value name, Value args) {
  Value values = py_tuple_from_array(py_to_array(args));
  int n = (int)zx_length(values);
  Value message = n ? zx_get(values, 0) : zx("");
  Value result = zx_props("kind", name, "message", message, "args", values);
  if (zx_equal(name, "StopIteration")) {
    zx_set(result, "value", n ? message : zx_null());
  }
  if (zx_equal(name, "SystemExit")) {
    zx_set(result, "code", n ? message : zx_null());
  }
  if (zx_equal(name, "ExceptionGroup") || zx_equal(name, "BaseExceptionGroup")) {
    Value members = zx_get(args, 1);
    if (n != 2 || !zxv_is_array(members) || !zx_length(members)) {
      py_throw("ValueError", "expected a non-empty exception sequence");
    }
    zx_set(result, "exceptions", py_tuple_from_array(py_to_array(members)));
  }
  return result;
}

static void define_exception(Value types, const char *name, const char *base) {
  Value type = zxv_bind(construct, zx(name));
  zx_set(type, "kind", name);
  zx_set(type, "__name__", name);
  zx_set(type, "__base__", base ? zx_get(types, base) : zx_null());
  zx_set(types, name, type);
}

static int matches(Value types, Value kind, Value target) {
  if (zxv_is_array(target)) {
    for (int i = 0; i < zx_length(target); i++) {
      if (matches(types, kind, zx_get(target, i))) {
        return 1;
      }
    }
    return 0;
  }
  if (py_absent(target) || py_absent(kind)) {
    return 0;
  }
  Value wanted = zx_get(target, "kind");
  if (py_absent(wanted)) {
    return 0;
  }
  if (zx_equal(wanted, kind)) {
    return 1;
  }
  if (zx_equal(kind, "ExceptionGroup") && zx_equal(wanted, "Exception")) {
    return 1;
  }
  Value current = zx_get(types, kind);
  if (py_absent(current)) {
    /* Module-defined exceptions also derive from Exception. */
    return zx_equal(wanted, "Exception") || zx_equal(wanted, "BaseException");
  }
  while (!py_absent(current)) {
    if (zx_equal(zx_get(current, "kind"), wanted)) {
      return 1;
    }
    current = zx_get(current, "__base__");
  }
  return 0;
}

static Value check_type(Value types, Value args) {
  Value obj = zx_get(args, 0);
  return zx_bool(!py_absent(obj) &&
                 matches(types, zx_get(obj, "kind"), zx_get(args, 1)));
}

static void zx_module_init(void) {
  Value types = zx_object();
  define_exception(types, "BaseException", NULL);
  define_exception(types, "BaseExceptionGroup", "BaseException");
  define_exception(types, "Exception", "BaseException");
  define_exception(types, "GeneratorExit", "BaseException");
  define_exception(types, "KeyboardInterrupt", "BaseException");
  define_exception(types, "SystemExit", "BaseException");
  define_exception(types, "ArithmeticError", "Exception");
  define_exception(types, "AssertionError", "Exception");
  define_exception(types, "AttributeError", "Exception");
  define_exception(types, "BufferError", "Exception");
  define_exception(types, "EOFError", "Exception");
  define_exception(types, "ImportError", "Exception");
  define_exception(types, "LookupError", "Exception");
  define_exception(types, "MemoryError", "Exception");
  define_exception(types, "NameError", "Exception");
  define_exception(types, "OSError", "Exception");
  define_exception(types, "ReferenceError", "Exception");
  define_exception(types, "RuntimeError", "Exception");
  define_exception(types, "StopAsyncIteration", "Exception");
  define_exception(types, "StopIteration", "Exception");
  define_exception(types, "SyntaxError", "Exception");
  define_exception(types, "SystemError", "Exception");
  define_exception(types, "TypeError", "Exception");
  define_exception(types, "ValueError", "Exception");
  define_exception(types, "JSONDecodeError", "ValueError");
  define_exception(types, "Warning", "Exception");
  define_exception(types, "BlockingIOError", "OSError");
  define_exception(types, "BytesWarning", "Warning");
  define_exception(types, "ChildProcessError", "OSError");
  define_exception(types, "ConnectionError", "OSError");
  define_exception(types, "DeprecationWarning", "Warning");
  define_exception(types, "EncodingWarning", "Warning");
  define_exception(types, "ExceptionGroup", "BaseExceptionGroup");
  define_exception(types, "FileExistsError", "OSError");
  define_exception(types, "FileNotFoundError", "OSError");
  define_exception(types, "FloatingPointError", "ArithmeticError");
  define_exception(types, "FutureWarning", "Warning");
  define_exception(types, "ImportWarning", "Warning");
  define_exception(types, "IndentationError", "SyntaxError");
  define_exception(types, "IndexError", "LookupError");
  define_exception(types, "InterruptedError", "OSError");
  define_exception(types, "IsADirectoryError", "OSError");
  define_exception(types, "KeyError", "LookupError");
  define_exception(types, "ModuleNotFoundError", "ImportError");
  define_exception(types, "NotADirectoryError", "OSError");
  define_exception(types, "NotImplementedError", "RuntimeError");
  define_exception(types, "OverflowError", "ArithmeticError");
  define_exception(types, "PendingDeprecationWarning", "Warning");
  define_exception(types, "PermissionError", "OSError");
  define_exception(types, "ProcessLookupError", "OSError");
  define_exception(types, "PythonFinalizationError", "RuntimeError");
  define_exception(types, "RecursionError", "RuntimeError");
  define_exception(types, "ResourceWarning", "Warning");
  define_exception(types, "RuntimeWarning", "Warning");
  define_exception(types, "SyntaxWarning", "Warning");
  define_exception(types, "TimeoutError", "OSError");
  define_exception(types, "UnboundLocalError", "NameError");
  define_exception(types, "UnicodeError", "ValueError");
  define_exception(types, "UnicodeWarning", "Warning");
  define_exception(types, "UserWarning", "Warning");
  define_exception(types, "ZeroDivisionError", "ArithmeticError");
  define_exception(types, "BrokenPipeError", "ConnectionError");
  define_exception(types, "ConnectionAbortedError", "ConnectionError");
  define_exception(types, "ConnectionRefusedError", "ConnectionError");
  define_exception(types, "ConnectionResetError", "ConnectionError");
  define_exception(types, "TabError", "IndentationError");
  define_exception(types, "UnicodeDecodeError", "UnicodeError");
  define_exception(types, "UnicodeEncodeError", "UnicodeError");
  define_exception(types, "UnicodeTranslateError", "UnicodeError");
  zx_set(types, "EnvironmentError", zx_get(types, "OSError"));
  zx_set(types, "IOError", zx_get(types, "OSError"));
  zxv_export("types", types, "Record<string, any>");
  zxv_export("matches", zxv_bind(check_type, types),
             "(error: any, type: any) => boolean");
}
