#ifndef ZIRAN_PY_OS_DESCRIPTORS_H
#define ZIRAN_PY_OS_DESCRIPTORS_H

#include "os_errors.h"
#include "os_posix.h"
#include <sys/eventfd.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/sendfile.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <unistd.h>

/* This file is included by builtin_io.c, which owns the image's file table.
 * All data, offsets and endpoint state live in the C99 descriptor layer. */
static Value os_message(int code) {
  if (code >= 0 && (size_t)code < sizeof os_messages / sizeof os_messages[0]) {
    return zx(os_messages[code]);
  }
  return zx_join("Unknown error ", py_digits(code));
}

static Value os_error_object(int code, Value path) {
  Value types = zxv_import("./exceptions.c", "types");
  Value error = zx_get(types, "OSError"), message = os_message(code);
  return py_absent(path) ? zx_call(error, code, message)
                         : zx_call(error, code, message, path);
}

static Value os_failure(int code, Value path) {
  zxv_throw(os_error_object(code, path));
  return zx_null();
}

static Value os_checked(long result, int returns_number) {
  if (result < 0) {
    return os_failure(errno, zx_null());
  }
  return returns_number ? zx(result) : zx_null();
}

static int os_default_int(Value value, int initial) {
  return zx_equal(value, zx_undefined()) ? initial : wait_integer(value);
}

static Value os_path_descriptor(Value op, Value args) {
  Value source = zx_get(args, 0);
  int creating = zx_equal(op, "open"), testing = zx_equal(op, "access");
  int flags = wait_integer(zx_get(args, 1));
  if (!creating && !testing && zxv_is_number(source)) {
    return os_checked(ftruncate(wait_integer(source), flags), 0);
  }
  Value dir = zx_get(args, creating ? 3 : 2);
  int dirfd = py_absent(dir) ? AT_FDCWD : wait_integer(dir);
  int mode = creating ? os_default_int(zx_get(args, 2), 0777) : 0;
  char *path = path_name(source);
  int result;
  if (testing) {
    int how = zx_truth(zx_get(args, 3)) ? AT_EACCESS : 0;
    Value follow = zx_get(args, 4);
    if (!zx_equal(follow, zx_undefined()) && !zx_truth(follow)) {
      how |= AT_SYMLINK_NOFOLLOW;
    }
    result = faccessat(dirfd, path, flags, how);
  } else if (creating) {
    result = __c_fd_open(dirfd, path, flags | O_CLOEXEC, (mode_t)mode);
  } else {
    result = truncate(path, flags);
  }
  int code = errno;
  free(path);
  if (testing) {
    return zx_bool(!result);
  }
  if (result < 0) {
    return os_failure(code, source);
  }
  return creating ? zx(result) : zx_null();
}

/* Linux abstract Unix addresses start with NUL. Their length, including
 * any trailing zeroes, is significant. An empty bind requests autobinding. */
static socklen_t os_unix_address(Value bytes, struct sockaddr_un *address) {
  size_t n;
  unsigned char *data = py_bytes_data(bytes, &n);
  if (n > sizeof address->sun_path || (n == sizeof address->sun_path && data[0])) {
    free(data);
    py_throw("OSError", "AF_UNIX path too long");
  }
  address->sun_family = AF_UNIX;
  if (n) {
    memcpy(address->sun_path, data, n);
  }
  free(data);
  return sizeof(sa_family_t) + n + (n && address->sun_path[0] != 0);
}

static Value os_unix_name(const struct sockaddr_un *address, socklen_t length) {
  if (!length) {
    return zx_null();
  }
  if (length <= sizeof(sa_family_t)) {
    return zx("");
  }
  size_t size = length - sizeof(sa_family_t);
  if (!address->sun_path[0]) {
    return py_make_bytes((const uint8_t *)address->sun_path, size);
  }
  return os_decode_path(address->sun_path, strnlen(address->sun_path, size));
}

static Value os_socket_name(Value op, int fd) {
  struct sockaddr_un address = {0};
  struct sockaddr *addr = (struct sockaddr *)&address;
  socklen_t size = sizeof address;
  int accepting = zx_equal(op, "accept");
  int result = accepting                     ? accept4(fd, addr, &size, SOCK_CLOEXEC)
               : zx_equal(op, "getsockname") ? getsockname(fd, addr, &size)
                                             : getpeername(fd, addr, &size);
  if (result < 0) {
    return os_failure(errno, zx_null());
  }
  Value name = os_unix_name(&address, size);
  return accepting ? py_tuple_from_array(zx_list(result, name)) : name;
}

static Value os_transfer_bytes(Value op, int fd, Value buffer, Value offset,
                               Value target) {
  int to = zx_equal(op, "sendto"), from = zx_equal(op, "recvfrom");
  int sending = to || zx_equal(op, "send"), receiving = from || zx_equal(op, "recv");
  struct sockaddr_un address = {0};
  socklen_t length = to ? os_unix_address(target, &address) : sizeof address;
  int flags = sending || receiving ? wait_integer(offset) : 0;
  int writing = sending || zx_equal(op, "write") || zx_equal(op, "pwrite");
  int positioned = zx_equal(op, "pread") || zx_equal(op, "pwrite");
  long pos = positioned ? integer_arg(offset) : 0;
  size_t n;
  unsigned char *bytes;
  if (writing) {
    buffer = py_contiguous_bytes(buffer);
    if (!py_is_bytes(buffer)) {
      py_throw("TypeError", "a bytes-like object is required");
    }
    bytes = py_bytes_data(buffer, &n);
  } else {
    int count = wait_integer(buffer);
    if (count < 0) {
      return os_failure(EINVAL, zx_null());
    }
    n = (size_t)count;
    bytes = malloc(n ? n : 1);
    if (!bytes) {
      py_throw("MemoryError", "cannot allocate read buffer");
    }
  }
  ssize_t result;
  if (sending) {
    result = sendto(fd, bytes, n, flags | MSG_NOSIGNAL,
                    to ? (struct sockaddr *)&address : NULL, to ? length : 0);
  } else if (receiving) {
    result = recvfrom(fd, bytes, n, flags, from ? (struct sockaddr *)&address : NULL,
                      from ? &length : NULL);
    /* MSG_TRUNC can report a packet size larger than the copied payload. */
    if (result > 0 && (size_t)result > n) {
      result = n;
    }
  } else {
    result = writing ? __c_fd_write(fd, bytes, n, pos, positioned)
                     : __c_fd_read(fd, bytes, n, pos, positioned);
  }
  int code = errno;
  Value value = result < 0 || writing ? zx(result) : py_make_bytes(bytes, result);
  free(bytes);
  if (result < 0) {
    return os_failure(code, zx_null());
  }
  return from ? py_tuple_from_array(zx_list(value, os_unix_name(&address, length)))
              : value;
}

/* Validate every buffer before touching the descriptor. Scatter only the
 * bytes actually read, preserving the unused tail of the last buffer. */
static Value os_vectors(Value op, int fd, Value buffers, Value offset, Value flags) {
  int writing = zx_equal(op, "writev") || zx_equal(op, "pwritev");
  int positioned = zx_equal(op, "preadv") || zx_equal(op, "pwritev");
  int options = os_default_int(flags, 0);
  long pos = positioned ? integer_arg(offset) : -1;
  if (!zxv_is_array(buffers)) {
    py_throw("TypeError", "buffers must be a sequence");
  }
  size_t count = zx_length(buffers), total = 0;
  if (count > IOV_MAX) {
    return os_failure(EINVAL, zx_null());
  }
  Value snapshots = zx_array();
  for (size_t i = 0; i < count; i++) {
    Value item = zx_get(buffers, i);
    if (!writing && !py_absent(item) && zx_truth(zx_get(item, "$readonly"))) {
      py_throw("BufferError", "memoryview: underlying buffer is not writable");
    }
    if (!writing && py_is_bytes(item)) {
      py_throw("BufferError", "Object is not writable.");
    }
    if (!writing && (py_absent(item) || !zx_truth(zx_get(item, "$buffer")))) {
      py_throw("TypeError", "a writable bytes-like object is required");
    }
    Value bytes = py_contiguous_bytes(item);
    if (!py_is_bytes(bytes)) {
      py_throw("TypeError", "a bytes-like object is required");
    }
    size_t size = zx_length(bytes);
    if (size > INT_MAX - total) {
      return os_failure(EINVAL, zx_null());
    }
    total += size;
    zxv_append(snapshots, bytes);
  }
  struct iovec *list = calloc(count ? count : 1, sizeof *list);
  unsigned char *data = malloc(total ? total : 1);
  if (!list || !data) {
    free(list);
    free(data);
    py_throw("MemoryError", "cannot allocate vector buffer");
  }
  size_t at = 0;
  for (size_t i = 0; i < count; i++) {
    Value bytes = zx_get(snapshots, i);
    list[i].iov_base = data + at;
    list[i].iov_len = zx_length(bytes);
    if (writing) {
      for (size_t j = 0; j < list[i].iov_len; j++) {
        data[at + j] = (unsigned char)zx_number(zx_get(bytes, j));
      }
    }
    at += list[i].iov_len;
  }
  ssize_t done = __c_vector_io2(fd, list, count, pos, options, writing);
  int code = errno;
  if (!writing && done > 0) {
    at = 0;
    for (size_t i = 0; i < count && at < (size_t)done; i++) {
      Value item = zx_get(buffers, i), out = zx_get(item, "$data");
      int start = zx_number(zx_get(item, "$start"));
      for (size_t j = 0; j < list[i].iov_len && at < (size_t)done; j++) {
        zx_set(out, start + j, data[at++]);
      }
    }
  }
  free(data);
  free(list);
  return done < 0 ? os_failure(code, zx_null()) : zx(done);
}

/* Event counters and Linux device IDs can exceed both signed int and the exact range of
 * a double. Convert one 32-bit word at a time across the Value boundary. */
static uint64_t os_unsigned(Value number, int initial, int device) {
  Value integer = zxv_builtin(114);
  if (!zx_equal(zxv_typeof(number), "bigint")) {
    if (!py_is_real(number) || py_is_float(number)) {
      py_throw("TypeError", "an integer is required");
    }
    number = zx_call(integer, zx_number(number));
  }
  if (zxv_integer_less(number, zx_call(integer, 0))) {
    if (device) {
      if (zxv_integer_less(number, zx_call(integer, -1))) {
        py_throw("OverflowError", "can't convert negative int to unsigned");
      }
      return UINT64_MAX;
    }
    py_throw("ValueError", "value must be positive");
  }
  Value word = zx_call(integer, 32);
  Value limit = zxv_integer_shift_left(zx_call(integer, 1), word);
  Value high = zxv_integer_shift_right(number, word);
  if (initial && !zxv_integer_less(number, limit)) {
    py_throw("OverflowError", "Python int too large for C unsigned int");
  }
  if (!zxv_integer_less(high, limit)) {
    py_throw("OverflowError", "int too big to convert");
  }
  uint32_t hi = zx_number(zxv_digits(high, 10));
  uint32_t lo = zx_number(zxv_digits(zxv_integer_remainder(number, limit), 10));
  return ((uint64_t)hi << 32) | lo;
}

static Value os_unsigned_value(uint64_t number) {
  uint32_t hi = number >> 32, lo = number;
  if (hi < (1u << 21)) {
    return zx(hi * 4294967296.0 + lo);
  }
  Value integer = zxv_builtin(114);
  Value high = zxv_integer_shift_left(zx_call(integer, hi), zx_call(integer, 32));
  return zxv_integer_add(high, zx_call(integer, lo));
}

#include "os_linux.h"
#include "os_spawn.h"
#include "os_resource.h"
#include "os_terminal.h"
#include "os_xattr.h"
#include "os_timer.h"
#include "os_select.h"

/* Linux resolves fixed limits without looking up a nonempty path or an
 * open descriptor. Other selectors need the actual object in the image.
 * A -1 result is indeterminate unless the query also sets errno. */
static long os_config_limit(const char *name, int fd, int key) {
  if (name && !*name) {
    return __c_path_error(ENOENT);
  }
  switch (key) {
  case OS_NO_SELECTOR:
    return __c_path_error(EINVAL);
  case OS_SOCKET_LIMIT:
    return -1;
  case _PC_MAX_CANON:
  case _PC_MAX_INPUT:
  case _PC_NO_TRUNC:
  case _PC_PATH_MAX:
  case _PC_PIPE_BUF:
  case _PC_PRIO_IO:
  case _PC_REC_INCR_XFER_SIZE:
  case _PC_REC_MAX_XFER_SIZE:
  case _PC_SYMLINK_MAX:
  case _PC_SYNC_IO:
  case _PC_VDISABLE:
    return __c_path_limit(key, 0);
  case _PC_ASYNC_IO:
    if (name) {
      __c_file *file = __c_find_path(name, 1);
      return file && S_ISREG(file->mode) ? 1 : -1;
    } else {
      struct __c_description *d = __c_get_fd(fd);
      return d && d->file && S_ISREG(d->file->mode) ? 1 : -1;
    }
  case _PC_FILESIZEBITS:
    if (!name) {
      struct __c_description *d = __c_get_fd(fd);
      if (!d) {
        return -1;
      }
      if (d->endpoint) {
        return 32;
      }
    }
    break;
  }
  return name ? pathconf(name, key) : fpathconf(fd, key);
}

static Value os_path_limit(Value path, int fd, int key) {
  char *name = py_absent(path) ? NULL : path_name(path);
  errno = 0;
  long result = os_config_limit(name, fd, key);
  int code = errno;
  free(name);
  if (result == -1 && code) {
    return os_failure(code, code == EINVAL ? zx_null() : path);
  }
  return zx(result);
}

/* CPython first converts through signed long, then checks for narrowing to
 * Linux's 32-bit uid_t/gid_t. Both -1 and UINT32_MAX mean unchanged. */
static uint32_t os_owner_id(Value value, const char *name) {
  if (!py_absent(value) &&
      zx_equal(zxv_typeof(zx_get(value, "__index__")), "function")) {
    value = zx_method(value, "__index__");
    if ((!py_is_real(value) || py_is_float(value)) &&
        !zx_equal(zxv_typeof(value), "bigint")) {
      py_throw_val("TypeError", zx_join("__index__ returned non-int (type ",
                                        py_type_name(value), ")"));
    }
  }
  double number;
  if (zx_equal(zxv_typeof(value), "bigint")) {
    Value integer = zxv_builtin(114);
    Value limit = zxv_integer_shift_left(zx_call(integer, 1), zx_call(integer, 63));
    if (!zxv_integer_less(value, limit)) {
      py_throw_val("OverflowError", zx_join(name, " is greater than maximum"));
    }
    number = zx_number(zxv_digits(value, 10));
  } else {
    if (!py_is_real(value) || py_is_float(value)) {
      py_throw_val("TypeError",
                   zx_join(name, " should be integer, not ", py_type_name(value)));
    }
    number = zx_number(value);
  }
  if (number < -1 || number > 4294967295.0) {
    py_throw_val("OverflowError", zx_join(name, " is less than minimum"));
  }
  return number == -1 ? UINT32_MAX : (uint32_t)number;
}

static Value os_change_owner(Value op, Value args) {
  Value source = zx_get(args, 0);
  uid_t owner = os_owner_id(zx_get(args, 1), "uid");
  gid_t group = os_owner_id(zx_get(args, 2), "gid");
  if (zx_equal(op, "fchown")) {
    return os_checked(fchown(wait_integer(source), owner, group), 0);
  }
  Value dir = zx_get(args, 3), follow = zx_get(args, 4);
  int dirfd = py_absent(dir) ? AT_FDCWD : wait_integer(dir);
  int link = zx_equal(op, "lchown") ||
             (!zx_equal(follow, zx_undefined()) && !py_truth(follow));
  if (zxv_is_number(source)) {
    if (dirfd != AT_FDCWD) {
      py_throw("ValueError", "chown: can't specify both dir_fd and fd");
    }
    if (link) {
      py_throw("ValueError", "chown: cannot use fd and follow_symlinks together");
    }
    int fd = wait_integer(source);
    if (fd < 0) {
      return os_failure(EFAULT, source);
    }
    return fchown(fd, owner, group) < 0 ? os_failure(errno, source) : zx_null();
  }
  char *path = path_name(source);
  int result = fchownat(dirfd, path, owner, group, link ? AT_SYMLINK_NOFOLLOW : 0);
  int code = errno;
  free(path);
  return result < 0 ? os_failure(code, source) : zx_null();
}

/* The same file table resolves paths, directory handles and open files.
 * CPython exposes f_fsid as an attribute beyond the ten tuple elements. */
static Value os_volume(Value source, int fd_only) {
  struct statvfs st;
  if (fd_only || zxv_is_number(source)) {
    int fd = wait_integer(source);
    if (!fd_only && fd == -1) {
      return os_failure(EFAULT, source);
    }
    if (fstatvfs(fd, &st) < 0) {
      return os_failure(errno, fd_only ? zx_null() : source);
    }
  } else {
    char *path = checked_path_name(source, "statvfs: embedded null character in path");
    int result = statvfs(path, &st);
    int code = errno;
    free(path);
    if (result < 0) {
      return os_failure(code, source);
    }
  }
  return zx_list(st.f_bsize, st.f_frsize, st.f_blocks, st.f_bfree, st.f_bavail,
                 st.f_files, st.f_ffree, st.f_favail, st.f_flag, st.f_namemax,
                 st.f_fsid);
}

static Value os_fd_call(Value op, Value args) {
  Value first = zx_get(args, 0), second = zx_get(args, 1), third = zx_get(args, 2);
  Value fourth = zx_get(args, 3), fifth = zx_get(args, 4);
  if (zx_equal(op, "chown") || zx_equal(op, "lchown") || zx_equal(op, "fchown")) {
    return os_change_owner(op, args);
  }
  if (zx_equal(op, "statvfs") || zx_equal(op, "fstatvfs")) {
    return os_volume(first, zx_equal(op, "fstatvfs"));
  }
  if (zx_equal(op, "prlimit")) {
    return os_prlimit(first, second, third);
  }
  if (zx_equal(op, "getrusage")) {
    return os_getrusage(first);
  }
  if (zx_equal(op, "times")) {
    return os_process_times();
  }
  if (zx_equal(op, "uname")) {
    return os_uname();
  }
  if (zx_equal(op, "posix_spawn") || zx_equal(op, "posix_spawnp")) {
    return os_spawn_child(op, args);
  }
  if (zx_equal(op, "wait") || zx_equal(op, "waitpid")) {
    int any = zx_equal(op, "wait"), status = 0;
    pid_t pid = any ? -1 : wait_integer(first);
    int flags = any ? 0 : wait_integer(second);
    pid_t result;
    do {
      result = waitpid(pid, &status, flags);
    } while (result < 0 && errno == EINTR);
    return result < 0 ? os_failure(errno, zx_null())
                      : py_tuple_from_array(zx_list(result, status));
  }
  if (zx_equal(op, "pidfd_open")) {
    return os_checked(
        syscall(SYS_pidfd_open, wait_integer(first), os_default_int(second, 0)), 1);
  }
  if (zx_equal(op, "getpid")) {
    return os_checked(getpid(), 1);
  }
  if (zx_equal(op, "getppid")) {
    return os_checked(getppid(), 1);
  }
  if (zx_equal(op, "getpgrp")) {
    return os_checked(getpgrp(), 1);
  }
  if (zx_equal(op, "getpgid")) {
    return os_checked(getpgid(wait_integer(first)), 1);
  }
  if (zx_equal(op, "getsid")) {
    return os_checked(getsid(wait_integer(first)), 1);
  }
  if (zx_equal(op, "getuid") || zx_equal(op, "geteuid") || zx_equal(op, "getresuid")) {
    return os_identity(op, 1);
  }
  if (zx_equal(op, "getgid") || zx_equal(op, "getegid") || zx_equal(op, "getresgid")) {
    return os_identity(op, 0);
  }
  if (zx_equal(op, "getgroups")) {
    return os_groups();
  }
  if (zx_equal(op, "setpriority")) {
    int which = wait_integer(first), who = wait_integer(second);
    return os_checked(setpriority(which, (id_t)who, wait_integer(third)), 0);
  }
  if (zx_equal(op, "getpriority") || zx_equal(op, "nice")) {
    int increment = zx_equal(op, "nice");
    int value = wait_integer(first), who = increment ? 0 : wait_integer(second);
    /* Both queries and increments can successfully return -1. */
    errno = 0;
    int priority = increment ? nice(value) : getpriority(value, (id_t)who);
    return priority == -1 && errno ? os_failure(errno, zx_null()) : zx(priority);
  }
  if (zx_equal(op, "getloadavg")) {
    double samples[3];
    if (getloadavg(samples, 3) != 3) {
      py_throw("OSError", "Load averages are unobtainable");
    }
    return zx_list(samples[0], samples[1], samples[2]);
  }
  if (zx_equal(op, "sched_getparam") || zx_equal(op, "sched_setparam") ||
      zx_equal(op, "sched_setscheduler") || zx_equal(op, "sched_setaffinity")) {
    return os_scheduler_call(op, first, second, third);
  }
  if (zx_equal(op, "sched_getscheduler")) {
    return os_checked(sched_getscheduler(wait_integer(first)), 1);
  }
  if (zx_equal(op, "sched_getaffinity")) {
    return os_affinity(wait_integer(first));
  }
  if (zx_equal(op, "sched_rr_get_interval")) {
    struct timespec interval;
    if (sched_rr_get_interval(wait_integer(first), &interval) < 0) {
      return os_failure(errno, zx_null());
    }
    return zx(interval.tv_sec + interval.tv_nsec / 1e9);
  }
  if (zx_equal(op, "sched_yield")) {
    return os_checked(sched_yield(), 0);
  }
  if (zx_equal(op, "cpu_count")) {
    long count = sysconf(_SC_NPROCESSORS_ONLN);
    return count > 0 ? zx(count) : zx_null();
  }
  if (zx_equal(op, "ctermid")) {
    char name[L_ctermid];
    char *path = ctermid(name);
    return path && *path ? os_decode_path(path, strlen(path))
                         : os_failure(errno, zx_null());
  }
  if (zx_equal(op, "putenv") || zx_equal(op, "unsetenv")) {
    char *key = path_name(first);
    char *value = zx_equal(op, "putenv") ? path_name(second) : NULL;
    int result = value ? setenv(key, value, 1) : unsetenv(key);
    int code = errno;
    free(key);
    free(value);
    return result ? os_failure(code, zx_null()) : zx_null();
  }
  if (zx_equal(op, "sysconf")) {
    int key = wait_integer(first);
    if (key == _SC_SIGQUEUE_MAX) {
      struct rlimit limit;
      if (getrlimit(RLIMIT_SIGPENDING, &limit) < 0) {
        return os_failure(errno, zx_null());
      }
      return limit.rlim_cur == RLIM_INFINITY ? zx(-1)
                                             : os_unsigned_value(limit.rlim_cur);
    }
    if (key == _SC_AVPHYS_PAGES) {
      /* Linux counts free pages here, excluding buffer cache pages. */
      struct sysinfo info;
      long size = sysconf(_SC_PAGESIZE);
      if (size <= 0 || sysinfo(&info) < 0) {
        return os_failure(errno, zx_null());
      }
      return os_unsigned_value((uint64_t)info.freeram * info.mem_unit / size);
    }
    errno = 0;
    long result = sysconf(key);
    if (result == -1 && errno) {
      return os_failure(errno, zx_null());
    }
    return result < 0 ? zx(result) : os_unsigned_value((uint64_t)result);
  }
  if (zx_equal(op, "pathconf") && !zxv_is_number(first)) {
    return os_path_limit(first, -1, wait_integer(second));
  }
  if (zx_equal(op, "epoll_create")) {
    return os_checked(epoll_create1(EPOLL_CLOEXEC), 1);
  }
  if (zx_equal(op, "epoll_ctl")) {
    return os_epoll_control(first, second, third, fourth);
  }
  if (zx_equal(op, "epoll_wait")) {
    return os_epoll_events(first, second, third);
  }
  if (zx_equal(op, "select")) {
    return os_select(args);
  }
  if (zx_equal(op, "poll")) {
    return os_poll(first, second);
  }
  if (zx_equal(op, "open") || zx_equal(op, "access") || zx_equal(op, "truncate")) {
    return os_path_descriptor(op, args);
  }
  if (zx_equal(op, "mkfifo") || zx_equal(op, "mknod")) {
    int fifo = zx_equal(op, "mkfifo");
    mode_t mode = (mode_t)os_default_int(second, fifo ? 0666 : 0600);
    dev_t device =
        fifo || zx_equal(third, zx_undefined()) ? 0 : os_unsigned(third, 0, 1);
    Value dir = fifo ? third : fourth;
    int dirfd = py_absent(dir) ? AT_FDCWD : wait_integer(dir);
    char *name = path_name(first);
    int result =
        fifo ? mkfifoat(dirfd, name, mode) : mknodat(dirfd, name, mode, device);
    int code = errno;
    free(name);
    /* CPython reports node creation failures without a filename. */
    return result < 0 ? os_failure(code, zx_null()) : zx_null();
  }
  if (zx_equal(op, "pipe") || zx_equal(op, "pipe2")) {
    int pair[2];
    int flags = zx_equal(op, "pipe") ? O_CLOEXEC : wait_integer(first);
    if (pipe2(pair, flags)) {
      return os_failure(errno, zx_null());
    }
    return py_tuple_from_array(zx_list(pair[0], pair[1]));
  }
  if (zx_equal(op, "major") || zx_equal(op, "minor") || zx_equal(op, "makedev")) {
    return os_device(op, first, second);
  }
  if (zx_equal(op, "urandom") || zx_equal(op, "getrandom")) {
    return os_random(op, first, second);
  }
  if (zx_equal(op, "memfd_create")) {
    int flags = os_default_int(second, MFD_CLOEXEC);
    size_t length;
    char *name = os_encode_path(filename(first), &length);
    if (strlen(name) != length) {
      free(name);
      py_throw("ValueError", "embedded null byte");
    }
    int result = memfd_create(name, flags);
    int code = errno;
    free(name);
    return result < 0 ? os_failure(code, zx_null()) : zx(result);
  }
  if (zx_equal(op, "eventfd")) {
    unsigned initial = os_unsigned(first, 1, 0);
    return os_checked(eventfd(initial, os_default_int(second, EFD_CLOEXEC)), 1);
  }
  if (zx_equal(op, "get_terminal_size")) {
    int fd = os_default_int(first, STDOUT_FILENO);
    struct winsize size;
    if (fcntl(fd, F_GETFD) < 0 || tcgetwinsize(fd, &size) < 0) {
      return os_failure(errno, zx_null());
    }
    /* os.terminal_size is (columns, lines), opposite to termios. */
    return zx_list(size.ws_col, size.ws_row);
  }
  if (zx_equal(op, "openpty")) {
    return os_openpty();
  }
  if (zx_equal(op, "posix_openpt")) {
    return os_checked(posix_openpt(wait_integer(first) | O_CLOEXEC), 1);
  }
  int terminal = os_terminal_control(op);
  int sync = zx_equal(op, "fsync") || zx_equal(op, "fdatasync");
  int control = zx_equal(op, "fcntl") || zx_equal(op, "flock");
  int limit = zx_equal(op, "fpathconf") || zx_equal(op, "pathconf");
  if ((sync || control || limit || terminal) &&
      (!py_is_real(first) || (terminal && py_is_float(first))) &&
      !zx_equal(zxv_typeof(first), "bigint")) {
    if (py_absent(first) || py_absent(zx_get(first, "fileno"))) {
      py_throw("TypeError", "argument must be an int, or have a fileno() method.");
    }
    first = zx_method(first, "fileno");
    if (!py_is_real(first) || py_is_float(first)) {
      py_throw("TypeError", "fileno() returned a non-integer");
    }
  }
  int fd = wait_integer(first);
  if (zx_equal(op, "ttyname")) {
    char *name = ttyname(fd);
    return name ? os_decode_path(name, strlen(name)) : os_failure(errno, zx_null());
  }
  if (zx_equal(op, "tcgetpgrp")) {
    return os_checked(tcgetpgrp(fd), 1);
  }
  if (zx_equal(op, "socket") || zx_equal(op, "socketpair")) {
    int domain = fd, type = wait_integer(second) | SOCK_CLOEXEC;
    int protocol = wait_integer(third);
    if (zx_equal(op, "socket")) {
      return os_checked(socket(domain, type, protocol), 1);
    }
    int pair[2];
    if (socketpair(domain, type, protocol, pair)) {
      return os_failure(errno, zx_null());
    }
    return py_tuple_from_array(zx_list(pair[0], pair[1]));
  }
  if (zx_equal(op, "bind") || zx_equal(op, "connect")) {
    struct sockaddr_un address = {0};
    socklen_t length = os_unix_address(second, &address);
    struct sockaddr *addr = (struct sockaddr *)&address;
    return os_checked(
        zx_equal(op, "bind") ? bind(fd, addr, length) : connect(fd, addr, length), 0);
  }
  if (zx_equal(op, "listen")) {
    return os_checked(listen(fd, wait_integer(second)), 0);
  }
  if (zx_equal(op, "accept") || zx_equal(op, "getsockname") ||
      zx_equal(op, "getpeername")) {
    return os_socket_name(op, fd);
  }
  if (zx_equal(op, "getsockopt") || zx_equal(op, "setsockopt")) {
    int level = wait_integer(second), name = wait_integer(third), value;
    socklen_t size = sizeof value;
    if (zx_equal(op, "setsockopt")) {
      value = wait_integer(fourth);
      return os_checked(setsockopt(fd, level, name, &value, size), 0);
    }
    if (getsockopt(fd, level, name, &value, &size)) {
      return os_failure(errno, zx_null());
    }
    return zx(value);
  }
  if (zx_equal(op, "shutdown")) {
    return os_checked(shutdown(fd, wait_integer(second)), 0);
  }
  if (zx_equal(op, "timerfd_create")) {
    return os_checked(timerfd_create(fd, os_default_int(second, 0) | TFD_CLOEXEC), 1);
  }
  if (zx_equal(op, "timerfd_gettime_ns") || zx_equal(op, "timerfd_settime_ns")) {
    return os_timer(fd, zx_equal(op, "timerfd_settime_ns"), 1, second, third, fourth);
  }
  if (zx_equal(op, "timerfd_gettime") || zx_equal(op, "timerfd_settime")) {
    return os_timer(fd, zx_equal(op, "timerfd_settime"), 0, second, third, fourth);
  }
  if (zx_equal(op, "lockf")) {
    return os_checked(lockf64(fd, wait_integer(second), integer_arg(third)), 0);
  }
  if (zx_equal(op, "strerror")) {
    return os_message(fd);
  }
  if (zx_equal(op, "eventfd_read")) {
    eventfd_t value;
    if (eventfd_read(fd, &value)) {
      return os_failure(errno, zx_null());
    }
    return os_unsigned_value(value);
  }
  if (zx_equal(op, "eventfd_write")) {
    return os_checked(eventfd_write(fd, os_unsigned(second, 0, 0)), 0);
  }
  if (zx_equal(op, "close")) {
    return os_checked(close(fd), 0);
  }
  if (zx_equal(op, "closerange")) {
    int high = wait_integer(second);
    if (high > fd && high > 0) {
      close_range(fd < 0 ? 0 : fd, high - 1, 0);
    }
    return zx_null();
  }
  if (zx_equal(op, "read") || zx_equal(op, "write") || zx_equal(op, "pread") ||
      zx_equal(op, "pwrite") || zx_equal(op, "send") || zx_equal(op, "recv") ||
      zx_equal(op, "sendto") || zx_equal(op, "recvfrom")) {
    return os_transfer_bytes(op, fd, second, third, fourth);
  }
  if (zx_equal(op, "readv") || zx_equal(op, "writev") || zx_equal(op, "preadv") ||
      zx_equal(op, "pwritev")) {
    return os_vectors(op, fd, second, third, fourth);
  }
  if (zx_equal(op, "lseek")) {
    return os_checked(lseek(fd, integer_arg(second), wait_integer(third)), 1);
  }
  if (zx_equal(op, "dup")) {
    return os_checked(__c_duplicate(fd, 0, FD_CLOEXEC), 1);
  }
  if (zx_equal(op, "dup2")) {
    int to = wait_integer(second);
    int inherit = zx_equal(third, zx_undefined()) || zx_truth(third);
    return os_checked(inherit ? dup2(fd, to) : dup3(fd, to, O_CLOEXEC), 1);
  }
  if (zx_equal(op, "get_blocking") || zx_equal(op, "set_blocking")) {
    int flags = fcntl(fd, F_GETFL);
    if (flags < 0) {
      return os_failure(errno, zx_null());
    }
    if (zx_equal(op, "get_blocking")) {
      return zx_bool(!(flags & O_NONBLOCK));
    }
    return os_checked(
        fcntl(fd, F_SETFL, zx_truth(second) ? flags & ~O_NONBLOCK : flags | O_NONBLOCK),
        0);
  }
  if (zx_equal(op, "get_inheritable")) {
    int flags = fcntl(fd, F_GETFD);
    return flags < 0 ? os_failure(errno, zx_null()) : zx_bool(!(flags & FD_CLOEXEC));
  }
  if (zx_equal(op, "set_inheritable")) {
    return os_checked(fcntl(fd, F_SETFD, zx_truth(second) ? 0 : FD_CLOEXEC), 0);
  }
  if (zx_equal(op, "device_encoding")) {
    return isatty(fd) ? zx("UTF-8") : zx_null();
  }
  if (zx_equal(op, "isatty")) {
    return zx_bool(isatty(fd));
  }
  if (zx_equal(op, "fchmod")) {
    return os_checked(fchmod(fd, wait_integer(second)), 0);
  }
  if (zx_equal(op, "fchdir")) {
    return os_checked(fchdir(fd), 0);
  }
  if (zx_equal(op, "ftruncate")) {
    return os_checked(ftruncate(fd, integer_arg(second)), 0);
  }
  if (sync || control || limit || terminal) {
    if (fd < 0) {
      py_throw_val("ValueError",
                   zx_join("file descriptor cannot be a negative integer (",
                           py_digits(fd), ")"));
    }
    if (terminal) {
      return os_terminal_call(op, fd, second, third);
    }
    if (limit) {
      return os_path_limit(zx_null(), fd, wait_integer(second));
    }
    if (zx_equal(op, "flock")) {
      return os_checked(flock(fd, wait_integer(second)), 0);
    }
    if (zx_equal(op, "fcntl")) {
      int command = wait_integer(second);
      int result = fcntl(fd, command, (int)integer_arg(third));
      /* Linux sets O_LARGEFILE implicitly on disk files, but not on pipes
       * or anonymous kernel descriptors. */
      if (result >= 0 && command == F_GETFL && __c_get_fd(fd)->file) {
        result |= 0100000;
      }
      return os_checked(result, 1);
    }
    return os_checked(zx_equal(op, "fsync") ? fsync(fd) : fdatasync(fd), 0);
  }
  if (zx_equal(op, "posix_fadvise") || zx_equal(op, "posix_fallocate")) {
    long pos = integer_arg(second), length = integer_arg(third);
    int code = zx_equal(op, "posix_fadvise")
                   ? posix_fadvise(fd, pos, length, wait_integer(fourth))
                   : posix_fallocate(fd, pos, length);
    return code ? os_failure(code, zx_null()) : zx_null();
  }
  if (zx_equal(op, "copy_file_range") || zx_equal(op, "splice")) {
    long count = integer_arg(third);
    if (count < 0) {
      py_throw("ValueError", "negative value for 'count' not allowed");
    }
    off64_t from = py_absent(fourth) ? 0 : integer_arg(fourth);
    off64_t to = py_absent(fifth) ? 0 : integer_arg(fifth);
    if (zx_equal(op, "splice")) {
      Value given = zx_get(args, 5);
      unsigned flags = zx_equal(given, zx_undefined()) ? 0 : os_unsigned(given, 1, 0);
      return os_checked(splice(fd, py_absent(fourth) ? NULL : &from,
                               wait_integer(second), py_absent(fifth) ? NULL : &to,
                               count, flags),
                        1);
    }
    return os_checked(copy_file_range(fd, py_absent(fourth) ? NULL : &from,
                                      wait_integer(second),
                                      py_absent(fifth) ? NULL : &to, count, 0),
                      1);
  }
  if (zx_equal(op, "sendfile")) {
    long count = integer_arg(fourth);
    if (count < 0) {
      return os_failure(EINVAL, zx_null());
    }
    off64_t from = py_absent(third) ? 0 : integer_arg(third);
    return os_checked(
        sendfile64(fd, wait_integer(second), py_absent(third) ? NULL : &from, count),
        1);
  }
  py_throw("NotImplementedError", "unknown descriptor operation");
  return zx_null();
}
#endif
