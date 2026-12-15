#include "py_common.h"

/* Pure C99 POSIX path engine shared by pathlib and os.path. */

static char *normalize_posix(const char *raw, size_t len, int *is_abs) {
  int abs = len > 0 && raw[0] == '/';
  *is_abs = abs;
  /* Two leading slashes (not three) collapse to one in POSIX/pathlib. */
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
  size_t out_cap = 2;
  for (size_t k = 0; k < count; k++) {
    out_cap += plen[k] + 1;
  }
  char *out = (char *)malloc(out_cap);
  size_t pos = 0;
  if (abs) {
    out[pos++] = '/';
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
  if (len <= 1) {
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

static int glob_match(const char *pat, size_t plen, const char *str, size_t slen) {
  size_t pi = 0, si = 0, star = (size_t)-1, match = 0;
  while (si < slen) {
    if (pi < plen && (pat[pi] == '?' || pat[pi] == str[si])) {
      pi++;
      si++;
    } else if (pi < plen && pat[pi] == '*') {
      star = pi++;
      match = si;
    } else if (star != (size_t)-1) {
      pi = star + 1;
      si = ++match;
    } else {
      return 0;
    }
  }
  while (pi < plen && pat[pi] == '*') {
    pi++;
  }
  return pi == plen;
}

static zx_value make_path(const char *raw, size_t len);

static zx_value path_join_impl(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  (void)kw;
  size_t cur_len = 0;
  char *cur = py_cstr(zxv_get(self, zxv_string("_raw")), &cur_len);
  for (size_t i = 0; i < n; i++) {
    zx_value part_val = zxv_get(args, zxv_number((double)i));
    zx_value raw_part = zxv_get(part_val, zxv_string("_raw"));
    size_t plen = 0;
    char *part = py_cstr(py_absent(raw_part) ? part_val : raw_part, &plen);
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
  zx_value out = make_path(cur, cur_len);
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
      strcmp(new_name, "..") == 0) {
    free(new_name);
    py_throw("ValueError", "Invalid name");
  }
  size_t raw_len = 0;
  char *raw = py_cstr(zxv_get(self, zxv_string("_raw")), &raw_len);
  size_t cur_name_len = 0;
  find_name(raw, raw_len, &cur_name_len);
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
  zx_value out = make_path(buf, prefix + nlen);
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

static zx_value path_relative_to(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value other = py_require_arg(args, n, 0, kw, "other");
  if (py_absent(zxv_get(other, zxv_string("_raw")))) {
    size_t olen = 0;
    char *os = py_cstr(other, &olen);
    other = make_path(os, olen);
    free(os);
  }
  size_t slen = 0, olen = 0;
  char *s = py_cstr(zxv_get(self, zxv_string("_raw")), &slen);
  char *o = py_cstr(zxv_get(other, zxv_string("_raw")), &olen);
  if (strcmp(s, o) == 0) {
    free(s);
    free(o);
    return make_path(".", 1);
  }
  int match = 0;
  size_t skip = 0;
  if (strcmp(o, "/") == 0 && slen > 1 && s[0] == '/') {
    match = 1;
    skip = 1;
  } else if (strcmp(o, ".") == 0 && s[0] != '/') {
    match = 1;
    skip = 0;
  } else if (slen > olen && strncmp(s, o, olen) == 0 && s[olen] == '/') {
    match = 1;
    skip = olen + 1;
  }
  if (!match) {
    free(s);
    free(o);
    py_throw("ValueError", "not in the subpath");
  }
  zx_value res = make_path(s + skip, slen - skip);
  free(s);
  free(o);
  return res;
}

static zx_value path_is_relative_to(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value other = py_require_arg(args, n, 0, kw, "other");
  if (py_absent(zxv_get(other, zxv_string("_raw")))) {
    size_t olen = 0;
    char *os = py_cstr(other, &olen);
    other = make_path(os, olen);
    free(os);
  }
  size_t slen = 0, olen = 0;
  char *s = py_cstr(zxv_get(self, zxv_string("_raw")), &slen);
  char *o = py_cstr(zxv_get(other, zxv_string("_raw")), &olen);
  int match = (strcmp(s, o) == 0) || (strcmp(o, "/") == 0 && s[0] == '/') ||
              (strcmp(o, ".") == 0 && s[0] != '/') ||
              (slen > olen && strncmp(s, o, olen) == 0 && s[olen] == '/');
  free(s);
  free(o);
  return zxv_boolean(match);
}

static zx_value path_match(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value pat_val = py_require_arg(args, n, 0, kw, "path_pattern");
  size_t plen = 0, slen = 0;
  char *pat = py_cstr(pat_val, &plen);
  char *s = py_cstr(zxv_get(self, zxv_string("_raw")), &slen);
  if (plen == 0) {
    free(pat);
    free(s);
    py_throw("ValueError", "empty pattern");
  }
  int ok = 0;
  if (pat[0] == '/') {
    ok = glob_match(pat, plen, s, slen);
  } else {
    /* Match from right-hand components. */
    zx_value p_parts = zxv_get(make_path(pat, plen), zxv_string("parts"));
    zx_value s_parts = zxv_get(self, zxv_string("parts"));
    size_t np = (size_t)zxv_length(p_parts), ns = (size_t)zxv_length(s_parts);
    if (np <= ns) {
      ok = 1;
      for (size_t i = 0; i < np; i++) {
        size_t a_len = 0, b_len = 0;
        char *a = py_cstr(zxv_get(p_parts, zxv_number((double)i)), &a_len);
        char *b = py_cstr(zxv_get(s_parts, zxv_number((double)(ns - np + i))), &b_len);
        int eq = glob_match(a, a_len, b, b_len);
        free(a);
        free(b);
        if (!eq) {
          ok = 0;
          break;
        }
      }
    }
  }
  free(pat);
  free(s);
  return zxv_boolean(ok);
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
  return zxv_boolean(zxv_equal(zxv_get(self, zxv_string("_raw")), raw_other));
}

static zx_value path_as_posix(zx_value self, zx_value args) {
  (void)args;
  return zxv_get(self, zxv_string("_raw"));
}

static zx_value path_is_absolute(zx_value self, zx_value args) {
  (void)args;
  return zxv_get(self, zxv_string("_abs"));
}

static zx_value make_path_depth(const char *raw, size_t len, int build_parents) {
  int abs = 0;
  char *norm = normalize_posix(raw, len, &abs);
  size_t nlen = strlen(norm);
  size_t name_len = 0;
  const char *name = find_name(norm, nlen, &name_len);
  size_t ext_pos = split_ext_pos(name, name_len);

  zx_value parts = zxv_array();
  size_t p_idx = 0;
  if (abs) {
    zxv_set(parts, zxv_number((double)p_idx++), zxv_string("/"));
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
  zx_value obj =
      zxv_record("_raw", raw_val, "_abs", zxv_boolean(abs), "anchor",
                 abs ? zxv_string("/") : __zxv_empty_string(), "root",
                 abs ? zxv_string("/") : __zxv_empty_string(), "drive",
                 __zxv_empty_string(), "parts", py_tuple_from_array(parts), "name",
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
    while (strcmp(cur, "/") != 0 && strcmp(cur, ".") != 0) {
      size_t sl = clen;
      while (sl > 0 && cur[sl - 1] != '/') {
        sl--;
      }
      if (sl == 0) {
        strcpy(cur, ".");
        clen = 1;
      } else if (sl == 1 && cur[0] == '/') {
        cur[1] = 0;
        clen = 1;
      } else {
        cur[sl - 1] = 0;
        clen = sl - 1;
      }
      zxv_set(parents, zxv_number((double)parent_count++),
              make_path_depth(cur, clen, 0));
    }
    free(cur);
    zx_value parent = parent_count > 0 ? zxv_get(parents, zxv_number(0)) : obj;
    zxv_set(obj, zxv_string("parent"), parent);
    zxv_set(obj, zxv_string("parents"), py_tuple_from_array(parents));
  }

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

static zx_value make_path(const char *raw, size_t len) {
  return make_path_depth(raw, len, 1);
}

static zx_value path_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value base = make_path(".", 1);
  return zxv_length(args) == 0 ? base : path_join_impl(base, args);
}

static void zx_module_init(void) {
  zx_value ctor = zxv_bind(path_ctor, zxv_undefined());
  zxv_export("Path", ctor, "(...segments: string[]) => any");
  zxv_export("PurePath", ctor, "(...segments: string[]) => any");
  zxv_export("PurePosixPath", ctor, "(...segments: string[]) => any");
  zxv_export("PosixPath", ctor, "(...segments: string[]) => any");
}
