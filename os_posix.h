#ifndef ZIRAN_PY_OS_POSIX_H
#define ZIRAN_PY_OS_POSIX_H

#include "py_common.h"
#include <zx.h>

/* Negative codes never overlap the C library's configuration selectors. */
#define OS_NO_SELECTOR (-1)
#define OS_SOCKET_LIMIT (-2)
#define OS_FIXED_LIMIT (-3)
#define OS_SIGNAL_STACK (-4)

static Value os_argument(Value name, const char *parameter, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  size_t total = n + (py_absent(kw) ? 0 : zx_length(zxv_keys(kw)));
  if (zx_equal(name, "WCOREDUMP")) {
    if (!py_absent(kw)) {
      py_throw("TypeError", "posix.WCOREDUMP() takes no keyword arguments");
    }
    if (n != 1) {
      py_throw_val("TypeError",
                   zx_join("posix.WCOREDUMP() takes exactly one argument (",
                           py_digits(n), " given)"));
    }
  }
  if (total > 1) {
    py_throw_val("TypeError", zx_join(name, "() takes at most 1 argument (",
                                      py_digits(total), " given)"));
  }
  Value arg = py_arg(args, n, 0, kw, parameter, zx_undefined());
  if (zx_equal(arg, zx_undefined())) {
    py_throw_val("TypeError", zx_join(name, "() missing required argument '", parameter,
                                      "' (pos 1)"));
  }
  return arg;
}

static Value path_value(Value unused, Value args) {
  (void)unused;
  Value path = os_argument(zx("fspath"), "path", args);
  if (zxv_is_string(path) || py_is_bytes(path)) {
    return path;
  }
  if (py_absent(path) || py_absent(zx_get(path, "__fspath__"))) {
    py_throw_val("TypeError", zx_join("expected str, bytes or os.PathLike object, not ",
                                      py_type_name(path)));
  }
  Value value = zx_method(path, "__fspath__");
  if (!zxv_is_string(value) && !py_is_bytes(value)) {
    py_throw_val("TypeError", zx_join("expected ", py_type_name(path),
                                      ".__fspath__() to return str or bytes, not ",
                                      py_type_name(value)));
  }
  return value;
}

static int os_integer(Value value, int path_fd) {
  if (!py_absent(value) &&
      zx_equal(zxv_typeof(zx_get(value, "__index__")), "function")) {
    value = zx_method(value, "__index__");
    if (!py_is_real(value) || py_is_float(value)) {
      if (!zx_equal(zxv_typeof(value), "bigint")) {
        py_throw_val("TypeError", zx_join("__index__ returned non-int (type ",
                                          py_type_name(value), ")"));
      }
    }
  }
  if (zx_equal(zxv_typeof(value), "bigint")) {
    if (path_fd) {
      py_throw("OverflowError", zxv_char_code(zxv_digits(value, 10), 0) == '-'
                                    ? "fd is less than minimum"
                                    : "fd is greater than maximum");
    }
    py_throw("OverflowError", "Python int too large to convert to C int");
  }
  if (!py_is_real(value) || py_is_float(value)) {
    py_throw_val("TypeError", zx_join("'", py_type_name(value),
                                      "' object cannot be interpreted as an integer"));
  }
  double n = zx_number(value);
  if (n < -2147483648.0 || n > 2147483647.0) {
    if (path_fd) {
      py_throw("OverflowError",
               n < 0 ? "fd is less than minimum" : "fd is greater than maximum");
    }
    py_throw("OverflowError", "Python int too large to convert to C int");
  }
  return (int)n;
}

static int wait_integer(Value value) {
  return os_integer(value, 0);
}

/* Decode an existing Linux wait status. This does not start or wait on a
 * process. A continued child and a stopped child have no exit code. */
static Value wait_status(Value name, Value args) {
  int status = wait_integer(os_argument(name, "status", args));
  unsigned raw = (unsigned)status;
  int code = (int)((raw >> 8) & 255), signal = (int)(raw & 127);
  int stopped = (raw & 255) == 127;
  if (zx_equal(name, "WCOREDUMP")) {
    return zx_bool(raw & 128);
  }
  if (zx_equal(name, "WIFCONTINUED")) {
    return zx_bool(status == 65535);
  }
  if (zx_equal(name, "WIFEXITED")) {
    return zx_bool(signal == 0);
  }
  if (zx_equal(name, "WIFSIGNALED")) {
    return zx_bool(signal > 0 && signal < 127);
  }
  if (zx_equal(name, "WIFSTOPPED")) {
    return zx_bool(stopped);
  }
  if (zx_equal(name, "WTERMSIG")) {
    return zx(signal);
  }
  if (zx_equal(name, "WEXITSTATUS") || zx_equal(name, "WSTOPSIG")) {
    return zx(code);
  }
  if (!signal) {
    return zx(code);
  }
  if (signal < 127) {
    return zx(-signal);
  }
  if (stopped) {
    py_throw_val("ValueError",
                 zx_join("process stopped by delivery of signal ", py_digits(code)));
  }
  py_throw_val("ValueError", zx_join("invalid wait status: ", py_digits(status)));
}

#endif
