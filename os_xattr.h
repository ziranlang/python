#ifndef ZIRAN_PY_OS_XATTR_H
#define ZIRAN_PY_OS_XATTR_H
#include <sys/xattr.h>

/* Follow the inode across hard links and unlink. The image file table owns
 * all attributes. Only the Python boundary converts names and byte buffers. */
static Value os_xattr(Value op, Value args) {
  int list = zx_equal(op, "listxattr"), set = zx_equal(op, "setxattr");
  int remove = zx_equal(op, "removexattr");
  Value source = zx_get(args, 0);
  Value follow = zx_get(args, list ? 1 : set ? 4 : 2);
  int target = zx_equal(follow, zx_undefined()) || py_truth(follow);
  int descriptor = zxv_is_number(source);
  if (descriptor && !target) {
    py_throw_val("ValueError",
                 zx_join(op, ": cannot use fd and follow_symlinks together"));
  }
  int fd = descriptor ? wait_integer(source) : -1;
  int flags = set ? os_default_int(zx_get(args, 3), 0) : 0;
  Value data = set ? py_contiguous_bytes(zx_get(args, 2)) : zx_null();
  if (set && !py_is_bytes(data)) {
    py_throw("TypeError", "a bytes-like object is required");
  }
  if (descriptor && fd < 0) {
    return os_failure(EFAULT, source);
  }
  __c_file *file;
  if (descriptor) {
    file = __c_xattr_file(fd);
  } else {
    char *path = path_name(source);
    file = __c_find_path(path, target);
    free(path);
  }
  if (!file) {
    return os_failure(errno, source);
  }
  char *name = list ? NULL : path_name(zx_get(args, 1));
  if (set || remove) {
    size_t length = 0;
    unsigned char *bytes = set ? py_bytes_data(data, &length) : NULL;
    int status = set ? __c_xattr_set(file, name, bytes, length, flags)
                     : __c_xattr_remove(file, name);
    int code = errno;
    free(name);
    free(bytes);
    return status ? os_failure(code, source) : zx_null();
  }
  ssize_t n = list ? __c_xattr_list(file, NULL, 0) : __c_xattr_get(file, name, NULL, 0);
  int code = errno;
  if (n < 0) {
    free(name);
    return os_failure(code, source);
  }
  char *buffer = malloc(n ? n : 1);
  if (!buffer) {
    free(name);
    py_throw("MemoryError", "cannot allocate attribute buffer");
  }
  n = list ? __c_xattr_list(file, buffer, n) : __c_xattr_get(file, name, buffer, n);
  code = errno;
  free(name);
  if (n < 0) {
    free(buffer);
    return os_failure(code, source);
  }
  Value result;
  if (list) {
    result = zx_array();
    for (size_t i = 0; i < (size_t)n;) {
      size_t length = strlen(buffer + i);
      zxv_append(result, os_decode_path(buffer + i, length));
      i += length + 1;
    }
  } else {
    result = py_make_bytes((const unsigned char *)buffer, n);
  }
  free(buffer);
  return result;
}
#endif
