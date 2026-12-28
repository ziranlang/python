#ifndef ZIRAN_PY_OS_FILES_H
#define ZIRAN_PY_OS_FILES_H

#include "os_posix.h"
#include "os_encoding.h"
#include "py_equal.h"
#include <sched.h>
#include <unistd.h>

/* Use the same file table as open() and pathlib. Only the Python boundary
 * distinguishes byte paths from text paths and resolves __fspath__. */
#define OS_FS zxv_import("./builtin_io.c", "_filesystem")

typedef struct {
  const char *name;
  int key;
  int selector;
  long limit;
} OsSelector;

static Value os_config_names(const OsSelector *entries, size_t count) {
  Value result = zxv_new_map(zx_array());
  for (size_t i = 0; i < count; i++) {
    zx_method(result, "set", entries[i].name, entries[i].key);
  }
  return result;
}

static Value os_raise_errno(int code) {
  Value message = zx_call(OS_FS, "descriptor", "strerror", zx_list(code));
  Value types = zxv_import("./exceptions.c", "types");
  zxv_throw(zx_call(zx_get(types, "OSError"), code, message));
  return zx_null();
}

static Value os_priority(Value op, Value args) {
  int policy = wait_integer(os_argument(op, "policy", args));
  int limit = zx_equal(op, "sched_get_priority_min") ? sched_get_priority_min(policy)
                                                     : sched_get_priority_max(policy);
  return limit < 0 ? os_raise_errno(errno) : zx(limit);
}

static Value os_filename(Value value) {
  return path_value(zx_null(), zx_list(value));
}

/* The frontend supplies the Python struct-sequence constructor. */
static Value os_record_factory, os_terminal_record, os_scheduler_record,
    os_volume_record, os_times_record, os_uname_record;

static Value os_stat_records(Value unused, Value args) {
  (void)unused;
  os_record_factory = zx_get(args, 0);
  os_terminal_record = zx_get(args, 1);
  os_scheduler_record = zx_get(args, 2);
  os_volume_record = zx_get(args, 3);
  os_times_record = zx_get(args, 4);
  os_uname_record = zx_get(args, 5);
  return zx_null();
}

typedef struct {
  const char *name;
  int required, positional, named;
  const char *keys[6];
} OsSignature;

static Value os_fdopen(Value op, Value args) {
  return zx_call(OS_FS, op, args);
}

/* These are Python functions, with Python's keyword and arity diagnostics. */
static Value os_env_arguments(Value op, Value args, Value *missing) {
  const char *first = missing ? "key" : "env";
  size_t count = missing ? 2 : 1;
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (!py_absent(kw)) {
    Value names = zxv_keys(kw);
    for (int i = 0; i < zx_length(names); i++) {
      Value key = zx_get(names, i);
      if (!zx_equal(key, first) && !(missing && zx_equal(key, "default"))) {
        py_throw_val("TypeError",
                     zx_join(op, "() got an unexpected keyword argument '", key, "'"));
      }
      if (n > (zx_equal(key, first) ? 0 : 1)) {
        py_throw_val("TypeError",
                     zx_join(op, "() got multiple values for argument '", key, "'"));
      }
    }
  }
  if (n > count) {
    py_throw_val("TypeError",
                 zx_join(op, "() takes from ", missing ? "1 to 2" : "0 to 1",
                         " positional arguments but ", py_digits(n), " were given"));
  }
  Value value = py_arg(args, n, 0, kw, first, zx_undefined());
  if (missing) {
    if (zx_equal(value, zx_undefined())) {
      py_throw_val("TypeError",
                   zx_join(op, "() missing 1 required positional argument: 'key'"));
    }
    *missing = py_arg(args, n, 1, kw, "default", zx_null());
  }
  return value;
}

/* Direct putenv/unsetenv calls bypass Python's mapping. Preserve each key
 * before its first mutation, including a previously absent value. */
static Value os_environment_snapshot;
static int os_environment_attached;

/* When _Environ is linked, both views own one complete snapshot from the
 * process provider. An absent key then means deleted or never inherited. */
static Value os_attach_environment(Value unused, Value args) {
  (void)unused;
  os_environment_snapshot = zx_get(args, 0);
  os_environment_attached = 1;
  return zx_null();
}

static Value os_environment_entry(Value key) {
  Value saved = zx_method(os_environment_snapshot, "get", key);
  return !os_environment_attached && zx_equal(saved, zx_undefined())
             ? zx_call(OS_FS, "env", key)
             : saved;
}

static Value os_env_operand(Value arg) {
  Value value = os_filename(arg);
  if (py_is_bytes(value) && !zx_equal(py_type_name(value), "bytes")) {
    py_throw_val("TypeError", zx_join("expected str, bytes or os.PathLike object, not ",
                                      py_type_name(value)));
  }
  Value text = os_decode(os_encode(value));
  for (int i = 0; i < zx_length(text); i++) {
    if (!zx_char_code(text, i)) {
      py_throw("ValueError", "embedded null byte");
    }
  }
  return text;
}

static Value os_change_environment(Value op, Value fields) {
  Value key = os_env_operand(zx_get(fields, 0));
  int put = zx_equal(op, "putenv");
  Value value = put ? os_env_operand(zx_get(fields, 1)) : zx_null();
  if (put && zx_number(zx_method(key, "indexOf", "=")) >= 0) {
    py_throw("ValueError", "illegal environment variable name");
  }
  if (!os_environment_attached &&
      !zx_truth(zx_method(os_environment_snapshot, "has", key))) {
    zx_method(os_environment_snapshot, "set", key, zx_call(OS_FS, "env", key));
  }
  return zx_call(OS_FS, "descriptor", op, zx_list(key, value));
}

/* A lookup in the environment mapping accepts keys containing NUL or '='.
 * Such keys cannot name a POSIX entry. Do not pass them to the C path API. */
static Value os_getenv(Value op, Value args) {
  Value missing;
  Value key = os_env_arguments(op, args, &missing);
  int bytes = zx_equal(op, "getenvb");
  if (bytes ? (!py_is_bytes(key) || !zx_equal(py_type_name(key), "bytes"))
            : !zxv_is_string(key)) {
    py_throw_val("TypeError", zx_join(bytes ? "bytes" : "str", " expected, not ",
                                      py_type_name(key)));
  }
  key = os_decode(key);
  for (int i = 0; i < zx_length(key); i++) {
    int c = zx_char_code(key, i);
    if (!c || c == '=') {
      return missing;
    }
  }
  Value value = os_environment_entry(key);
  if (py_absent(value)) {
    return missing;
  }
  return bytes ? os_encode(value) : value;
}

static Value os_read_entry(Value request, Value args) {
  (void)args;
  Value env = zx_get(request, 0), name = zx_get(request, 1);
  if (zxv_is_string(name)) {
    if (py_absent(zx_get(env, "get"))) {
      py_throw_val("AttributeError",
                   zx_join("'", py_type_name(env), "' object has no attribute 'get'"));
    }
    return zx_method(env, "get", name);
  }
  if (py_absent(zx_get(env, "__getitem__"))) {
    return zx_undefined();
  }
  return zx_method(env, "__getitem__", name);
}

/* dict compares byte keys by value. Mapping subclasses may accept only
 * one key type, and must see the same get and subscript calls as in Python. */
static Value os_exec_entry(Value env, Value name) {
  if (py_is_map(env)) {
    return zx_method(env, "get", py_map_key(env, name));
  }
  Value result = zxv_protect(zxv_bind(os_read_entry, zx_list(env, name)));
  Value item = zx_get(result, 1);
  if (zx_truth(zx_get(result, 0))) {
    return item;
  }
  Value kind = zx_get(item, "kind");
  if (zx_equal(kind, "TypeError") ||
      (!zxv_is_string(name) && zx_equal(kind, "KeyError"))) {
    return zx_undefined();
  }
  zxv_throw(item);
  return zx_undefined();
}

static Value os_exec_path(Value op, Value args) {
  Value env = os_env_arguments(op, args, NULL);
  Value path;
  if (py_absent(env)) {
    path = os_environment_entry(zx("PATH"));
  } else {
    path = os_exec_entry(env, zx("PATH"));
    Value alternative = os_exec_entry(env, os_encode(zx("PATH")));
    if (!zx_equal(alternative, zx_undefined())) {
      if (!py_absent(path)) {
        py_throw("ValueError", "env cannot contain 'PATH' and b'PATH' keys");
      }
      path = alternative;
    }
  }
  if (py_absent(path)) {
    path = zx(OS_DEFPATH);
  } else if (py_is_bytes(path)) {
    path = os_decode(path);
  }
  if (!zxv_is_string(path) && py_absent(zx_get(path, "split"))) {
    py_throw_val("AttributeError",
                 zx_join("'", py_type_name(path), "' object has no attribute 'split'"));
  }
  return zx_method(path, "split", OS_PATHSEP);
}

static Value os_mask(Value op, Value args) {
  return zx_call(OS_FS, op, wait_integer(os_argument(op, "mask", args)));
}

static Value os_path_codec(Value name, Value args) {
  static const char *const keys[] = {"filename"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  int cwd = zx_equal(name, "getcwd") || zx_equal(name, "getcwdb");
  if (n > (cwd ? 0 : 1)) {
    py_throw("TypeError", "too many positional arguments");
  }
  py_validate_keywords(kw, n, keys, cwd ? 0 : 1);
  Value path = cwd ? zx_call(OS_FS, "cwd")
                   : os_filename(py_require_arg(args, n, 0, kw, keys[0]));
  return zx_equal(name, "fsencode") || zx_equal(name, "getcwdb") ? os_encode(path)
                                                                 : os_decode(path);
}

/* A trailing slash belongs to the leaf. Never try to prune the root. */
static Value os_parent(Value path) {
  size_t n = (size_t)zx_length(path);
  while (n && zx_char_code(path, n - 1) == '/') {
    n--;
  }
  while (n && zx_char_code(path, n - 1) != '/') {
    n--;
  }
  while (n && zx_char_code(path, n - 1) == '/') {
    n--;
  }
  return zxv_units(path, 0, n);
}

static int os_is_directory(Value st) {
  return !py_absent(st) && ((int)zx_number(zx_get(st, "st_mode")) & 0170000) == 0040000;
}

static int os_make_parents(Value path) {
  Value missing = zx_array();
  for (Value parent = os_parent(path); zx_length(parent); parent = os_parent(parent)) {
    Value st = zx_call(OS_FS, "stat", parent);
    if (!py_absent(st)) {
      if (!os_is_directory(st)) {
        py_throw_val("NotADirectoryError", parent);
      }
      break;
    }
    zxv_append(missing, parent);
  }
  for (size_t n = (size_t)zx_length(missing); n; n--) {
    zx_call(OS_FS, "mkdir", zx_get(missing, n - 1), 0777, zx_bool(1));
  }
  return zx_length(missing) > 0;
}

static Value os_remove_parent(Value path, Value args) {
  (void)args;
  return zx_call(OS_FS, "rmdir", path);
}

static void os_prune(Value path) {
  for (Value parent = os_parent(path); zx_length(parent); parent = os_parent(parent)) {
    Value result = zxv_protect(zxv_bind(os_remove_parent, parent));
    if (!zx_truth(zx_get(result, 0))) {
      break;
    }
  }
}

static Value os_single_path(Value op, Value args) {
  static const char *const path_keys[] = {"path", "mode"};
  static const char *const name_keys[] = {"name", "mode", "exist_ok"};
  int list = zx_equal(op, "listdir"), make = zx_equal(op, "makedirs");
  int prune = zx_equal(op, "removedirs"), chmod = zx_equal(op, "chmod");
  const char *const *keys = make || prune ? name_keys : path_keys;
  size_t count = make ? 3 : chmod || zx_equal(op, "mkdir") ? 2 : 1;
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > count) {
    py_throw("TypeError", "too many positional arguments");
  }
  py_validate_keywords(kw, n, keys, count);
  Value input = list ? py_arg(args, n, 0, kw, keys[0], zx_null())
                     : py_require_arg(args, n, 0, kw, keys[0]);
  Value source = list && py_absent(input) ? zx(".") : os_filename(input);
  Value path = os_decode(source);
  if (!zx_length(path)) {
    py_throw_val("FileNotFoundError", path);
  }
  if (zx_equal(op, "chdir")) {
    return zx_call(OS_FS, op, path);
  }
  if (list || zx_equal(op, "readlink")) {
    Value result = zx_call(OS_FS, op, path);
    if (py_is_bytes(source)) {
      if (!list) {
        return os_encode(result);
      }
      for (int i = 0; i < zx_length(result); i++) {
        zx_set(result, i, os_encode(zx_get(result, i)));
      }
    }
    return result;
  }
  if (count > 1) {
    Value mode = chmod ? py_require_arg(args, n, 1, kw, "mode")
                       : py_arg(args, n, 1, kw, "mode", zx(0777));
    int bits = wait_integer(mode);
    if (!chmod) {
      size_t end = (size_t)zx_length(path);
      while (end > 1 && zx_char_code(path, end - 1) == '/') {
        end--;
      }
      path = zxv_units(path, 0, end);
    }
    if (make) {
      if (os_make_parents(path) && zxv_ends_with(path, zx("/."))) {
        return zx_null();
      }
      if (zx_truth(py_arg(args, n, 2, kw, "exist_ok", zx_bool(0))) &&
          os_is_directory(zx_call(OS_FS, "stat", path))) {
        return zx_null();
      }
    }
    return zx_call(OS_FS, chmod ? "chmod" : "mkdir", path, bits, zx_bool(0));
  }
  zx_call(OS_FS, prune || zx_equal(op, "rmdir") ? "rmdir" : "unlink", path);
  if (prune) {
    os_prune(path);
  }
  return zx_null();
}

static Value os_two_paths(Value op, Value args) {
  static const char *const paths[] = {"src", "dst", "target_is_directory"};
  static const char *const move[] = {"old", "new"};
  int parents = zx_equal(op, "renames"), symbolic = zx_equal(op, "symlink");
  const char *const *keys = parents ? move : paths;
  size_t count = symbolic ? 3 : 2;
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > count) {
    py_throw("TypeError", "too many positional arguments");
  }
  py_validate_keywords(kw, n, keys, count);
  Value src = os_decode(os_filename(py_require_arg(args, n, 0, kw, keys[0])));
  Value dst = os_decode(os_filename(py_require_arg(args, n, 1, kw, keys[1])));
  if (!zx_length(src) || !zx_length(dst)) {
    py_throw("FileNotFoundError", "empty path");
  }
  if (zx_equal(op, "link") && py_absent(zx_call(OS_FS, "lstat", src))) {
    py_throw_val("FileNotFoundError", src);
  }
  if (symbolic || zx_equal(op, "link")) {
    return zx_call(OS_FS, symbolic ? "symlink" : "hardlink", dst, src);
  }
  if (parents) {
    os_make_parents(dst);
  }
  zx_call(OS_FS, "rename", src, dst);
  if (parents) {
    os_prune(src);
  }
  return zx_null();
}
#endif
