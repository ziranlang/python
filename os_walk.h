#ifndef ZIRAN_PY_OS_WALK_H
#define ZIRAN_PY_OS_WALK_H

static Value os_directory_names(const char *name) {
  Value names = zx_array();
  for (__c_file *p = __c_files; p; p = p->next) {
    const char *leaf = __c_child(p->name, name);
    if (leaf) {
      zxv_append(names, os_decode_path(leaf, strlen(leaf)));
    }
  }
  return names;
}

/* Each active directory owns one frame. fwalk keeps its descriptor open
 * until the last child has returned. Explicit close and exceptions unwind
 * the same stack, leaving the caller's dir_fd untouched. */
static void os_tree_pop(Value stack) {
  int i = zx_length(stack) - 1;
  Value fd = zx_get(zx_get(stack, i), "fd");
  zxv_splice(stack, i, 1, zx_array());
  if (!py_absent(fd)) {
    close((int)zx_number(fd));
  }
}

static Value os_tree_close(Value state, Value args) {
  (void)args;
  Value stack = zx_get(state, "stack");
  while (zx_length(stack)) {
    os_tree_pop(stack);
  }
  zx_set(state, "closed", zx_bool(1));
  return zx_null();
}

static Value os_tree_child(Value root, Value name) {
  Value child = os_decode(name);
  if (zx_char_code(child, 0) == '/') {
    return child;
  }
  return zx_join(root, zxv_ends_with(root, zx("/")) ? "" : "/", child);
}

static int os_tree_enter(Value state, Value frame, int first) {
  int descriptors = zx_truth(zx_get(state, "descriptors")),
      binary = zx_truth(zx_get(state, "binary"));
  int follow = zx_truth(zx_get(state, "follow"));
  Value name = zx_get(frame, "name"), parent = zx_get(frame, "parent");
  int dir = py_absent(parent) ? AT_FDCWD : wait_integer(parent);
  char *path = path_name(name), joined[FILENAME_MAX];
  const char *resolved = __c_at_path(dir, path, joined);
  __c_file *file =
      resolved ? __c_find_path(resolved, follow || (first && !descriptors)) : NULL;
  int code = errno;
  if (file && file->symlink && !follow) {
    free(path);
    return 0;
  }
  if (file && !file->directory) {
    if (first && descriptors && !follow) {
      free(path);
      return 0;
    }
    file = NULL;
    code = ENOTDIR;
  }
  if (file && !(file->mode & 0400)) {
    file = NULL;
    code = EACCES;
  }
  if (file && descriptors) {
    int flags =
        O_RDONLY | O_NONBLOCK | O_DIRECTORY | O_CLOEXEC | (follow ? 0 : O_NOFOLLOW);
    int fd = __c_fd_open(dir, path, flags, 0);
    if (fd < 0) {
      file = NULL;
      code = errno;
    } else {
      zx_set(frame, "fd", fd);
    }
  }
  free(path);
  if (!file) {
    if (descriptors && first) {
      os_failure(code, name);
    }
    Value handler = zx_get(state, "onerror");
    if (!py_absent(handler)) {
      zx_call(handler, os_error_object(code, name));
    }
    return 0;
  }
  Value names = os_directory_names(file->name), dirs = zx_array(), files = zx_array();
  Value root = os_decode_path(file->name, strlen(file->name));
  for (int i = 0; i < zx_length(names); i++) {
    Value leaf = zx_get(names, i);
    char *full = path_name(os_tree_child(root, leaf));
    __c_file *entry = __c_find_path(full, 1);
    free(full);
    zxv_append(entry && entry->directory ? dirs : files,
               binary ? os_encode(leaf) : leaf);
  }
  Value row = zx_list(zx_get(frame, "path"), dirs, files);
  if (descriptors) {
    zxv_append(row, zx_get(frame, "fd"));
  }
  zx_set(frame, "row", py_tuple_from_array(row));
  return 1;
}

static Value os_tree_advance(Value state, Value args) {
  (void)args;
  Value stack = zx_get(state, "stack");
  int preorder = zx_truth(zx_get(state, "preorder"));
  int descriptors = zx_truth(zx_get(state, "descriptors"));
  if (!zx_truth(zx_get(state, "started"))) {
    Value top = path_value(zx_null(), zx_list(zx_get(state, "top")));
    zx_set(state, "started", zx_bool(1));
    zx_set(state, "binary", zx_bool(py_is_bytes(top)));
    zxv_append(stack,
               zx_props("name", top, "path", top, "parent", zx_get(state, "parent")));
  }
  while (zx_length(stack)) {
    Value frame = zx_get(stack, zx_length(stack) - 1);
    if (py_absent(zx_get(frame, "row"))) {
      if (!os_tree_enter(state, frame, zx_length(stack) == 1)) {
        os_tree_pop(stack);
        continue;
      }
      if (preorder) {
        return zx_props("done", zx_bool(0), "value", zx_get(frame, "row"));
      }
    }
    Value row = zx_get(frame, "row"), dirs = zx_get(row, 1);
    /* Snapshot only after resuming. A caller may reorder or prune dirs. */
    if (py_absent(zx_get(frame, "children"))) {
      zx_set(frame, "children", zxv_range(dirs, 0, zx_length(dirs)));
      zx_set(frame, "at", 0);
    }
    Value children = zx_get(frame, "children");
    int at = zx_number(zx_get(frame, "at"));
    if (at < zx_length(children)) {
      Value name = zx_get(children, at);
      int binary = zx_truth(zx_get(state, "binary"));
      if (binary != py_is_bytes(name)) {
        py_throw("TypeError", "Can't mix strings and bytes in path components");
      }
      Value path = os_tree_child(os_decode(zx_get(row, 0)), name);
      if (binary) {
        path = os_encode(path);
      }
      zx_set(frame, "at", at + 1);
      zxv_append(stack, zx_props("name", descriptors ? name : path, "path", path,
                                 "parent", zx_get(frame, "fd")));
      continue;
    }
    if (!preorder && !zx_truth(zx_get(frame, "yielded"))) {
      zx_set(frame, "yielded", zx_bool(1));
      return zx_props("done", zx_bool(0), "value", row);
    }
    os_tree_pop(stack);
  }
  zx_set(state, "closed", zx_bool(1));
  return zx_props("done", zx_bool(1));
}

static Value os_tree_step(Value state, Value args) {
  if (zx_truth(zx_get(state, "closed"))) {
    return zx_props("done", zx_bool(1));
  }
  Value result = zxv_protect(zxv_bind(os_tree_advance, state));
  if (!zx_truth(zx_get(result, 0))) {
    os_tree_close(state, args);
    zxv_throw(zx_get(result, 1));
  }
  return zx_get(result, 1);
}

static Value os_tree_iterator(Value state) {
  zx_set(state, "stack", zx_array());
  return zx_props("next", zxv_bind(os_tree_step, state), "close",
                  zxv_bind(os_tree_close, state));
}
#endif
