#include "py_common.h"

static int cmp_lt(zx_value a, zx_value b) {
  if (zxv_is_number(a) && zxv_is_number(b)) {
    return zxv_as_number(a) < zxv_as_number(b);
  }
  if (zxv_is_string(a) && zxv_is_string(b)) {
    char *sa = py_cstr(a, NULL);
    char *sb = py_cstr(b, NULL);
    int r = strcmp(sa, sb) < 0;
    free(sa);
    free(sb);
    return r;
  }
  return zxv_less_equal(a, b) && !zxv_equal(a, b);
}

static size_t bisect_pos(zx_value a, zx_value x, size_t lo, size_t hi, zx_value key_fn,
                         int right) {
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    if (mid >= (size_t)zxv_length(a)) {
      py_throw("IndexError", "list index out of range");
    }
    zx_value mv = zxv_get(a, zxv_number((double)mid));
    if (!py_absent(key_fn)) {
      mv = zxv_call1(key_fn, mv);
    }
    if (right ? cmp_lt(x, mv) : !cmp_lt(mv, x)) {
      hi = mid;
    } else {
      lo = mid + 1;
    }
  }
  return lo;
}

static zx_value bisect_impl(zx_value args, int right, int insort) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value a = py_require_arg(args, n, 0, kw, "a");
  zx_value x = py_require_arg(args, n, 1, kw, "x");
  size_t len = (size_t)zxv_length(a);
  long long lo_i =
      (long long)zxv_as_number(py_arg(args, n, 2, kw, "lo", zxv_number(0)));
  zx_value hi_val = py_arg(args, n, 3, kw, "hi", zxv_null());
  zx_value key_fn = py_arg(args, n, 4, kw, "key", zxv_null());
  if (lo_i < 0) {
    py_throw("ValueError", "lo must be non-negative");
  }
  size_t lo = (size_t)lo_i;
  long long end = py_absent(hi_val) ? -1 : (long long)zxv_as_number(hi_val);
  size_t hi = end == -1 ? len : end < 0 ? 0 : (size_t)end;
  /* Search keys are already projected. An inserted object needs projection. */
  zx_value xk = !insort || py_absent(key_fn) ? x : zxv_call1(key_fn, x);
  size_t pos = bisect_pos(a, xk, lo, hi, key_fn, right);
  if (insort) {
    zxv_method3(a, "splice", zxv_number((double)pos), zxv_number(0), x);
    return zxv_null();
  }
  return zxv_number((double)pos);
}

static zx_value py_bisect_left(zx_value ctx, zx_value args) {
  (void)ctx;
  return bisect_impl(args, 0, 0);
}

static zx_value py_bisect_right(zx_value ctx, zx_value args) {
  (void)ctx;
  return bisect_impl(args, 1, 0);
}

static zx_value py_insort_left(zx_value ctx, zx_value args) {
  (void)ctx;
  return bisect_impl(args, 0, 1);
}

static zx_value py_insort_right(zx_value ctx, zx_value args) {
  (void)ctx;
  return bisect_impl(args, 1, 1);
}

static void zx_module_init(void) {
  zxv_export("bisect_left", zxv_bind(py_bisect_left, zxv_undefined()),
             "(a: any[], x: any, lo?: number, hi?: number, key?: any) => number");
  zxv_export("bisect_right", zxv_bind(py_bisect_right, zxv_undefined()),
             "(a: any[], x: any, lo?: number, hi?: number, key?: any) => number");
  zxv_export("bisect", zxv_bind(py_bisect_right, zxv_undefined()),
             "(a: any[], x: any, lo?: number, hi?: number, key?: any) => number");
  zxv_export("insort_left", zxv_bind(py_insort_left, zxv_undefined()),
             "(a: any[], x: any, lo?: number, hi?: number, key?: any) => null");
  zxv_export("insort_right", zxv_bind(py_insort_right, zxv_undefined()),
             "(a: any[], x: any, lo?: number, hi?: number, key?: any) => null");
  zxv_export("insort", zxv_bind(py_insort_right, zxv_undefined()),
             "(a: any[], x: any, lo?: number, hi?: number, key?: any) => null");
}
