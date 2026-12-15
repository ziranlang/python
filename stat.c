#include "py_common.h"
#include <zx.h>

static Value mode_bits(Value selector, Value args) {
  Value arg = zx_get(args, 0);
  double value = zx_number(arg);
  if (zx_length(args) != 1 || !zxv_is_number(arg) || value != floor(value) ||
      fabs(value) > 4294967295.0) {
    py_throw("TypeError", "expected a file mode integer");
  }
  int mode = (int)((long long)value & 0xffff);
  int kind = mode & 0xf000;
  int op = (int)zx_number(selector);
  if (op == -1) {
    return zx(kind);
  }
  if (op == -2) {
    return zx(mode & 0xfff);
  }
  if (op >= 0) {
    return zx_bool(op != 0 && kind == op);
  }
  char text[11] = "?---------";
  text[0] = "?pc?d?b?-?l?s???"[kind >> 12];
  for (int i = 0; i < 9; i++) {
    if (mode & (256 >> i)) {
      text[i + 1] = "rwx"[i % 3];
    }
  }
  for (int i = 0; i < 3; i++) {
    int slot = 3 * (i + 1);
    if (mode & (2048 >> i)) {
      text[slot] = text[slot] == 'x' ? "sst"[i] : "SST"[i];
    }
  }
  return zxv_string(text);
}

static void zx_module_init(void) {
  zxv_export("filemode", zxv_bind(mode_bits, zx(-3)), "(mode: number) => string");
  zxv_export("S_ENFMT", zx(1024), "number");
  zxv_export("S_IEXEC", zx(64), "number");
  zxv_export("S_IFBLK", zx(24576), "number");
  zxv_export("S_IFCHR", zx(8192), "number");
  zxv_export("S_IFDIR", zx(16384), "number");
  zxv_export("S_IFDOOR", zx(0), "number");
  zxv_export("S_IFIFO", zx(4096), "number");
  zxv_export("S_IFLNK", zx(40960), "number");
  zxv_export("S_IFMT", zxv_bind(mode_bits, zx(-1)), "(mode: number) => number");
  zxv_export("S_IFPORT", zx(0), "number");
  zxv_export("S_IFREG", zx(32768), "number");
  zxv_export("S_IFSOCK", zx(49152), "number");
  zxv_export("S_IFWHT", zx(0), "number");
  zxv_export("S_IMODE", zxv_bind(mode_bits, zx(-2)), "(mode: number) => number");
  zxv_export("S_IREAD", zx(256), "number");
  zxv_export("S_IRGRP", zx(32), "number");
  zxv_export("S_IROTH", zx(4), "number");
  zxv_export("S_IRUSR", zx(256), "number");
  zxv_export("S_IRWXG", zx(56), "number");
  zxv_export("S_IRWXO", zx(7), "number");
  zxv_export("S_IRWXU", zx(448), "number");
  zxv_export("S_ISBLK", zxv_bind(mode_bits, zx(24576)), "(mode: number) => boolean");
  zxv_export("S_ISCHR", zxv_bind(mode_bits, zx(8192)), "(mode: number) => boolean");
  zxv_export("S_ISDIR", zxv_bind(mode_bits, zx(16384)), "(mode: number) => boolean");
  zxv_export("S_ISDOOR", zxv_bind(mode_bits, zx(0)), "(mode: number) => boolean");
  zxv_export("S_ISFIFO", zxv_bind(mode_bits, zx(0)), "(mode: number) => boolean");
  zxv_export("S_ISGID", zx(1024), "number");
  zxv_export("S_ISLNK", zxv_bind(mode_bits, zx(40960)), "(mode: number) => boolean");
  zxv_export("S_ISPORT", zxv_bind(mode_bits, zx(0)), "(mode: number) => boolean");
  zxv_export("S_ISREG", zxv_bind(mode_bits, zx(32768)), "(mode: number) => boolean");
  zxv_export("S_ISSOCK", zxv_bind(mode_bits, zx(49152)), "(mode: number) => boolean");
  zxv_export("S_ISUID", zx(2048), "number");
  zxv_export("S_ISVTX", zx(512), "number");
  zxv_export("S_ISWHT", zxv_bind(mode_bits, zx(0)), "(mode: number) => boolean");
  zxv_export("S_IWGRP", zx(16), "number");
  zxv_export("S_IWOTH", zx(2), "number");
  zxv_export("S_IWRITE", zx(128), "number");
  zxv_export("S_IWUSR", zx(128), "number");
  zxv_export("S_IXGRP", zx(8), "number");
  zxv_export("S_IXOTH", zx(1), "number");
  zxv_export("S_IXUSR", zx(64), "number");
}
