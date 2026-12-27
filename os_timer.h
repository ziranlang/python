#ifndef ZIRAN_PY_OS_TIMER_H
#define ZIRAN_PY_OS_TIMER_H
#include <sys/timerfd.h>

/* Keep nanoseconds integral across the Python/C boundary, including when
 * the interval exceeds the exact range of a double. */
static struct timespec os_timer_part(Value value, int nanos_mode) {
  if (zx_equal(value, zx_undefined())) {
    return __c_timer_split(0);
  }
  if (!nanos_mode) {
    if (!py_absent(value) &&
        zx_equal(zxv_typeof(zx_get(value, "__float__")), "function")) {
      value = zx_method(value, "__float__");
    }
    if (zx_equal(zxv_typeof(value), "bigint")) {
      py_throw("OverflowError", "timestamp out of range for platform time_t");
    }
    if (!py_is_real(value)) {
      py_throw_val("TypeError",
                   zx_join("must be real number, not ", py_type_name(value)));
    }
    double ns = floor(zx_number(value) * 1e9);
    if (!isfinite(ns) || ns < -0x1p63 || ns >= 0x1p63) {
      py_throw("OverflowError", "timestamp out of range for platform time_t");
    }
    return __c_timer_split(ns < 0 ? -1 : (int64_t)ns);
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

static Value os_timer(int fd, int setting, int nanos, Value flags, Value initial,
                      Value interval) {
  struct itimerspec result;
  if (setting) {
    int options = os_default_int(flags, 0);
    struct itimerspec time;
    time.it_value = os_timer_part(initial, nanos);
    time.it_interval = os_timer_part(interval, nanos);
    if (timerfd_settime(fd, options, &time, &result)) {
      return os_failure(errno, zx_null());
    }
  } else if (timerfd_gettime(fd, &result)) {
    return os_failure(errno, zx_null());
  }
  if (!nanos) {
    return zx_list(result.it_value.tv_sec + result.it_value.tv_nsec * 1e-9,
                   result.it_interval.tv_sec + result.it_interval.tv_nsec * 1e-9);
  }
  return py_tuple_from_array(
      zx_list(os_unsigned_value(__c_timer_ns(&result.it_value)),
              os_unsigned_value(__c_timer_ns(&result.it_interval))));
}
#endif
