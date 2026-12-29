#ifndef ZIRAN_PY_COROUTINE_H
#define ZIRAN_PY_COROUTINE_H

#include "py_common.h"
#include "py_warnings.h"
#include <zx.h>

/* The Python protocol checks arguments before touching the suspended body.
 * The same bound methods drive Python frames and native sleep coroutines. */
static size_t coroutine_args(Value args, const char *name) {
  Value keywords;
  size_t n = py_split_args(args, &keywords);
  if (!py_absent(keywords)) {
    py_throw_val("TypeError",
                 zxv_concat(zx("coroutine."),
                            zxv_concat(zx(name), zx("() takes no keyword arguments"))));
  }
  return n;
}

static Value coroutine_send(Value resume, Value args) {
  size_t n = coroutine_args(args, "send");
  if (n != 1) {
    py_throw_val("TypeError",
                 zxv_concat(zx("coroutine.send() takes exactly one argument ("),
                            zxv_concat(py_digits(n), zx(" given)"))));
  }
  return zxv_call2(resume, zx("next"), zx_get(args, 0));
}

static Value coroutine_close(Value resume, Value args) {
  size_t n = coroutine_args(args, "close");
  if (n) {
    py_throw_val("TypeError", zxv_concat(zx("coroutine.close() takes no arguments ("),
                                         zxv_concat(py_digits(n), zx(" given)"))));
  }
  return zxv_call2(resume, zx("close"), zx_null());
}

static Value injected_exception(Value args, Value unused) {
  (void)unused;
  Value exception = zx_get(args, 0), value = zx_get(args, 1), trace = zx_get(args, 2);
  if (!py_absent(trace) && !zx_equal(py_type_name(trace), "traceback")) {
    py_throw("TypeError", "throw() third argument must be a traceback object");
  }
  Value registry = zx_import("./exception_registry.c", "registry");
  Value base = zx_get(zx_get(registry, "types"), "BaseException");
  if (py_absent(exception) ||
      !zx_truth(zx_method(registry, "matches", exception, base))) {
    Value name = py_type_name(exception);
    if (zx_equal(zxv_typeof(exception), "function")) {
      name = zx_truth(zx_get(exception, "$function")) ? zx("function") : zx("type");
    }
    py_throw_val("TypeError", zxv_concat(zx("exceptions must be classes or instances "
                                            "deriving from BaseException, not "),
                                         name));
  }
  if (zx_equal(zxv_typeof(exception), "function")) {
    if (py_absent(value)) {
      exception = zxv_call0(exception);
    } else if (zx_truth(zx_method(registry, "matches", value, exception))) {
      exception = value;
    } else if (zx_truth(zx_get(value, "$tuple"))) {
      exception = zxv_call(exception, value);
    } else {
      exception = zxv_call1(exception, value);
    }
  } else if (!py_absent(value)) {
    py_throw("TypeError", "instance exception may not have a separate value");
  }
  if (!py_absent(trace)) {
    zx_set(exception, "__traceback__", trace);
  }
  return exception;
}

static Value coroutine_throw(Value resume, Value args) {
  size_t n = coroutine_args(args, "throw");
  if (!n) {
    py_throw("TypeError", "throw expected at least 1 argument, got 0");
  }
  if (n > 3) {
    py_throw_val("TypeError", zxv_concat(zx("throw expected at most 3 arguments, got "),
                                         py_digits(n)));
  }
  if (n > 1) {
    py_deprecated("the (type, exc, tb) signature of throw() is deprecated, use the "
                  "single-arg signature instead.");
  }
  Value exception = injected_exception(args, zx_undefined());
  return zxv_call2(resume, zx("throw"), exception);
}

static void coroutine_methods(Value self, Value resume) {
  zx_set(self, "send", zxv_bind(coroutine_send, resume));
  zx_set(self, "throw", zxv_bind(coroutine_throw, resume));
  zx_set(self, "close", zxv_bind(coroutine_close, resume));
}

#endif
