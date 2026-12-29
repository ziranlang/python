/* What Python's `await` takes: a coroutine, an asyncio future, an object with
 * __await__ or a promise of another language. Each becomes an awaitable of the
 * engine. Coroutines and futures also have a "then" for JavaScript's `await`; an
 * object of the program with a "then" is nothing to wait for. */
#include "py_coroutine.h"
#include <zx.h>

static int callable(Value value) {
  return zx_equal(zxv_typeof(value), "function");
}

static Value done(Value target, Value args) {
  zxv_awaitable_settle(target, zx_get(args, 0), 0);
  return zx_undefined();
}

static Value failed(Value target, Value args) {
  zxv_awaitable_settle(target, zx_get(args, 0), 1);
  return zx_undefined();
}

/* Coroutines */

static Value start(Value coroutine) {
  if (zx_truth(zx_get(coroutine, "$used"))) {
    py_throw("RuntimeError", "cannot reuse already awaited coroutine");
  }
  zx_set(coroutine, "$used", zx_bool(1));
  return zxv_call0(zx_get(coroutine, "$start"));
}

static void pass_value(Value calls, Value value) {
  zxv_call1(zx_get(calls, 0), value);
}

static void pass_error(Value calls, Value error) {
  zxv_call1(zx_get(calls, 1), error);
}

static Value then(Value coroutine, Value calls) {
  zxv_awaitable_react(start(coroutine), zxv_callback(pass_value),
                      zxv_callback(pass_error), calls);
  return zx_undefined();
}

static Value itself(Value coroutine, Value args) {
  (void)args;
  return coroutine;
}

/* A coroutine that calls START, an async function, when something waits for it. */
static Value coroutine(Value body) {
  Value self = zx_props("$used", 0, "$awaits", 1);
  if (callable(body)) {
    zx_set(self, "$start", body);
  } else {
    zx_set(self, "$start", zx_get(body, "run"));
    coroutine_methods(self, zx_get(body, "resume"));
  }
  zx_set(self, "then", zxv_bind(then, self));
  zx_set(self, "__await__", zxv_bind(itself, self));
  return self;
}

/* Objects with __await__ */

static Value awaitable(Value value);

/* The iterator's next step, as [whether it ended, value]. */
static Value step(Value iterator, Value error, Value stopped) {
  int python = !callable(zx_get(iterator, "next"));
  if (zx_truth(stopped)) {
    Value give = zx_get(iterator, "throw");
    if (!callable(give)) {
      zxv_throw(error);
    }
    Value result = zxv_call_this(give, iterator, zx_list(error));
    return python ? zx_list(0, result)
                  : zx_list(zx_get(result, "done"), zx_get(result, "value"));
  }
  if (python) {
    return zx_list(0, zx_method(iterator, "__next__"));
  }
  Value result = zxv_call_this(zx_get(iterator, "next"), iterator, zx_list(zx_null()));
  return zx_list(zx_get(result, "done"), zx_get(result, "value"));
}

static void resume(Value run, Value value);
static void stop(Value run, Value error);

static void end(Value run, Value value) {
  zxv_awaitable_settle(zx_get(run, 1), py_absent(value) ? zx_null() : value, 0);
}

/* Runs an iterator from __await__, which gives one thing to wait for after another. A
 * bare `yield` lets other work go first. RUN is [iterator, awaitable]. */
static void drive(Value run, Value error, int stopped) {
  Value next = zx_protect(zxv_callback(step), zx_get(run, 0), error, zx_bool(stopped));
  Value result = zx_get(next, 1);
  if (!zx_truth(zx_get(next, 0))) {
    if (!py_absent(result) && zx_equal(zx_get(result, "kind"), "StopIteration")) {
      end(run, zx_get(result, "value"));
    } else {
      zxv_awaitable_settle(zx_get(run, 1), result, 1);
    }
    return;
  }
  Value item = zx_get(result, 1);
  if (zx_truth(zx_get(result, 0))) {
    end(run, item);
    return;
  }
  Value wait = py_absent(item) ? zx_list(1, zxv_delay(zx(0)))
                               : zx_protect(zxv_callback(awaitable), item);
  if (zx_truth(zx_get(wait, 0))) {
    zxv_awaitable_react(zx_get(wait, 1), zxv_callback(resume), zxv_callback(stop), run);
  } else {
    drive(run, zx_get(wait, 1), 1);
  }
}

static void resume(Value run, Value value) {
  (void)value;
  drive(run, zx_undefined(), 0);
}

static void stop(Value run, Value error) {
  drive(run, error, 1);
}

static int promise(Value value) {
  return zxv_value_type(value) == ZXV_USERDATA &&
         zx_equal(zxv_userdata_class(value), "Promise");
}

static Value awaitable(Value value) {
  if (promise(value)) {
    return value;
  }
  if (!py_absent(value) && zx_equal(zxv_typeof(value), "object")) {
    if (!py_absent(zx_get(value, "$start"))) {
      return start(value);
    }
    Value method = zx_get(value, "__await__"), target = zxv_awaitable_new();
    if (zx_truth(zx_get(value, "$awaits"))) {
      zxv_call_this(zx_get(value, "then"), value,
                    zx_list(zxv_bind(done, target), zxv_bind(failed, target)));
      return target;
    }
    if (callable(method)) {
      Value iterator = zx_method(value, "__await__");
      if (!py_absent(iterator) && zx_truth(zx_get(iterator, "$awaits"))) {
        return awaitable(iterator);
      }
      if (py_absent(iterator) || !(callable(zx_get(iterator, "next")) ||
                                   callable(zx_get(iterator, "__next__")))) {
        py_throw_val("TypeError",
                     zxv_concat(zx("__await__() returned non-iterator of type '"),
                                zxv_concat(py_type_name(iterator), zx("'"))));
      }
      drive(zx_list(iterator, target), zx_undefined(), 0);
      return target;
    }
  }
  Value name = callable(value) ? zx("function") : py_type_name(value);
  py_throw_val("TypeError", zxv_concat(zxv_concat(zx("object "), name),
                                       zx(" can't be used in 'await' expression")));
  return zx_undefined();
}

static void keep(Value wait, Value value) {
  zx_set(wait, "value", value);
}

static void keep_none(Value wait, Value error) {
  (void)wait;
  (void)error;
}

/* `yield from x.__await__()`: what to wait for, and its value once it has come. */
static Value outcome(Value value) {
  Value waited = awaitable(value);
  Value wait = zx_props("awaitable", waited, "value", zx_null());
  zxv_awaitable_react(waited, zxv_callback(keep), zxv_callback(keep_none), wait);
  return wait;
}

static void zx_module_init(void) {
  zxv_export("outcome", zxv_callback(outcome));
  zxv_export("awaitable", zxv_callback(awaitable));
  zxv_export("coroutine", zxv_callback(coroutine));
}
