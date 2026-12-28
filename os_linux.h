#ifndef ZIRAN_PY_OS_LINUX_H
#define ZIRAN_PY_OS_LINUX_H

#include <sched.h>
#include <sys/times.h>
#include <sys/utsname.h>

/* times() counts scheduler ticks, including the elapsed field. The clock
 * used by clock() to measure CPU time can have a different frequency. */
static Value os_process_times(void) {
  errno = 0;
  long frequency = sysconf(_SC_CLK_TCK);
  if (frequency <= 0) {
    return os_failure(errno ? errno : EINVAL, zx_null());
  }
  struct tms usage;
  clock_t elapsed = times(&usage);
  if (elapsed == (clock_t)-1) {
    return os_failure(errno, zx_null());
  }
  double ticks = (double)frequency;
  return zx_list(usage.tms_utime / ticks, usage.tms_stime / ticks,
                 usage.tms_cutime / ticks, usage.tms_cstime / ticks, elapsed / ticks);
}

static Value os_uname(void) {
  struct utsname info;
  if (uname(&info) < 0) {
    return os_failure(errno, zx_null());
  }
  return zx_list(os_decode_path(info.sysname, strlen(info.sysname)),
                 os_decode_path(info.nodename, strlen(info.nodename)),
                 os_decode_path(info.release, strlen(info.release)),
                 os_decode_path(info.version, strlen(info.version)),
                 os_decode_path(info.machine, strlen(info.machine)));
}

/* Read all three IDs together. This also preserves the provider's error
 * status, which a bare unsigned uid_t or gid_t cannot represent. */
static Value os_identity(Value op, int user) {
  unsigned real, effective, saved;
  int rc = user ? getresuid(&real, &effective, &saved)
                : getresgid(&real, &effective, &saved);
  if (rc < 0) {
    return os_failure(errno, zx_null());
  }
  if (zx_equal(op, "getresuid") || zx_equal(op, "getresgid")) {
    return py_tuple_from_array(zx_list(real, effective, saved));
  }
  return zx(zx_equal(op, "geteuid") || zx_equal(op, "getegid") ? effective : real);
}

static Value os_groups(void) {
  int count = getgroups(0, NULL);
  if (count < 0) {
    return os_failure(errno, zx_null());
  }
  Value result = zx_array();
  if (!count) {
    return result;
  }
  gid_t *groups = malloc((size_t)count * sizeof *groups);
  if (!groups) {
    py_throw("MemoryError", "");
  }
  int n = getgroups(count, groups);
  int code = errno;
  for (int i = 0; i < n; i++) {
    zxv_append(result, zx(groups[i]));
  }
  free(groups);
  return n < 0 ? os_failure(code, zx_null()) : result;
}

/* Linux rejects a mask smaller than the kernel's CPU set. Grow the buffer
 * in that case, retaining sparse CPU numbers even above CPU_SETSIZE. */
static Value os_affinity(pid_t pid) {
  size_t cpus = CPU_SETSIZE;
  for (;;) {
    size_t size = CPU_ALLOC_SIZE(cpus);
    cpu_set_t *mask = CPU_ALLOC(cpus);
    if (!mask) {
      py_throw("MemoryError", "");
    }
    if (sched_getaffinity(pid, size, mask) == 0) {
      Value numbers = zx_array();
      for (size_t i = 0; i < cpus; i++) {
        if (CPU_ISSET_S(i, size, mask)) {
          zxv_append(numbers, zx(i));
        }
      }
      CPU_FREE(mask);
      return zxv_new_set(numbers);
    }
    int code = errno;
    CPU_FREE(mask);
    if (code != EINVAL || cpus > INT32_MAX / 2) {
      return os_failure(code, zx_null());
    }
    cpus *= 2;
  }
}

/* Validate before allocating a variable-width Linux CPU mask. A failing
 * iterator or integer conversion must not leak the mask or change affinity. */
static Value os_set_affinity(pid_t pid, Value source) {
  Value values = py_to_array(source);
  size_t cpus = CPU_SETSIZE;
  for (size_t i = 0; i < zx_length(values); i++) {
    Value item = zx_get(values, i);
    if ((!py_is_real(item) || py_is_float(item)) &&
        !zx_equal(zxv_typeof(item), "bigint")) {
      py_throw_val(
          "TypeError",
          zx_join("expected an iterator of ints, but iterator yielded <class '",
                  py_type_name(item), "'>"));
    }
    int cpu = wait_integer(item);
    if (cpu < 0) {
      py_throw("ValueError", "negative CPU number");
    }
    if ((size_t)cpu >= cpus) {
      cpus = (size_t)cpu + 1;
    }
  }
  size_t size = CPU_ALLOC_SIZE(cpus);
  cpu_set_t *mask = CPU_ALLOC(cpus);
  if (!mask) {
    py_throw("MemoryError", "");
  }
  CPU_ZERO_S(size, mask);
  for (size_t i = 0; i < zx_length(values); i++) {
    CPU_SET_S((int)zx_number(zx_get(values, i)), size, mask);
  }
  int result = sched_setaffinity(pid, size, mask);
  int code = errno;
  CPU_FREE(mask);
  return result < 0 ? os_failure(code, zx_null()) : zx_null();
}

static Value os_scheduler_call(Value op, Value first, Value second, Value third) {
  if (py_is_real(first) && !py_is_float(first)) {
    if (zx_number(first) > INT32_MAX) {
      py_throw("OverflowError", "signed integer is greater than maximum");
    }
    if (zx_number(first) < -2147483648.0) {
      py_throw("OverflowError", "signed integer is less than minimum");
    }
  }
  pid_t pid = wait_integer(first);
  if (zx_equal(op, "sched_setaffinity")) {
    return os_set_affinity(pid, second);
  }
  struct sched_param param;
  if (zx_equal(op, "sched_getparam")) {
    if (sched_getparam(pid, &param) < 0) {
      return os_failure(errno, zx_null());
    }
    return zx(param.sched_priority);
  }
  if (zx_equal(op, "sched_setparam")) {
    param.sched_priority = wait_integer(second);
    return os_checked(sched_setparam(pid, &param), 0);
  }
  int policy = wait_integer(second);
  param.sched_priority = wait_integer(third);
  return os_checked(sched_setscheduler(pid, policy, &param), 0);
}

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
