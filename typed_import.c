#include <zx.h>

/* Python floats are objects with an identity of their own. Packages written in
 * other languages expect plain numbers. Everything that leaves Python passes
 * send(), everything that comes back passes receive(). A list, dictionary or
 * record that holds floats or callbacks is represented by one lasting copy. Both
 * are brought to the same state whenever the value crosses and after each call. */

enum { DEEPEST = 200 };

static Value lookup(Value context, const char *table, Value key) {
  return zxv_method1(zx_get(context, table), "get", key);
}

static void remember(Value context, const char *table, Value key, Value value) {
  zxv_method2(zx_get(context, table), "set", key, value);
}

static int present(Value value) {
  return zxv_value_type(value) != ZXV_UNDEFINED;
}

static int scalar(Value value) {
  int type = zxv_value_type(value);
  return type <= ZXV_STRING || type == ZXV_NULL;
}

static int callable(Value value) {
  return zxv_value_type(value) == ZXV_FUNCTION;
}

/* What a weak collection takes as a key. Large integers are no references. */
static int reference(Value value) {
  int type = zxv_value_type(value);
  return type == ZXV_ARRAY || type == ZXV_OBJECT || type == ZXV_FUNCTION ||
         (type == ZXV_USERDATA && !zxv_equal(zxv_typeof(value), zx("bigint")));
}

static int promise(Value value) {
  return !scalar(value) && present(zxv_promise_info(value));
}

static int known(Value context, Value value) {
  return reference(value) && present(lookup(context, "known", value));
}

static int boxed(Value value) {
  return zxv_value_type(value) == ZXV_OBJECT &&
         zxv_equal(zx_get(value, "$python_float"), zx_bool(1));
}

enum { NO_CONTAINER, LIST, DICTIONARY, RECORD };

static int container(Value context, Value value) {
  int type = zxv_value_type(value);
  if (type == ZXV_ARRAY) {
    return LIST;
  }
  if (type != ZXV_OBJECT && type != ZXV_USERDATA) {
    return NO_CONTAINER;
  }
  if (zxv_truth(zxv_call1(zx_get(context, "isMap"), value))) {
    return DICTIONARY;
  }
  if (type != ZXV_OBJECT || present(zx_get(value, "$type"))) {
    return NO_CONTAINER;
  }
  Value prototype = zxv_get_prototype(value);
  return zxv_value_type(prototype) == ZXV_NULL ||
                 zxv_same(prototype, zx_get(context, "plain"))
             ? RECORD
             : NO_CONTAINER;
}

static Value members(Value context, Value value, int kind) {
  return kind == LIST         ? value
         : kind == DICTIONARY ? zxv_call1(zx_get(context, "entries"), value)
                              : zxv_keys(value);
}

static void too_deep(void) {
  zxv_throw(zxv_type_error(
      zx("a value passed from Python to a package is nested too deeply")));
}

/* Whether VALUE needs send(). OWNED values came from a package, so functions in
 * them are its own. */
static int carries(Value context, Value value, Value seen, int owned, int depth) {
  if (scalar(value)) {
    return 0;
  }
  if (boxed(value)) {
    return 1;
  }
  if (callable(value)) {
    return present(lookup(context, "raw", value)) ||
           (!owned && !known(context, value) && !present(zx_get(value, "$members")));
  }
  int kind = container(context, value);
  if (!kind) {
    return 0;
  }
  if (present(lookup(context, "sent", value))) {
    return 1;
  }
  if (depth > DEEPEST) {
    too_deep();
  }
  owned = known(context, value);
  Value items = members(context, value, kind);
  int length = zx_length(items);
  for (int i = 0; i < length; i++) {
    Value item = zx_get(items, i);
    if (kind == RECORD) {
      item = zx_get(value, item);
    }
    if (scalar(item)) {
      continue;
    }
    if (!present(seen)) {
      seen = zxv_new_set(zx_array());
      zxv_method1(seen, "add", value);
    }
    if (reference(item) && !callable(item)) {
      if (zxv_truth(zxv_method1(seen, "has", item))) {
        continue;
      }
      zxv_method1(seen, "add", item);
    }
    if (carries(context, item, seen, owned, depth + 1)) {
      return 1;
    }
  }
  return 0;
}

static Value send(Value context, Value value, Value seen, int owned);
static void synchronize(Value context, Value value, Value copy, Value seen);
static Value receive(Value context, Value value);

static Value send_result(Value context, Value result) {
  return carries(context, result, zxv_undefined(), 0, 0)
             ? send(context, result, zxv_new_set(zx_array()), 0)
             : result;
}

/* A new result for what CHANGE(context, value) makes of a later value. */
static Value changed(Value state, Value value) {
  Value outcome = zx_protect(zx_get(state, "change"), zx_get(state, "context"), value);
  zxv_awaitable_settle(zx_get(state, "result"), zx_get(outcome, 1),
                       !zx_truth(zx_get(outcome, 0)));
  return zxv_undefined();
}

static Value unchanged(Value state, Value error) {
  zxv_awaitable_settle(zx_get(state, "result"), error, 1);
  return zxv_undefined();
}

static Value later(Value context, Value source, Value change) {
  Value result = zxv_awaitable_new();
  zxv_awaitable_react(
      source, zxv_callback(changed), zxv_callback(unchanged),
      zxv_record("result", result, "context", context, "change", change));
  return result;
}

/* A package calls a Python function. */
static Value call_back(Value state, Value args) {
  Value context = zx_get(state, "context"), values = zx_array();
  int length = zx_length(args);
  for (int i = 0; i < length; i++) {
    zxv_append(values, receive(context, zx_get(args, i)));
  }
  Value result = zxv_invoke_values(zx_get(state, "function"), values);
  if (promise(result)) {
    return later(context, result, zxv_callback(send_result));
  }
  return send_result(context, result);
}

static Value outgoing(Value context, Value function) {
  Value view = lookup(context, "sent", function);
  if (!present(view)) {
    view = zxv_bind(call_back, zxv_record("context", context, "function", function));
    remember(context, "sent", function, view);
    remember(context, "origin", view, function);
  }
  return view;
}

static Value send(Value context, Value value, Value seen, int owned) {
  if (boxed(value)) {
    return zxv_method0(value, "valueOf");
  }
  if (callable(value)) {
    Value raw = lookup(context, "raw", value);
    if (present(raw)) {
      return raw;
    }
    return owned || known(context, value) || present(zx_get(value, "$members"))
               ? value
               : outgoing(context, value);
  }
  int kind = container(context, value);
  if (!kind) {
    return value;
  }
  Value copy = lookup(context, "sent", value);
  if (!present(copy)) {
    if (!carries(context, value, zxv_undefined(), owned, 0)) {
      return value;
    }
    copy = kind == LIST         ? zx_array()
           : kind == DICTIONARY ? zxv_new_map(zx_array())
                                : zx_object();
    remember(context, "sent", value, copy);
    remember(context, "origin", copy, value);
  }
  synchronize(context, value, copy, seen);
  return copy;
}

/* The members of a container in a row, keys before their values. */
static Value flat(Value context, Value value, int kind) {
  if (kind == LIST) {
    return zxv_range(value, 0, zx_length(value));
  }
  Value items = members(context, value, kind), row = zx_array();
  int length = zx_length(items);
  for (int i = 0; i < length; i++) {
    Value item = zx_get(items, i);
    zxv_append(row, kind == RECORD ? item : zx_get(item, 0));
    zxv_append(row, kind == RECORD ? zx_get(value, item) : zx_get(item, 1));
  }
  return row;
}

static int alike(Value a, Value b) {
  return zxv_same(a, b) ||
         (zxv_is_number(a) && zxv_is_number(b) && !zxv_equal(a, a) && !zxv_equal(b, b));
}

static int rows_alike(Value a, Value b) {
  int length = zx_length(a);
  if (length != zx_length(b)) {
    return 0;
  }
  for (int i = 0; i < length; i++) {
    if (!alike(zx_get(a, i), zx_get(b, i))) {
      return 0;
    }
  }
  return 1;
}

static void fill(Value copy, Value row, int kind) {
  int length = zx_length(row);
  if (kind == LIST) {
    zxv_splice(copy, 0, zx_length(copy), row);
    return;
  }
  if (kind == DICTIONARY) {
    zxv_method0(copy, "clear");
  } else {
    Value old = zxv_keys(copy);
    for (int i = 0; i < zx_length(old); i++) {
      zxv_delete_property(copy, zx_get(old, i));
    }
  }
  for (int i = 0; i < length; i += 2) {
    if (kind == DICTIONARY) {
      zxv_method2(copy, "set", zx_get(row, i), zx_get(row, i + 1));
    } else {
      zx_set(copy, zx_get(row, i), zx_get(row, i + 1));
    }
  }
}

/* Give VALUE the members of THEIRS, the package's row. OURS is what VALUE looks
 * like to a package, so members that still agree keep their Python objects. */
static void adopt(Value context, Value value, Value ours, Value theirs, int kind) {
  int length = zx_length(theirs), before = zx_length(ours);
  if (kind == LIST) {
    if (before > length) {
      zxv_splice(value, length, before - length, zx_array());
      before = length;
    }
    for (int i = 0; i < length; i++) {
      Value now = zx_get(theirs, i);
      if (i >= before) {
        zxv_append(value, receive(context, now));
      } else if (!alike(zx_get(ours, i), now)) {
        zx_set(value, i, receive(context, now));
      }
    }
    return;
  }
  Value left = zxv_new_map(zx_array()), row = flat(context, value, kind);
  for (int i = 0; i < length; i += 2) {
    zxv_method2(left, "set", zx_get(theirs, i), zx_get(theirs, i + 1));
  }
  for (int i = 0; i < before; i += 2) {
    Value name = zx_get(ours, i), key = zx_get(row, i);
    if (!zxv_truth(zxv_method1(left, "has", name))) {
      if (kind == RECORD) {
        zxv_delete_property(value, key);
      } else {
        zxv_method1(value, "delete", key);
      }
      continue;
    }
    Value now = zxv_method1(left, "get", name);
    zxv_method1(left, "delete", name);
    if (alike(zx_get(ours, i + 1), now)) {
      continue;
    }
    if (kind == RECORD) {
      zx_set(value, key, receive(context, now));
    } else {
      zxv_method2(value, "set", key, receive(context, now));
    }
  }
  Value added = zxv_call1(zx_get(context, "entries"), left);
  for (int i = 0; i < zx_length(added); i++) {
    Value pair = zx_get(added, i);
    Value key = receive(context, zx_get(pair, 0)),
          now = receive(context, zx_get(pair, 1));
    if (kind == RECORD) {
      zx_set(value, key, now);
    } else {
      zxv_method2(value, "set", key, now);
    }
  }
}

/* Python's container and the package's copy change independently. Compare both
 * with the state they last agreed on and bring the older one up to date. */
static void synchronize(Value context, Value value, Value copy, Value seen) {
  if (zxv_truth(zxv_method1(seen, "has", value))) {
    return;
  }
  zxv_method1(seen, "add", value);
  int kind = container(context, value), owned = known(context, value);
  Value ours = flat(context, value, kind);
  int length = zx_length(ours);
  for (int i = 0; i < length; i++) {
    Value item = zx_get(ours, i);
    if (!scalar(item)) {
      zx_set(ours, i, send(context, item, seen, owned));
    }
  }
  Value agreed = lookup(context, "agreed", copy);
  if (!present(agreed)) {
    fill(copy, ours, kind);
    remember(context, "agreed", copy, ours);
    return;
  }
  Value theirs = kind == LIST ? copy : flat(context, copy, kind);
  if (rows_alike(ours, theirs)) {
    if (!rows_alike(ours, agreed)) {
      remember(context, "agreed", copy, ours);
    }
    return;
  }
  if (rows_alike(theirs, agreed)) {
    fill(copy, ours, kind);
    remember(context, "agreed", copy, ours);
  } else if (rows_alike(ours, agreed)) {
    adopt(context, value, ours, theirs, kind);
    remember(context, "agreed", copy,
             kind == LIST ? flat(context, copy, kind) : theirs);
  } else {
    zxv_throw(zxv_type_error(
        zx("Python and a package both changed the same list, dictionary or record")));
  }
}

/* After a call only the package's side can bring news. What Python changed in a
 * callback crosses with the next call. */
static void collect(Value context, Value value, Value copy, Value seen) {
  Value agreed = lookup(context, "agreed", copy);
  int kind = container(context, value);
  if (!rows_alike(kind == LIST ? copy : flat(context, copy, kind), agreed)) {
    synchronize(context, value, copy, seen);
    return;
  }
  int length = zx_length(agreed);
  for (int i = 0; i < length; i++) {
    Value item = zx_get(agreed, i);
    if (scalar(item) || callable(item) || !reference(item) ||
        zxv_truth(zxv_method1(seen, "has", item))) {
      continue;
    }
    zxv_method1(seen, "add", item);
    Value origin = lookup(context, "origin", item);
    if (present(origin)) {
      collect(context, origin, item, seen);
    }
  }
}

static Value call_foreign(Value state, Value args);

/* A package function that Python holds. Static members and the prototype of a
 * class stay reachable, and every alias gives the same view. */
static Value incoming(Value context, Value function) {
  Value view = lookup(context, "views", function);
  if (!present(view)) {
    view = zxv_bind(call_foreign, zxv_record("context", context, "function", function));
    zxv_set_prototype(view, function);
    remember(context, "views", function, view);
    remember(context, "raw", view, function);
    remember(context, "known", view, zx(1));
    remember(context, "known", function, zx(1));
  }
  return view;
}

static Value receive(Value context, Value value) {
  if (scalar(value)) {
    return value;
  }
  if (promise(value)) {
    return later(context, value, zxv_callback(receive));
  }
  if (!reference(value)) {
    return value;
  }
  Value origin = lookup(context, "origin", value);
  if (present(origin)) {
    if (!callable(value)) {
      synchronize(context, origin, value, zxv_new_set(zx_array()));
    }
    return origin;
  }
  if (callable(value)) {
    return present(lookup(context, "raw", value)) || present(zx_get(value, "$members"))
               ? value
               : incoming(context, value);
  }
  if (zxv_is_array(value)) {
    Value length = zx(zx_length(value));
    if (!zxv_same(lookup(context, "known", value), length)) {
      remember(context, "known", value, length);
      for (int i = 0; i < zx_length(value); i++) {
        Value item = zx_get(value, i);
        if (reference(item) && !present(zx_get(item, "$type")) &&
            !present(lookup(context, "known", item))) {
          remember(context, "known", item, zx(1));
        }
      }
    }
  } else if (!present(zx_get(value, "$type"))) {
    remember(context, "known", value, zx(1));
  }
  return value;
}

static void finish(Value state) {
  Value context = zx_get(state, "context");
  Value from = zx_get(state, "args"), sent = zx_get(state, "sent");
  Value seen = zxv_new_set(zx_array());
  for (int i = 0; i < zx_length(from); i++) {
    Value old = zx_get(from, i);
    if (reference(old) && !callable(old) &&
        zxv_same(lookup(context, "sent", old), zx_get(sent, i))) {
      collect(context, old, zx_get(sent, i), seen);
    }
  }
}

static Value perform(Value state, Value args) {
  return zxv_call_this(zx_get(state, "function"), zx_get(state, "receiver"),
                       zx_get(state, "sent"));
}

static Value call(Value context, Value function, Value receiver, Value args) {
  int length = zx_length(args), copied = 0, containers = 0;
  Value sent = args, seen = zxv_undefined();
  for (int i = 0; i < length; i++) {
    Value item = zx_get(args, i), out = item;
    if (scalar(item)) {
      continue;
    }
    if (boxed(item)) {
      out = zxv_method0(item, "valueOf");
    } else if (carries(context, item, zxv_undefined(), 0, 0)) {
      if (!present(seen)) {
        seen = zxv_new_set(zx_array());
      }
      out = send(context, item, seen, 0);
      containers = containers || !callable(item);
    }
    if (!copied && !zxv_same(item, out)) {
      sent = zxv_range(args, 0, length);
      copied = 1;
    }
    if (copied) {
      zx_set(sent, i, out);
    }
  }
  if (!containers) {
    return receive(context, zxv_call_this(function, receiver, sent));
  }
  /* Changes count even when the call throws. */
  Value state = zxv_record("context", context, "function", function, "receiver",
                           receiver, "args", args, "sent", sent);
  Value result = zxv_protect(zxv_bind(perform, state));
  finish(state);
  if (!zxv_truth(zx_get(result, 0))) {
    zxv_throw(zx_get(result, 1));
  }
  return receive(context, zx_get(result, 1));
}

static Value call_foreign(Value state, Value args) {
  return call(zx_get(state, "context"), zx_get(state, "function"), zxv_undefined(),
              args);
}

static Value target(Value context, Value value) {
  Value raw = callable(value) ? lookup(context, "raw", value) : zxv_undefined();
  return present(raw) ? raw : value;
}

static Value api_receive(Value context, Value args) {
  return receive(context, zx_get(args, 0));
}

static Value api_send(Value context, Value args) {
  return send_result(context, zx_get(args, 0));
}

static Value api_target(Value context, Value args) {
  return target(context, zx_get(args, 0));
}

static Value api_method(Value context, Value args) {
  return call(context, zx_get(args, 1), zx_get(args, 0), zx_get(args, 2));
}

/* Every Python file of a program shares one boundary. The first one supplies
 * the weak collections, so that short-lived callbacks and lists can go. */
static Value boundary(Value state, Value args) {
  Value api = zx_get(state, "api");
  if (present(api)) {
    return api;
  }
  Value weak = zx_get(args, 0);
  Value context =
      zxv_record("known", zxv_call0(weak), "views", zxv_call0(weak), "raw",
                 zxv_call0(weak), "sent", zxv_call0(weak), "origin", zxv_call0(weak),
                 "agreed", zxv_call0(weak), "isMap", zx_get(args, 1), "entries",
                 zx_get(args, 2), "plain", zxv_get_prototype(zx_object()));
  api = zxv_record("known", zx_get(context, "known"), "receive",
                   zxv_bind(api_receive, context), "send", zxv_bind(api_send, context),
                   "target", zxv_bind(api_target, context), "method",
                   zxv_bind(api_method, context));
  zx_set(state, "api", api);
  return api;
}

static void zx_module_init(void) {
  zxv_export("boundary", zxv_bind(boundary, zx_import("./edge.c", "state")));
}
