#ifndef ZIRAN_PY_OS_DIRECTORY_H
#define ZIRAN_PY_OS_DIRECTORY_H

#include "os_files.h"
#include "py_members.h"
#include "py_text.h"

static Value os_entry_type;

static Value os_metadata(Value st, Value path) {
  if (py_absent(st)) {
    Value types = zxv_import("./exceptions.c", "types");
    zxv_throw(zx_call(zx_get(types, "FileNotFoundError"), 2,
                      "No such file or directory", path));
  }
  return zx_call(os_record_factory, st);
}

static Value os_read_stat(Value op, Value args) {
  static const char *const keys[] = {"path", "dir_fd", "follow_symlinks"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  int fd = zx_equal(op, "fstat"), follow = zx_equal(op, "stat");
  if (n > 1 || (fd && (n != 1 || !py_absent(kw)))) {
    py_throw("TypeError", "expected one file or descriptor");
  }
  py_validate_keywords(kw, n, keys, follow ? 3 : 2);
  Value source = py_require_arg(args, n, 0, kw, "path");
  Value dir = py_arg(args, n, 1, kw, "dir_fd", zx_null());
  int target =
      follow && zx_truth(py_arg(args, n, 2, kw, "follow_symlinks", zx_bool(1)));
  if (fd || (follow && zxv_is_number(source))) {
    if (!py_absent(dir)) {
      py_throw("ValueError", "stat: can't specify dir_fd without matching path");
    }
    if (follow && !target) {
      py_throw("ValueError", "stat: cannot use fd and follow_symlinks together");
    }
    return os_metadata(zx_call(OS_FS, "fstat", wait_integer(source)), source);
  }
  Value name = os_filename(source);
  return os_metadata(zx_call(OS_FS, "statat", name, dir, zx_bool(target)), name);
}

static Value os_utime(Value unused, Value args) {
  (void)unused;
  static const char *const keys[] = {"path", "times", "ns", "dir_fd",
                                     "follow_symlinks"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 2) {
    py_throw("TypeError", "utime takes at most 2 positional arguments");
  }
  py_validate_keywords(kw, n, keys, 5);
  Value source = py_require_arg(args, n, 0, kw, keys[0]);
  Value times = py_arg(args, n, 1, kw, keys[1], zx_null());
  Value ns = py_arg(args, n, 2, kw, keys[2], zx_undefined());
  Value dir = py_arg(args, n, 3, kw, keys[3], zx_null());
  Value follow = py_arg(args, n, 4, kw, keys[4], zx_bool(1));
  int nanos = !zx_equal(ns, zx_undefined());
  if (nanos && !py_absent(times)) {
    py_throw("ValueError",
             "utime: you may specify either 'times' or 'ns' but not both");
  }
  Value pair = nanos ? ns : times;
  if ((nanos || !py_absent(times)) &&
      (!zxv_is_array(pair) || !zx_truth(zx_get(pair, "$tuple")) ||
       zx_length(pair) != 2)) {
    py_throw("TypeError",
             nanos ? "utime: 'ns' must be a tuple of two ints"
                   : "utime: 'times' must be either a tuple of two ints or None");
  }
  if (zxv_is_number(source)) {
    if (!py_absent(dir)) {
      py_throw("ValueError", "utime: can't specify dir_fd without matching path");
    }
    if (!zx_truth(follow)) {
      py_throw("ValueError", "utime: cannot use fd and follow_symlinks together");
    }
  } else {
    source = os_filename(source);
  }
  return zx_call(OS_FS, "utime", source, zx_list(pair, zx_bool(nanos), dir, follow));
}

static Value os_entry_path(Value entry, Value args) {
  (void)args;
  return zx_get(entry, "path");
}

static Value os_entry_readonly(Value unused, Value args) {
  (void)unused;
  (void)args;
  py_throw("AttributeError", "readonly attribute");
  return zx_null();
}

/* The directory enumeration provides the inode and the entry's own type.
 * Followed and unfollowed stat calls have distinct caches for a symlink. */
static Value os_entry_query(Value context, Value args) {
  Value state = zx_get(context, 0), op = zx_get(context, 1), kw;
  size_t n = py_split_args(args, &kw);
  int metadata = zx_equal(op, "stat"), dir = zx_equal(op, "is_dir"),
      file = zx_equal(op, "is_file");
  static const char *const keys[] = {"follow_symlinks"};
  py_validate_keywords(kw, 0, keys, metadata || dir || file ? 1 : 0);
  if (n) {
    py_throw("TypeError", "expected no positional arguments");
  }
  if (zx_equal(op, "inode")) {
    return zx_get(state, "ino");
  }
  int kind = (int)zx_number(zx_get(state, "kind"));
  if (zx_equal(op, "is_symlink")) {
    return zx_bool(kind == 0120000);
  }
  if (zx_equal(op, "is_junction")) {
    // POSIX directories have no Windows reparse points.
    return zx_bool(0);
  }
  int follow = kind == 0120000 && zx_truth(py_arg(args, n, 0, kw, keys[0], zx_bool(1)));
  if (metadata || follow) {
    const char *key = follow ? "stat" : "lstat";
    Value record = zx_get(state, key);
    if (py_absent(record)) {
      Value path = zx_get(state, "path");
      Value st = zx_call(OS_FS, key, os_decode(path));
      if (!metadata && py_absent(st)) {
        return zx_bool(0);
      }
      record = os_metadata(st, path);
      zx_set(state, key, record);
    }
    if (metadata) {
      return record;
    }
    kind = (int)zx_number(zx_get(record, "st_mode")) & 0170000;
  }
  return zx_bool(kind == (dir ? 0040000 : 0100000));
}

static const char *const os_entry_methods[] = {
    "inode", "is_dir", "is_file", "is_symlink", "is_junction", "stat", NULL};

static Value os_no_entry(Value unused, Value args) {
  (void)unused;
  (void)args;
  py_throw("TypeError", "cannot create 'posix.DirEntry' instances");
  return zx_null();
}

static Value os_entry_class(void) {
  static const char *const fields[] = {"path", NULL};
  os_entry_type = zxv_bind(os_no_entry, zx_null());
  zx_set(os_entry_type, "__name__", "DirEntry");
  zx_set(os_entry_type, "__module__", "posix");
  py_class_members(os_entry_type, os_entry_methods, fields);
  /* The callable already has a non-writable name property. Replace its
   * configurable descriptor, just as pathlib does for Path.name. */
  Value name = zx_props("__objclass__", os_entry_type, "__name__", "name");
  zx_set(name, "__get__", zxv_bind(py_explicit_field, name));
  zxv_define_property(os_entry_type, zx("name"),
                      zx_props("value", name, "configurable", zx_bool(1)));
  return os_entry_type;
}

static Value os_join_child(Value root, Value name) {
  return zx_join(root, zxv_ends_with(root, zx("/")) ? "" : "/", name);
}

static Value os_entry(Value path, Value name, Value st, int binary) {
  Value public_path = binary ? os_encode(path) : path;
  Value entry = zx_props("$type", os_entry_type, "name",
                         binary ? os_encode(name) : name, "path", public_path);
  Value state = zx_props("path", public_path, "ino", zx_get(st, "st_ino"), "kind",
                         (int)zx_number(zx_get(st, "st_mode")) & 0170000);
  zx_set(entry, "__fspath__", zxv_bind(os_entry_path, entry));
  zx_set(entry, "__setattr__", zxv_bind(os_entry_readonly, zx_null()));
  zx_set(entry, "__delattr__", zx_get(entry, "__setattr__"));
  for (size_t i = 0; os_entry_methods[i]; i++) {
    const char *method = os_entry_methods[i];
    zx_set(entry, method, zxv_bind(os_entry_query, zx_list(state, method)));
  }
  return entry;
}

static Value os_scan_close(Value state, Value args) {
  (void)args;
  zx_set(state, "names", zx_null());
  return zx_null();
}

static Value os_scan_step(Value state, Value args) {
  Value names = zx_get(state, "names"), root = zx_get(state, "root");
  int i = (int)zx_number(zx_get(state, "index"));
  while (!py_absent(names) && i < zx_length(names)) {
    Value name = zx_get(names, i++), path = os_join_child(root, name);
    zx_set(state, "index", i);
    Value st = zx_call(OS_FS, "lstat", path);
    if (!py_absent(st)) {
      Value item = os_entry(path, name, st, zx_truth(zx_get(state, "binary")));
      return zx_props("done", zx_bool(0), "value", item);
    }
  }
  os_scan_close(state, args);
  return zx_props("done", zx_bool(1));
}

static Value os_next(Value step, Value args) {
  (void)args;
  Value result = zx_call(step);
  if (zx_truth(zx_get(result, "done"))) {
    zxv_throw(zx_call(zx_get(zxv_import("./exceptions.c", "types"), "StopIteration")));
  }
  return zx_get(result, "value");
}

static Value os_walk(Value op, Value args) {
  static const char *const walk[] = {"top", "topdown", "onerror", "followlinks"};
  static const char *const fwalk[] = {"top", "topdown", "onerror", "follow_symlinks",
                                      "dir_fd"};
  int descriptors = zx_equal(op, "fwalk");
  const char *const *keys = descriptors ? fwalk : walk;
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > (descriptors ? 3 : 4)) {
    py_throw("TypeError", "too many positional arguments");
  }
  py_validate_keywords(kw, n, keys, descriptors ? 5 : 4);
  Value top = descriptors ? py_arg(args, n, 0, kw, keys[0], zx("."))
                          : py_require_arg(args, n, 0, kw, keys[0]);
  Value state = zx_props("top", top, "descriptors", zx_bool(descriptors), "preorder",
                         py_arg(args, n, 1, kw, keys[1], zx_bool(1)), "onerror",
                         py_arg(args, n, 2, kw, keys[2], zx_null()), "follow",
                         py_arg(args, n, 3, kw, keys[3], zx_bool(0)), "parent",
                         py_arg(args, n, 4, kw, "dir_fd", zx_null()));
  Value it = zx_call(OS_FS, "walk", state);
  zx_set(it, "__next__", zxv_bind(os_next, zx_get(it, "next")));
  zx_set(it, "__iter__", zxv_bind(py_iterator_self, it));
  return it;
}

static Value os_scandir(Value unused, Value args) {
  (void)unused;
  static const char *const keys[] = {"path"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  py_validate_keywords(kw, n, keys, 1);
  if (n > 1) {
    py_throw("TypeError", "scandir accepts at most one path");
  }
  Value source = py_arg(args, n, 0, kw, "path", zx_null());
  Value path = py_absent(source) ? zx(".") : os_filename(source),
        root = os_decode(path);
  Value state = zx_props("root", root, "binary", zx_bool(py_is_bytes(path)), "index", 0,
                         "names", zx_call(OS_FS, "listdir", root));
  Value step = zxv_bind(os_scan_step, state), close = zxv_bind(os_scan_close, state);
  Value iterator = zx_props("next", step, "__next__", zxv_bind(os_next, step), "close",
                            close, "__exit__", close);
  zx_set(iterator, "__iter__", zxv_bind(py_iterator_self, iterator));
  zx_set(iterator, "__enter__", zx_get(iterator, "__iter__"));
  return iterator;
}
#endif
