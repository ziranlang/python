#include "py_common.h"

static zx_value arr_slice_copy(zx_value arr) {
  size_t len = (size_t)zxv_length(arr);
  zx_value out = zxv_array();
  for (size_t i = 0; i < len; i++) {
    zxv_set(out, zxv_number((double)i), zxv_get(arr, zxv_number((double)i)));
  }
  return out;
}

static int norm_index(size_t len, double raw) {
  long long i = (long long)raw;
  if (i < 0) {
    i += (long long)len;
  }
  if (i < 0 || (size_t)i >= len) {
    py_throw("IndexError", "index out of range");
  }
  return (int)i;
}

/* ---- deque ---- */

static void deque_trim_left(zx_value items, int maxlen) {
  if (maxlen < 0) {
    return;
  }
  while ((int)zxv_length(items) > maxlen) {
    zxv_method0(items, "shift");
  }
}

static void deque_trim_right(zx_value items, int maxlen) {
  if (maxlen < 0) {
    return;
  }
  while ((int)zxv_length(items) > maxlen) {
    zxv_method0(items, "pop");
  }
}

static zx_value deque_append(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  int maxlen = (int)zxv_as_number(zxv_get(self, zxv_string("_maxlen")));
  if (maxlen == 0) {
    return zxv_null();
  }
  zxv_method1(items, "push", zxv_get(args, zxv_number(0)));
  deque_trim_left(items, maxlen);
  return zxv_null();
}

static zx_value deque_appendleft(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  int maxlen = (int)zxv_as_number(zxv_get(self, zxv_string("_maxlen")));
  if (maxlen == 0) {
    return zxv_null();
  }
  zxv_method1(items, "unshift", zxv_get(args, zxv_number(0)));
  deque_trim_right(items, maxlen);
  return zxv_null();
}

static zx_value deque_pop(zx_value self, zx_value args) {
  (void)args;
  zx_value items = zxv_get(self, zxv_string("_items"));
  if (zxv_length(items) == 0) {
    py_throw("IndexError", "pop from an empty deque");
  }
  return zxv_method0(items, "pop");
}

static zx_value deque_popleft(zx_value self, zx_value args) {
  (void)args;
  zx_value items = zxv_get(self, zxv_string("_items"));
  if (zxv_length(items) == 0) {
    py_throw("IndexError", "pop from an empty deque");
  }
  return zxv_method0(items, "shift");
}

static zx_value deque_extend(zx_value self, zx_value args) {
  zx_value arr = py_to_array(zxv_get(args, zxv_number(0)));
  size_t len = (size_t)zxv_length(arr);
  for (size_t i = 0; i < len; i++) {
    deque_append(self, zxv_list(zxv_get(arr, zxv_number((double)i))));
  }
  return zxv_null();
}

static zx_value deque_extendleft(zx_value self, zx_value args) {
  zx_value arr = py_to_array(zxv_get(args, zxv_number(0)));
  size_t len = (size_t)zxv_length(arr);
  for (size_t i = 0; i < len; i++) {
    deque_appendleft(self, zxv_list(zxv_get(arr, zxv_number((double)i))));
  }
  return zxv_null();
}

static zx_value deque_rotate(zx_value self, zx_value args) {
  int n = zxv_length(args) > 0 ? (int)zxv_as_number(zxv_get(args, zxv_number(0))) : 1;
  zx_value items = zxv_get(self, zxv_string("_items"));
  int len = (int)zxv_length(items);
  if (len <= 1) {
    return zxv_null();
  }
  n %= len;
  if (n < 0) {
    n += len;
  }
  for (int i = 0; i < n; i++) {
    zxv_method1(items, "unshift", zxv_method0(items, "pop"));
  }
  return zxv_null();
}

static zx_value deque_clear(zx_value self, zx_value args) {
  (void)args;
  zxv_set(self, zxv_string("_items"), zxv_array());
  return zxv_null();
}

static zx_value deque_reverse(zx_value self, zx_value args) {
  (void)args;
  zxv_method0(zxv_get(self, zxv_string("_items")), "reverse");
  return zxv_null();
}

static zx_value deque_count(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  zx_value target = zxv_get(args, zxv_number(0));
  size_t len = (size_t)zxv_length(items), hits = 0;
  for (size_t i = 0; i < len; i++) {
    if (zxv_equal(zxv_get(items, zxv_number((double)i)), target)) {
      hits++;
    }
  }
  return zxv_number((double)hits);
}

static zx_value deque_index(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  zx_value target = zxv_get(args, zxv_number(0));
  size_t len = (size_t)zxv_length(items);
  size_t start =
      zxv_length(args) > 1 ? (size_t)zxv_as_number(zxv_get(args, zxv_number(1))) : 0;
  size_t stop =
      zxv_length(args) > 2 ? (size_t)zxv_as_number(zxv_get(args, zxv_number(2))) : len;
  if (stop > len) {
    stop = len;
  }
  for (size_t i = start; i < stop; i++) {
    if (zxv_equal(zxv_get(items, zxv_number((double)i)), target)) {
      return zxv_number((double)i);
    }
  }
  py_throw("ValueError", "value is not in deque");
}

static zx_value deque_insert(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  int maxlen = (int)zxv_as_number(zxv_get(self, zxv_string("_maxlen")));
  int len = (int)zxv_length(items);
  if (maxlen >= 0 && len >= maxlen) {
    py_throw("IndexError", "deque already at its maximum size");
  }
  int pos = (int)zxv_as_number(zxv_get(args, zxv_number(0)));
  if (pos < 0) {
    pos += len;
  }
  if (pos < 0) {
    pos = 0;
  }
  if (pos > len) {
    pos = len;
  }
  zxv_method3(items, "splice", zxv_number((double)pos), zxv_number(0),
              zxv_get(args, zxv_number(1)));
  return zxv_null();
}

static zx_value deque_remove(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  zx_value idx = deque_index(self, args);
  zxv_method2(items, "splice", idx, zxv_number(1));
  return zxv_null();
}

static zx_value deque_len(zx_value self, zx_value args) {
  (void)args;
  return zxv_number(zxv_length(zxv_get(self, zxv_string("_items"))));
}

static zx_value deque_getitem(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  int idx = norm_index((size_t)zxv_length(items),
                       zxv_as_number(zxv_get(args, zxv_number(0))));
  return zxv_get(items, zxv_number((double)idx));
}

static zx_value deque_setitem(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  int idx = norm_index((size_t)zxv_length(items),
                       zxv_as_number(zxv_get(args, zxv_number(0))));
  zxv_set(items, zxv_number((double)idx), zxv_get(args, zxv_number(1)));
  return zxv_null();
}

static zx_value deque_iter(zx_value self, zx_value args) {
  (void)args;
  return zxv_method0(zxv_get(self, zxv_string("_items")), "values");
}

static zx_value deque_contains(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  zx_value target = zxv_get(args, zxv_number(0));
  size_t len = (size_t)zxv_length(items);
  for (size_t i = 0; i < len; i++) {
    if (zxv_equal(zxv_get(items, zxv_number((double)i)), target)) {
      return zxv_boolean(1);
    }
  }
  return zxv_boolean(0);
}

static zx_value deque_str(zx_value self, zx_value args) {
  (void)args;
  zx_value items = zxv_get(self, zxv_string("_items"));
  zx_value parts = zxv_array();
  size_t len = (size_t)zxv_length(items);
  for (size_t i = 0; i < len; i++) {
    zx_value v = zxv_get(items, zxv_number((double)i));
    zx_value rep = zxv_is_string(v)
                       ? zxv_concat(zxv_string("'"), zxv_concat(v, zxv_string("'")))
                       : zxv_to_string(v);
    zxv_set(parts, zxv_number((double)i), rep);
  }
  zx_value body = zxv_method1(parts, "join", zxv_string(", "));
  return zxv_concat(zxv_string("deque(["), zxv_concat(body, zxv_string("])")));
}

static zx_value deque_eq(zx_value self, zx_value args) {
  zx_value other = zxv_get(args, zxv_number(0));
  if (py_absent(other)) {
    return zxv_boolean(0);
  }
  zx_value oi = zxv_get(other, zxv_string("_items"));
  if (py_absent(oi)) {
    return zxv_boolean(0);
  }
  zx_value si = zxv_get(self, zxv_string("_items"));
  size_t len = (size_t)zxv_length(si);
  if (len != (size_t)zxv_length(oi)) {
    return zxv_boolean(0);
  }
  for (size_t i = 0; i < len; i++) {
    if (!zxv_equal(zxv_get(si, zxv_number((double)i)),
                   zxv_get(oi, zxv_number((double)i)))) {
      return zxv_boolean(0);
    }
  }
  return zxv_boolean(1);
}

static zx_value deque_copy(zx_value self, zx_value args);

static zx_value make_deque(zx_value items, int maxlen) {
  zx_value obj = zxv_record("_items", items, "_maxlen", zxv_number((double)maxlen));
  if (maxlen >= 0) {
    zxv_set(obj, zxv_string("maxlen"), zxv_number((double)maxlen));
  } else {
    zxv_set(obj, zxv_string("maxlen"), zxv_null());
  }
  zxv_set(obj, zxv_string("append"), zxv_bind(deque_append, obj));
  zxv_set(obj, zxv_string("appendleft"), zxv_bind(deque_appendleft, obj));
  zxv_set(obj, zxv_string("pop"), zxv_bind(deque_pop, obj));
  zxv_set(obj, zxv_string("popleft"), zxv_bind(deque_popleft, obj));
  zxv_set(obj, zxv_string("extend"), zxv_bind(deque_extend, obj));
  zxv_set(obj, zxv_string("extendleft"), zxv_bind(deque_extendleft, obj));
  zxv_set(obj, zxv_string("rotate"), zxv_bind(deque_rotate, obj));
  zxv_set(obj, zxv_string("clear"), zxv_bind(deque_clear, obj));
  zxv_set(obj, zxv_string("reverse"), zxv_bind(deque_reverse, obj));
  zxv_set(obj, zxv_string("count"), zxv_bind(deque_count, obj));
  zxv_set(obj, zxv_string("index"), zxv_bind(deque_index, obj));
  zxv_set(obj, zxv_string("insert"), zxv_bind(deque_insert, obj));
  zxv_set(obj, zxv_string("remove"), zxv_bind(deque_remove, obj));
  zxv_set(obj, zxv_string("copy"), zxv_bind(deque_copy, obj));
  zxv_set(obj, zxv_string("__len__"), zxv_bind(deque_len, obj));
  zxv_set(obj, zxv_string("__getitem__"), zxv_bind(deque_getitem, obj));
  zxv_set(obj, zxv_string("__setitem__"), zxv_bind(deque_setitem, obj));
  zxv_set(obj, zxv_string("__iter__"), zxv_bind(deque_iter, obj));
  zxv_set(obj, zxv_string("__contains__"), zxv_bind(deque_contains, obj));
  zxv_set(obj, zxv_string("__str__"), zxv_bind(deque_str, obj));
  zxv_set(obj, zxv_string("__repr__"), zxv_bind(deque_str, obj));
  zxv_set(obj, zxv_string("__eq__"), zxv_bind(deque_eq, obj));
  return obj;
}

static zx_value deque_copy(zx_value self, zx_value args) {
  (void)args;
  return make_deque(arr_slice_copy(zxv_get(self, zxv_string("_items"))),
                    (int)zxv_as_number(zxv_get(self, zxv_string("_maxlen"))));
}

static zx_value deque_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value init = py_arg(args, n, 0, kw, "iterable", zxv_undefined());
  zx_value ml_val = py_arg(args, n, 1, kw, "maxlen", zxv_null());
  int maxlen = py_absent(ml_val) ? -1 : (int)zxv_as_number(ml_val);
  zx_value d = make_deque(zxv_array(), maxlen);
  if (!zxv_equal(init, zxv_undefined())) {
    deque_extend(d, zxv_list(init));
  }
  return d;
}

/* ---- Ordered / Keyed dict helper (for Counter, OrderedDict, defaultdict) ---- */

static int find_key_index(zx_value keys, zx_value key) {
  size_t len = (size_t)zxv_length(keys);
  for (size_t i = 0; i < len; i++) {
    if (zxv_equal(zxv_get(keys, zxv_number((double)i)), key)) {
      return (int)i;
    }
  }
  return -1;
}

static void store_set(zx_value self, zx_value key, zx_value val) {
  zx_value keys = zxv_get(self, zxv_string("_keys"));
  zx_value vals = zxv_get(self, zxv_string("_vals"));
  int idx = find_key_index(keys, key);
  if (idx >= 0) {
    zxv_set(vals, zxv_number((double)idx), val);
  } else {
    size_t pos = (size_t)zxv_length(keys);
    zxv_set(keys, zxv_number((double)pos), key);
    zxv_set(vals, zxv_number((double)pos), val);
  }
}

static zx_value store_keys(zx_value self, zx_value args) {
  (void)args;
  return arr_slice_copy(zxv_get(self, zxv_string("_keys")));
}

static zx_value store_values(zx_value self, zx_value args) {
  (void)args;
  return arr_slice_copy(zxv_get(self, zxv_string("_vals")));
}

static zx_value store_items(zx_value self, zx_value args) {
  (void)args;
  zx_value keys = zxv_get(self, zxv_string("_keys"));
  zx_value vals = zxv_get(self, zxv_string("_vals"));
  size_t len = (size_t)zxv_length(keys);
  zx_value out = zxv_array();
  for (size_t i = 0; i < len; i++) {
    zxv_set(out, zxv_number((double)i),
            py_tuple_from_array(zxv_list(zxv_get(keys, zxv_number((double)i)),
                                         zxv_get(vals, zxv_number((double)i)))));
  }
  return out;
}

static zx_value store_len(zx_value self, zx_value args) {
  (void)args;
  return zxv_number(zxv_length(zxv_get(self, zxv_string("_keys"))));
}

static zx_value store_iter(zx_value self, zx_value args) {
  (void)args;
  return zxv_method0(zxv_get(self, zxv_string("_keys")), "values");
}

static zx_value store_contains(zx_value self, zx_value args) {
  return zxv_boolean(find_key_index(zxv_get(self, zxv_string("_keys")),
                                    zxv_get(args, zxv_number(0))) >= 0);
}

static zx_value store_clear(zx_value self, zx_value args) {
  (void)args;
  zxv_set(self, zxv_string("_keys"), zxv_array());
  zxv_set(self, zxv_string("_vals"), zxv_array());
  return zxv_null();
}

static zx_value store_get(zx_value self, zx_value args) {
  zx_value key = zxv_get(args, zxv_number(0));
  zx_value def = zxv_length(args) > 1 ? zxv_get(args, zxv_number(1)) : zxv_null();
  int idx = find_key_index(zxv_get(self, zxv_string("_keys")), key);
  if (idx < 0) {
    return def;
  }
  return zxv_get(zxv_get(self, zxv_string("_vals")), zxv_number((double)idx));
}

static zx_value store_setitem(zx_value self, zx_value args) {
  store_set(self, zxv_get(args, zxv_number(0)), zxv_get(args, zxv_number(1)));
  return zxv_null();
}

static zx_value store_dict_str(zx_value self, const char *prefix, const char *suffix) {
  zx_value keys = zxv_get(self, zxv_string("_keys"));
  zx_value vals = zxv_get(self, zxv_string("_vals"));
  size_t len = (size_t)zxv_length(keys);
  zx_value parts = zxv_array();
  for (size_t i = 0; i < len; i++) {
    zx_value k = zxv_get(keys, zxv_number((double)i));
    zx_value v = zxv_get(vals, zxv_number((double)i));
    zx_value ks = zxv_is_string(k)
                      ? zxv_concat(zxv_string("'"), zxv_concat(k, zxv_string("'")))
                      : zxv_to_string(k);
    zx_value vs = zxv_is_string(v)
                      ? zxv_concat(zxv_string("'"), zxv_concat(v, zxv_string("'")))
                      : zxv_to_string(v);
    zxv_set(parts, zxv_number((double)i),
            zxv_concat(ks, zxv_concat(zxv_string(": "), vs)));
  }
  return zxv_concat(
      zxv_string(prefix),
      zxv_concat(zxv_method1(parts, "join", zxv_string(", ")), zxv_string(suffix)));
}

/* ---- Counter ---- */

static zx_value counter_getitem(zx_value self, zx_value args) {
  zx_value key = zxv_get(args, zxv_number(0));
  int idx = find_key_index(zxv_get(self, zxv_string("_keys")), key);
  if (idx < 0) {
    return zxv_number(0);
  }
  return zxv_get(zxv_get(self, zxv_string("_vals")), zxv_number((double)idx));
}

static zx_value counter_update(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 0) {
    zx_value src = zxv_get(args, zxv_number(0));
    if (py_is_map(src) ||
        (!py_absent(src) && !zxv_is_array(src) && !zxv_is_string(src) &&
         !py_absent(zxv_get(src, zxv_string("items"))))) {
      zx_value items = py_is_map(src) ? py_map_entries(src) : zxv_method0(src, "items");
      size_t len = (size_t)zxv_length(items);
      for (size_t i = 0; i < len; i++) {
        zx_value pair = zxv_get(items, zxv_number((double)i));
        zx_value k = zxv_get(pair, zxv_number(0));
        double cur = zxv_as_number(counter_getitem(self, zxv_list(k)));
        double add = zxv_as_number(zxv_get(pair, zxv_number(1)));
        store_set(self, k, zxv_number(cur + add));
      }
    } else if (!py_absent(src) && !zxv_is_array(src) && !zxv_is_string(src) &&
               zxv_equal(zxv_typeof(src), zxv_string("object")) &&
               zxv_equal(zxv_typeof(zxv_get(src, zxv_string("length"))),
                         zxv_string("undefined")) &&
               zxv_equal(zxv_typeof(zxv_get(src, zxv_string("next"))),
                         zxv_string("undefined")) &&
               zxv_equal(zxv_typeof(zxv_get(src, zxv_string("__iter__"))),
                         zxv_string("undefined"))) {
      zx_value entries = py_map_entries(src);
      size_t len = (size_t)zxv_length(entries);
      for (size_t i = 0; i < len; i++) {
        zx_value pair = zxv_get(entries, zxv_number((double)i));
        zx_value k = zxv_get(pair, zxv_number(0));
        double cur = zxv_as_number(counter_getitem(self, zxv_list(k)));
        double add = zxv_as_number(zxv_get(pair, zxv_number(1)));
        store_set(self, k, zxv_number(cur + add));
      }
    } else {
      zx_value arr = py_to_array(src);
      size_t len = (size_t)zxv_length(arr);
      for (size_t i = 0; i < len; i++) {
        zx_value k = zxv_get(arr, zxv_number((double)i));
        double cur = zxv_as_number(counter_getitem(self, zxv_list(k)));
        store_set(self, k, zxv_number(cur + 1));
      }
    }
  }
  if (!py_absent(kw)) {
    zx_value keys = zxv_keys(kw);
    size_t len = (size_t)zxv_length(keys);
    for (size_t i = 0; i < len; i++) {
      zx_value k = zxv_get(keys, zxv_number((double)i));
      double cur = zxv_as_number(counter_getitem(self, zxv_list(k)));
      store_set(self, k, zxv_number(cur + zxv_as_number(zxv_get(kw, k))));
    }
  }
  return zxv_null();
}

static zx_value counter_most_common(zx_value self, zx_value args) {
  zx_value items = store_items(self, zxv_array());
  size_t len = (size_t)zxv_length(items);
  /* Stable insertion sort descending by count. */
  for (size_t i = 1; i < len; i++) {
    zx_value cur = zxv_get(items, zxv_number((double)i));
    double cv = zxv_as_number(zxv_get(cur, zxv_number(1)));
    size_t j = i;
    while (j > 0 && zxv_as_number(zxv_get(zxv_get(items, zxv_number((double)(j - 1))),
                                          zxv_number(1))) < cv) {
      zxv_set(items, zxv_number((double)j),
              zxv_get(items, zxv_number((double)(j - 1))));
      j--;
    }
    zxv_set(items, zxv_number((double)j), cur);
  }
  if (zxv_length(args) > 0 && !py_absent(zxv_get(args, zxv_number(0)))) {
    int limit = (int)zxv_as_number(zxv_get(args, zxv_number(0)));
    if (limit < 0) {
      limit = 0;
    }
    if ((size_t)limit < len) {
      zx_value sliced = zxv_array();
      for (int i = 0; i < limit; i++) {
        zxv_set(sliced, zxv_number((double)i), zxv_get(items, zxv_number((double)i)));
      }
      return sliced;
    }
  }
  return items;
}

static zx_value counter_total(zx_value self, zx_value args) {
  (void)args;
  zx_value vals = zxv_get(self, zxv_string("_vals"));
  size_t len = (size_t)zxv_length(vals);
  double sum = 0;
  for (size_t i = 0; i < len; i++) {
    sum += zxv_as_number(zxv_get(vals, zxv_number((double)i)));
  }
  return zxv_number(sum);
}

static zx_value counter_elements(zx_value self, zx_value args) {
  (void)args;
  zx_value keys = zxv_get(self, zxv_string("_keys"));
  zx_value vals = zxv_get(self, zxv_string("_vals"));
  size_t len = (size_t)zxv_length(keys), idx = 0;
  zx_value out = zxv_array();
  for (size_t i = 0; i < len; i++) {
    zx_value k = zxv_get(keys, zxv_number((double)i));
    int count = (int)zxv_as_number(zxv_get(vals, zxv_number((double)i)));
    for (int c = 0; c < count; c++) {
      zxv_set(out, zxv_number((double)idx++), k);
    }
  }
  return out;
}

static zx_value counter_str(zx_value self, zx_value args) {
  (void)args;
  if (zxv_length(zxv_get(self, zxv_string("_keys"))) == 0) {
    return zxv_string("Counter()");
  }
  return store_dict_str(self, "Counter({", "})");
}

static zx_value make_counter(void) {
  zx_value obj = zxv_record("_keys", zxv_array(), "_vals", zxv_array());
  zxv_set(obj, zxv_string("keys"), zxv_bind(store_keys, obj));
  zxv_set(obj, zxv_string("values"), zxv_bind(store_values, obj));
  zxv_set(obj, zxv_string("items"), zxv_bind(store_items, obj));
  zxv_set(obj, zxv_string("get"), zxv_bind(store_get, obj));
  zxv_set(obj, zxv_string("clear"), zxv_bind(store_clear, obj));
  zxv_set(obj, zxv_string("update"), zxv_bind(counter_update, obj));
  zxv_set(obj, zxv_string("most_common"), zxv_bind(counter_most_common, obj));
  zxv_set(obj, zxv_string("total"), zxv_bind(counter_total, obj));
  zxv_set(obj, zxv_string("elements"), zxv_bind(counter_elements, obj));
  zxv_set(obj, zxv_string("__len__"), zxv_bind(store_len, obj));
  zxv_set(obj, zxv_string("__iter__"), zxv_bind(store_iter, obj));
  zxv_set(obj, zxv_string("__contains__"), zxv_bind(store_contains, obj));
  zxv_set(obj, zxv_string("__getitem__"), zxv_bind(counter_getitem, obj));
  zxv_set(obj, zxv_string("__setitem__"), zxv_bind(store_setitem, obj));
  zxv_set(obj, zxv_string("__str__"), zxv_bind(counter_str, obj));
  zxv_set(obj, zxv_string("__repr__"), zxv_bind(counter_str, obj));
  return obj;
}

static zx_value counter_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value c = make_counter();
  counter_update(c, args);
  return c;
}

/* ---- defaultdict ---- */

static zx_value dd_getitem(zx_value self, zx_value args) {
  zx_value key = zxv_get(args, zxv_number(0));
  int idx = find_key_index(zxv_get(self, zxv_string("_keys")), key);
  if (idx >= 0) {
    return zxv_get(zxv_get(self, zxv_string("_vals")), zxv_number((double)idx));
  }
  zx_value factory = zxv_get(self, zxv_string("default_factory"));
  if (py_absent(factory)) {
    py_throw("KeyError", "key not found");
  }
  zx_value val = zxv_call0(factory);
  store_set(self, key, val);
  return val;
}

static zx_value dd_str(zx_value self, zx_value args) {
  (void)args;
  return store_dict_str(self, "defaultdict({", "})");
}

static zx_value dd_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value factory = zxv_length(args) > 0 ? zxv_get(args, zxv_number(0)) : zxv_null();
  zx_value obj = zxv_record("_keys", zxv_array(), "_vals", zxv_array(),
                            "default_factory", factory);
  zxv_set(obj, zxv_string("keys"), zxv_bind(store_keys, obj));
  zxv_set(obj, zxv_string("values"), zxv_bind(store_values, obj));
  zxv_set(obj, zxv_string("items"), zxv_bind(store_items, obj));
  zxv_set(obj, zxv_string("get"), zxv_bind(store_get, obj));
  zxv_set(obj, zxv_string("clear"), zxv_bind(store_clear, obj));
  zxv_set(obj, zxv_string("__len__"), zxv_bind(store_len, obj));
  zxv_set(obj, zxv_string("__iter__"), zxv_bind(store_iter, obj));
  zxv_set(obj, zxv_string("__contains__"), zxv_bind(store_contains, obj));
  zxv_set(obj, zxv_string("__getitem__"), zxv_bind(dd_getitem, obj));
  zxv_set(obj, zxv_string("__setitem__"), zxv_bind(store_setitem, obj));
  zxv_set(obj, zxv_string("__str__"), zxv_bind(dd_str, obj));
  zxv_set(obj, zxv_string("__repr__"), zxv_bind(dd_str, obj));
  return obj;
}

/* ---- OrderedDict ---- */

static zx_value od_getitem(zx_value self, zx_value args) {
  zx_value key = zxv_get(args, zxv_number(0));
  int idx = find_key_index(zxv_get(self, zxv_string("_keys")), key);
  if (idx < 0) {
    py_throw("KeyError", "key not found");
  }
  return zxv_get(zxv_get(self, zxv_string("_vals")), zxv_number((double)idx));
}

static zx_value od_move_to_end(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value key = py_require_arg(args, n, 0, kw, "key");
  int last = zxv_truth(py_arg(args, n, 1, kw, "last", zxv_boolean(1)));
  zx_value keys = zxv_get(self, zxv_string("_keys"));
  zx_value vals = zxv_get(self, zxv_string("_vals"));
  int idx = find_key_index(keys, key);
  if (idx < 0) {
    py_throw("KeyError", "key not found");
  }
  zx_value val = zxv_get(vals, zxv_number((double)idx));
  zxv_method2(keys, "splice", zxv_number((double)idx), zxv_number(1));
  zxv_method2(vals, "splice", zxv_number((double)idx), zxv_number(1));
  if (last) {
    zxv_method1(keys, "push", key);
    zxv_method1(vals, "push", val);
  } else {
    zxv_method1(keys, "unshift", key);
    zxv_method1(vals, "unshift", val);
  }
  return zxv_null();
}

static zx_value od_popitem(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  int last = zxv_truth(py_arg(args, n, 0, kw, "last", zxv_boolean(1)));
  zx_value keys = zxv_get(self, zxv_string("_keys"));
  zx_value vals = zxv_get(self, zxv_string("_vals"));
  if (zxv_length(keys) == 0) {
    py_throw("KeyError", "dictionary is empty");
  }
  zx_value k = last ? zxv_method0(keys, "pop") : zxv_method0(keys, "shift");
  zx_value v = last ? zxv_method0(vals, "pop") : zxv_method0(vals, "shift");
  return py_tuple_from_array(zxv_list(k, v));
}

static zx_value od_str(zx_value self, zx_value args) {
  (void)args;
  zx_value items = store_items(self, zxv_array());
  if (zxv_length(items) == 0) {
    return zxv_string("OrderedDict()");
  }
  return store_dict_str(self, "OrderedDict({", "})");
}

static zx_value od_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value obj = zxv_record("_keys", zxv_array(), "_vals", zxv_array());
  zxv_set(obj, zxv_string("keys"), zxv_bind(store_keys, obj));
  zxv_set(obj, zxv_string("values"), zxv_bind(store_values, obj));
  zxv_set(obj, zxv_string("items"), zxv_bind(store_items, obj));
  zxv_set(obj, zxv_string("get"), zxv_bind(store_get, obj));
  zxv_set(obj, zxv_string("clear"), zxv_bind(store_clear, obj));
  zxv_set(obj, zxv_string("move_to_end"), zxv_bind(od_move_to_end, obj));
  zxv_set(obj, zxv_string("popitem"), zxv_bind(od_popitem, obj));
  zxv_set(obj, zxv_string("__len__"), zxv_bind(store_len, obj));
  zxv_set(obj, zxv_string("__iter__"), zxv_bind(store_iter, obj));
  zxv_set(obj, zxv_string("__contains__"), zxv_bind(store_contains, obj));
  zxv_set(obj, zxv_string("__getitem__"), zxv_bind(od_getitem, obj));
  zxv_set(obj, zxv_string("__setitem__"), zxv_bind(store_setitem, obj));
  zxv_set(obj, zxv_string("__str__"), zxv_bind(od_str, obj));
  zxv_set(obj, zxv_string("__repr__"), zxv_bind(od_str, obj));
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 0) {
    zx_value pairs = py_to_array(zxv_get(args, zxv_number(0)));
    size_t plen = (size_t)zxv_length(pairs);
    for (size_t i = 0; i < plen; i++) {
      zx_value p = zxv_get(pairs, zxv_number((double)i));
      store_set(obj, zxv_get(p, zxv_number(0)), zxv_get(p, zxv_number(1)));
    }
  }
  if (!py_absent(kw)) {
    zx_value keys = zxv_keys(kw);
    size_t klen = (size_t)zxv_length(keys);
    for (size_t i = 0; i < klen; i++) {
      zx_value k = zxv_get(keys, zxv_number((double)i));
      store_set(obj, k, zxv_get(kw, k));
    }
  }
  return obj;
}

/* ---- namedtuple ---- */

static zx_value nt_getitem(zx_value self, zx_value args) {
  zx_value vals = zxv_get(self, zxv_string("_values"));
  int idx =
      norm_index((size_t)zxv_length(vals), zxv_as_number(zxv_get(args, zxv_number(0))));
  return zxv_get(vals, zxv_number((double)idx));
}

static zx_value nt_len(zx_value self, zx_value args) {
  (void)args;
  return zxv_number(zxv_length(zxv_get(self, zxv_string("_values"))));
}

static zx_value nt_iter(zx_value self, zx_value args) {
  (void)args;
  return zxv_method0(zxv_get(self, zxv_string("_values")), "values");
}

static zx_value nt_asdict(zx_value self, zx_value args) {
  (void)args;
  zx_value fields = zxv_get(self, zxv_string("_fields"));
  zx_value vals = zxv_get(self, zxv_string("_values"));
  size_t len = (size_t)zxv_length(fields);
  zx_value out = zxv_object();
  for (size_t i = 0; i < len; i++) {
    zxv_set(out, zxv_get(fields, zxv_number((double)i)),
            zxv_get(vals, zxv_number((double)i)));
  }
  return out;
}

static zx_value nt_str(zx_value self, zx_value args) {
  (void)args;
  zx_value tname = zxv_get(self, zxv_string("_typename"));
  zx_value fields = zxv_get(self, zxv_string("_fields"));
  zx_value vals = zxv_get(self, zxv_string("_values"));
  size_t len = (size_t)zxv_length(fields);
  zx_value parts = zxv_array();
  for (size_t i = 0; i < len; i++) {
    zx_value f = zxv_get(fields, zxv_number((double)i));
    zx_value v = zxv_get(vals, zxv_number((double)i));
    zx_value vs = zxv_is_string(v)
                      ? zxv_concat(zxv_string("'"), zxv_concat(v, zxv_string("'")))
                      : zxv_to_string(v);
    zxv_set(parts, zxv_number((double)i),
            zxv_concat(f, zxv_concat(zxv_string("="), vs)));
  }
  return zxv_concat(tname,
                    zxv_concat(zxv_string("("),
                               zxv_concat(zxv_method1(parts, "join", zxv_string(", ")),
                                          zxv_string(")"))));
}

static zx_value nt_instantiate(zx_value meta, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value fields = zxv_get(meta, zxv_string("fields"));
  zx_value tname = zxv_get(meta, zxv_string("typename"));
  size_t count = (size_t)zxv_length(fields);
  zx_value vals = zxv_array();
  zx_value obj = zxv_record("_typename", tname, "_fields", fields, "_values", vals);
  for (size_t i = 0; i < count; i++) {
    zx_value f = zxv_get(fields, zxv_number((double)i));
    zx_value v = (i < n) ? zxv_get(args, zxv_number((double)i))
                         : (!py_absent(kw) ? zxv_get(kw, f) : zxv_undefined());
    if (zxv_equal(v, zxv_undefined())) {
      py_throw("TypeError", "missing required namedtuple argument");
    }
    zxv_set(vals, zxv_number((double)i), v);
    zxv_set(obj, f, v);
  }
  zxv_set(obj, zxv_string("_asdict"), zxv_bind(nt_asdict, obj));
  zxv_set(obj, zxv_string("__getitem__"), zxv_bind(nt_getitem, obj));
  zxv_set(obj, zxv_string("__len__"), zxv_bind(nt_len, obj));
  zxv_set(obj, zxv_string("__iter__"), zxv_bind(nt_iter, obj));
  zxv_set(obj, zxv_string("__str__"), zxv_bind(nt_str, obj));
  zxv_set(obj, zxv_string("__repr__"), zxv_bind(nt_str, obj));
  return obj;
}

static zx_value namedtuple_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value tname = py_require_arg(args, n, 0, kw, "typename");
  zx_value fnames = py_require_arg(args, n, 1, kw, "field_names");
  zx_value fields = zxv_array();
  if (zxv_is_string(fnames)) {
    size_t len = 0, idx = 0;
    char *s = py_cstr(fnames, &len);
    size_t i = 0;
    while (i < len) {
      while (i < len && (s[i] == ' ' || s[i] == ',' || s[i] == '\t' || s[i] == '\n')) {
        i++;
      }
      if (i >= len) {
        break;
      }
      size_t st = i;
      while (i < len && s[i] != ' ' && s[i] != ',' && s[i] != '\t' && s[i] != '\n') {
        i++;
      }
      zxv_set(fields, zxv_number((double)idx++), py_str_n(s + st, i - st));
    }
    free(s);
  } else {
    fields = py_to_array(fnames);
  }
  zx_value meta = zxv_record("typename", tname, "fields", py_tuple_from_array(fields));
  return zxv_bind(nt_instantiate, meta);
}

static void zx_module_init(void) {
  zxv_export("deque", zxv_bind(deque_ctor, zxv_undefined()),
             "(iterable?: any, maxlen?: number | null) => any");
  zxv_export("Counter", zxv_bind(counter_ctor, zxv_undefined()),
             "(iterable?: any) => any");
  zxv_export("defaultdict", zxv_bind(dd_ctor, zxv_undefined()),
             "(default_factory?: any) => any");
  zxv_export("OrderedDict", zxv_bind(od_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("namedtuple", zxv_bind(namedtuple_ctor, zxv_undefined()),
             "(typename: string, field_names: any) => any");
}
