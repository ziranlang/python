#include "py_common.h"

static zx_value op_join(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  (void)kw;
  if (n == 0) {
    return __zxv_empty_string();
  }
  size_t cur_len = 0;
  char *cur = py_cstr(zxv_get(args, zxv_number(0)), &cur_len);
  for (size_t i = 1; i < n; i++) {
    size_t plen = 0;
    char *part = py_cstr(zxv_get(args, zxv_number((double)i)), &plen);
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
    size_t need_slash = (cur_len > 0 && cur[cur_len - 1] != '/') ? 1 : 0;
    char *next = (char *)malloc(cur_len + need_slash + plen + 1);
    memcpy(next, cur, cur_len);
    if (need_slash) {
      next[cur_len] = '/';
    }
    memcpy(next + cur_len + need_slash, part, plen);
    next[cur_len + need_slash + plen] = 0;
    free(cur);
    free(part);
    cur = next;
    cur_len = cur_len + need_slash + plen;
  }
  zx_value res = py_str_n(cur, cur_len);
  free(cur);
  return res;
}

static zx_value op_split(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  size_t len = 0;
  char *s = py_cstr(py_require_arg(args, n, 0, kw, "p"), &len);
  size_t slash = len;
  while (slash > 0 && s[slash - 1] != '/') {
    slash--;
  }
  zx_value tail = py_str_n(s + slash, len - slash);
  size_t head_len = slash;
  while (head_len > 1 && s[head_len - 1] == '/') {
    head_len--;
  }
  zx_value head = head_len == 0 ? __zxv_empty_string() : py_str_n(s, head_len);
  free(s);
  return py_tuple_from_array(zxv_list(head, tail));
}

static zx_value op_basename(zx_value ctx, zx_value args) {
  return zxv_get(op_split(ctx, args), zxv_number(1));
}

static zx_value op_dirname(zx_value ctx, zx_value args) {
  return zxv_get(op_split(ctx, args), zxv_number(0));
}

static zx_value op_splitext(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  size_t len = 0;
  char *s = py_cstr(py_require_arg(args, n, 0, kw, "p"), &len);
  size_t slash = len;
  while (slash > 0 && s[slash - 1] != '/') {
    slash--;
  }
  size_t dot = len;
  for (size_t i = len; i > slash + 1;) {
    i--;
    if (s[i] == '.') {
      int all_dots = 1;
      for (size_t j = slash; j < i; j++) {
        if (s[j] != '.') {
          all_dots = 0;
          break;
        }
      }
      if (!all_dots) {
        dot = i;
        break;
      }
    }
  }
  zx_value root = py_str_n(s, dot);
  zx_value ext = dot < len ? py_str_n(s + dot, len - dot) : __zxv_empty_string();
  free(s);
  return py_tuple_from_array(zxv_list(root, ext));
}

static zx_value op_isabs(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  size_t len = 0;
  char *s = py_cstr(py_require_arg(args, n, 0, kw, "s"), &len);
  int abs = len > 0 && s[0] == '/';
  free(s);
  return zxv_boolean(abs);
}

static zx_value op_normpath(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  size_t len = 0;
  char *s = py_cstr(py_require_arg(args, n, 0, kw, "path"), &len);
  if (len == 0) {
    free(s);
    return zxv_string(".");
  }
  int abs = s[0] == '/';
  int double_slash =
      (len >= 2 && s[0] == '/' && s[1] == '/' && (len == 2 || s[2] != '/'));
  char **stack = (char **)malloc((len + 1) * sizeof(char *));
  size_t *slen = (size_t *)malloc((len + 1) * sizeof(size_t));
  size_t top = 0;
  size_t i = 0;
  while (i < len) {
    while (i < len && s[i] == '/') {
      i++;
    }
    if (i >= len) {
      break;
    }
    size_t st = i;
    while (i < len && s[i] != '/') {
      i++;
    }
    size_t seg = i - st;
    if (seg == 1 && s[st] == '.') {
      continue;
    }
    if (seg == 2 && s[st] == '.' && s[st + 1] == '.') {
      if (top > 0 && !(slen[top - 1] == 2 && stack[top - 1][0] == '.' &&
                       stack[top - 1][1] == '.')) {
        top--;
      } else if (!abs) {
        stack[top] = s + st;
        slen[top++] = seg;
      }
      continue;
    }
    stack[top] = s + st;
    slen[top++] = seg;
  }
  char *out = (char *)malloc(len + 4);
  size_t pos = 0;
  if (abs) {
    out[pos++] = '/';
    if (double_slash) {
      out[pos++] = '/';
    }
  }
  for (size_t k = 0; k < top; k++) {
    if (k > 0) {
      out[pos++] = '/';
    }
    memcpy(out + pos, stack[k], slen[k]);
    pos += slen[k];
  }
  if (pos == 0) {
    out[pos++] = '.';
  }
  out[pos] = 0;
  zx_value res = py_str_n(out, pos);
  free(out);
  free(stack);
  free(slen);
  free(s);
  return res;
}

static void zx_module_init(void) {
  zxv_export("sep", zxv_string("/"), "string");
  zxv_export("altsep", zxv_null(), "any");
  zxv_export("extsep", zxv_string("."), "string");
  zxv_export("pathsep", zxv_string(":"), "string");
  zxv_export("curdir", zxv_string("."), "string");
  zxv_export("pardir", zxv_string(".."), "string");
  zxv_export("join", zxv_bind(op_join, zxv_undefined()),
             "(...paths: string[]) => string");
  zxv_export("split", zxv_bind(op_split, zxv_undefined()),
             "(path: string) => string[]");
  zxv_export("basename", zxv_bind(op_basename, zxv_undefined()),
             "(path: string) => string");
  zxv_export("dirname", zxv_bind(op_dirname, zxv_undefined()),
             "(path: string) => string");
  zxv_export("splitext", zxv_bind(op_splitext, zxv_undefined()),
             "(path: string) => string[]");
  zxv_export("isabs", zxv_bind(op_isabs, zxv_undefined()), "(path: string) => boolean");
  zxv_export("normpath", zxv_bind(op_normpath, zxv_undefined()),
             "(path: string) => string");
}
