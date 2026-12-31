#include "../records/keymap.h"
#include "py_args.h"
#include <string.h>

static Value wrap(Value table, Value type, Value repr, Value iterate_fn,
                  Value getitem_fn);

static int has_object_fields(Value value) {
  if (py_absent(value)) {
    return 0;
  }
  Value kind = zxv_typeof(value);
  return zx_equal(kind, "object") || zx_equal(kind, "function");
}

static int subtype(Value child, Value parent) {
  if (py_absent(child) || py_absent(parent)) {
    return 0;
  }
  if (zx_equal(child, parent)) {
    return 1;
  }
  Value bases = zx_get(child, "__bases__");
  if (!zxv_is_array(bases)) {
    Value base = zx_get(child, "__base__");
    return !py_absent(base) && !zx_equal(base, child) && subtype(base, parent);
  }
  for (size_t i = 0; i < (size_t)zx_length(bases); i++) {
    if (subtype(zx_get(bases, i), parent)) {
      return 1;
    }
  }
  return 0;
}

static Value key_equal(Value context, Value args) {
  Value left = zx_get(args, 0), right = zx_get(args, 1);
  if (zx_equal(left, right)) {
    return zx_bool(1);
  }
  if (zxv_is_string(left) && zxv_is_string(right)) {
    return zx_bool(0);
  }
  /* Tuple equality uses identity before element rich comparison, preserving
   * shared NaN keys and the short-circuit order of user callbacks. */
  if (zxv_is_array(left) && zxv_is_array(right) && zx_truth(zx_get(left, "$tuple")) &&
      zx_truth(zx_get(right, "$tuple"))) {
    if (!zx_equal(zx_length(left), zx_length(right))) {
      return zx_bool(0);
    }
    for (size_t i = 0; i < (size_t)zx_length(left); i++) {
      if (!zx_truth(key_equal(context, zx_list(zx_get(left, i), zx_get(right, i))))) {
        return zx_bool(0);
      }
    }
    return zx_bool(1);
  }
  int lo = has_object_fields(left), ro = has_object_fields(right);
  Value lt = lo ? zx_get(left, "$type") : zx_undefined();
  Value rt = ro ? zx_get(right, "$type") : zx_undefined();
  Value lm = lo ? zx_get(left, "__eq__") : zx_undefined();
  Value rm = ro ? zx_get(right, "__eq__") : zx_undefined();
  int lcall = zx_equal(zxv_typeof(lm), "function"),
      rcall = zx_equal(zxv_typeof(rm), "function");
  int reflected = rcall && !zx_equal(lt, rt) && subtype(rt, lt);
  Value ni = zx_get(context, "notimplemented"), truth = zx_get(context, "truth");
  if (reflected) {
    Value result = zx_method(right, "__eq__", left);
    if (!zx_equal(result, ni)) {
      return zxv_call1(truth, result);
    }
  }
  if (lcall) {
    Value result = zx_method(left, "__eq__", right);
    if (!zx_equal(result, ni)) {
      return zxv_call1(truth, result);
    }
  }
  if (rcall && !reflected) {
    Value result = zx_method(right, "__eq__", left);
    if (!zx_equal(result, ni)) {
      return zxv_call1(truth, result);
    }
  }
  if (lcall || rcall) {
    return zx_bool(0);
  }
  return zxv_call2(zx_get(context, "fallback"), left, right);
}

static Value sync_native(Value self, Value args) {
  (void)args;
  Value table = zx_get(self, "$dictionary"), native = zx_get(self, "$native"),
        seen = zx_get(self, "$native_entries"), before = zxv_table_changes(native);
  Value order = zx_get(table, "order");
  for (size_t i = 0; i < (size_t)zx_length(order); i++) {
    Value entry = zx_get(order, i);
    if (zx_truth(zx_get(entry, "live")) &&
        !zx_truth(zx_method(native, "has", zx_get(entry, "key")))) {
      zx_method(seen, "delete", zx_get(entry, "key"));
      km_remove_entry(table, entry);
    }
  }
  Value it = zx_method(native, "entries");
  for (;;) {
    Value current = zx_method(it, "next");
    if (zx_truth(zx_get(current, "done"))) {
      break;
    }
    Value pair = zx_get(current, "value"), key = zx_get(pair, 0),
          value = zx_get(pair, 1);
    Value entry = zx_method(seen, "get", key);
    if (py_absent(entry) || !zx_truth(zx_get(entry, "live"))) {
      Value hash = zxv_call1(zx_get(table, "hash"), key);
      entry = km_find(table, key, hash);
      if (zx_equal(entry, zx_undefined())) {
        entry = km_append(table, key, value, hash);
      } else if (!zx_equal(zx_get(entry, "key"), key)) {
        zx_method(native, "delete", key);
        key = zx_get(entry, "key");
        if (!zxv_is_string(key) && !zxv_is_number(key)) {
          zx_set(native, "$plainKeys", zx_bool(0));
        }
        zx_method(native, "set", key, value);
      }
      zx_method(seen, "set", key, entry);
    }
    zx_set(entry, "value", value);
  }
  /* A key the program deleted and wrote again sits at its new place in the Map
     while the table kept the old entry. When the live entries no longer follow
     the Map's order, the table takes the Map's order. */
  Value native_order = zx_array();
  Value it2 = zx_method(native, "entries");
  for (;;) {
    Value current = zx_method(it2, "next");
    if (zx_truth(zx_get(current, "done"))) {
      break;
    }
    Value entry = zx_method(seen, "get", zx_get(zx_get(current, "value"), 0));
    if (!py_absent(entry) && zx_truth(zx_get(entry, "live"))) {
      zx_method(native_order, "push", entry);
    }
  }
  int agree = 1;
  size_t live = 0;
  for (size_t i = 0; i < (size_t)zx_length(order); i++) {
    Value entry = zx_get(order, i);
    if (!zx_truth(zx_get(entry, "live"))) {
      continue;
    }
    if (!zx_equal(entry, zx_get(native_order, live++))) {
      agree = 0;
      break;
    }
  }
  if (agree && live != (size_t)zx_length(native_order)) {
    agree = 0;
  }
  if (!agree) {
    zx_set(table, "order", native_order);
  }
  /* Equality and hashing may run caller code that writes the Map again. Then
     the next access compares once more. */
  zx_set(self, "$changes",
         zx_equal(zxv_table_changes(native), before) ? before : zx_undefined());
  return table;
}

static Value table_of(Value self) {
  Value table = zx_get(self, "$dictionary"), native = zx_get(self, "$native");
  if (py_absent(native) ||
      zx_equal(zx_get(self, "$changes"), zxv_table_changes(native)) ||
      zx_truth(zx_get(self, "$syncing"))) {
    return table;
  }
  zx_set(self, "$syncing", zx_bool(1));
  Value result = zxv_protect(zx_get(self, "$sync_native"));
  zx_set(self, "$syncing", zx_bool(0));
  if (!zx_truth(zx_get(result, 0))) {
    zxv_throw(zx_get(result, 1));
  }
  return table;
}

/* The table and the Map took the same write. Unless somebody else wrote the
   Map since the last comparison, the two still agree. */
static void mirrored(Value self, Value native, Value before) {
  zx_set(self, "$changes",
         zx_equal(zx_get(self, "$changes"), before) ? zxv_table_changes(native)
                                                    : zx_undefined());
}

static void mirror_assignment(Value self, Value result, Value key, Value value) {
  Value native = zx_get(self, "$native");
  if (py_absent(native)) {
    return;
  }
  Value before = zxv_table_changes(native);
  if (zx_truth(zx_get(result, "found"))) {
    key = zx_get(result, "key");
  }
  if (!zxv_is_string(key) && !zxv_is_number(key)) {
    zx_set(native, "$plainKeys", zx_bool(0));
  }
  zx_method(native, "set", key, value);
  zx_method(zx_get(self, "$native_entries"), "set", key, zx_get(result, "entry"));
  mirrored(self, native, before);
}

static Value assign(Value self, Value key, Value value, int only_missing) {
  Value result = km_assign(table_of(self), key, value, only_missing);
  if (!only_missing || !zx_truth(zx_get(result, "found"))) {
    mirror_assignment(self, result, key, value);
  }
  return result;
}

static void mirror_deletion(Value self, Value result) {
  Value native = zx_get(self, "$native");
  if (py_absent(native) || !zx_truth(zx_get(result, "found"))) {
    return;
  }
  Value before = zxv_table_changes(native);
  zx_method(native, "delete", zx_get(result, "key"));
  zx_method(zx_get(self, "$native_entries"), "delete", zx_get(result, "key"));
  mirrored(self, native, before);
}

static Value erase(Value self, Value key) {
  Value result = km_erase(table_of(self), key);
  mirror_deletion(self, result);
  return result;
}

static Value start_iteration(Value self, Value source) {
  Value result = zxv_call1(zx_get(self, "$iterate"), source);
  if (zxv_is_array(result) || zxv_is_string(result)) {
    return zx_method(result, "values");
  }
  return result;
}

static Value start_pair(Value request, Value args) {
  (void)args;
  return start_iteration(zx_get(request, 0), zx_get(request, 1));
}

static Value call_next(Value it, Value args) {
  (void)args;
  return zx_method(it, "__next__");
}

static Value step(Value it) {
  if (zx_equal(zxv_typeof(zx_get(it, "next")), "function")) {
    return zx_method(it, "next");
  }
  if (zx_equal(zxv_typeof(zx_get(it, "__next__")), "function")) {
    Value result = zxv_protect(zxv_bind(call_next, it));
    if (zx_truth(zx_get(result, 0))) {
      return zx_props("done", zx_bool(0), "value", zx_get(result, 1));
    }
    Value error = zx_get(result, 1);
    if (zx_equal(zx_get(error, "kind"), "StopIteration")) {
      return zx_props("done", zx_bool(1));
    }
    zxv_throw(error);
  }
  py_throw_values(zx("TypeError"), zx("object is not an iterator"));
  return zx_null();
}

static void merge(Value self, Value source) {
  Value table = table_of(self);
  if (zx_equal(source, self)) {
    return;
  }
  Value other = has_object_fields(source) && !py_absent(zx_get(source, "$dictionary"))
                    ? table_of(source)
                    : zx_undefined();
  if (!py_absent(other)) {
    Value source_order = zx_get(other, "order");
    size_t source_size = (size_t)zx_number(zx_get(other, "size"));
    if (!source_size) {
      return;
    }
    size_t source_capacity = (size_t)zx_number(zx_get(other, "capacity"));
    if (zx_equal(zx_get(table, "size"), 0) &&
        source_size == (size_t)zx_length(source_order) &&
        (source_capacity == 8 || (source_capacity / 2) * 2 / 3 < source_size)) {
      Value clone = km_clone(other);
      Value fields[] = {zx("slots"), zx("capacity"), zx("usable"),
                        zx("order"), zx("size"),     zx("sequence")};
      for (size_t i = 0; i < sizeof fields / sizeof *fields; i++) {
        zx_set(table, fields[i], zx_get(clone, fields[i]));
      }
      zx_set(table, "version", zx_number(zx_get(table, "version")) + 1);
      Value order = zx_get(table, "order");
      for (size_t i = 0; i < (size_t)zx_length(order); i++) {
        Value entry = zx_get(order, i);
        mirror_assignment(self, km_result(entry), zx_get(entry, "key"),
                          zx_get(entry, "value"));
      }
      return;
    }
    size_t capacity = (size_t)zx_number(zx_get(table, "capacity"));
    if (capacity * 2 / 3 < source_size) {
      size_t total = (size_t)zx_number(zx_get(table, "size")) + source_size;
      km_resize(table, (total * 3 + 1) / 2);
    }
    Value order = zx_get(other, "order");
    size_t original_count = (size_t)zx_length(order);
    for (size_t i = 0; i < original_count; i++) {
      order = zx_get(table_of(source), "order");
      Value entry = zx_get(order, i);
      if (zx_truth(zx_get(entry, "live"))) {
        Value key = zx_get(entry, "key"), value = zx_get(entry, "value");
        Value result = km_assign_hash(table, key, value, zx_get(entry, "hash"), 0);
        mirror_assignment(self, result, key, value);
        if ((size_t)zx_length(zx_get(table_of(source), "order")) != original_count) {
          py_throw_values(zx("RuntimeError"), zx("dict mutated during update"));
        }
      }
    }
    return;
  }
  Value keys = has_object_fields(source) ? zx_get(source, "keys") : zx_undefined();
  int mapping = !zxv_is_array(source) && !zxv_is_string(source) &&
                py_absent(zx_get(source, "byteLength")) &&
                zx_equal(zxv_typeof(keys), "function");
  Value it = start_iteration(self, mapping ? zx_method(source, "keys") : source);
  size_t index = 0;
  for (;; index++) {
    Value item = step(it);
    if (zx_truth(zx_get(item, "done"))) {
      break;
    }
    Value key = zx_get(item, "value"), value;
    if (mapping) {
      value = zxv_call2(zx_get(self, "$getitem"), source, key);
    } else {
      Value started = zxv_protect(zxv_bind(start_pair, zx_list(self, key))),
            sequence = zx_array();
      if (!zx_truth(zx_get(started, 0))) {
        py_throw_values(zx("TypeError"),
                        zx_join("cannot convert dictionary update sequence element #",
                                zxv_to_string(zx((double)index)), " to a sequence"));
      }
      Value pair = zx_get(started, 1);
      for (;;) {
        Value current = step(pair);
        if (zx_truth(zx_get(current, "done"))) {
          break;
        }
        zx_method(sequence, "push", zx_get(current, "value"));
      }
      if (!zx_equal(zx_length(sequence), 2)) {
        py_throw_values(zx("ValueError"),
                        zx_join("dictionary update sequence element #",
                                zxv_to_string(zx((double)index)), " has length ",
                                zxv_to_string(zx((double)zx_length(sequence))),
                                "; 2 is required"));
      }
      key = zx_get(sequence, 0);
      value = zx_get(sequence, 1);
    }
    assign(self, key, value, 0);
  }
}

static Value update(Value self, Value args) {
  Value keywords;
  size_t n = py_split_args(args, &keywords);
  if (n > 1) {
    py_throw_values(zx("TypeError"), zx("update expected at most 1 argument"));
  }
  if (n) {
    merge(self, zx_get(args, 0));
  }
  if (!py_absent(keywords)) {
    Value names = zxv_keys(keywords);
    for (size_t i = 0; i < (size_t)zx_length(names); i++) {
      Value key = zx_get(names, i);
      assign(self, key, zx_get(keywords, key), 0);
    }
  }
  return zx_null();
}

static Value required(Value result, Value key) {
  if (!zx_truth(zx_get(result, "found"))) {
    py_throw_values(zx("KeyError"), key);
  }
  return zx_get(result, "value");
}

/* Refuses a wrong number of arguments. Operators that CPython calls through a wrapper
   do not say which method it was. */
static void refuse_count(const char *name, size_t n, size_t minimum, size_t maximum) {
  int one = minimum == 1 && maximum == 1, wrapper = 0;
  const char *wrappers[] = {"__setitem__", "__delitem__", "__len__",
                            "__iter__",    "__eq__",      "__ror__"};
  for (size_t i = 0; i < sizeof wrappers / sizeof *wrappers; i++) {
    wrapper |= !strcmp(name, wrappers[i]);
  }
  if (!wrapper && (one || !maximum)) {
    py_throw_val("TypeError", zx_join("dict.", name,
                                      one ? "() takes exactly one argument ("
                                          : "() takes no arguments (",
                                      py_digits(n), " given)"));
  }
  size_t limit = n < minimum ? minimum : maximum;
  py_throw_val("TypeError",
               zx_join(wrapper ? "" : name,
                       wrapper && maximum < 2 ? "expected " : " expected ",
                       minimum == maximum ? ""
                       : n < minimum      ? "at least "
                                          : "at most ",
                       py_digits(limit), limit == 1 ? " argument" : " arguments",
                       ", got ", py_digits(n)));
}

static size_t positional(Value args, const char *name, size_t minimum, size_t maximum) {
  Value keywords;
  size_t n = py_split_args(args, &keywords);
  if (!py_absent(keywords) && zx_length(zxv_keys(keywords))) {
    py_throw_val("TypeError", zx_join("dict.", name, "() takes no keyword arguments"));
  }
  if (n < minimum || n > maximum) {
    refuse_count(name, n, minimum, maximum);
  }
  return n;
}

/* A key the Map holds itself, and a Map that took no key whose equality is
   its own: the Map answers the point reads and writes itself, and the table
   catches up when a whole-view read needs it. */
static int plain_map(Value self, Value key) {
  Value native = zx_get(self, "$native"), marked;
  if (py_absent(native) || (!zxv_is_string(key) && !zxv_is_number(key))) {
    return 0;
  }
  marked = zx_get(native, "$plainKeys");
  return py_absent(marked) || zx_truth(marked);
}

/* Whether a write of KEY can go to the Map alone. While the table matches the Map, a
   write keeps both in step, or every later whole-view read would compare them all.
   NaN differs from itself, so only the table can tell two of them apart. */
static int map_ahead(Value self, Value key) {
  return plain_map(self, key) && zx_equal(key, key) &&
         !zx_equal(zx_get(self, "$changes"),
                   zxv_table_changes(zx_get(self, "$native")));
}

static Value getitem(Value self, Value args) {
  positional(args, "__getitem__", 1, 1);
  Value key = zx_get(args, 0);
  if (plain_map(self, key)) {
    Value native = zx_get(self, "$native");
    if (zx_truth(zx_method(native, "has", key))) {
      return zx_method(native, "get", key);
    }
    py_throw_values(zx("KeyError"), key);
    return zx_null();
  }
  return required(km_lookup(table_of(self), key), key);
}

static Value setitem(Value self, Value args) {
  positional(args, "__setitem__", 2, 2);
  Value key = zx_get(args, 0), value = zx_get(args, 1);
  if (map_ahead(self, key)) {
    zx_method(zx_get(self, "$native"), "set", key, value);
    return zx_null();
  }
  assign(self, key, value, 0);
  return zx_null();
}

static Value delitem(Value self, Value args) {
  positional(args, "__delitem__", 1, 1);
  Value key = zx_get(args, 0);
  if (map_ahead(self, key)) {
    Value native = zx_get(self, "$native");
    if (!zx_truth(zx_method(native, "has", key))) {
      py_throw_values(zx("KeyError"), key);
    }
    zx_method(native, "delete", key);
    return zx_null();
  }
  required(erase(self, key), key);
  return zx_null();
}

static Value contains(Value self, Value args) {
  positional(args, "__contains__", 1, 1);
  Value key = zx_get(args, 0);
  if (plain_map(self, key)) {
    return zx_bool(zx_truth(zx_method(zx_get(self, "$native"), "has", key)));
  }
  return zx_get(km_lookup(table_of(self), key), "found");
}

static Value length(Value self, Value args) {
  positional(args, "__len__", 0, 0);
  return zx_get(table_of(self), "size");
}

static Value get(Value self, Value args) {
  positional(args, "get", 1, 2);
  Value key = zx_get(args, 0);
  if (plain_map(self, key)) {
    Value native = zx_get(self, "$native");
    if (zx_truth(zx_method(native, "has", key))) {
      return zx_method(native, "get", key);
    }
    return zx_length(args) > 1 ? zx_get(args, 1) : zx_null();
  }
  Value result = km_lookup(table_of(self), key);
  return zx_truth(zx_get(result, "found")) ? zx_get(result, "value")
         : zx_length(args) > 1             ? zx_get(args, 1)
                                           : zx_null();
}

static Value setdefault(Value self, Value args) {
  positional(args, "setdefault", 1, 2);
  Value key = zx_get(args, 0),
        value = zx_length(args) > 1 ? zx_get(args, 1) : zx_null();
  if (plain_map(self, key)) {
    Value native = zx_get(self, "$native");
    if (zx_truth(zx_method(native, "has", key))) {
      return zx_method(native, "get", key);
    }
    zx_method(native, "set", key, value);
    return value;
  }
  Value result = assign(self, key, value, 1);
  return zx_truth(zx_get(result, "found")) ? zx_get(result, "value") : value;
}

static Value pop(Value self, Value args) {
  positional(args, "pop", 1, 2);
  Value key = zx_get(args, 0);
  if (plain_map(self, key)) {
    Value native = zx_get(self, "$native");
    if (zx_truth(zx_method(native, "has", key))) {
      Value value = zx_method(native, "get", key);
      zx_method(native, "delete", key);
      return value;
    }
    if (zx_length(args) > 1) {
      return zx_get(args, 1);
    }
    py_throw_values(zx("KeyError"), key);
    return zx_null();
  }
  Value table = table_of(self);
  Value result =
      zx_truth(zx_get(table, "size")) ? erase(self, key) : km_result(zx_undefined());
  if (!zx_truth(zx_get(result, "found")) && zx_length(args) > 1) {
    return zx_get(args, 1);
  }
  return required(result, key);
}

static Value popitem(Value self, Value args) {
  positional(args, "popitem", 0, 0);
  (void)args;
  Value table = table_of(self), order = zx_get(table, "order");
  size_t count = (size_t)zx_length(order);
  while (count) {
    Value entry = zx_get(order, --count);
    /* Drop removed entries at the end, or each call would pass them all again. */
    if (!zx_truth(zx_get(entry, "live"))) {
      zx_method(order, "pop");
      continue;
    }
    Value pair =
        py_tuple_from_array(zx_list(zx_get(entry, "key"), zx_get(entry, "value")));
    Value removed = km_remove_entry(table, entry);
    mirror_deletion(self, removed);
    return pair;
  }
  py_throw_values(zx("KeyError"), zx("popitem(): dictionary is empty"));
  return zx_null();
}

static Value clear(Value self, Value args) {
  positional(args, "clear", 0, 0);
  (void)args;
  km_clear(table_of(self));
  Value native = zx_get(self, "$native");
  if (!py_absent(native)) {
    Value before = zxv_table_changes(native);
    zx_method(native, "clear");
    zx_method(zx_get(self, "$native_entries"), "clear");
    mirrored(self, native, before);
  }
  return zx_null();
}

static Value copy(Value self, Value args) {
  positional(args, "copy", 0, 0);
  Value table = table_of(self), out;
  size_t used = (size_t)zx_number(zx_get(table, "size"));
  if (used && used >= (size_t)zx_length(zx_get(table, "order")) * 2 / 3) {
    out = km_clone(table);
  } else {
    out = km_new(zx_get(table, "hash"), zx_get(table, "equal"));
  }
  zx_set(out, "equal-context", zx_get(table, "equal-context"));
  zx_set(out, "viewtypes", zx_get(table, "viewtypes"));
  Value result = wrap(out, zx_get(self, "$type"), zx_get(self, "$repr"),
                      zx_get(self, "$iterate"), zx_get(self, "$getitem"));
  if (used && !zx_truth(zx_get(out, "size"))) {
    merge(result, self);
  }
  return result;
}

static Value native_next(Value self, Value args);

static Value iterator_self(Value self, Value args) {
  (void)args;
  return self;
}

static Value next(Value self, Value args) {
  (void)args;
  if (zx_truth(zx_get(self, "done"))) {
    py_throw_values(zx("StopIteration"), zx(""));
  }
  Value table = table_of(zx_get(self, "owner"));
  if (!zx_equal(zx_get(self, "size"), zx_get(table, "size"))) {
    py_throw_values(zx("RuntimeError"), zx("dictionary changed size during iteration"));
  }
  Value order = zx_get(table, "order");
  size_t pos = (size_t)zx_number(zx_get(self, "pos"));
  int reverse = zx_truth(zx_get(self, "reverse"));
  while (reverse ? pos > 0 : pos < (size_t)zx_length(order)) {
    size_t at = reverse ? --pos : pos++;
    zx_set(self, "pos", (double)pos);
    Value entry = zx_get(order, at);
    if (!zx_truth(zx_get(entry, "live"))) {
      continue;
    }
    Value remaining = zx_get(self, "remaining");
    if (!zx_truth(remaining)) {
      py_throw_values(zx("RuntimeError"),
                      zx("dictionary keys changed during iteration"));
    }
    zx_set(self, "remaining", zx_number(remaining) - 1);
    Value kind = zx_get(self, "kind");
    if (zx_equal(kind, 0)) {
      return zx_get(entry, "key");
    }
    if (zx_equal(kind, 1)) {
      return zx_get(entry, "value");
    }
    return py_tuple_from_array(zx_list(zx_get(entry, "key"), zx_get(entry, "value")));
  }
  zx_set(self, "done", zx_bool(1));
  py_throw_values(zx("StopIteration"), zx(""));
  return zx_null();
}

/* Read the live table through its owner on each step. Keeping a second order
 * array here would retain stale entries when the dictionary is rebuilt. */
static Value iterator(Value owner, int kind, int reverse) {
  Value table = table_of(owner), size = zx_get(table, "size");
  Value it = zx_props("owner", owner, "size", size, "remaining", size, "pos",
                      zx(reverse ? zx_length(zx_get(table, "order")) : 0), "reverse",
                      zx_bool(reverse), "kind", zx(kind), "done", zx_bool(0));
  zx_set(it, "$iteratorName",
         reverse ? (kind == 0   ? zx("dict_reversekeyiterator")
                    : kind == 1 ? zx("dict_reversevalueiterator")
                                : zx("dict_reverseitemiterator"))
                 : (kind == 0   ? zx("dict_keyiterator")
                    : kind == 1 ? zx("dict_valueiterator")
                                : zx("dict_itemiterator")));
  zx_set(it, "__iter__", zxv_bind(iterator_self, it));
  zx_set(it, "__next__", zxv_bind(next, it));
  zx_set(it, "next", zxv_bind(native_next, it));
  return it;
}

static Value iterate(Value self, Value args) {
  positional(args, "__iter__", 0, 0);
  return iterator(self, 0, 0);
}

static Value reversed(Value self, Value args) {
  positional(args, "__reversed__", 0, 0);
  return iterator(self, 0, 1);
}

static Value view_iter(Value self, Value args) {
  (void)args;
  return iterator(zx_get(self, "owner"), (int)zx_number(zx_get(self, "kind")), 0);
}

static Value view_reverse(Value self, Value args) {
  (void)args;
  return iterator(zx_get(self, "owner"), (int)zx_number(zx_get(self, "kind")), 1);
}

static Value view_length(Value self, Value args) {
  (void)args;
  return zx_get(table_of(zx_get(self, "owner")), "size");
}

static Value view_contains(Value self, Value args) {
  Value table = table_of(zx_get(self, "owner")), key = zx_get(args, 0);
  int kind = (int)zx_number(zx_get(self, "kind"));
  if (kind == 0) {
    return zx_get(km_lookup(table, key), "found");
  }
  if (kind == 2) {
    if (!zxv_is_array(key) || !zx_equal(zx_length(key), 2)) {
      return zx_bool(0);
    }
    Value result = km_lookup(table, zx_get(key, 0));
    if (!zx_truth(zx_get(result, "found"))) {
      return zx_bool(0);
    }
    Value value = zx_get(result, "value");
    return zx_bool(zx_equal(value, zx_get(key, 1)) ||
                   zx_truth(zxv_call2(zx_get(table, "equal"), value, zx_get(key, 1))));
  }
  Value order = zx_get(table, "order");
  for (size_t i = 0; i < (size_t)zx_length(order); i++) {
    Value entry = zx_get(order, i);
    if (!zx_truth(zx_get(entry, "live"))) {
      continue;
    }
    Value value = zx_get(entry, "value");
    if (zx_equal(value, key) ||
        zx_truth(zxv_call2(zx_get(table, "equal"), value, key))) {
      return zx_bool(1);
    }
  }
  return zx_bool(0);
}

static Value view_repr(Value self, Value args) {
  (void)args;
  Value values = zx_array(), it = view_iter(self, zx_array());
  for (;;) {
    Value current = step(it);
    if (zx_truth(zx_get(current, "done"))) {
      break;
    }
    zx_method(values, "push", zx_get(current, "value"));
  }
  Value kind = zx_get(self, "kind");
  Value name = zx_equal(kind, 0)   ? zx("dict_keys")
               : zx_equal(kind, 1) ? zx("dict_values")
                                   : zx("dict_items");
  return zx_join(name, "(", zxv_call1(zx_get(zx_get(self, "owner"), "$repr"), values),
                 ")");
}

static Value view(Value self, int kind) {
  Value result = zx_props("owner", self, "table", table_of(self), "kind", zx(kind));
  Value types = zx_get(table_of(self), "viewtypes");
  if (!py_absent(types)) {
    zx_set(result, "$type",
           zx_get(types, kind == 0   ? "keys"
                         : kind == 1 ? "values"
                                     : "items"));
  }
  zx_set(result, "__repr__", zxv_bind(view_repr, result));
  zx_set(result, "__str__", zxv_bind(view_repr, result));
  zx_set(result, "__iter__", zxv_bind(view_iter, result));
  zx_set(result, "__reversed__", zxv_bind(view_reverse, result));
  zx_set(result, "__len__", zxv_bind(view_length, result));
  zx_set(result, "__contains__", zxv_bind(view_contains, result));
  return result;
}

static Value keys(Value self, Value args) {
  positional(args, "keys", 0, 0);
  (void)args;
  return view(self, 0);
}

static Value values(Value self, Value args) {
  positional(args, "values", 0, 0);
  (void)args;
  return view(self, 1);
}

static Value items(Value self, Value args) {
  positional(args, "items", 0, 0);
  (void)args;
  return view(self, 2);
}

static Value render(Value self, Value args) {
  (void)args;
  Value parts = zx_array(), order = zx_get(table_of(self), "order"),
        repr = zx_get(self, "$repr");
  for (size_t i = 0; i < (size_t)zx_length(order); i++) {
    Value entry = zx_get(order, i);
    if (!zx_truth(zx_get(entry, "live"))) {
      continue;
    }
    Value key = zxv_call1(repr, zx_get(entry, "key")),
          value = zxv_call1(repr, zx_get(entry, "value"));
    zx_method(parts, "push", zx_join(key, ": ", value));
  }
  return zx_join("{", zx_method(parts, "join", ", "), "}");
}

static Value repr(Value self, Value args) {
  (void)args;
  if (zx_truth(zx_get(self, "$printing"))) {
    return zx("{...}");
  }
  zx_set(self, "$printing", zx_bool(1));
  Value result = zxv_protect(zxv_bind(render, self));
  zx_set(self, "$printing", zx_bool(0));
  if (!zx_truth(zx_get(result, 0))) {
    zxv_throw(zx_get(result, 1));
  }
  return zx_get(result, 1);
}

static Value empty_like(Value self) {
  Value table = table_of(self);
  Value out = km_new(zx_get(table, "hash"), zx_get(table, "equal"));
  zx_set(out, "equal-context", zx_get(table, "equal-context"));
  zx_set(out, "viewtypes", zx_get(table, "viewtypes"));
  return wrap(out, zx_get(self, "$type"), zx_get(self, "$repr"),
              zx_get(self, "$iterate"), zx_get(self, "$getitem"));
}

static Value fromkeys(Value self, Value args) {
  size_t n = positional(args, "fromkeys", 1, 2);
  Value out = empty_like(self), it = start_iteration(self, zx_get(args, 0));
  Value value = n > 1 ? zx_get(args, 1) : zx_null();
  for (;;) {
    Value current = step(it);
    if (zx_truth(zx_get(current, "done"))) {
      break;
    }
    km_assign(table_of(out), zx_get(current, "value"), value, 0);
  }
  return out;
}

static Value equal(Value self, Value args) {
  positional(args, "__eq__", 1, 1);
  Value other = zx_get(args, 0);
  if (!has_object_fields(other) || py_absent(zx_get(other, "$dictionary"))) {
    return zx_get(self, "$notimplemented");
  }
  Value table = table_of(self), right = table_of(other);
  if (!zx_equal(zx_get(table, "size"), zx_get(right, "size"))) {
    return zx_bool(0);
  }
  Value order = zx_get(table, "order");
  for (size_t i = 0; i < (size_t)zx_length(order); i++) {
    Value entry = zx_get(order, i);
    if (!zx_truth(zx_get(entry, "live"))) {
      continue;
    }
    Value found = km_find(right, zx_get(entry, "key"), zx_get(entry, "hash"));
    if (zx_equal(found, zx_undefined())) {
      return zx_bool(0);
    }
    Value a = zx_get(entry, "value"), b = zx_get(found, "value");
    if (!zx_equal(a, b) && !zx_truth(zxv_call2(zx_get(table, "equal"), a, b))) {
      return zx_bool(0);
    }
  }
  return zx_bool(1);
}

static Value union_right(Value self, Value args) {
  positional(args, "__ror__", 1, 1);
  Value other = zx_get(args, 0);
  if (!has_object_fields(other) || py_absent(zx_get(other, "$dictionary"))) {
    return zx_get(self, "$notimplemented");
  }
  Value out = copy(self, zx_array());
  merge(out, other);
  return out;
}

static Value union_left(Value self, Value args) {
  positional(args, "union_left", 1, 1);
  Value other = zx_get(args, 0);
  if (!has_object_fields(other) || py_absent(zx_get(other, "$dictionary"))) {
    return zx_get(self, "$notimplemented");
  }
  Value out = copy(other, zx_array());
  merge(out, self);
  return out;
}

static Value union_inplace(Value self, Value args) {
  positional(args, "ior", 1, 1);
  merge(self, zx_get(args, 0));
  return self;
}

static Value native_set(Value self, Value args) {
  assign(self, zx_get(args, 0), zx_get(args, 1), 0);
  return self;
}

static Value native_delete(Value self, Value args) {
  return zx_get(erase(self, zx_get(args, 0)), "found");
}

static Value native_next(Value self, Value args) {
  (void)args;
  Value result = zxv_protect(zxv_bind(next, self));
  if (zx_truth(zx_get(result, 0))) {
    return zx_props("done", zx_bool(0), "value", zx_get(result, 1));
  }
  Value error = zx_get(result, 1);
  if (zx_equal(zx_get(error, "kind"), "StopIteration")) {
    return zx_props("done", zx_bool(1));
  }
  zxv_throw(error);
  return zx_null();
}

static Value entries(Value self, Value args) {
  (void)args;
  return iterator(self, 2, 0);
}

static Value wrap(Value table, Value type, Value repr_function, Value iterate_fn,
                  Value getitem_fn) {
  Value self = zx_props(
      "$dictionary", table, "$type", type, "$repr", repr_function, "$notimplemented",
      zx_get(zx_get(table, "equal-context"), "notimplemented"), "$iterate", iterate_fn,
      "$getitem", getitem_fn, "__hash__", zx_null());
#define METHOD(name, fn) zx_set(self, name, zxv_bind(fn, self))
  METHOD("__getitem__", getitem);
  METHOD("__setitem__", setitem);
  METHOD("__delitem__", delitem);
  METHOD("__contains__", contains);
  METHOD("__len__", length);
  METHOD("__iter__", iterate);
  METHOD("__reversed__", reversed);
  METHOD("__repr__", repr);
  METHOD("__str__", repr);
  METHOD("get", get);
  METHOD("setdefault", setdefault);
  METHOD("pop", pop);
  METHOD("popitem", popitem);
  METHOD("fromkeys", fromkeys);
  METHOD("__eq__", equal);
  METHOD("__or__", union_right);
  METHOD("__ror__", union_left);
  METHOD("__ior__", union_inplace);
  METHOD("set", native_set);
  METHOD("delete", native_delete);
  METHOD("has", contains);
  METHOD("entries", entries);
  METHOD("update", update);
  METHOD("clear", clear);
  METHOD("copy", copy);
  METHOD("keys", keys);
  METHOD("values", values);
  METHOD("items", items);
#undef METHOD
  zxv_define_property(self, zx("size"), zx_props("get", zxv_bind(length, self)));
  return self;
}

static Value create(Value context, Value args) {
  (void)context;
  Value equality = zx_props("fallback", zx_get(args, 1), "truth", zx_get(args, 4),
                            "notimplemented", zx_get(args, 5));
  Value table = km_new(zx_get(args, 0), zxv_bind(key_equal, equality));
  zx_set(table, "equal-context", equality);
  zx_set(table, "viewtypes", zx_get(args, 8));
  return wrap(table, zx_get(args, 2), zx_get(args, 3), zx_get(args, 6),
              zx_get(args, 7));
}

static Value adopt(Value context, Value args) {
  (void)context;
  Value self = zx_get(args, 0);
  zx_set(self, "$native", zx_get(args, 1));
  zx_set(self, "$native_entries", zxv_new_map(zx_array()));
  /* Retain the protected callback like the adapter's other bound methods. */
  zx_set(self, "$sync_native", zxv_bind(sync_native, self));
  table_of(self);
  return self;
}

/* Expose a Python dictionary through the existing generic Map boundary without
 * recomputing stored hashes. Generic SDK aliases keep their native identity. */
static Value mapping(Value context, Value args) {
  (void)context;
  Value self = zx_get(args, 0), native = zx_get(self, "$native");
  if (!py_absent(native)) {
    return native;
  }
  Value table = table_of(self), order = zx_get(table, "order");
  native = zxv_new_map(zx_array());
  Value seen = zxv_new_map(zx_array());
  for (size_t i = 0; i < (size_t)zx_length(order); i++) {
    Value entry = zx_get(order, i);
    if (!zx_truth(zx_get(entry, "live"))) {
      continue;
    }
    Value key = zx_get(entry, "key");
    if (!zxv_is_string(key) && !zxv_is_number(key)) {
      zx_set(native, "$plainKeys", zx_bool(0));
    }
    zx_method(native, "set", key, zx_get(entry, "value"));
    zx_method(seen, "set", key, entry);
  }
  zx_set(self, "$native", native);
  zx_set(self, "$native_entries", seen);
  zx_set(self, "$sync_native", zxv_bind(sync_native, self));
  zx_set(self, "$syncing", zx_bool(0));
  zx_set(self, "$changes", zxv_table_changes(native));
  return native;
}

/* Most keys are text. The other ones ask the program's hash function. */
static Value hash_key(Value hash, Value args) {
  Value key = zx_get(args, 0);
  return zxv_is_string(key) ? zxv_text_hash(key) : zxv_call1(hash, key);
}

static Value primitive_hash(Value context, Value args) {
  (void)context;
  return zxv_bind(hash_key, zx_get(args, 0));
}

static void zx_module_init(void) {
  zxv_export("primitiveHash", zxv_bind(primitive_hash, zx_null()));
  zxv_export("mapping", zxv_bind(mapping, zx_null()));
  zxv_export("adopt", zxv_bind(adopt, zx_null()));
  zxv_export("create", zxv_bind(create, zx_null()));
}
