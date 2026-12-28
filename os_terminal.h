#ifndef ZIRAN_PY_OS_TERMINAL_H
#define ZIRAN_PY_OS_TERMINAL_H

#include <pty.h>

static Value os_openpty(void) {
  int master, slave;
  if (openpty(&master, &slave, NULL, NULL, NULL) < 0) {
    return os_failure(errno, zx_null());
  }
  if (fcntl(master, F_SETFD, FD_CLOEXEC) < 0 || fcntl(slave, F_SETFD, FD_CLOEXEC) < 0) {
    int error = errno;
    close(master);
    close(slave);
    return os_failure(error, zx_null());
  }
  return py_tuple_from_array(zx_list(master, slave));
}

static int os_terminal_control(Value op) {
  return zx_equal(op, "grantpt") || zx_equal(op, "unlockpt") ||
         zx_equal(op, "ptsname") || zx_equal(op, "tcgetattr") ||
         zx_equal(op, "tcsetattr") || zx_equal(op, "tcgetwinsize") ||
         zx_equal(op, "tcsetwinsize") || zx_equal(op, "tcdrain") ||
         zx_equal(op, "tcflush") || zx_equal(op, "tcflow") ||
         zx_equal(op, "tcsendbreak");
}

/* Linux carries 19 control bytes. CPython exposes glibc's wider array. */
#define PY_NCCS 32

static Value os_tcgetattr(int fd) {
  struct termios t;
  if (tcgetattr(fd, &t) < 0) {
    return os_failure(errno, zx_null());
  }
  Value cc = zx_array();
  for (int i = 0; i < PY_NCCS; i++) {
    uint8_t c = i < NCCS ? t.c_cc[i] : 0;
    int number = !(t.c_lflag & ICANON) && (i == VMIN || i == VTIME);
    zxv_append(cc, number ? zx(c) : py_make_bytes(&c, 1));
  }
  return zx_list(os_unsigned_value(t.c_iflag), os_unsigned_value(t.c_oflag),
                 os_unsigned_value(t.c_cflag), os_unsigned_value(t.c_lflag),
                 cfgetispeed(&t), cfgetospeed(&t), cc);
}

static Value os_tcsetattr(int fd, int when, Value attrs) {
  /* Preserve the line discipline, which isn't part of the Python list. */
  struct termios t;
  if (tcgetattr(fd, &t) < 0) {
    return os_failure(errno, zx_null());
  }
  t.c_iflag = integer_arg(zx_get(attrs, 0));
  t.c_oflag = integer_arg(zx_get(attrs, 1));
  t.c_cflag = integer_arg(zx_get(attrs, 2));
  t.c_lflag = integer_arg(zx_get(attrs, 3));
  if (cfsetispeed(&t, wait_integer(zx_get(attrs, 4))) < 0 ||
      cfsetospeed(&t, wait_integer(zx_get(attrs, 5))) < 0) {
    return os_failure(errno, zx_null());
  }
  Value cc = zx_get(attrs, 6);
  for (int i = 0; i < PY_NCCS; i++) {
    Value item = zx_get(cc, i);
    size_t n;
    unsigned char *bytes = py_is_bytes(item) ? py_bytes_data(item, &n) : NULL;
    int c;
    if (bytes && n == 1) {
      c = bytes[0];
    } else if (py_is_real(item) && !py_is_float(item)) {
      c = integer_arg(item);
    } else {
      py_throw("TypeError",
               "tcsetattr: elements of attributes must be characters or integers");
      return zx_null();
    }
    if (i < NCCS) {
      t.c_cc[i] = c;
    }
  }
  return os_checked(tcsetattr(fd, when, &t), 0);
}

static Value os_terminal_call(Value op, int fd, Value second, Value third) {
  if (fcntl(fd, F_GETFD) < 0) {
    return os_failure(errno, zx_null());
  }
  if (zx_equal(op, "grantpt") || zx_equal(op, "unlockpt") || zx_equal(op, "ptsname")) {
    char *peer = ptsname(fd);
    if (zx_equal(op, "ptsname")) {
      return peer ? os_decode_path(peer, strlen(peer)) : os_failure(errno, zx_null());
    }
    if (!peer) {
      return os_failure(errno == ENOTTY ? EINVAL : errno, zx_null());
    }
    return os_checked(zx_equal(op, "grantpt") ? grantpt(fd) : unlockpt(fd), 0);
  }
  if (zx_equal(op, "tcgetattr")) {
    return os_tcgetattr(fd);
  }
  if (zx_equal(op, "tcsetattr")) {
    return os_tcsetattr(fd, wait_integer(second), third);
  }
  if (zx_equal(op, "tcgetwinsize") || zx_equal(op, "tcsetwinsize")) {
    struct winsize size;
    if (tcgetwinsize(fd, &size) < 0) {
      return os_failure(errno, zx_null());
    }
    if (zx_equal(op, "tcgetwinsize")) {
      return py_tuple_from_array(zx_list(size.ws_row, size.ws_col));
    }
    long rows = integer_arg(zx_get(second, 0)), cols = integer_arg(zx_get(second, 1));
    if (rows < 0 || rows > 65535 || cols < 0 || cols > 65535) {
      py_throw("OverflowError", "winsize value(s) out of range.");
    }
    size.ws_row = rows;
    size.ws_col = cols;
    return os_checked(tcsetwinsize(fd, &size), 0);
  }
  if (zx_equal(op, "tcdrain")) {
    return os_checked(tcdrain(fd), 0);
  }
  int arg = wait_integer(second);
  if (zx_equal(op, "tcflush")) {
    return os_checked(tcflush(fd, arg), 0);
  }
  if (zx_equal(op, "tcflow")) {
    return os_checked(tcflow(fd, arg), 0);
  }
  return os_checked(tcsendbreak(fd, arg), 0);
}
#endif
