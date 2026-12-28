#ifndef ZIRAN_PY_OS_RESOURCE_H
#define ZIRAN_PY_OS_RESOURCE_H

/* Run in the same module as open and dup so an image's descriptor limit
 * governs the very next allocation. Never change the host runner's limits. */
static Value os_limit_value(uint64_t limit) {
  return limit == RLIM64_INFINITY ? zx(-1) : os_unsigned_value(limit);
}

static Value os_prlimit(Value pid, Value resource, Value limits) {
  int process = wait_integer(pid), key = wait_integer(resource);
  struct rlimit64 prior, next;
  int update = !py_absent(limits);
  if (update) {
    next.rlim_cur = os_unsigned(zx_get(limits, 0), 0, 1);
    next.rlim_max = os_unsigned(zx_get(limits, 1), 0, 1);
  }
  if (prlimit64(process, key, update ? &next : NULL, &prior) < 0) {
    if (errno == EINVAL) {
      py_throw("ValueError", "current limit exceeds maximum limit");
    }
    if (errno == EPERM) {
      py_throw("ValueError", "not allowed to raise maximum limit");
    }
    return os_failure(errno, zx_null());
  }
  return py_tuple_from_array(
      zx_list(os_limit_value(prior.rlim_cur), os_limit_value(prior.rlim_max)));
}

static Value os_getrusage(Value who) {
  struct rusage u;
  if (getrusage(wait_integer(who), &u) < 0) {
    if (errno == EINVAL) {
      py_throw("ValueError", "invalid who parameter");
    }
    return os_failure(errno, zx_null());
  }
  return zx_list(u.ru_utime.tv_sec, u.ru_utime.tv_usec, u.ru_stime.tv_sec,
                 u.ru_stime.tv_usec, u.ru_maxrss, u.ru_ixrss, u.ru_idrss, u.ru_isrss,
                 u.ru_minflt, u.ru_majflt, u.ru_nswap, u.ru_inblock, u.ru_oublock,
                 u.ru_msgsnd, u.ru_msgrcv, u.ru_nsignals, u.ru_nvcsw, u.ru_nivcsw);
}
#endif
