#include <zx.h>

/* Python floats retain object identity in dynamic arguments. Only a declared
 * numeric slot requires the primitive payload at a foreign call boundary. */
static Value invoke_typed(Value function, Value args) {
  for (int i = 0; i < zx_length(args); i++) {
    Value value = zx_get(args, i);
    if (zxv_value_type(value) == ZXV_OBJECT &&
        zxv_parameter_type(function, zx(i)) == ZXV_NUMBER &&
        zxv_equal(zx_get(value, "$python_float"), zx_bool(1))) {
      zx_set(args, i, zxv_method0(value, "valueOf"));
    }
  }
  return zxv_invoke_values(function, args);
}

/* Share a view across aliases, including a subsequent from-import. */
static Value adapt(Value cache, Value function) {
  if (!zxv_is_closure(function)) {
    return function;
  }
  Value prior = zxv_method1(cache, "get", function);
  if (!zxv_equal(prior, zxv_undefined())) {
    return prior;
  }
  for (int i = 0;; i++) {
    double type = zxv_parameter_type(function, zx(i));
    if (type < 0) {
      return function;
    }
    if (type == ZXV_NUMBER) {
      Value bound = zxv_bind(invoke_typed, function);
      zxv_method2(cache, "set", function, bound);
      return bound;
    }
  }
}

static Value imported(Value cache, Value args) {
  return adapt(cache, zx_get(args, 0));
}

static Value namespace_view(Value cache, Value args) {
  Value source = zx_get(args, 0);
  Value prior = zxv_method1(cache, "get", source);
  if (!zxv_equal(prior, zxv_undefined())) {
    return prior;
  }
  Value keys = zxv_keys(source);
  Value view = zx_object();
  int changed = 0;
  for (int i = 0; i < zx_length(keys); i++) {
    Value key = zx_get(keys, i);
    Value original = zx_get(source, key);
    Value adapted = adapt(cache, original);
    if (zxv_is_closure(original) && !zxv_equal(original, adapted)) {
      changed = 1;
    }
    zx_set(view, key, adapted);
  }
  if (!changed) {
    view = source;
  }
  zxv_method2(cache, "set", source, view);
  return view;
}

static void zx_module_init(void) {
  Value cache = zxv_new_map(zx_array());
  zxv_export("member", zxv_bind(imported, cache));
  zxv_export("namespaceView", zxv_bind(namespace_view, cache));
}
