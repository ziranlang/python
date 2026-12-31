#define _GNU_SOURCE 1
#include "py_common.h"
#include "py_case.h"
#include "os_encoding.h"
#include "../bytes/utf8.h"
#include <zx.h>
#include <sys/stat.h>
#include <pwd.h>
#include <grp.h>

static Value file_text(Value bytes);
static Value os_failure(int code, Value path);
static Value open_file(Value from_os, Value args);
static Value unsupported_type;

static Value unsupported(Value state, Value args) {
  Value type = zx_get(state, "type");
  Value error = zxv_call(zx_get(type, "__base__"), args);
  zx_set(error, "$type", type);
  zx_set(error, "kind", "UnsupportedOperation");
  return error;
}

/* Input is a line of UTF-8 bytes on the command-line host. Only the
 * terminating LF is removed. A final unterminated line is still a value. */
static Value input_line(Value unused, Value args) {
  (void)unused;
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 1 || !py_absent(kw)) {
    py_throw("TypeError", "input expects at most one positional argument");
  }
  if (n) {
    Value prompt = utf8_bytes(zx_text(zx_get(args, 0)));
    for (int i = 0; i < zx_length(prompt); i++) {
      if (putchar((int)byte_at(prompt, i)) == EOF) {
        py_throw("OSError", "error writing prompt");
      }
    }
    fflush(stdout);
  }
  Value bytes = zx_array();
  int c;
  size_t length = 0;
  /* An earlier end of input does not stop the next call from asking again. */
  clearerr(stdin);
  while ((c = getchar()) != EOF && c != '\n') {
    zx_set(bytes, length++, c);
  }
  if (c == EOF && !length) {
    py_throw("EOFError", "EOF when reading a line");
  }
  return file_text(bytes);
}

/* Keep FILE pointers inside the C adapter. Reopening the same path shares
 * contents, while each Python file object owns its cursor and lifetime. */
typedef struct PyFile {
  FILE *file;
  int binary, readable, writable, fd, backslash;
  double id;
  struct PyFile *next;
} PyFile;

static PyFile *files;
static double serial = 2;

static PyFile **lookup_file(Value self) {
  double id = zx_number(zx_get(self, "$handle"));
  PyFile **entry = &files;
  while (*entry && (*entry)->id != id) {
    entry = &(*entry)->next;
  }
  return entry;
}

static PyFile *require_file(Value self) {
  PyFile *entry = *lookup_file(self);
  if (!entry) {
    py_throw("ValueError", "I/O operation on closed file");
  }
  struct __c_description *description = __c_get_fd(entry->fd);
  if (!description ||
      (!entry->file->descriptor && description->file != entry->file->file)) {
    Value types = zxv_import("./exceptions.c", "types");
    zxv_throw(zx_call(zx_get(types, "OSError"), 9, "Bad file descriptor"));
  }
  if (!entry->file->descriptor && ftell(entry->file) != description->offset) {
    fseek(entry->file, description->offset, SEEK_SET);
  }
  return entry;
}

static void stream_position(PyFile *entry) {
  if (!entry->file->descriptor) {
    __c_slots[entry->fd].description->offset = ftell(entry->file);
  }
}

static void check_arity(Value args, int minimum, int maximum) {
  int count = zx_length(args);
  if (count < minimum || count > maximum) {
    py_throw("TypeError", "invalid file method argument count");
  }
}

static Value exit_file(Value self, Value args) {
  (void)args;
  PyFile **link = lookup_file(self);
  PyFile *entry = *link;
  if (entry) {
    *link = entry->next;
    zx_set(self, "closed", zx_bool(1));
    struct __c_description *d = __c_get_fd(entry->fd);
    int valid = d && (entry->file->descriptor || d->file == entry->file->file);
    if (valid && !entry->file->descriptor) {
      close(entry->fd);
    }
    int wrapped = entry->file->descriptor;
    int status = fclose(entry->file), code = errno;
    free(entry);
    if (!valid) {
      Value types = zxv_import("./exceptions.c", "types");
      zxv_throw(zx_call(zx_get(types, "OSError"), 9, "Bad file descriptor"));
    }
    if (status) {
      if (wrapped) {
        return os_failure(code, zx_null());
      }
      py_throw("OSError", "file close failed");
    }
  }
  return zx_null();
}

static Value close_file(Value self, Value args) {
  check_arity(args, 0, 0);
  return exit_file(self, args);
}

static Value readable_file(Value self, Value args) {
  check_arity(args, 0, 0);
  return zx_bool(require_file(self)->readable);
}

static Value writable_file(Value self, Value args) {
  check_arity(args, 0, 0);
  return zx_bool(require_file(self)->writable);
}

static Value seekable_file(Value self, Value args) {
  check_arity(args, 0, 0);
  PyFile *entry = require_file(self);
  return zx_bool(!entry->file->descriptor || ftell(entry->file) >= 0);
}

static Value enter_file(Value self, Value args) {
  check_arity(args, 0, 0);
  require_file(self);
  return self;
}

static Value flush_file(Value self, Value args) {
  check_arity(args, 0, 0);
  if (fflush(require_file(self)->file)) {
    return os_failure(errno, zx_null());
  }
  return zx_null();
}

static Value tell_file(Value self, Value args) {
  check_arity(args, 0, 0);
  long position = ftell(require_file(self)->file);
  return position < 0 ? os_failure(errno, zx_null()) : zx(position);
}

static long integer_arg(Value value) {
  if (!zxv_is_number(value) || zx_number(value) != floor(zx_number(value))) {
    py_throw("TypeError", "an integer is required");
  }
  if (fabs(zx_number(value)) > 2147483647) {
    py_throw("OverflowError", "offset too large");
  }
  return (long)zx_number(value);
}

/* Resize the open inode in place. Other handles and hard links must observe
 * the change even when the original path was renamed or unlinked. */
static Value truncate_file(Value self, Value args) {
  check_arity(args, 0, 1);
  PyFile *entry = require_file(self);
  if (!entry->writable) {
    zxv_throw(zx_call(unsupported_type, zx_truth(zx_get(self, "$raw"))
                                            ? "File not open for writing"
                                            : "truncate"));
  }
  Value size = zx_get(args, 0);
  long length = py_absent(size) ? ftell(entry->file) : integer_arg(size);
  if (length < 0) {
    py_throw("OSError", "[Errno 22] Invalid argument");
  }
  if (fflush(entry->file)) {
    return os_failure(errno, zx_null());
  }
  if (entry->file->descriptor) {
    if (ftruncate(entry->fd, length)) {
      return os_failure(errno, zx_null());
    }
  } else if (__c_resize_file(entry->file->file, length)) {
    py_throw("MemoryError", "cannot extend file");
  }
  return zx(length);
}

static Value seek_file(Value self, Value args) {
  check_arity(args, 1, 2);
  PyFile *entry = require_file(self);
  long offset = integer_arg(zx_get(args, 0));
  long origin = zx_length(args) > 1 ? integer_arg(zx_get(args, 1)) : 0;
  if (origin < 0 || origin > 2 || (!origin && offset < 0)) {
    py_throw("ValueError", "invalid seek");
  }
  if (!entry->binary && origin && offset) {
    py_throw("OSError", "nonzero relative seek on text stream");
  }
  if (entry->file->descriptor && ftell(entry->file) < 0 && errno == ESPIPE) {
    zxv_throw(zx_call(unsupported_type, "File or stream is not seekable."));
  }
  if (fseek(entry->file, offset, origin)) {
    py_throw("OSError", "file seek failed");
  }
  stream_position(entry);
  return zx(ftell(entry->file));
}

static Value decode_text(Value bytes, Value ignored) {
  (void)ignored;
  Value pending = zx_undefined();
  return read_utf8(bytes, 0, zx_length(bytes), &pending, 0, 1);
}

static Value file_text(Value bytes) {
  Value result = zxv_protect(zxv_bind(decode_text, bytes));
  if (!zx_truth(zx_get(result, 0))) {
    Value error = zx_get(result, 1);
    if (zx_equal(zx_get(error, "code"), "ERR_ENCODING_INVALID_ENCODED_DATA")) {
      py_throw("UnicodeDecodeError", "invalid UTF-8 sequence");
    }
    zxv_throw(error);
  }
  return zx_get(result, 1);
}

static Value read_data(Value self, Value args, int line, Value dest) {
  check_arity(args, 0, 1);
  PyFile *entry = require_file(self);
  if (!entry->readable) {
    zxv_throw(zx_call(unsupported_type, zx_truth(zx_get(self, "$raw"))
                                            ? "File not open for reading"
                                        : entry->binary ? "read"
                                                        : "not readable"));
  }
  if (entry->file->descriptor && entry->file->buffered && fflush(entry->file)) {
    return os_failure(errno, zx_null());
  }
  /* Another handle can extend a regular file after the last read hit EOF. */
  if (feof(entry->file) && !ferror(entry->file)) {
    clearerr(entry->file);
  }
  Value size = zx_get(args, 0);
  long limit = py_absent(size) ? -1 : integer_arg(size);
  int into = !py_absent(dest);
  Value bytes = into ? zx_get(dest, "$data") : zx_array();
  size_t start = into ? zx_number(zx_get(dest, "$start")) : 0;
  size_t count = 0;
  long units = 0;
  while (limit < 0 || units < limit) {
    int c = fgetc(entry->file);
    if (c == EOF) {
      break;
    }
    if (!entry->binary && c == '\r') {
      int next = fgetc(entry->file);
      if (next != '\n' && next != EOF) {
        ungetc(next, entry->file);
      }
      c = '\n';
    }
    zx_set(bytes, start + count++, c);
    if (!entry->binary && c >= 0xc0) {
      int remaining = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
      while (remaining--) {
        int next = fgetc(entry->file);
        if (next == EOF) {
          break;
        }
        zx_set(bytes, count++, next);
      }
    }
    units++;
    if (line && c == '\n') {
      break;
    }
  }
  if (ferror(entry->file)) {
    if (entry->file->descriptor) {
      int code = errno;
      clearerr(entry->file);
      if (code != EAGAIN) {
        return os_failure(code, zx_null());
      }
      /* Raw readline calls read(1) and requires bytes. Buffered readline
       * returns the available prefix, including an empty one. */
      if (line && zx_truth(zx_get(self, "$raw"))) {
        py_throw("OSError",
                 "read() should have returned a bytes object, not 'NoneType'");
      }
      if (!line && !count) {
        if (entry->binary) {
          return zx_null();
        }
        if (limit < 0) {
          py_throw("TypeError", "can't concat NoneType to bytes");
        }
      }
    } else {
      py_throw("OSError", "file read failed");
    }
  }
  stream_position(entry);
  if (into) {
    return zx(count);
  }
  return entry->binary ? zxv_new_bytes(bytes) : file_text(bytes);
}

static Value read_file(Value self, Value args) {
  return read_data(self, args, 0, zx_null());
}

static Value readall_file(Value self, Value args) {
  check_arity(args, 0, 0);
  return read_data(self, args, 0, zx_null());
}

static Value readinto_file(Value self, Value args) {
  check_arity(args, 1, 1);
  Value dest = zx_get(args, 0);
  py_check_readinto(dest, zx("readinto"), zx_truth(zx_get(self, "$raw")));
  return read_data(self, zx_list(zx_get(dest, "$count")), 0, dest);
}

static Value readline_file(Value self, Value args) {
  return read_data(self, args, 1, zx_null());
}

static Value next_file_line(Value self, Value args) {
  check_arity(args, 0, 0);
  Value line = readline_file(self, args);
  if (!zx_length(line)) {
    Value types = zxv_import("./exceptions.c", "types");
    zxv_throw(zxv_call(zx_get(types, "StopIteration"), zx_array()));
  }
  return line;
}

/* UTF-8 encodes every scalar value. Only isolated surrogates require an
 * escape. Keep the input character count separate from the encoded length. */
static Value escape_output(Value value, int *characters) {
  size_t length = (size_t)zx_length(value), used = 0;
  if (length > (SIZE_MAX - 1) / 6) {
    py_throw("OverflowError", "text is too long");
  }
  size_t capacity = length * 6;
  char *bytes = malloc(capacity + 1);
  if (!bytes) {
    py_throw("MemoryError", "cannot encode text");
  }
  for (size_t at = 0; at < length;) {
    unsigned point = py_string_point(value, &at);
    if (point >= 0xd800 && point <= 0xdfff) {
      snprintf(bytes + used, 7, "\\u%04x", point);
      used += 6;
    } else {
      zx_text_utf8_put(point, bytes, capacity, &used);
    }
    (*characters)++;
  }
  Value result = py_make_bytes((const uint8_t *)bytes, used);
  free(bytes);
  return result;
}

static Value write_file(Value self, Value args) {
  check_arity(args, 1, 1);
  PyFile *entry = require_file(self);
  if (!entry->writable) {
    zxv_throw(zx_call(unsupported_type, zx_truth(zx_get(self, "$raw"))
                                            ? "File not open for writing"
                                        : entry->binary ? "write"
                                                        : "not writable"));
  }
  Value value = zx_get(args, 0);
  if (entry->binary) {
    value = py_contiguous_bytes(value);
    if (!py_is_bytes(value)) {
      py_throw("TypeError", "a bytes-like object is required");
    }
  } else if (!zxv_is_string(value)) {
    py_throw("TypeError", "write requires a string");
  }
  int characters = 0;
  Value bytes = entry->binary      ? value
                : entry->backslash ? escape_output(value, &characters)
                                   : utf8_bytes(value);
  int written = 0;
  for (int i = 0; i < zx_length(bytes); i++) {
    int byte = (int)byte_at(bytes, i);
    if (fputc(byte, entry->file) == EOF) {
      if (entry->file->descriptor) {
        int code = errno;
        clearerr(entry->file);
        if (code == EAGAIN && zx_truth(zx_get(self, "$raw"))) {
          return written ? zx(written) : zx_null();
        }
        return os_failure(code, zx_null());
      }
      py_throw("OSError", "file write failed");
    }
    if (entry->binary || (byte & 0xc0) != 0x80) {
      written++;
    }
  }
  stream_position(entry);
  return zx(entry->backslash ? characters : written);
}

/* Keep metadata and stream operations in this translation unit. The portable
 * namespace has one device, one user (uid/gid 0), and one directory root. */
static Value stat_values(const struct stat *info) {
  Value result =
      zx_props("st_mode", info->st_mode, "st_dev", info->st_dev, "st_ino", info->st_ino,
               "st_nlink", info->st_nlink, "st_uid", 0, "st_gid", 0, "st_size",
               info->st_size, "st_atime", info->st_atime, "st_mtime", info->st_mtime,
               "st_ctime", info->st_ctime);
  zx_set(result, "accessed_ns", info->st_atim.tv_nsec);
  zx_set(result, "modified_ns", info->st_mtim.tv_nsec);
  return result;
}

static Value file_stat(__c_file *entry) {
  __c_file *f = __c_inode(entry);
  if (!f) {
    return zx_null();
  }
  struct stat info;
  __c_stat_file(f, &info);
  return stat_values(&info);
}

static Value filename(Value path) {
  if (py_is_bytes(path)) {
    return os_decode(path);
  }
  if (!zxv_is_string(path)) {
    path = zx_get(path, "_raw");
  }
  if (!zxv_is_string(path)) {
    py_throw("TypeError", "expected a path");
  }
  return path;
}

static char *checked_path_name(Value arg, const char *null_error) {
  size_t length;
  char *s = os_encode_path(filename(arg), &length);
  if (strlen(s) != length) {
    free(s);
    py_throw("ValueError", null_error);
  }
  return s;
}

static char *path_name(Value arg) {
  return checked_path_name(arg, "embedded null character");
}

static Value file_number(Value self, Value args) {
  check_arity(args, 0, 0);
  return zx(require_file(self)->fd);
}

#include "os_descriptors.h"
#include "os_walk.h"

static Value filesystem(Value ignored, Value args) {
  (void)ignored;
  Value op = zx_get(args, 0), arg = zx_get(args, 1), other = zx_get(args, 2);
  if (zx_equal(op, "fdopen")) {
    return open_file(zx_bool(1), arg);
  }
  if (zx_equal(op, "walk")) {
    return os_tree_iterator(arg);
  }
  if (zx_equal(op, "xattr")) {
    return os_xattr(arg, other);
  }
  if (zx_equal(op, "descriptor")) {
    return os_fd_call(arg, other);
  }
  if (zx_equal(op, "can_set_owner")) {
    /* Archive ownership is privileged. A host without an effective user
     * cannot authorize a change of owner. */
    return zx_bool(geteuid() == 0);
  }
  if (zx_equal(op, "owner_id")) {
    char *name = path_name(arg);
    Value id = zx_null();
    if (zx_truth(other)) {
      struct group *group = getgrnam(name);
      if (group) {
        id = zx(group->gr_gid);
      }
    } else {
      struct passwd *user = getpwnam(name);
      if (user) {
        id = zx(user->pw_uid);
      }
    }
    free(name);
    return id;
  }
  if (zx_equal(op, "umask")) {
    unsigned previous = __c_creation_mask;
    __c_creation_mask = (unsigned)(int)zx_number(arg) & 0777;
    return zx(previous);
  }
  if (zx_equal(op, "cwd")) {
    return os_decode_path(__c_cwd, strlen(__c_cwd));
  }
  if (zx_equal(op, "env") || zx_equal(op, "home")) {
    int home = zx_equal(op, "home");
    char *key = home ? py_strdup("HOME") : path_name(arg);
    char *v = getenv(key);
    if (!v && home) {
      v = "/";
    }
    free(key);
    return v ? os_decode_path(v, strlen(v)) : zx_null();
  }
  if (zx_equal(op, "statat")) {
    int fd = py_absent(other) ? AT_FDCWD : wait_integer(other);
    char joined[FILENAME_MAX], *path = path_name(arg);
    const char *name = __c_at_path(fd, path, joined);
    __c_file *file = name ? __c_find_path(name, zx_truth(zx_get(args, 3))) : NULL;
    int code = errno;
    free(path);
    return file ? file_stat(file) : os_failure(code, arg);
  }
  if (zx_equal(op, "utime")) {
    return os_update_times(arg, other);
  }
  if (zx_equal(op, "fstat")) {
    struct stat info;
    if (fstat(wait_integer(arg), &info)) {
      return os_failure(errno, zx_null());
    }
    return stat_values(&info);
  }
  char *path = path_name(arg);
  int real = zx_equal(op, "realpath"),
      allow = real && (!zx_truth(other) || zx_equal(other, "ALLOW_MISSING"));
  int follow =
      !(zx_equal(op, "lstat") || zx_equal(op, "readlink") || zx_equal(op, "unlink") ||
        zx_equal(op, "rmdir") || zx_equal(op, "lchmod") || zx_equal(op, "mkdir") ||
        zx_equal(op, "rename") || zx_equal(op, "symlink") || zx_equal(op, "hardlink"));
  char name[FILENAME_MAX];
  int status = __c_resolve_ex(path, name, follow, allow, 0);
  free(path);
  __c_file *entry = status ? NULL : __c_at(name), *f = __c_inode(entry);
  if (zx_equal(op, "stat") || zx_equal(op, "lstat")) {
    return file_stat(f);
  }
  if (status == -2) {
    py_throw("OSError", "too many levels of symbolic links");
  }
  if (status) {
    py_throw("FileNotFoundError", "parent directory not found");
  }
  if (real) {
    if (!allow && !f) {
      py_throw("FileNotFoundError", "file does not exist");
    }
    return os_decode_path(name, strlen(name));
  }
  if (zx_equal(op, "symlink") || zx_equal(op, "hardlink") || zx_equal(op, "rename")) {
    int move = zx_equal(op, "rename");
    if (!move && entry) {
      py_throw("FileExistsError", "file already exists");
    }
    if (move && !entry) {
      py_throw("FileNotFoundError", "source not found");
    }
    char *dest = path_name(other);
    int error =
        move ? rename(name, dest) : __c_link(dest, name, zx_equal(op, "symlink"));
    free(dest);
    if (error) {
      py_throw("OSError", "could not create link or rename path");
    }
    return zx_null();
  }
  if (zx_equal(op, "mkdir") || zx_equal(op, "touch")) {
    int dir = zx_equal(op, "mkdir");
    if (f && (!zx_truth(zx_get(args, 3)) || (dir && !f->directory))) {
      py_throw("FileExistsError", "file already exists");
    }
    if (!f) {
      f = __c_create(name, dir);
      if (!f) {
        py_throw("OSError", "cannot create file");
      }
      f->mode = (dir ? 0040000 : 0100000) |
                ((unsigned)zx_number(other) & 0777 & ~__c_creation_mask);
    } else if (!dir) {
      f->accessed = f->modified = f->changed = __c_file_time();
    }
    return zx_null();
  }
  if (!f) {
    py_throw("FileNotFoundError", "file does not exist");
  }
  if (zx_equal(op, "chdir")) {
    if (!f->directory) {
      py_throw("NotADirectoryError", "not a directory");
    }
    if (__c_chdir(name)) {
      py_throw("OSError", "cannot change directory");
    }
    return zx_null();
  }
  if (zx_equal(op, "readlink")) {
    if (!entry->symlink) {
      py_throw("OSError", "not a symbolic link");
    }
    return os_decode_path(entry->symlink, strlen(entry->symlink));
  }
  if (zx_equal(op, "chmod") || zx_equal(op, "lchmod")) {
    if (entry->symlink) {
      py_throw("NotImplementedError", "cannot change symlink permissions");
    }
    f->mode = (f->mode & 0170000) | ((unsigned)zx_number(other) & 07777);
    f->changed = __c_file_time();
    return zx_null();
  }
  if (zx_equal(op, "unlink") || zx_equal(op, "rmdir")) {
    if (zx_equal(op, "rmdir") && !f->directory) {
      py_throw("NotADirectoryError", "not a directory");
    }
    if (zx_equal(op, "unlink") && f->directory) {
      py_throw("IsADirectoryError", "is a directory");
    }
    if (remove(name)) {
      py_throw("OSError", "cannot remove directory entry");
    }
    return zx_null();
  }
  if (zx_equal(op, "listdir")) {
    if (!f->directory) {
      py_throw("NotADirectoryError", "not a directory");
    }
    return os_directory_names(name);
  }
  py_throw("ValueError", "unknown filesystem operation");
}

static FILE *open_path(Value path, int op, int update, const char *flags) {
  size_t length;
  char *name = os_encode_path(path, &length);
  if (strlen(name) != length) {
    free(name);
    py_throw("ValueError", "embedded null character");
  }
  if (op == 'x') {
    FILE *prior = fopen(name, "rb");
    if (prior) {
      fclose(prior);
      free(name);
      py_throw("FileExistsError", "file already exists");
    }
  }
  FILE *file = fopen(name, flags);
  free(name);
  if (!file) {
    py_throw("FileNotFoundError", "file or directory not found");
  }
  /* Python append/update starts at EOF even when reading is enabled. */
  if (op == 'a' && update && fseek(file, 0, SEEK_END)) {
    fclose(file);
    py_throw("OSError", "file seek failed");
  }
  return file;
}

/* Python wraps the supplied descriptor without reopening or truncating its
 * inode. Append mode seeks once but does not set O_APPEND on other users.
 * The shared C stream hooks own cursor updates for files and pipe endpoints. */
static FILE *wrap_descriptor(int fd, int op, int update, int closefd, int buffering) {
  if (fd < 0) {
    py_throw("ValueError", "negative file descriptor");
  }
  struct __c_description *d = __c_get_fd(fd);
  if (!d || (d->file && d->file->directory)) {
    os_failure(d ? EISDIR : EBADF, d ? zx(fd) : zx_null());
  }
  if (update && buffering && !d->file) {
    if (closefd) {
      close(fd);
    }
    zxv_throw(zx_call(unsupported_type, "File or stream is not seekable."));
  }
  FILE *file = calloc(1, sizeof *file);
  if (!file ||
      (buffering && setvbuf(file, NULL, _IOFBF, buffering > 1 ? buffering : BUFSIZ))) {
    free(file);
    py_throw("MemoryError", "cannot allocate file object");
  }
  file->readable = update || op == 'r';
  file->writable = update || op != 'r';
  __c_stream_bind(file, fd);
  if (!closefd) {
    file->close_stream = NULL;
  }
  if (op == 'a' && d->file) {
    fseek(file, 0, SEEK_END);
  }
  return file;
}

static Value open_file(Value from_os, Value args) {
  Value kw;
  size_t count = py_split_args(args, &kw);
  const char *names[] = {zx_truth(from_os) ? "fd" : "file",
                         "mode",
                         "buffering",
                         "encoding",
                         "errors",
                         "newline",
                         "closefd"};
  if (count > 7) {
    py_throw("TypeError", "too many positional arguments");
  }
  py_validate_keywords(kw, count, names, 7);
  Value input = py_require_arg(args, count, 0, kw, names[0]);
  int wrapped = (py_is_real(input) && !py_is_float(input)) ||
                zx_equal(zxv_typeof(input), "bigint");
  if (zx_truth(from_os) && !wrapped) {
    py_throw_val("TypeError", zx_join("invalid fd type (<class '", py_type_name(input),
                                      "'>, expected integer)"));
  }
  int fd = wrapped ? wait_integer(input) : -1;
  Value path = wrapped ? input : filename(input);
  Value mode = py_arg(args, count, 1, kw, "mode", zx("r"));
  Value encoding = py_arg(args, count, 3, kw, "encoding", zx_null());
  Value errors = py_arg(args, count, 4, kw, "errors", zx_null());
  int closefd = py_truth(py_arg(args, count, 6, kw, "closefd", zx_bool(1)));
  int buffering = wait_integer(py_arg(args, count, 2, kw, "buffering", zx(-1)));
  if (!zxv_is_string(mode)) {
    py_throw("TypeError", "expected a string mode");
  }
  if (!wrapped && !closefd) {
    py_throw("ValueError", "Cannot use closefd=False with file name");
  }
  if ((!wrapped && buffering != -1 && buffering != 0) ||
      !py_absent(py_arg(args, count, 5, kw, "newline", zx_null()))) {
    py_throw("NotImplementedError", "unsupported file buffering or newline option");
  }
  int op = 0, binary = 0, text_mode = 0, update = 0;
  for (int i = 0; i < zx_length(mode); i++) {
    int c = (int)zx_char_code(mode, i);
    if ((c == 'r' || c == 'w' || c == 'a' || c == 'x') && !op) {
      op = c;
    } else if (c == 'b' && !binary) {
      binary = 1;
    } else if (c == 't' && !text_mode) {
      text_mode = 1;
    } else if (c == '+' && !update) {
      update = 1;
    } else {
      py_throw("ValueError", "invalid mode");
    }
  }
  if (!op || (binary && text_mode)) {
    py_throw("ValueError", "invalid mode");
  }
  if (!py_absent(encoding)) {
    if (binary) {
      py_throw("ValueError", "binary mode doesn't take an encoding argument");
    }
    if (!zxv_is_string(encoding)) {
      py_throw("TypeError", "encoding must be a string");
    }
    Value name = py_lower(encoding);
    if (!zx_equal(name, "utf-8") && !zx_equal(name, "utf8") &&
        !zx_equal(name, "utf_8")) {
      py_throw("LookupError", "only UTF-8 files are supported");
    }
  }
  if (!py_absent(errors)) {
    if (binary) {
      py_throw("ValueError", "binary mode doesn't take an errors argument");
    }
    if (!zxv_is_string(errors)) {
      py_throw("TypeError", "errors must be a string");
    }
    if (!zx_equal(errors, "backslashreplace") || op == 'r' || update) {
      py_throw("NotImplementedError", "unsupported file error handler or mode");
    }
  }
  if (!binary && !buffering) {
    py_throw("ValueError", "can't have unbuffered text I/O");
  }
  char flags[4] = {op == 'x' ? 'w' : op, 'b', update ? '+' : 0, 0};
  FILE *file = wrapped ? wrap_descriptor(fd, op, update, closefd, buffering)
                       : open_path(path, op, update, flags);
  if (binary) {
    /* TextIOWrapper preserves the original mode. Buffered binary files
     * expose the raw stream's canonical mode after truncation. */
    flags[0] = op == 'w' && update ? 'r' : op;
    mode = zxv_string(flags);
  }
  PyFile *entry = malloc(sizeof(PyFile));
  if (!entry) {
    fclose(file);
    py_throw("MemoryError", "cannot allocate file object");
  }
  if (!wrapped) {
    /* A stream and its public descriptor hold separate references to the same
     * inode. Duplicates retain the description and its offset after fclose. */
    fd = __c_free_fd(0);
    struct __c_description *description =
        fd < 0 ? NULL : calloc(1, sizeof *description);
    if (!description) {
      free(entry);
      fclose(file);
      return os_failure(fd < 0 ? EMFILE : ENOMEM, input);
    }
    description->file = file->file;
    description->file->handles++;
    description->flags = (update      ? O_RDWR
                          : op == 'r' ? O_RDONLY
                                      : O_WRONLY) |
                         (op == 'a' ? O_APPEND : 0);
    description->references = 1;
    description->offset = ftell(file);
    __c_slots[fd].description = description;
    __c_slots[fd].flags = FD_CLOEXEC;
    if (!buffering) {
      /* Raw streams share the descriptor offset even after os.read/lseek. */
      __c_stream_bind(file, fd);
      if (op == 'a') {
        fseek(file, 0, SEEK_END);
      }
    }
  }
  entry->fd = fd;
  entry->next = files;
  files = entry;
  entry->id = ++serial;
  entry->file = file;
  entry->binary = binary;
  entry->backslash = !py_absent(errors);
  entry->readable = update || op == 'r';
  entry->writable = update || op != 'r';
  Value self = zx_props("$handle", entry->id, "name", py_is_bytes(input) ? input : path,
                        "mode", mode, "closed", zx_bool(0));
  if (!binary) {
    zx_set(self, "errors", entry->backslash ? errors : zx("strict"));
  }
  if (!buffering) {
    zx_set(self, "$raw", zx_bool(1));
    zx_set(self, "readall", zxv_bind(readall_file, self));
    zx_set(self, "closefd", zx_bool(closefd));
  }
  zx_set(self, "fileno", zxv_bind(file_number, self));
  zx_set(self, "readable", zxv_bind(readable_file, self));
  zx_set(self, "writable", zxv_bind(writable_file, self));
  zx_set(self, "seekable", zxv_bind(seekable_file, self));
  zx_set(self, "read", zxv_bind(read_file, self));
  if (binary) {
    zx_set(self, "readinto", zxv_bind(readinto_file, self));
  }
  zx_set(self, "readline", zxv_bind(readline_file, self));
  zx_set(self, "write", zxv_bind(write_file, self));
  zx_set(self, "seek", zxv_bind(seek_file, self));
  zx_set(self, "tell", zxv_bind(tell_file, self));
  zx_set(self, "truncate", zxv_bind(truncate_file, self));
  zx_set(self, "flush", zxv_bind(flush_file, self));
  zx_set(self, "close", zxv_bind(close_file, self));
  zx_set(self, "__iter__", zxv_bind(enter_file, self));
  zx_set(self, "__next__", zxv_bind(next_file_line, self));
  zx_set(self, "__enter__", zxv_bind(enter_file, self));
  zx_set(self, "__exit__", zxv_bind(exit_file, self));
  return self;
}

static void zx_module_init(void) {
  Value types = zxv_import("./exceptions.c", "types");
  Value state = zx_object();
  unsupported_type = zxv_bind(unsupported, state);
  Value error = unsupported_type;
  zx_set(state, "type", error);
  zx_set(error, "kind", "UnsupportedOperation");
  zx_set(error, "__name__", "UnsupportedOperation");
  zx_set(error, "__module__", "io");
  zx_set(error, "__base__", zx_get(types, "OSError"));
  zx_set(error, "__bases__",
         py_tuple_from_array(
             zx_list(zx_get(types, "OSError"), zx_get(types, "ValueError"))));
  zxv_export("_UnsupportedOperation", error);
  zxv_export("_filesystem", zxv_bind(filesystem, zx_null()));
  zxv_export("input", zxv_bind(input_line, zx_null()));
  zxv_export("open", zxv_bind(open_file, zx_null()));
}
