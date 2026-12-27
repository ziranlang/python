#ifndef ZIRAN_PY_OS_LINUX_H
#define ZIRAN_PY_OS_LINUX_H

/* Linux dev_t splits major after 12 bits and minor after 8 bits. Python
 * maps the all-ones sentinel back to -1 for each component. */
static uint32_t os_component(Value value) {
  uint64_t n = os_unsigned(value, 0, 1);
  if (n > UINT32_MAX && n != UINT64_MAX) {
    py_throw("OverflowError", "Python int too large to convert to C unsigned int");
  }
  return (uint32_t)n;
}

static Value os_device(Value op, Value first, Value second) {
  if (zx_equal(op, "makedev")) {
    uint64_t a = os_component(first), b = os_component(second);
    uint64_t device =
        ((a & 4095) << 8) | ((a >> 12) << 44) | (b & 255) | ((b >> 8) << 20);
    return device == UINT64_MAX ? zx(-1) : os_unsigned_value(device);
  }
  uint64_t device = os_unsigned(first, 0, 1);
  uint32_t value = zx_equal(op, "major")
                       ? ((device >> 8) & 4095) | ((device >> 44) << 12)
                       : (device & 255) | (((device >> 20) & 0xffffff) << 8);
  return value == UINT32_MAX ? zx(-1) : zx(value);
}

/* randomId exposes the host's 16 fresh bytes as lowercase hex. No PRNG
 * state is shared with Python's seeded random module. */
static Value os_random(Value op, Value size, Value options) {
  int count = wait_integer(size), flags = os_default_int(options, 0);
  if (count < 0 && zx_equal(op, "urandom")) {
    py_throw("ValueError", "negative argument not allowed");
  }
  if (count < 0 || (flags & ~7) || (flags & 6) == 6) {
    return os_failure(EINVAL, zx_null());
  }
  Value result = zxv_new_bytes(zx(count));
  for (int i = 0; i < count;) {
    Value hex = zxv_random_id();
    for (int j = 0; j < 32 && i < count; j += 2) {
      int a = zx_char_code(hex, j), b = zx_char_code(hex, j + 1);
      int byte = (a <= '9' ? a - '0' : a - 'a' + 10) * 16 +
                 (b <= '9' ? b - '0' : b - 'a' + 10);
      zx_set(result, i++, byte);
    }
  }
  return result;
}

/* Split integer nanoseconds before converting to a double. A negative
 * fractional timestamp belongs to the preceding whole second. */
static void os_time_parts(Value value, int nanos, struct timespec *part) {
  double seconds, remainder = 0;
  if (nanos) {
    Value integer = zxv_builtin(114), scale = zx_call(integer, 1000000000);
    if (!zx_equal(zxv_typeof(value), "bigint")) {
      if (!py_is_real(value) || py_is_float(value)) {
        py_throw("TypeError", "an integer is required");
      }
      value = zx_call(integer, zx_number(value));
    }
    seconds = zx_number(zxv_digits(zxv_integer_divide(value, scale), 10));
    remainder = zx_number(zxv_digits(zxv_integer_remainder(value, scale), 10));
  } else {
    if (!py_is_real(value) && !zx_equal(zxv_typeof(value), "bigint")) {
      py_throw("TypeError", "an integer is required");
    }
    double time = zx_number(value);
    if (isnan(time)) {
      py_throw("ValueError", "Invalid value NaN (not a number)");
    }
    /* Split toward zero before rounding the signed fractional part. */
    seconds = time < 0 ? ceil(time) : floor(time);
    remainder = floor((time - seconds) * 1000000000.0);
  }
  if (remainder < 0) {
    seconds--;
    remainder += 1000000000;
  } else if (remainder >= 1000000000) {
    seconds++;
    remainder -= 1000000000;
  }
  if (seconds < -2147483648.0 || seconds > 2147483647.0) {
    py_throw("OverflowError", "timestamp out of range for platform time_t");
  }
  part->tv_sec = (long)seconds;
  part->tv_nsec = (long)remainder;
}

static Value os_update_times(Value source, Value fields) {
  Value pair = zx_get(fields, 0), dir = zx_get(fields, 2);
  struct timespec times[2];
  if (!py_absent(pair)) {
    for (int i = 0; i < 2; i++) {
      os_time_parts(zx_get(pair, i), zx_truth(zx_get(fields, 1)), &times[i]);
    }
  }
  if (zxv_is_number(source)) {
    return os_checked(futimens(wait_integer(source), py_absent(pair) ? NULL : times),
                      0);
  }
  int fd = py_absent(dir) ? AT_FDCWD : wait_integer(dir);
  int flags = zx_truth(zx_get(fields, 3)) ? 0 : AT_SYMLINK_NOFOLLOW;
  char *path = path_name(source);
  int rc = utimensat(fd, path, py_absent(pair) ? NULL : times, flags);
  int code = errno;
  free(path);
  return rc < 0 ? os_failure(code, source) : zx_null();
}
#endif
