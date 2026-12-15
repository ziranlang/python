#include "py_common.h"

static int item_less(zx_value a, zx_value b) {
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
  if (zxv_is_array(a) && zxv_is_array(b)) {
    size_t la = (size_t)zxv_length(a), lb = (size_t)zxv_length(b);
    size_t lim = la < lb ? la : lb;
    for (size_t i = 0; i < lim; i++) {
      zx_value xa = zxv_get(a, zxv_number((double)i));
      zx_value xb = zxv_get(b, zxv_number((double)i));
      if (!zxv_equal(xa, xb)) {
        return item_less(xa, xb);
      }
    }
    return la < lb;
  }
  return zxv_less_equal(a, b) && !zxv_equal(a, b);
}

static void siftdown(zx_value heap, size_t startpos, size_t pos) {
  zx_value newitem = zxv_get(heap, zxv_number((double)pos));
  while (pos > startpos) {
    size_t parentpos = (pos - 1) >> 1;
    zx_value parent = zxv_get(heap, zxv_number((double)parentpos));
    if (item_less(newitem, parent)) {
      zxv_set(heap, zxv_number((double)pos), parent);
      pos = parentpos;
      continue;
    }
    break;
  }
  zxv_set(heap, zxv_number((double)pos), newitem);
}

static void siftup(zx_value heap, size_t pos) {
  size_t endpos = (size_t)zxv_length(heap);
  size_t startpos = pos;
  zx_value newitem = zxv_get(heap, zxv_number((double)pos));
  size_t childpos = 2 * pos + 1;
  while (childpos < endpos) {
    size_t rightpos = childpos + 1;
    if (rightpos < endpos && !item_less(zxv_get(heap, zxv_number((double)childpos)),
                                        zxv_get(heap, zxv_number((double)rightpos)))) {
      childpos = rightpos;
    }
    zxv_set(heap, zxv_number((double)pos), zxv_get(heap, zxv_number((double)childpos)));
    pos = childpos;
    childpos = 2 * pos + 1;
  }
  zxv_set(heap, zxv_number((double)pos), newitem);
  siftdown(heap, startpos, pos);
}

static zx_value py_heappush(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value heap = py_require_arg(args, n, 0, kw, "heap");
  zx_value item = py_require_arg(args, n, 1, kw, "item");
  size_t len = (size_t)zxv_length(heap);
  zxv_set(heap, zxv_number((double)len), item);
  siftdown(heap, 0, len);
  return zxv_null();
}

static zx_value py_heappop(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value heap = py_require_arg(args, n, 0, kw, "heap");
  size_t len = (size_t)zxv_length(heap);
  if (len == 0) {
    py_throw("IndexError", "index out of range");
  }
  zx_value lastelt = zxv_method0(heap, "pop");
  if (len > 1) {
    zx_value returnitem = zxv_get(heap, zxv_number(0));
    zxv_set(heap, zxv_number(0), lastelt);
    siftup(heap, 0);
    return returnitem;
  }
  return lastelt;
}

static zx_value py_heapify(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value x = py_require_arg(args, n, 0, kw, "x");
  size_t len = (size_t)zxv_length(x);
  for (size_t i = len / 2; i > 0;) {
    i--;
    siftup(x, i);
  }
  return zxv_null();
}

static zx_value py_heapreplace(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value heap = py_require_arg(args, n, 0, kw, "heap");
  zx_value item = py_require_arg(args, n, 1, kw, "item");
  if (zxv_length(heap) == 0) {
    py_throw("IndexError", "index out of range");
  }
  zx_value ret = zxv_get(heap, zxv_number(0));
  zxv_set(heap, zxv_number(0), item);
  siftup(heap, 0);
  return ret;
}

static zx_value py_heappushpop(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value heap = py_require_arg(args, n, 0, kw, "heap");
  zx_value item = py_require_arg(args, n, 1, kw, "item");
  if (zxv_length(heap) > 0 && item_less(zxv_get(heap, zxv_number(0)), item)) {
    zx_value top = zxv_get(heap, zxv_number(0));
    zxv_set(heap, zxv_number(0), item);
    siftup(heap, 0);
    return top;
  }
  return item;
}

static zx_value n_extremes(zx_value args, int largest) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  int k = (int)zxv_as_number(py_require_arg(args, n, 0, kw, "n"));
  zx_value arr = py_to_array(py_require_arg(args, n, 1, kw, "iterable"));
  zx_value key_fn = py_arg(args, n, 2, kw, "key", zxv_null());
  size_t len = (size_t)zxv_length(arr);
  if (k <= 0) {
    return zxv_array();
  }
  zx_value keys = zxv_array();
  for (size_t i = 0; i < len; i++) {
    zx_value item = zxv_get(arr, zxv_number((double)i));
    zxv_set(keys, zxv_number((double)i),
            py_absent(key_fn) ? item : zxv_call1(key_fn, item));
  }
  /* Insertion sort indices for stable tie-breaking. */
  zx_value order = zxv_array();
  for (size_t i = 0; i < len; i++) {
    zxv_set(order, zxv_number((double)i), zxv_number((double)i));
  }
  for (size_t i = 1; i < len; i++) {
    double cur_idx = zxv_as_number(zxv_get(order, zxv_number((double)i)));
    zx_value cur_k = zxv_get(keys, zxv_number(cur_idx));
    size_t j = i;
    while (j > 0) {
      double prev_idx = zxv_as_number(zxv_get(order, zxv_number((double)(j - 1))));
      zx_value prev_k = zxv_get(keys, zxv_number(prev_idx));
      int swap = largest ? item_less(prev_k, cur_k) : item_less(cur_k, prev_k);
      if (!swap) {
        break;
      }
      zxv_set(order, zxv_number((double)j), zxv_number(prev_idx));
      j--;
    }
    zxv_set(order, zxv_number((double)j), zxv_number(cur_idx));
  }
  size_t limit = (size_t)k < len ? (size_t)k : len;
  zx_value out = zxv_array();
  for (size_t i = 0; i < limit; i++) {
    zxv_set(out, zxv_number((double)i),
            zxv_get(arr, zxv_get(order, zxv_number((double)i))));
  }
  return out;
}

static zx_value py_nlargest(zx_value ctx, zx_value args) {
  (void)ctx;
  return n_extremes(args, 1);
}

static zx_value py_nsmallest(zx_value ctx, zx_value args) {
  (void)ctx;
  return n_extremes(args, 0);
}

static void zx_module_init(void) {
  zxv_export("heappush", zxv_bind(py_heappush, zxv_undefined()),
             "(heap: any[], item: any) => null");
  zxv_export("heappop", zxv_bind(py_heappop, zxv_undefined()), "(heap: any[]) => any");
  zxv_export("heapify", zxv_bind(py_heapify, zxv_undefined()), "(x: any[]) => null");
  zxv_export("heapreplace", zxv_bind(py_heapreplace, zxv_undefined()),
             "(heap: any[], item: any) => any");
  zxv_export("heappushpop", zxv_bind(py_heappushpop, zxv_undefined()),
             "(heap: any[], item: any) => any");
  zxv_export("nlargest", zxv_bind(py_nlargest, zxv_undefined()),
             "(n: number, iterable: any, key?: any) => any[]");
  zxv_export("nsmallest", zxv_bind(py_nsmallest, zxv_undefined()),
             "(n: number, iterable: any, key?: any) => any[]");
}
