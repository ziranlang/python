#include "py_common.h"
#include <zx.h>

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
  Value items = zx_get(self, "_items");
  zx_method(items, "splice", 0, zx_length(items));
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
  int start = zx_length(args) > 1 ? (int)zx_number(zx_get(args, 1)) : 0;
  int stop = zx_length(args) > 2 ? (int)zx_number(zx_get(args, 2)) : (int)len;
  if (start < 0) {
    start += (int)len;
  }
  if (start < 0) {
    start = 0;
  }
  if (stop < 0) {
    stop += (int)len;
  }
  if (stop > (int)len) {
    stop = (int)len;
  }
  for (int i = start; i < stop; i++) {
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
  if (!py_absent(ml_val) && maxlen < 0) {
    py_throw("ValueError", "maxlen must be non-negative");
  }
  zx_value d = make_deque(zxv_array(), maxlen);
  if (!zxv_equal(init, zxv_undefined())) {
    deque_extend(d, zxv_list(init));
  }
  return d;
}

/* ---- Ordered / Keyed dict helper (for Counter, OrderedDict, defaultdict) ----
 */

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

/* All three mappings keep parallel ordered key and value arrays. Shallow
 * copies and snapshot iteration retain the original elements. */
static Value dd_ctor(Value ctx, Value args);
static Value od_ctor(Value ctx, Value args);
static Value make_counter(void);
static Value od_popitem(Value self, Value args);

static Value map_pairs(Value source) {
  if (zxv_is_array(source) || zxv_is_string(source)) {
    return py_to_array(source);
  }
  if (!py_absent(source) && zx_equal(zxv_typeof(zx_get(source, "items")), "function")) {
    return py_to_array(zx_method(source, "items"));
  }
  if (!py_absent(source) &&
      (!py_absent(zx_get(source, "next")) || !py_absent(zx_get(source, "__iter__"))) &&
      !py_is_map(source)) {
    return py_to_array(source);
  }
  return py_map_entries(source);
}

static void apply_items(Value self, Value src, int sign) {
  int counts =
      sign &&
      (zxv_is_array(src) || zxv_is_string(src) ||
       (!py_is_map(src) && py_absent(zx_get(src, "items")) &&
        (!py_absent(zx_get(src, "next")) || !py_absent(zx_get(src, "__iter__")))));
  Value entries = counts ? py_to_array(src) : map_pairs(src);
  for (int i = 0; i < zx_length(entries); ++i) {
    Value pair = zx_get(entries, i);
    if (!counts && zx_length(pair) != 2) {
      py_throw("ValueError", "expected a key/value pair");
    }
    Value key = counts ? pair : zx_get(pair, 0), val = counts ? zx(1) : zx_get(pair, 1);
    if (sign) {
      val = zx(zx_number(counter_getitem(self, zx_list(key))) + sign * zx_number(val));
    }
    store_set(self, key, val);
  }
}

static Value map_change(Value self, Value args, int sign) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 1) {
    py_throw("TypeError", "expected at most one mapping");
  }
  if (n && !py_absent(zx_get(args, 0))) {
    apply_items(self, zx_get(args, 0), sign);
  }
  if (!py_absent(kw)) {
    apply_items(self, kw, sign);
  }
  return zx_null();
}

static Value map_update(Value self, Value args) {
  return map_change(self, args, zx_equal(zx_get(self, "_type"), "Counter"));
}

static Value counter_subtract(Value self, Value args) {
  return map_change(self, args, -1);
}

static Value map_pop(Value self, Value args) {
  Value key = zx_get(args, 0), keys = zx_get(self, "_keys"),
        values = zx_get(self, "_vals");
  int i = find_key_index(keys, key);
  if (i < 0) {
    if (zx_length(args) > 1) {
      return zx_get(args, 1);
    }
    py_throw_val("KeyError", key);
  }
  Value result = zx_get(values, i);
  zx_method(keys, "splice", i, 1);
  zx_method(values, "splice", i, 1);
  return result;
}

static Value map_default(Value self, Value args) {
  Value key = zx_get(args, 0);
  if (zx_truth(store_contains(self, args))) {
    return store_get(self, args);
  }
  Value val = zx_length(args) > 1 ? zx_get(args, 1) : zx_null();
  store_set(self, key, val);
  return val;
}

static Value new_mapping(Value type, Value factory) {
  if (zx_equal(type, "Counter")) {
    return make_counter();
  }
  if (zx_equal(type, "defaultdict")) {
    return dd_ctor(zx_null(), zx_list(factory));
  }
  return od_ctor(zx_null(), zx_array());
}

static Value map_copy(Value self, Value args) {
  (void)args;
  Value out = new_mapping(zx_get(self, "_type"), zx_get(self, "default_factory"));
  zx_set(out, "_keys", store_keys(self, zx_array()));
  zx_set(out, "_vals", store_values(self, zx_array()));
  return out;
}

static Value map_fromkeys(Value type, Value args) {
  if (zx_equal(type, "Counter")) {
    py_throw("NotImplementedError",
             "Counter.fromkeys() is undefined. Use Counter(iterable) instead.");
  }
  Value out = new_mapping(type, zx_null()), keys = py_to_array(zx_get(args, 0)),
        val = zx_length(args) > 1 ? zx_get(args, 1) : zx_null();
  for (int i = 0; i < zx_length(keys); i++) {
    store_set(out, zx_get(keys, i), val);
  }
  return out;
}

static Value mapping(const char *kind) {
  Value type = zx(kind),
        obj = zx_props("_keys", zx_array(), "_vals", zx_array(), "_type", type);
  zx_set(obj, "keys", zxv_bind(store_keys, obj));
  zx_set(obj, "values", zxv_bind(store_values, obj));
  zx_set(obj, "items", zxv_bind(store_items, obj));
  zx_set(obj, "get", zxv_bind(store_get, obj));
  zx_set(obj, "clear", zxv_bind(store_clear, obj));
  zx_set(obj, "update", zxv_bind(map_update, obj));
  zx_set(obj, "copy", zxv_bind(map_copy, obj));
  zx_set(obj, "pop", zxv_bind(map_pop, obj));
  zx_set(obj, "popitem", zxv_bind(od_popitem, obj));
  zx_set(obj, "setdefault", zxv_bind(map_default, obj));
  zx_set(obj, "fromkeys", zxv_bind(map_fromkeys, type));
  zx_set(obj, "__len__", zxv_bind(store_len, obj));
  zx_set(obj, "__iter__", zxv_bind(store_iter, obj));
  zx_set(obj, "__contains__", zxv_bind(store_contains, obj));
  zx_set(obj, "__setitem__", zxv_bind(store_setitem, obj));
  return obj;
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
  Value obj = mapping("Counter");
  zx_set(obj, "subtract", zxv_bind(counter_subtract, obj));
  zx_set(obj, "most_common", zxv_bind(counter_most_common, obj));
  zx_set(obj, "total", zxv_bind(counter_total, obj));
  zx_set(obj, "elements", zxv_bind(counter_elements, obj));
  zx_set(obj, "__getitem__", zxv_bind(counter_getitem, obj));
  zx_set(obj, "__str__", zxv_bind(counter_str, obj));
  zx_set(obj, "__repr__", zx_get(obj, "__str__"));
  return obj;
}

static zx_value counter_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value c = make_counter();
  map_update(c, args);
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
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value factory = n ? zx_get(args, 0) : zx_null();
  if (!py_absent(factory) && !zx_equal(zxv_typeof(factory), "function")) {
    py_throw("TypeError", "first argument must be callable or None");
  }
  Value obj = mapping("defaultdict");
  zx_set(obj, "default_factory", factory);
  zx_set(obj, "__getitem__", zxv_bind(dd_getitem, obj));
  zx_set(obj, "__str__", zxv_bind(dd_str, obj));
  zx_set(obj, "__repr__", zx_get(obj, "__str__"));
  map_update(obj, zx_method(args, "slice", n ? 1 : 0));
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
  Value obj = mapping("OrderedDict");
  zx_set(obj, "move_to_end", zxv_bind(od_move_to_end, obj));
  zx_set(obj, "__getitem__", zxv_bind(od_getitem, obj));
  zx_set(obj, "__str__", zxv_bind(od_str, obj));
  zx_set(obj, "__repr__", zx_get(obj, "__str__"));
  map_update(obj, args);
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

static Value user_dict(Value ctx, Value args) {
  Value data = od_ctor(ctx, args), self = zx_props("data", data);
  Value names = zxv_keys(data);
  for (int i = 0; i < zx_length(names); i++) {
    Value name = zx_get(names, i), member = zx_get(data, name);
    if (zx_equal(zxv_typeof(member), "function")) {
      zx_set(self, name, member);
    }
  }
  return self;
}

static Value user_pop(Value self, Value args) {
  Value data = zx_get(self, "data");
  int idx = norm_index((size_t)zx_length(data),
                       zx_length(args) ? zx_number(zx_get(args, 0)) : -1);
  return zx_get(zx_method(data, "splice", idx, 1), 0);
}

static Value user_list(Value ctx, Value args) {
  (void)ctx;
  Value data = zx_length(args) ? py_to_array(zx_get(args, 0)) : zx_array();
  Value self = zx_props("data", data, "_items", data, "_maxlen", -1);
  zx_set(self, "__len__", zxv_bind(deque_len, self));
  zx_set(self, "__iter__", zxv_bind(deque_iter, self));
  zx_set(self, "__getitem__", zxv_bind(deque_getitem, self));
  zx_set(self, "__setitem__", zxv_bind(deque_setitem, self));
  zx_set(self, "__contains__", zxv_bind(deque_contains, self));
  zx_set(self, "append", zxv_bind(deque_append, self));
  zx_set(self, "insert", zxv_bind(deque_insert, self));
  zx_set(self, "reverse", zxv_bind(deque_reverse, self));
  zx_set(self, "extend", zxv_bind(deque_extend, self));
  zx_set(self, "index", zxv_bind(deque_index, self));
  zx_set(self, "remove", zxv_bind(deque_remove, self));
  zx_set(self, "count", zxv_bind(deque_count, self));
  zx_set(self, "pop", zxv_bind(user_pop, self));
  zx_set(self, "clear", zxv_bind(deque_clear, self));
  return self;
}

static Value user_string(Value ctx, Value args);

static Value user_string_op(Value ctx, Value args) {
  Value obj = zx_get(ctx, 0), op = zx_get(ctx, 1), text = zx_get(obj, "data");
  if (zx_equal(op, "__str__")) {
    return text;
  }
  Value result;
  if (zx_equal(op, "__getitem__")) {
    result = deque_getitem(obj, args);
  } else if (zx_equal(op, "upper")) {
    result = zx_method(text, "toUpperCase");
  } else if (zx_equal(op, "lower")) {
    result = zx_method(text, "toLowerCase");
  } else if (zx_equal(op, "strip")) {
    result = zx_method(text, "trim");
  } else {
    result = zx_join(text, zx_get(args, 0));
  }
  return user_string(zx_null(), zx_list(result));
}

static Value user_string(Value ctx, Value args) {
  (void)ctx;
  Value arg = zx_get(args, 0);
  Value text = !py_absent(arg) && zxv_is_string(zx_get(arg, "data"))
                   ? zx_get(arg, "data")
                   : zxv_to_string(arg);
  Value self = zx_props("data", text, "_items", py_to_array(text));
  zx_set(self, "__len__", zxv_bind(deque_len, self));
  zx_set(self, "__iter__", zxv_bind(deque_iter, self));
  static const char *const ops[] = {"__str__", "__getitem__", "__add__",
                                    "upper",   "lower",       "strip"};
  for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); i++) {
    zx_set(self, ops[i], zxv_bind(user_string_op, zx_list(self, ops[i])));
  }
  return self;
}

/* Look up keys in live mappings from left to right. Enumeration retains the
 * order in which keys would first appear when updating from right to left. */
static Value chain_ctor(Value ctx, Value args);

static Value chain_op(Value ctx, Value args) {
  Value self = zx_get(ctx, 0), op = zx_get(ctx, 1), maps = zx_get(self, "maps"),
        first = zx_get(maps, 0), key = zx_get(args, 0);
  if (zx_equal(op, "new_child")) {
    return chain_ctor(zx_null(), zx_method(zx_list(zx_length(args) ? key : zx_object()),
                                           "concat", maps));
  }
  if (zx_equal(op, "__setitem__")) {
    Value value = zx_get(args, 1);
    if (py_is_map(first)) {
      zx_method(first, "set", key, value);
    } else if (!py_absent(zx_get(first, "__setitem__"))) {
      zx_method(first, "__setitem__", key, value);
    } else {
      zx_set(first, key, value);
    }
    return zx_null();
  }
  if (zx_equal(op, "get") || zx_equal(op, "__getitem__") ||
      zx_equal(op, "__contains__")) {
    for (int i = 0; i < zx_length(maps); i++) {
      Value map = zx_get(maps, i);
      int found = py_is_map(map) ? zx_truth(zx_method(map, "has", key))
                  : !py_absent(zx_get(map, "__contains__"))
                      ? zx_truth(zx_method(map, "__contains__", key))
                      : !zx_equal(zx_get(map, key), zx_undefined());
      if (found) {
        if (zx_equal(op, "__contains__")) {
          return zx_bool(1);
        }
        if (py_is_map(map)) {
          return zx_method(map, "get", key);
        }
        if (!py_absent(zx_get(map, "__getitem__"))) {
          return zx_method(map, "__getitem__", key);
        }
        return zx_get(map, key);
      }
    }
    if (zx_equal(op, "__contains__")) {
      return zx_bool(0);
    }
    if (zx_equal(op, "get")) {
      return zx_length(args) > 1 ? zx_get(args, 1) : zx_null();
    }
    py_throw_val("KeyError", key);
  }
  Value combined = od_ctor(zx_null(), zx_array());
  for (int i = (int)zx_length(maps) - 1; i >= 0; i--) {
    apply_items(combined, zx_get(maps, i), 0);
  }
  return zx_call(zx_get(combined, op));
}

static Value chain_ctor(Value ctx, Value args) {
  (void)ctx;
  Value maps = zx_length(args) ? py_to_array(args) : zx_list(zx_object());
  Value self = zx_props("maps", maps);
  static const char *const ops[] = {
      "__getitem__", "__setitem__", "__contains__", "get",      "keys",
      "items",       "values",      "__len__",      "__iter__", "new_child"};
  for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); i++) {
    zx_set(self, ops[i], zxv_bind(chain_op, zx_list(self, ops[i])));
  }
  return self;
}

static Value mapping_class(Value ctor, const char *kind) {
  zx_set(ctor, "fromkeys", zxv_bind(map_fromkeys, zx(kind)));
  return ctor;
}

static void zx_module_init(void) {
  zxv_export("ChainMap", zxv_bind(chain_ctor, zx_null()), "(...maps: any[]) => any");
  zxv_export("UserDict", zxv_bind(user_dict, zx_null()), "(initial?: any) => any");
  zxv_export("UserList", zxv_bind(user_list, zx_null()), "(items?: any) => any");
  zxv_export("UserString", zxv_bind(user_string, zx_null()), "(text: any) => any");
  zxv_export("deque", zxv_bind(deque_ctor, zxv_undefined()),
             "(iterable?: any, maxlen?: number | null) => any");
  zxv_export("Counter", mapping_class(zxv_bind(counter_ctor, zx_null()), "Counter"),
             "{ (iterable?: any): any; fromkeys(keys: any, value?: any): never }");
  zxv_export("defaultdict", mapping_class(zxv_bind(dd_ctor, zx_null()), "defaultdict"),
             "{ (default_factory?: any, items?: any): any; fromkeys(keys: any, "
             "value?: any): any }");
  zxv_export("OrderedDict", mapping_class(zxv_bind(od_ctor, zx_null()), "OrderedDict"),
             "{ (...args: any[]): any; fromkeys(keys: any, value?: any): any }");
  zxv_export("namedtuple", zxv_bind(namedtuple_ctor, zxv_undefined()),
             "(typename: string, field_names: any) => any");
}
