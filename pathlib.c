#include "path_protocol.h"

/* Lexical paths keep .. components intact. Only filesystem operations resolve them. */

static char *normalize_posix(const char *raw, size_t len, int *is_abs) {
  int abs = len > 0 && raw[0] == '/';
  *is_abs = abs;
  /* Exactly two leading slashes form a distinct POSIX root. */
  int two = len >= 2 && raw[0] == '/' && raw[1] == '/' && (len == 2 || raw[2] != '/');
  size_t cap = len + 4;
  char **parts = (char **)malloc((cap + 1) * sizeof(char *));
  size_t *plen = (size_t *)malloc((cap + 1) * sizeof(size_t));
  size_t count = 0;
  size_t i = 0;
  while (i < len) {
    while (i < len && raw[i] == '/') {
      i++;
    }
    if (i >= len) {
      break;
    }
    size_t start = i;
    while (i < len && raw[i] != '/') {
      i++;
    }
    size_t seg_len = i - start;
    if (seg_len == 1 && raw[start] == '.') {
      continue;
    }
    parts[count] = (char *)(raw + start);
    plen[count] = seg_len;
    count++;
  }
  size_t out_cap = 3;
  for (size_t k = 0; k < count; k++) {
    out_cap += plen[k] + 1;
  }
  char *out = (char *)malloc(out_cap);
  size_t pos = 0;
  if (abs) {
    out[pos++] = '/';
    if (two) {
      out[pos++] = '/';
    }
  }
  for (size_t k = 0; k < count; k++) {
    if (k > 0) {
      out[pos++] = '/';
    }
    memcpy(out + pos, parts[k], plen[k]);
    pos += plen[k];
  }
  if (pos == 0) {
    out[pos++] = '.';
  }
  out[pos] = 0;
  free(parts);
  free(plen);
  return out;
}

static const char *find_name(const char *s, size_t len, size_t *out_len) {
  if (len == 1 && (s[0] == '/' || s[0] == '.')) {
    *out_len = 0;
    return s;
  }
  size_t slash = len;
  while (slash > 0 && s[slash - 1] != '/') {
    slash--;
  }
  *out_len = len - slash;
  return s + slash;
}

static size_t split_ext_pos(const char *name, size_t len) {
  if (len <= 1 || name[len - 1] == '.') {
    return len;
  }
  /* Leading dot files like ".bashrc" have no suffix unless another dot follows. */
  size_t i = len;
  while (i > 1) {
    i--;
    if (name[i] == '.') {
      int all_dots = 1;
      for (size_t j = 0; j < i; j++) {
        if (name[j] != '.') {
          all_dots = 0;
          break;
        }
      }
      return all_dots ? len : i;
    }
  }
  return len;
}

static Value windows_ctor(Value ctx, Value args);
static Value with_segments(Value self, Value args);
static Value make_path_depth(const char *raw, size_t len, int build_parents, int kind);

static Value make_like(Value self, const char *raw, size_t len) {
  if (zx_truth(zx_get(self, "_windows"))) {
    return windows_ctor(zx_null(), zx_list(py_str_n(raw, len)));
  }
  return make_path_depth(raw, len, 1, (int)zx_number(zx_get(self, "_kind")));
}

static zx_value path_join_impl(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  (void)kw;
  size_t cur_len = 0;
  char *cur = py_cstr(zxv_get(self, zxv_string("_raw")), &cur_len);
  for (size_t i = 0; i < n; i++) {
    zx_value part_val = zxv_get(args, zxv_number((double)i));
    size_t plen = 0;
    char *part = py_cstr(path_text(part_val), &plen);
    if (plen > 0 && part[0] == '/') {
      free(cur);
      cur = part;
      cur_len = plen;
      continue;
    }
    if (plen == 0) {
      free(part);
      continue;
    }
    size_t next_len = cur_len + 1 + plen;
    char *joined = (char *)malloc(next_len + 1);
    if (strcmp(cur, ".") == 0) {
      memcpy(joined, part, plen);
      joined[plen] = 0;
      next_len = plen;
    } else if (cur_len > 0 && cur[cur_len - 1] == '/') {
      memcpy(joined, cur, cur_len);
      memcpy(joined + cur_len, part, plen);
      joined[cur_len + plen] = 0;
      next_len = cur_len + plen;
    } else {
      memcpy(joined, cur, cur_len);
      joined[cur_len] = '/';
      memcpy(joined + cur_len + 1, part, plen);
      joined[next_len] = 0;
    }
    free(cur);
    free(part);
    cur = joined;
    cur_len = next_len;
  }
  zx_value out = make_like(self, cur, cur_len);
  free(cur);
  return out;
}

static zx_value path_truediv(zx_value self, zx_value args) {
  return path_join_impl(self, args);
}

static zx_value path_with_name(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value name_val = py_require_arg(args, n, 0, kw, "name");
  size_t nlen = 0;
  char *new_name = py_cstr(name_val, &nlen);
  if (nlen == 0 || strchr(new_name, '/') != NULL || strcmp(new_name, ".") == 0 ||
      (zx_truth(zx_get(self, "_windows")) && strchr(new_name, '\\') != NULL)) {
    free(new_name);
    py_throw("ValueError", "Invalid name");
  }
  size_t raw_len = 0;
  char *raw = py_cstr(zxv_get(self, zxv_string("_raw")), &raw_len);
  size_t cur_name_len = 0;
  char *name = py_cstr(zx_get(self, "name"), &cur_name_len);
  free(name);
  if (cur_name_len == 0) {
    free(new_name);
    free(raw);
    py_throw("ValueError", "Path has an empty name");
  }
  size_t prefix = raw_len - cur_name_len;
  char *buf = (char *)malloc(prefix + nlen + 1);
  memcpy(buf, raw, prefix);
  memcpy(buf + prefix, new_name, nlen);
  buf[prefix + nlen] = 0;
  zx_value out = make_like(self, buf, prefix + nlen);
  free(buf);
  free(new_name);
  free(raw);
  return out;
}

static zx_value path_with_stem(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value stem_val = py_require_arg(args, n, 0, kw, "stem");
  zx_value suf = zxv_get(self, zxv_string("suffix"));
  return path_with_name(self, zxv_list(zxv_concat(stem_val, suf)));
}

static zx_value path_with_suffix(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value suf_val = py_require_arg(args, n, 0, kw, "suffix");
  size_t slen = 0;
  char *suf = py_cstr(suf_val, &slen);
  if (slen > 0 && (suf[0] != '.' || slen == 1)) {
    free(suf);
    py_throw("ValueError", "Invalid suffix");
  }
  free(suf);
  zx_value stem = zxv_get(self, zxv_string("stem"));
  if (zxv_length(stem) == 0) {
    py_throw("ValueError", "Path has an empty name");
  }
  return path_with_name(self, zxv_list(zxv_concat(stem, suf_val)));
}

static Value path_case(Value text, int sensitive) {
  return sensitive ? text : zx_method(text, "toLowerCase");
}

static Value relative_path(Value self, Value args, int test) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value arg = py_require_arg(args, n, 0, kw, "other");
  Value other = !py_absent(arg) && !py_absent(zx_get(arg, "parts"))
                    ? arg
                    : with_segments(self, zx_list(arg));
  int windows = zx_truth(zx_get(self, "_windows"));
  int same_root = windows == zx_truth(zx_get(other, "_windows")) &&
                  zx_equal(path_case(zx_get(self, "anchor"), !windows),
                           path_case(zx_get(other, "anchor"), !windows));
  if (!same_root) {
    if (test) {
      return zx_bool(0);
    }
    py_throw("ValueError", "paths have different anchors");
  }
  Value src = zx_get(self, "parts"), base = zx_get(other, "parts");
  int common = 0;
  while (common < zx_length(src) && common < zx_length(base) &&
         zx_equal(path_case(zx_get(src, common), !windows),
                  path_case(zx_get(base, common), !windows))) {
    common++;
  }
  if (test) {
    return zx_bool(common == zx_length(base));
  }
  if (common < zx_length(base) &&
      !zx_truth(py_arg(args, n, 1, kw, "walk_up", zx_bool(0)))) {
    py_throw("ValueError", "path is not in the subpath");
  }
  Value pieces = zx_array();
  for (int i = common; i < zx_length(base); i++) {
    if (zx_equal(zx_get(base, i), "..")) {
      py_throw("ValueError", "cannot walk a '..' segment");
    }
    zx_method(pieces, "push", "..");
  }
  return with_segments(self,
                       zx_method(pieces, "concat", zx_method(src, "slice", common)));
}

static Value path_relative_to(Value self, Value args) {
  return relative_path(self, args, 0);
}

static Value path_is_relative_to(Value self, Value args) {
  return relative_path(self, args, 1);
}

static zx_value path_str(zx_value self, zx_value args) {
  (void)args;
  return zxv_get(self, zxv_string("_raw"));
}

static zx_value path_repr(zx_value self, zx_value args) {
  (void)args;
  return zxv_concat(zxv_string("PosixPath('"),
                    zxv_concat(zxv_get(self, zxv_string("_raw")), zxv_string("')")));
}

static zx_value path_eq(zx_value self, zx_value args) {
  zx_value other = zxv_get(args, zxv_number(0));
  if (py_absent(other)) {
    return zxv_boolean(0);
  }
  zx_value raw_other = zxv_get(other, zxv_string("_raw"));
  if (py_absent(raw_other)) {
    return zxv_boolean(0);
  }
  return zx_bool(!zx_truth(zx_get(other, "_windows")) &&
                 zx_equal(zx_get(self, "_raw"), raw_other));
}

static zx_value path_as_posix(zx_value self, zx_value args) {
  (void)args;
  return zxv_get(self, zxv_string("_raw"));
}

static zx_value path_is_absolute(zx_value self, zx_value args) {
  (void)args;
  return zxv_get(self, zxv_string("_abs"));
}

#define FS zxv_import("./builtin_io.c", "_filesystem")
#define POSIX(name) zxv_import("./os_path.c", #name)

static Value path_from(Value text, int kind) {
  size_t n;
  char *s = py_cstr(text, &n);
  Value result = make_path_depth(s, n, 1, kind);
  free(s);
  return result;
}

static Value path_stat(Value raw, int follow) {
  Value st = zx_call(FS, follow ? "stat" : "lstat", raw);
  if (py_absent(st)) {
    py_throw_val("FileNotFoundError", raw);
  }
  return st;
}

static int path_kind(Value raw, int follow) {
  Value st = zx_call(FS, follow ? "stat" : "lstat", raw);
  return py_absent(st) ? 0 : ((int)zx_number(zx_get(st, "st_mode")) & 0170000);
}

static Value transfer(Value request, Value args) {
  (void)args;
  Value stream = zx_get(request, 0);
  return zx_truth(zx_get(request, 1)) ? zx_method(stream, "write", zx_get(request, 2))
                                      : zx_method(stream, "read");
}

static Value path_io(Value raw, Value op, Value args) {
  Value open = zxv_import("./builtin_io.c", "open"), kw;
  if (zx_equal(op, "open")) {
    return zxv_call(open, zx_method(zx_list(raw), "concat", args));
  }
  int write = zx_truth(zx_method(op, "startsWith", "write")),
      binary = zx_truth(zx_method(op, "endsWith", "bytes"));
  size_t n = py_split_args(args, &kw);
  Value data = write ? py_require_arg(args, n, 0, kw, "data") : zx_null();
  if (write &&
      (binary ? !py_is_bytes(py_contiguous_bytes(data)) : !zxv_is_string(data))) {
    py_throw("TypeError", "invalid data for file mode");
  }
  Value encoding =
      binary ? zx_null() : py_arg(args, n, write, kw, "encoding", zx_null());
  Value stream = zx_call(
      open, raw, write ? (binary ? "wb" : "w") : (binary ? "rb" : "r"), -1, encoding);
  Value result = zxv_protect(zxv_bind(transfer, zx_list(stream, zx_bool(write), data)));
  zx_method(stream, "close");
  if (!zx_truth(zx_get(result, 0))) {
    zxv_throw(zx_get(result, 1));
  }
  return zx_get(result, 1);
}

static Value path_listing(Value self, Value op, Value args);

static Value path_filesystem(Value context, Value args) {
  Value self = zx_get(context, 0), op = zx_get(context, 1), raw = zx_get(self, "_raw"),
        kw;
  size_t n = py_split_args(args, &kw);
  Value follow = py_arg(args, n, 0, kw, "follow_symlinks", zx_bool(1));
  if (zx_equal(op, "absolute")) {
    if (zx_truth(zx_get(self, "_abs"))) {
      return self;
    }
    return path_from(zx_call(POSIX(join), zx_call(FS, "cwd"), raw), 0);
  }
  if (zx_equal(op, "resolve")) {
    return path_from(
        zx_call(FS, "realpath", raw, py_arg(args, n, 0, kw, "strict", zx_bool(0))), 0);
  }
  if (zx_equal(op, "expanduser")) {
    Value expanded = zx_call(POSIX(expanduser), raw);
    if (zx_char_code(raw, 0) == '~' && zx_equal(expanded, raw)) {
      py_throw("RuntimeError", "Could not determine home directory");
    }
    return path_from(expanded, 0);
  }
  if (zx_equal(op, "open") || zx_equal(op, "read_bytes") || zx_equal(op, "read_text") ||
      zx_equal(op, "write_bytes") || zx_equal(op, "write_text")) {
    return path_io(raw, op, args);
  }
  if (zx_equal(op, "iterdir") || zx_equal(op, "walk") || zx_equal(op, "glob") ||
      zx_equal(op, "rglob")) {
    return path_listing(self, op, args);
  }
  if (zx_equal(op, "stat") || zx_equal(op, "lstat")) {
    return path_stat(raw, zx_equal(op, "stat") && zx_truth(follow));
  }
  if (zx_equal(op, "owner") || zx_equal(op, "group")) {
    Value st = path_stat(raw, zx_truth(follow));
    Value id = zx_get(st, zx_equal(op, "owner") ? "st_uid" : "st_gid");
    /* The portable filesystem has a single root account and group. */
    if (!zx_equal(id, 0)) {
      py_throw_val("KeyError", id);
    }
    return zx("root");
  }
  if (zx_equal(op, "is_mount")) {
    return zx_call(POSIX(ismount), raw);
  }
  if (zx_equal(op, "is_junction")) {
    return zx_call(POSIX(isjunction), raw);
  }
  if (zx_equal(op, "samefile")) {
    return zx_call(POSIX(samefile), raw, path_text(zx_get(args, 0)));
  }
  if (zx_equal(op, "exists") || zx_truth(zx_method(op, "startsWith", "is_"))) {
    int kind = path_kind(raw, !zx_equal(op, "is_symlink") && zx_truth(follow));
    if (zx_equal(op, "exists")) {
      return zx_bool(kind != 0);
    }
    int expected = zx_equal(op, "is_dir")            ? 0040000
                   : zx_equal(op, "is_file")         ? 0100000
                   : zx_equal(op, "is_fifo")         ? 0010000
                   : zx_equal(op, "is_socket")       ? 0140000
                   : zx_equal(op, "is_char_device")  ? 0020000
                   : zx_equal(op, "is_block_device") ? 0060000
                                                     : 0120000;
    return zx_bool(kind == expected);
  }
  if (zx_equal(op, "mkdir")) {
    if (zx_truth(py_arg(args, n, 1, kw, "parents", zx_bool(0)))) {
      Value parents = zx_get(self, "parents");
      for (int i = (int)zx_length(parents) - 1; i >= 0; i--) {
        zx_call(FS, "mkdir", zx_get(zx_get(parents, i), "_raw"), 0777, zx_bool(1));
      }
    }
    return zx_call(FS, "mkdir", raw, py_arg(args, n, 0, kw, "mode", zx(0777)),
                   py_arg(args, n, 2, kw, "exist_ok", zx_bool(0)));
  }
  if (zx_equal(op, "touch")) {
    return zx_call(FS, "touch", raw, py_arg(args, n, 0, kw, "mode", zx(0666)),
                   py_arg(args, n, 1, kw, "exist_ok", zx_bool(1)));
  }
  if (zx_equal(op, "unlink") || zx_equal(op, "rmdir")) {
    if (zx_equal(op, "unlink") &&
        zx_truth(py_arg(args, n, 0, kw, "missing_ok", zx_bool(0))) &&
        !path_kind(raw, 0)) {
      return zx_null();
    }
    return zx_call(FS, op, raw);
  }
  if (zx_equal(op, "chmod") || zx_equal(op, "lchmod")) {
    int nofollow = zx_equal(op, "lchmod") ||
                   !zx_truth(py_arg(args, n, 1, kw, "follow_symlinks", zx_bool(1)));
    return zx_call(FS, nofollow ? "lchmod" : "chmod", raw,
                   py_require_arg(args, n, 0, kw, "mode"));
  }
  if (zx_equal(op, "readlink")) {
    return path_from(zx_call(FS, "readlink", raw), 0);
  }
  Value target = path_text(py_require_arg(args, n, 0, kw, "target"));
  if (zx_equal(op, "symlink_to") || zx_equal(op, "hardlink_to")) {
    return zx_call(FS, zx_equal(op, "symlink_to") ? "symlink" : "hardlink", raw,
                   target);
  }
  zx_call(FS, "rename", raw, target);
  return path_from(target, 0);
}

static void install_filesystem(Value obj) {
  static const char *const methods[] = {
      "absolute",   "chmod",       "exists",          "expanduser",     "glob",
      "group",      "hardlink_to", "is_block_device", "is_char_device", "is_dir",
      "is_fifo",    "is_file",     "is_junction",     "is_mount",       "is_socket",
      "is_symlink", "iterdir",     "lchmod",          "lstat",          "mkdir",
      "open",       "owner",       "read_bytes",      "read_text",      "readlink",
      "rename",     "replace",     "resolve",         "rglob",          "rmdir",
      "samefile",   "stat",        "symlink_to",      "touch",          "unlink",
      "walk",       "write_bytes", "write_text"};
  for (size_t i = 0; i < sizeof(methods) / sizeof(methods[0]); i++) {
    zx_set(obj, methods[i], zxv_bind(path_filesystem, zx_list(obj, methods[i])));
  }
}

/* Match one component at a time. A recursive wildcard may consume zero or
 * more complete components, ordinary wildcards never cross a separator. */
static int component_matches(Value name, Value pattern, int sensitive) {
  return zx_truth(zx_call(zxv_import("./fnmatch.c", "fnmatchcase"),
                          path_case(name, sensitive), path_case(pattern, sensitive)));
}

static int full_glob(Value names, Value pattern, int sensitive) {
  int n = (int)zx_length(names), m = (int)zx_length(pattern);
  int i = 0, j = 0, star = -1, mark = 0;
  while (i < n) {
    if (j < m && zx_equal(zx_get(pattern, j), "**")) {
      star = j++;
      mark = i;
    } else if (j < m &&
               component_matches(zx_get(names, i), zx_get(pattern, j), sensitive)) {
      i++;
      j++;
    } else if (star >= 0) {
      i = ++mark;
      j = star + 1;
    } else {
      return 0;
    }
  }
  while (j < m && zx_equal(zx_get(pattern, j), "**")) {
    j++;
  }
  return j == m;
}

static Value match_pattern(Value self, Value args, int full) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value arg = py_require_arg(args, n, 0, kw, full ? "pattern" : "path_pattern");
  Value spec = with_segments(self, zx_list(arg));
  Value flag = py_arg(args, n, 1, kw, "case_sensitive", zx_null());
  int sensitive =
      py_absent(flag) ? !zx_truth(zx_get(self, "_windows")) : zx_truth(flag);
  Value names = zx_get(self, "parts"), pattern = zx_get(spec, "parts");
  int count = (int)zx_length(pattern), extra = (int)zx_length(names) - count;
  if (!full) {
    if (!count) {
      py_throw("ValueError", "empty pattern");
    }
    if (extra < 0 || (extra && zx_length(zx_get(spec, "anchor")))) {
      return zx_bool(0);
    }
    for (int i = 0; i < count; i++) {
      if (!component_matches(zx_get(names, extra + i), zx_get(pattern, i), sensitive)) {
        return zx_bool(0);
      }
    }
    return zx_bool(1);
  }
  Value anchor = zx_get(spec, "anchor");
  if (zx_length(anchor)) {
    if (!zx_equal(path_case(anchor, sensitive),
                  path_case(zx_get(self, "anchor"), sensitive))) {
      return zx_bool(0);
    }
  } else if (zx_length(zx_get(self, "anchor")) && !zx_equal(zx_get(pattern, 0), "**")) {
    return zx_bool(0);
  }
  return zx_bool(full_glob(names, pattern, sensitive));
}

static Value path_match(Value self, Value args) {
  return match_pattern(self, args, 0);
}

static Value path_full_match(Value self, Value args) {
  return match_pattern(self, args, 1);
}

typedef struct {
  Value root, pattern, out, on_error;
  int walk, list, top, sensitive, directories, follow, recursive;
} PathVisit;

static Value read_directory(Value raw, Value args) {
  (void)args;
  return zx_call(FS, "listdir", raw);
}

static void visit_dir(PathVisit *visit, Value prefix) {
  Value current = zx_length(prefix) ? path_join_impl(visit->root, prefix) : visit->root;
  Value raw = zx_get(current, "_raw");
  Value scan = zxv_protect(zxv_bind(read_directory, raw));
  if (!zx_truth(zx_get(scan, 0))) {
    Value error = zx_get(scan, 1);
    if (visit->list) {
      zxv_throw(error);
    }
    if (visit->walk && !py_absent(visit->on_error)) {
      zx_call(visit->on_error, error);
    }
    return;
  }
  Value names = zx_get(scan, 1), dirs = zx_array(), files = zx_array();
  for (int i = 0; i < zx_length(names); i++) {
    Value name = zx_get(names, i), child = zx_call(POSIX(join), raw, name);
    if (visit->list) {
      zx_method(visit->out, "push", path_from(child, 0));
      continue;
    }
    int dir = path_kind(child, visit->follow) == 0040000;
    if (!visit->walk && (!visit->directories || dir)) {
      Value parts = zx_method(prefix, "concat", zx_list(name));
      if (full_glob(parts, visit->pattern, visit->sensitive)) {
        zx_method(visit->out, "push", path_from(child, 0));
      }
    }
    zx_method(dir ? dirs : files, "push", name);
  }
  if (visit->list) {
    return;
  }
  if (visit->walk && visit->top) {
    zx_method(visit->out, "push", py_tuple_from_array(zx_list(current, dirs, files)));
  }
  if (visit->walk || visit->recursive ||
      zx_length(prefix) + 1 < zx_length(visit->pattern)) {
    for (int i = 0; i < zx_length(dirs); i++) {
      visit_dir(visit, zx_method(prefix, "concat", zx_list(zx_get(dirs, i))));
    }
  }
  if (visit->walk && !visit->top) {
    zx_method(visit->out, "push", py_tuple_from_array(zx_list(current, dirs, files)));
  }
}

static Value path_listing(Value self, Value op, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  PathVisit visit = {0};
  visit.root = self;
  visit.out = zx_array();
  visit.walk = zx_equal(op, "walk");
  visit.list = zx_equal(op, "iterdir");
  if (visit.walk) {
    visit.top = zx_truth(py_arg(args, n, 0, kw, "top_down", zx_bool(1)));
    visit.on_error = py_arg(args, n, 1, kw, "on_error", zx_null());
    visit.follow = zx_truth(py_arg(args, n, 2, kw, "follow_symlinks", zx_bool(0)));
  } else if (!visit.list) {
    Value spec = path_text(py_require_arg(args, n, 0, kw, "pattern"));
    if (zx_char_code(spec, 0) == '/') {
      py_throw("NotImplementedError", "non-relative patterns are unsupported");
    }
    Value flag = py_arg(args, n, 1, kw, "case_sensitive", zx_null());
    visit.sensitive = py_absent(flag) || zx_truth(flag);
    visit.directories = zx_truth(zx_method(spec, "endsWith", "/"));
    visit.pattern = zx_get(path_from(spec, 1), "parts");
    if (zx_equal(op, "rglob")) {
      zx_method(visit.pattern, "unshift", "**");
    }
    if (!zx_length(visit.pattern)) {
      py_throw("ValueError", "empty pattern");
    }
    visit.recursive = zx_number(zx_method(visit.pattern, "indexOf", "**")) >= 0;
    visit.follow = !visit.recursive ||
                   zx_truth(py_arg(args, n, 2, kw, "recurse_symlinks", zx_bool(0)));
    if (full_glob(zx_array(), visit.pattern, visit.sensitive) &&
        path_kind(zx_get(self, "_raw"), 1) == 0040000) {
      zx_method(visit.out, "push", self);
    }
  }
  visit_dir(&visit, zx_array());
  return visit.out;
}

static Value path_ctor(Value ctx, Value args);

static Value with_segments(Value self, Value args) {
  return zx_truth(zx_get(self, "_windows")) ? windows_ctor(zx_null(), args)
                                            : path_ctor(zx_get(self, "_kind"), args);
}

static Value path_uri(Value self, Value args) {
  (void)args;
  if (!zx_truth(zx_get(self, "_abs"))) {
    py_throw("ValueError", "relative path can't be expressed as a file URI");
  }
  Value raw = zx_get(self, "_raw");
  if (zx_truth(zx_get(self, "_windows"))) {
    Value drive = zx_get(self, "drive");
    if (zx_length(drive) == 2) {
      return zx_join(
          "file:///", drive,
          zx_call(zxv_import("./urllib_parse.c", "quote"), zx_method(raw, "slice", 2)));
    }
    return zx_join("file:", zx_call(zxv_import("./urllib_parse.c", "quote"), raw));
  }
  return zx_join("file://", zx_call(zxv_import("./urllib_parse.c", "quote"), raw));
}

static Value path_from_uri(Value ctx, Value args) {
  (void)ctx;
  Value text = zx_get(args, 0);
  if (!zx_truth(zx_method(text, "startsWith", "file:"))) {
    py_throw("ValueError", "URI does not start with file:");
  }
  Value raw = zx_method(text, "slice", 5);
  if (zx_truth(zx_method(raw, "startsWith", "///"))) {
    raw = zx_method(raw, "slice", 2);
  } else if (zx_truth(zx_method(raw, "startsWith", "//localhost/"))) {
    raw = zx_method(raw, "slice", 11);
  }
  raw = zx_call(zxv_import("./urllib_parse.c", "unquote"), raw);
  if (zx_char_code(raw, 0) != '/') {
    py_throw("ValueError", "URI is not absolute");
  }
  return path_from(raw, 0);
}

static Value path_location(Value what, Value args) {
  (void)args;
  return path_from(zx_call(FS, what), 0);
}

static Value path_reserved(Value self, Value args) {
  (void)args;
  /* POSIX has no reserved device names. Windows compares the stem, ignoring
   * case, trailing spaces and the alternate data stream suffix. */
  if (!zx_truth(zx_get(self, "_windows"))) {
    return zx_bool(0);
  }
  Value name = zx_get(self, "name");
  if (!zx_length(name) || zx_equal(name, "..")) {
    return zx_bool(0);
  }
  if (zx_truth(zx_method(name, "endsWith", ".")) ||
      zx_truth(zx_method(name, "endsWith", " "))) {
    return zx_bool(1);
  }
  for (int i = 0; i < zx_length(name); i++) {
    int c = (int)zx_char_code(name, i);
    if (c < 32 || strchr(":*?\"<>|", c)) {
      return zx_bool(1);
    }
  }
  Value stem = zx_method(zx_method(zx_get(zx_method(name, "split", "."), 0), "trimEnd"),
                         "toUpperCase");
  if (zx_equal(stem, "CON") || zx_equal(stem, "PRN") || zx_equal(stem, "AUX") ||
      zx_equal(stem, "NUL") || zx_equal(stem, "CONIN$") || zx_equal(stem, "CONOUT$")) {
    return zx_bool(1);
  }
  Value head = zx_method(stem, "slice", 0, 3);
  int last = (int)zx_char_code(stem, 3);
  return zx_bool(
      zx_length(stem) == 4 && (zx_equal(head, "COM") || zx_equal(head, "LPT")) &&
      ((last >= '1' && last <= '9') || last == 185 || last == 178 || last == 179));
}

static Value path_parser(void) {
  return zx_props("join", POSIX(join), "split", POSIX(split), "splitroot",
                  POSIX(splitroot), "splitdrive", POSIX(splitdrive), "splitext",
                  POSIX(splitext), "basename", POSIX(basename), "dirname",
                  POSIX(dirname), "isabs", POSIX(isabs), "normpath", POSIX(normpath),
                  "normcase", POSIX(normcase), "sep", POSIX(sep), "altsep",
                  POSIX(altsep), "curdir", POSIX(curdir), "pardir", POSIX(pardir));
}

static void set_parents(Value obj, Value parents) {
  int parent_count = (int)zx_length(parents);
  for (int k = 0; k < (int)parent_count; k++) {
    Value ancestor = zx_get(parents, k);
    zx_set(ancestor, "parent",
           k + 1 < (int)parent_count ? zx_get(parents, k + 1) : ancestor);
    zx_set(ancestor, "parents",
           py_tuple_from_array(zx_method(parents, "slice", k + 1)));
  }
  zx_value parent = parent_count > 0 ? zxv_get(parents, zxv_number(0)) : obj;
  zxv_set(obj, zxv_string("parent"), parent);
  zxv_set(obj, zxv_string("parents"), py_tuple_from_array(parents));
}

static zx_value make_path_depth(const char *raw, size_t len, int build_parents,
                                int kind) {
  int abs = 0;
  char *norm = normalize_posix(raw, len, &abs);
  size_t nlen = strlen(norm);
  int two = abs && norm[1] == '/';
  Value anchor = zx(two ? "//" : abs ? "/" : "");
  size_t name_len = 0;
  const char *name = find_name(norm, nlen, &name_len);
  size_t ext_pos = split_ext_pos(name, name_len);

  zx_value parts = zxv_array();
  size_t p_idx = 0;
  if (abs) {
    zxv_set(parts, zxv_number((double)p_idx++), anchor);
  }
  size_t i = abs ? 1 : 0;
  while (i < nlen) {
    while (i < nlen && norm[i] == '/') {
      i++;
    }
    if (i >= nlen) {
      break;
    }
    size_t st = i;
    while (i < nlen && norm[i] != '/') {
      i++;
    }
    if (!(i - st == 1 && norm[st] == '.' && !abs && nlen == 1)) {
      zxv_set(parts, zxv_number((double)p_idx++), py_str_n(norm + st, i - st));
    }
  }

  zx_value suffixes = zxv_array();
  size_t s_idx = 0;
  if (ext_pos < name_len) {
    size_t cur = 0;
    /* Find first valid suffix dot. */
    size_t first_dot = name_len;
    for (size_t k = 1; k < name_len; k++) {
      if (name[k] == '.') {
        int all_dots = 1;
        for (size_t j = 0; j < k; j++) {
          if (name[j] != '.') {
            all_dots = 0;
            break;
          }
        }
        if (!all_dots) {
          first_dot = k;
          break;
        }
      }
    }
    cur = first_dot;
    while (cur < name_len) {
      size_t nxt = cur + 1;
      while (nxt < name_len && name[nxt] != '.') {
        nxt++;
      }
      zxv_set(suffixes, zxv_number((double)s_idx++), py_str_n(name + cur, nxt - cur));
      cur = nxt;
    }
  }

  zx_value raw_val = py_str_n(norm, nlen);
  zx_value obj = zxv_record(
      "_raw", raw_val, "_abs", zxv_boolean(abs), "anchor", anchor, "root", anchor,
      "drive", __zxv_empty_string(), "parts", py_tuple_from_array(parts), "name",
      py_str_n(name, name_len), "stem", py_str_n(name, ext_pos), "suffix",
      ext_pos < name_len ? py_str_n(name + ext_pos, name_len - ext_pos)
                         : __zxv_empty_string(),
      "suffixes", suffixes);

  if (build_parents) {
    zx_value parents = zxv_array();
    size_t parent_count = 0;
    char *cur = (char *)malloc(nlen + 1);
    memcpy(cur, norm, nlen + 1);
    size_t clen = nlen;
    while (strcmp(cur, "/") != 0 && strcmp(cur, "//") != 0 && strcmp(cur, ".") != 0) {
      size_t sl = clen;
      while (sl > 0 && cur[sl - 1] != '/') {
        sl--;
      }
      if (sl == 0) {
        strcpy(cur, ".");
        clen = 1;
      } else if (sl == (two ? 2 : 1) && cur[0] == '/') {
        cur[sl] = 0;
        clen = sl;
      } else {
        cur[sl - 1] = 0;
        clen = sl - 1;
      }
      zxv_set(parents, zxv_number((double)parent_count++),
              make_path_depth(cur, clen, 0, kind));
    }
    free(cur);
    set_parents(obj, parents);
  }

  zx_set(obj, "_kind", kind);
  zx_set(obj, "parser", path_parser());
  zx_set(obj, "as_uri", zxv_bind(path_uri, obj));
  zx_set(obj, "__fspath__", zxv_bind(path_str, obj));
  zx_set(obj, "is_reserved", zxv_bind(path_reserved, obj));
  zx_set(obj, "with_segments", zxv_bind(with_segments, obj));
  if (!kind) {
    install_filesystem(obj);
  }
  zx_set(obj, "full_match", zxv_bind(path_full_match, obj));
  zxv_set(obj, zxv_string("joinpath"), zxv_bind(path_join_impl, obj));
  zxv_set(obj, zxv_string("__truediv__"), zxv_bind(path_truediv, obj));
  zxv_set(obj, zxv_string("with_name"), zxv_bind(path_with_name, obj));
  zxv_set(obj, zxv_string("with_stem"), zxv_bind(path_with_stem, obj));
  zxv_set(obj, zxv_string("with_suffix"), zxv_bind(path_with_suffix, obj));
  zxv_set(obj, zxv_string("relative_to"), zxv_bind(path_relative_to, obj));
  zxv_set(obj, zxv_string("is_relative_to"), zxv_bind(path_is_relative_to, obj));
  zxv_set(obj, zxv_string("match"), zxv_bind(path_match, obj));
  zxv_set(obj, zxv_string("as_posix"), zxv_bind(path_as_posix, obj));
  zxv_set(obj, zxv_string("is_absolute"), zxv_bind(path_is_absolute, obj));
  zxv_set(obj, zxv_string("__str__"), zxv_bind(path_str, obj));
  zxv_set(obj, zxv_string("__repr__"), zxv_bind(path_repr, obj));
  zxv_set(obj, zxv_string("__eq__"), zxv_bind(path_eq, obj));
  free(norm);
  return obj;
}

static Value path_ctor(Value ctx, Value args) {
  int kind = (int)zx_number(ctx);
  if (!zx_length(args)) {
    return make_path_depth(".", 1, 1, kind);
  }
  if (zx_length(args) == 1) {
    return path_from(path_text(zx_get(args, 0)), kind);
  }
  return path_join_impl(zx_props("_raw", ".", "_kind", kind), args);
}

static Value windows_join(Value self, Value args) {
  return windows_ctor(zx_null(),
                      zx_method(zx_list(zx_get(self, "_raw")), "concat", args));
}

static Value windows_str(Value self, Value args) {
  (void)args;
  return zx_method(zx_method(zx_get(self, "_raw"), "split", "/"), "join", "\\");
}

static Value windows_equal(Value self, Value args) {
  Value other = zx_get(args, 0);
  return zx_bool(zx_truth(zx_get(other, "_windows")) &&
                 zx_equal(zx_method(zx_get(self, "_raw"), "toLowerCase"),
                          zx_method(zx_get(other, "_raw"), "toLowerCase")));
}

static Value windows_path(Value drive, int rooted, Value parts, int parents) {
  Value tail = zx_method(parts, "join", "/"), root = zx(rooted ? "\\" : "");
  Value slash_drive = zx_method(zx_method(drive, "split", "\\"), "join", "/");
  Value raw = zx_join(slash_drive, rooted ? "/" : "", tail);
  if (!zx_length(raw)) {
    raw = zx(".");
  }
  size_t len;
  char *text = py_cstr(tail, &len);
  Value obj = make_path_depth(text, len, 0, 1);
  free(text);
  Value anchor = zx_join(drive, root);
  Value sequence = zx_length(anchor) ? zx_method(zx_list(anchor), "concat", parts)
                                     : zx_method(parts, "slice", 0);
  zx_set(obj, "_windows", zx_bool(1));
  zx_set(obj, "_abs", zx_bool(rooted && zx_length(drive)));
  zx_set(obj, "drive", drive);
  zx_set(obj, "anchor", anchor);
  zx_set(obj, "root", root);
  zx_set(obj, "_raw", raw);
  zx_set(obj, "parts", py_tuple_from_array(sequence));
  zx_set(obj, "__str__", zxv_bind(windows_str, obj));
  zx_set(obj, "__fspath__", zxv_bind(windows_str, obj));
  zx_set(obj, "__eq__", zxv_bind(windows_equal, obj));
  zx_set(obj, "joinpath", zxv_bind(windows_join, obj));
  zx_set(obj, "__truediv__", zxv_bind(windows_join, obj));
  if (parents) {
    Value ancestry = zx_array();
    for (int i = (int)zx_length(parts) - 1; i >= 0; i--) {
      zx_method(ancestry, "push",
                windows_path(drive, rooted, zx_method(parts, "slice", 0, i), 0));
    }
    set_parents(obj, ancestry);
  }
  return obj;
}

static Value windows_ctor(Value ctx, Value args) {
  (void)ctx;
  Value parts = zx_array(), drive = zx("");
  int rooted = 0;
  for (int i = 0; i < zx_length(args); i++) {
    Value raw =
        zx_method(zx_method(path_text(zx_get(args, i)), "split", "\\"), "join", "/");
    Value subdrive = zx("");
    int c = (int)zx_char_code(raw, 0);
    if (((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) &&
        zx_char_code(raw, 1) == ':') {
      subdrive = zx_method(raw, "slice", 0, 2);
      raw = zx_method(raw, "slice", 2);
    } else if (zx_truth(zx_method(raw, "startsWith", "//"))) {
      Value unc = zx_method(raw, "split", "/");
      if (zx_length(unc) >= 4 && zx_length(zx_get(unc, 2)) &&
          zx_length(zx_get(unc, 3))) {
        subdrive = zx_join("\\\\", zx_get(unc, 2), "\\", zx_get(unc, 3));
        raw = zx_join("/", zx_method(zx_method(unc, "slice", 4), "join", "/"));
      }
    }
    if (zx_length(subdrive)) {
      if (!zx_equal(zx_method(subdrive, "toLowerCase"),
                    zx_method(drive, "toLowerCase"))) {
        parts = zx_array();
        rooted = 0;
      }
      drive = subdrive;
    }
    if (zx_char_code(raw, 0) == '/') {
      rooted = 1;
      parts = zx_array();
    }
    Value segments = zx_method(raw, "split", "/");
    for (int j = 0; j < zx_length(segments); j++) {
      Value part = zx_get(segments, j);
      if (zx_length(part) && !zx_equal(part, ".")) {
        zx_method(parts, "push", part);
      }
    }
  }
  return windows_path(drive, rooted, parts, 1);
}

static Value unsupported(Value type, Value args) {
  Value values = py_tuple_from_array(py_to_array(args));
  return zx_props("kind", "UnsupportedOperation", "args", values, "message",
                  zx_length(values) ? zx_get(values, 0) : zx(""), "$type",
                  zx_get(type, "cls"));
}

static Value windows_concrete(Value error, Value args) {
  (void)args;
  zxv_throw(zx_call(error, "cannot instantiate 'WindowsPath' on your system"));
}

static void zx_module_init(void) {
  Value ctor = zxv_bind(path_ctor, zx(0)), pure = zxv_bind(path_ctor, zx(1));
  zx_set(ctor, "cwd", zxv_bind(path_location, zx("cwd")));
  zx_set(ctor, "home", zxv_bind(path_location, zx("home")));
  zx_set(ctor, "from_uri", zxv_bind(path_from_uri, zx_null()));
  Value type = zx_object(), error = zxv_bind(unsupported, type);
  zx_set(type, "cls", error);
  zx_set(error, "kind", "UnsupportedOperation");
  zx_set(error, "__name__", "UnsupportedOperation");
  zx_set(error, "__base__",
         zx_get(zxv_import("./exceptions.c", "types"), "NotImplementedError"));
  zxv_export("UnsupportedOperation", error, "(message?: string) => any");
  zxv_export("Path", ctor,
             "{ (...segments: (string | { __fspath__(): string })[]): any; cwd(): any; "
             "home(): any; from_uri(uri: string): any }");
  zxv_export("PosixPath", ctor,
             "{ (...segments: (string | { __fspath__(): string })[]): any; cwd(): any; "
             "home(): any; from_uri(uri: string): any }");
  zxv_export("PurePath", pure,
             "(...segments: (string | { __fspath__(): string })[]) => any");
  zxv_export("PurePosixPath", pure,
             "(...segments: (string | { __fspath__(): string })[]) => any");
  zxv_export("PureWindowsPath", zxv_bind(windows_ctor, zx_null()),
             "(...segments: (string | { __fspath__(): string })[]) => any");
  zxv_export("WindowsPath", zxv_bind(windows_concrete, error),
             "(...segments: (string | { __fspath__(): string })[]) => never");
}
