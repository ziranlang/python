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

static Value claim(Value coroutine) {
  Value action = zx_get(coroutine, "$action");
  if (zx_truth(zx_get(coroutine, "$used"))) {
    if (py_absent(action)) {
      py_throw("RuntimeError", "cannot reuse already awaited coroutine");
    }
    py_throw("RuntimeError", zx_equal(action, "anext")
                                 ? "cannot reuse already awaited __anext__()/asend()"
                                 : "cannot reuse already awaited aclose()/athrow()");
  }
  zx_set(coroutine, "$used", zx_bool(1));
  return action;
}

static Value start(Value coroutine) {
  Value action = claim(coroutine);
  Value body = zx_get(coroutine, "$start");
  return py_absent(action) ? zxv_call0(body)
                           : zxv_call2(body, action, zx_get(coroutine, "$input"));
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

static Value deferred(Value body) {
  Value self = zx_props("$used", 0, "$awaits", 1, "$start", body);
  zx_set(self, "then", zxv_bind(then, self));
  zx_set(self, "__await__", zxv_bind(itself, self));
  return self;
}

static Value coroutine(Value body) {
  if (callable(body)) {
    return deferred(body);
  }
  Value self = deferred(zx_get(body, "run"));
  coroutine_methods(self, zx_get(body, "resume"));
  return self;
}

/* A selector loop advances the request with send(None) instead of waiting
 * through then(). Preserve the yielded Python value, even if it is awaitable. */
static Value resume_request(Value request, Value args) {
  Value method = zx_get(args, 0), value = zx_get(args, 1);
  if (zx_equal(method, "close")) {
    zx_set(request, "$used", zx_bool(1));
    return zx_null();
  }
  Value action = claim(request), input = zx_get(request, "$input");
  int close = zx_equal(action, "aclose");
  if (zx_equal(method, "throw")) {
    action = zx("athrow");
    input = zxv_bind(itself, value);
  } else if (!py_absent(value)) {
    if (!zx_equal(action, "anext")) {
      zx_set(request, "$used", zx_bool(0));
      py_throw("RuntimeError", "can't send non-None value to a just-started coroutine");
    }
    input = value;
  }
  Value resume = zx_get(zx_get(request, "$start"), "$step");
  Value step = zxv_call2(resume, action, input);
  if (close && !zx_truth(zx_get(step, "done"))) {
    py_throw("RuntimeError", "async generator ignored GeneratorExit");
  }
  Value registry = zx_import("./exception_registry.c", "registry");
  Value stop = zx_get(zx_get(registry, "types"), "StopIteration");
  zxv_throw(zx_truth(zx_get(step, "done")) ? zxv_call0(stop)
                                           : zxv_call1(stop, zx_get(step, "value")));
  return zx_undefined();
}

/* asend and athrow return single-use awaitables. Check the method signature at
 * the call site, but normalize the exception only when athrow actually resumes
 * a live generator. */
static Value generator_request(Value binding, Value args) {
  Value name = zx_get(binding, 1), keywords;
  size_t n = py_split_args(args, &keywords);
  int send = zx_equal(name, "asend"), inject = zx_equal(name, "athrow");
  int iter = zx_equal(name, "__aiter__"), advance = zx_equal(name, "__anext__");
  if (!py_absent(keywords)) {
    const char *prefix = iter || advance ? "wrapper "
                         : inject        ? ""
                                         : "async_generator.";
    py_throw_val("TypeError", zx_join(prefix, name, "() takes no keyword arguments"));
  }
  Value input = zx_null();
  if (inject) {
    if (n > 1) {
      py_deprecated("the (type, exc, tb) signature of athrow() is deprecated, use the "
                    "single-arg signature instead.");
    }
    input = n < 1 || n > 3 ? zx(n) : zxv_bind(injected_exception, args);
  } else if (n != (size_t)send) {
    if (iter || advance) {
      py_throw_val("TypeError", zx_join("expected 0 arguments, got ", py_digits(n)));
    }
    py_throw_val("TypeError", zx_join("async_generator.", name,
                                      send ? "() takes exactly one argument ("
                                           : "() takes no arguments (",
                                      py_digits(n), " given)"));
  } else if (send) {
    input = zx_get(args, 0);
  }
  if (iter) {
    return zx_get(binding, 0);
  }
  /* Each awaitable owns its pending input. Calling the shared resume function
   * from start avoids a separate argument list and bound callback per send. */
  Value start = zx_get(binding, 0);
  Value hook = zx_get(start, "$register");
  if (!py_absent(hook)) {
    zxv_call0(hook);
  }
  Value request = deferred(start);
  zx_set(request, "$action", send || advance ? zx("anext") : name);
  zx_set(request, "$input", input);
  coroutine_methods(request, zxv_bind(resume_request, request));
  return request;
}

static Value async_generator(Value resume) {
  Value self = zx_object();
  zx_set(self, "__aiter__", zxv_bind(generator_request, zx_list(self, "__aiter__")));
  const char *names[] = {"__anext__", "asend", "athrow", "aclose"};
  for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
    zx_set(self, names[i], zxv_bind(generator_request, zx_list(resume, names[i])));
  }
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
  zxv_export("asyncGenerator", zxv_callback(async_generator));
}
