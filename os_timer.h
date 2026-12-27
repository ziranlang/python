#ifndef ZIRAN_PY_OS_TIMER_H
#define ZIRAN_PY_OS_TIMER_H
#include <sys/timerfd.h>

/* Keep nanoseconds integral across the Python/C boundary, including when
 * the interval exceeds the exact range of a double. */
static struct timespec os_timer_part(Value value) {
  if (zx_equal(value, zx_undefined())) {
    return __c_timer_split(0);
  }
  if (!py_absent(value) &&
      zx_equal(zxv_typeof(zx_get(value, "__index__")), "function")) {
    value = zx_method(value, "__index__");
  }
  if (!zx_equal(zxv_typeof(value), "bigint") &&
      (!py_is_real(value) || py_is_float(value))) {
    py_throw_val("TypeError", zx_join("'", py_type_name(value),
                                      "' object cannot be interpreted as an integer"));
  }
  Value integer = zxv_builtin(114);
  if (!zx_equal(zxv_typeof(value), "bigint")) {
    value = zx_call(integer, zx_number(value));
  }
  if (zxv_integer_less(value, zx_call(integer, 0))) {
    if (zxv_integer_less(value, zxv_integer_shift_left(zx_call(integer, -1),
                                                       zx_call(integer, 63)))) {
      py_throw("OverflowError", "int too big to convert");
    }
    return __c_timer_split(-1);
  }
  uint64_t nanos = os_unsigned(value, 0, 0);
  if (nanos > INT64_MAX) {
    py_throw("OverflowError", "int too big to convert");
  }
  return __c_timer_split(nanos);
}

static Value os_timer(int fd, int setting, Value flags, Value initial, Value interval) {
  struct itimerspec result;
  if (setting) {
    int options = os_default_int(flags, 0);
    struct itimerspec time;
    time.it_value = os_timer_part(initial);
    time.it_interval = os_timer_part(interval);
    if (timerfd_settime(fd, options, &time, &result)) {
      return os_failure(errno, zx_null());
    }
  } else if (timerfd_gettime(fd, &result)) {
    return os_failure(errno, zx_null());
  }
  return py_tuple_from_array(
      zx_list(os_unsigned_value(__c_timer_ns(&result.it_value)),
              os_unsigned_value(__c_timer_ns(&result.it_interval))));
}
#endif
