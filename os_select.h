#ifndef ZIRAN_PY_OS_SELECT_H
#define ZIRAN_PY_OS_SELECT_H
#include <sys/select.h>
#include <sys/epoll.h>

/* The image file table lives in builtin_io.c. Keep the original Python
 * objects in select.py and report readiness in input order, including dupes. */
static Value os_select(Value args) {
  fd_set sets[3];
  int limit = 0;
  Value seconds = zx_get(args, 3);
  struct timespec timeout;
  if (!py_absent(seconds)) {
    double ns = ceil(zx_number(seconds) * 1e9);
    if (isnan(ns)) {
      py_throw("ValueError", "Invalid value NaN (not a number)");
    }
    if (ns >= 0x1p63 || ns < -0x1p63) {
      py_throw("OverflowError", "timestamp out of range for platform time_t");
    }
    if (ns < 0) {
      py_throw("ValueError", "timeout must be non-negative");
    }
    timeout = __c_timer_split((int64_t)ns);
  }
  for (int i = 0; i < 3; i++) {
    Value list = zx_get(args, i);
    FD_ZERO(&sets[i]);
    if (zx_length(list) > FD_SETSIZE) {
      py_throw("ValueError", "too many file descriptors in select()");
    }
    for (size_t j = 0; j < zx_length(list); j++) {
      int fd = wait_integer(zx_get(list, j));
      if (fd < 0 || fd >= FD_SETSIZE) {
        py_throw("ValueError", "filedescriptor out of range in select()");
      }
      FD_SET(fd, &sets[i]);
      if (fd >= limit) {
        limit = fd + 1;
      }
    }
  }
  if (pselect(limit, &sets[0], &sets[1], &sets[2], py_absent(seconds) ? NULL : &timeout,
              NULL) < 0) {
    return os_failure(errno, zx_null());
  }
  Value result = zx_array();
  for (int i = 0; i < 3; i++) {
    Value list = zx_get(args, i), ready = zx_array();
    for (size_t j = 0; j < zx_length(list); j++) {
      int fd = wait_integer(zx_get(list, j));
      if (fd >= 0 && fd < FD_SETSIZE && FD_ISSET(fd, &sets[i])) {
        zxv_append(ready, zx(j));
      }
    }
    zxv_append(result, ready);
  }
  return result;
}

static Value os_poll(Value entries, Value timeout) {
  int ms = py_absent(timeout) ? -1 : wait_integer(timeout);
  size_t count = zx_length(entries);
  /* Complete conversions before allocating the C event list. */
  Value fields = zx_array();
  for (size_t i = 0; i < count; i++) {
    Value pair = zx_get(entries, i);
    zxv_append(fields, zx(wait_integer(zx_get(pair, 0))));
    zxv_append(fields, zx(wait_integer(zx_get(pair, 1))));
  }
  struct pollfd *items = calloc(count ? count : 1, sizeof *items);
  if (!items) {
    py_throw("MemoryError", "out of memory");
  }
  for (size_t i = 0; i < count; i++) {
    items[i].fd = zx_number(zx_get(fields, i * 2));
    items[i].events = zx_number(zx_get(fields, i * 2 + 1));
  }
  if (poll(items, count, ms) < 0) {
    int code = errno;
    free(items);
    return os_failure(code, zx_null());
  }
  Value result = zx_array();
  for (size_t i = 0; i < count; i++) {
    if (items[i].revents) {
      zxv_append(result, py_tuple_from_array(
                             zx_list(items[i].fd, (unsigned short)items[i].revents)));
    }
  }
  free(items);
  return result;
}

static Value os_epoll_control(Value queue, Value operation, Value target, Value mask) {
  int handle = wait_integer(queue);
  int op = wait_integer(operation);
  int fd = wait_integer(target);
  struct epoll_event event = {0};
  event.events = (uint32_t)os_unsigned(mask, 1, 0);
  event.data.fd = fd;
  return os_checked(epoll_ctl(handle, op, fd, &event), 0);
}

static Value os_epoll_events(Value queue, Value timeout, Value maximum) {
  int fd = wait_integer(queue);
  int ms = wait_integer(timeout);
  int count = wait_integer(maximum);
  if (count <= 0 || count > INT_MAX / 12) {
    return os_failure(EINVAL, zx_null());
  }
  /* A batch can contain at most one event per registered watch. Count
   * watches rather than slots because aliases can keep old watches alive. */
  struct __c_description *handle = __c_get_fd(fd);
  if (!handle) {
    return os_failure(errno, zx_null());
  }
  if (!handle->endpoint || handle->endpoint->kind != __C_EPOLL) {
    return os_failure(EINVAL, zx_null());
  }
  int capacity = 0;
  for (struct __c_watch *w = handle->endpoint->watches; w && capacity < count;
       w = w->next) {
    capacity++;
  }
  if (!capacity) {
    capacity = 1;
  }
  struct epoll_event *events = calloc(capacity, sizeof *events);
  if (!events) {
    py_throw("MemoryError", "out of memory");
  }
  int ready = epoll_wait(fd, events, capacity, ms);
  if (ready < 0) {
    int code = errno;
    free(events);
    return os_failure(code, zx_null());
  }
  Value result = zx_array();
  for (int i = 0; i < ready; i++) {
    zxv_append(result,
               py_tuple_from_array(zx_list(events[i].data.fd, events[i].events)));
  }
  free(events);
  return result;
}
#endif
