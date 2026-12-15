#include "py_common.h"
#include <zx.h>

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

/* Each live input contributes one lookahead to the heap. Compare the input
 * index last so equal keys keep source order even in reverse mode. */
static int merge_before(Value a, Value b, int reverse) {
  Value x = zx_get(a, "score"), y = zx_get(b, "score");
  if (item_less(x, y)) {
    return !reverse;
  }
  if (item_less(y, x)) {
    return reverse;
  }
  return zx_number(zx_get(a, "order")) < zx_number(zx_get(b, "order"));
}

static void merge_sift(Value heap, int i, int reverse) {
  int n = (int)zx_length(heap);
  Value entry = zx_get(heap, i);
  while (2 * i + 1 < n) {
    int child = 2 * i + 1;
    if (child + 1 < n &&
        merge_before(zx_get(heap, child + 1), zx_get(heap, child), reverse)) {
      child++;
    }
    if (!merge_before(zx_get(heap, child), entry, reverse)) {
      break;
    }
    zx_set(heap, i, zx_get(heap, child));
    i = child;
  }
  zx_set(heap, i, entry);
}

static int merge_advance(Value entry, Value key) {
  Value step = zx_method(zx_get(entry, "iterator"), "next");
  if (zx_truth(zx_get(step, "done"))) {
    return 0;
  }
  Value value = zx_get(step, "value");
  zx_set(entry, "value", value);
  zx_set(entry, "score", py_absent(key) ? value : zx_call(key, value));
  return 1;
}

static Value merge_next(Value state, Value args) {
  (void)args;
  Value inputs = zx_get(state, "inputs"), heap = zx_get(state, "heap"),
        key = zx_get(state, "key");
  int reverse = zx_truth(zx_get(state, "reverse"));
  if (!py_absent(inputs)) {
    for (int i = 0; i < zx_length(inputs); i++) {
      Value item = zx_get(inputs, i);
      if (!py_absent(zx_get(item, "__iter__"))) {
        item = zx_method(item, "__iter__");
      }
      if (zxv_is_array(item)) {
        item = zx_method(item, "values");
      } else if (py_absent(zx_get(item, "next"))) {
        item = zx_method(py_to_array(item), "values");
      }
      Value entry = zx_props("iterator", item, "order", i);
      if (merge_advance(entry, key)) {
        zx_set(heap, zx_length(heap), entry);
      }
    }
    zx_set(state, "inputs", zx_null());
    for (int i = (int)zx_length(heap) / 2; i > 0; i--) {
      merge_sift(heap, i - 1, reverse);
    }
  } else if (zx_length(heap) == 1) {
    // Once there is no competition, forward the remaining iterator unchanged.
    return zx_method(zx_get(zx_get(heap, 0), "iterator"), "next");
  } else if (zx_length(heap) > 1) {
    if (!merge_advance(zx_get(heap, 0), key)) {
      Value last = zx_method(heap, "pop");
      zx_set(heap, 0, last);
    }
    merge_sift(heap, 0, reverse);
  }
  if (!zx_length(heap)) {
    return zx_props("done", zx_bool(1));
  }
  return zx_props("done", zx_bool(0), "value", zx_get(zx_get(heap, 0), "value"));
}

static Value merge_self(Value self, Value args) {
  (void)args;
  return self;
}

static Value py_merge(Value ctx, Value args) {
  (void)ctx;
  Value kw;
  int n = (int)py_split_args(args, &kw);
  const char *names[] = {"key", "reverse"};
  py_validate_keywords(kw, 0, names, 2);
  Value state = zx_props("inputs", zx_method(args, "slice", 0, n), "heap", zx_array(),
                         "key", py_arg(args, 0, 0, kw, "key", zx_null()), "reverse",
                         py_arg(args, 0, 0, kw, "reverse", zx_bool(0)));
  Value it = zx_props("next", zxv_bind(merge_next, state));
  zx_set(it, "__iter__", zxv_bind(merge_self, it));
  return it;
}

static void zx_module_init(void) {
  zxv_export("merge", zxv_bind(py_merge, zx_null()), "(...inputs: any[]) => any");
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
