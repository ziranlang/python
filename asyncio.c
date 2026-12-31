/* Python's asyncio on one loop, which runs one callback after another.
 *
 * Every callback waits for a delay of 0 ms. These delays end in order, and one
 * ends only when no other work is ready. So whatever a task does up to its next
 * wait happens within one callback, and tasks take turns as in CPython. */
#include "py_coroutine.h"
#include "py_text.h"
#include <stdio.h>
#include <zx.h>

enum { PENDING, DONE, FAILED, CANCELLED };

/* The longest delay of the runner. A longer sleep takes several. */
#define LONGEST_DELAY 2147483647.0

static Value cancel(Value self, Value message);
static Value new_task(Value loop, Value coroutine, Value name, Value context);

static Value error(const char *name, Value message) {
  Value registry = zx_import("./exception_registry.c", "registry");
  Value type = zx_get(zx_get(registry, "types"), name);
  return py_absent(message) ? zxv_call0(type) : zxv_call1(type, message);
}

/* What an error message calls a value that has the wrong type. */
static Value type_name(Value value) {
  if (py_absent(value)) {
    return zx("NoneType");
  }
  Value type = zx_get(value, "$type");
  if (!py_absent(type)) {
    return zx_get(type, "__name__");
  }
  if (zxv_is_array(value)) {
    return zx(zx_truth(zx_get(value, "$tuple")) ? "tuple" : "list");
  }
  return zx(zxv_is_string(value) ? "str" : "object");
}

static Value shown(Value value) {
  if (py_absent(value)) {
    return zx("None");
  }
  if (zx_equal(zxv_typeof(value), "boolean")) {
    return zx(zx_truth(value) ? "True" : "False");
  }
  if (py_is_real(value)) {
    return py_number_repr(value);
  }
  if (zxv_is_string(value)) {
    return zxv_concat(zxv_concat(zx("'"), value), zx("'"));
  }
  return zxv_concat(zxv_concat(zx("<"), type_name(value)), zx(" object>"));
}

static void require_coroutine(int valid, const char *kind, Value value) {
  if (!valid) {
    py_throw_val(kind, zxv_concat(zx("a coroutine was expected, got "), shown(value)));
  }
}

static int state_of(Value self) {
  return (int)zx_number(zx_get(self, "$state"));
}

/* Callbacks: a call is a function and its two arguments. */

static void run_call(Value call, Value ignored) {
  (void)ignored;
  zxv_call2(zx_get(call, 0), zx_get(call, 1), zx_get(call, 2));
}

static void next_turn(Value callback, Value data) {
  zxv_awaitable_react(zxv_delay(zx(0)), callback, callback, data);
}

static void call_soon(Value call) {
  next_turn(zxv_callback(run_call), call);
}

/* Futures: the results that tasks, sleeps and gather wait for. */

/* Explicit loops drain their own ready queues. Keep internal task wakeups
 * on the runner, but send public callbacks to the future's actual owner. */
static void schedule_callback(Value self, Value call) {
  Value enqueue = zx_get(self, "$enqueue");
  if (!py_absent(enqueue) && zx_truth(zx_get(call, 3))) {
    zxv_call2(enqueue, zx_get(call, 1), zx_get(call, 2));
  } else {
    call_soon(call);
  }
}

static void finish(Value self, int state, Value value) {
  if (state_of(self) != PENDING) {
    return;
  }
  Value callbacks = zx_get(self, "$callbacks");
  if (state == FAILED) {
    /* An explicit loop catches the exception in its driver before rejecting
     * the task. Restore the traceback saved as the user coroutine unwound. */
    Value coro = zx_get(self, "$stackCoro");
    Value trace = py_absent(coro) ? zx_null() : zx_get(coro, "$trace");
    if (!py_absent(trace)) {
      zx_set(value, "__traceback__", trace);
      zx_set(self, "$savedTrace", trace);
      zx_set(coro, "$trace", zx_null());
    }
  }
  zx_set(self, "$state", state);
  zx_set(self, "$value", value);
  zx_set(self, "$callbacks", zx_array());
  for (int i = 0; i < zx_length(callbacks); i++) {
    schedule_callback(self, zx_get(callbacks, i));
  }
}

/* Somebody has the error of the task SELF now, so it isn't lost. */
static void mark_retrieved(Value self) {
  if (state_of(self) == FAILED) {
    zx_set(self, "$retrieved", zx_bool(1));
  }
}

/* The tasks of FAILED whose error nobody has asked for. */
static Value never_retrieved(Value failed) {
  Value left = zx_array();
  for (int i = 0; i < zx_length(failed); i++) {
    if (!zx_truth(zx_get(zx_get(failed, i), "$retrieved"))) {
      zxv_append(left, zx_get(failed, i));
    }
  }
  return left;
}

static void add_failed(Value loop, Value task) {
  enum { SOME = 32 };

  Value failed = zx_get(loop, "$failed");
  if (zx_length(failed) >= SOME * 2 && zx_length(failed) % SOME == 0) {
    failed = never_retrieved(failed);
    zx_set(loop, "$failed", failed);
  }
  zxv_append(failed, task);
}

static Value error_line(Value value) {
  Value kind = zx_get(value, "kind"), message = zx_get(value, "message");
  if (py_absent(kind)) {
    kind = zx_get(value, "name"); /* An error of another language. */
  }
  Value line = py_absent(kind) ? zx("Exception") : kind;
  if (py_absent(message) || (zxv_is_string(message) && !zx_length(message))) {
    return line;
  }
  return zxv_concat(
      zxv_concat(line, zx(": ")),
      zxv_is_string(message) && !zx_equal(kind, "KeyError") ? message : shown(message));
}

/* CPython says this when it frees such a task. Here it is said when the loop ends. */
static void report_failed(Value loop) {
  Value lost = never_retrieved(zx_get(loop, "$failed"));
  zx_set(loop, "$failed", zx_array());
  for (int i = 0; i < zx_length(lost); i++) {
    Value task = zx_get(lost, i);
    Value text = zxv_concat(zx("Task exception was never retrieved\nfuture: "
                               "<Task finished name='"),
                            zxv_to_string(zx_get(task, "$name")));
    text = zxv_concat(text, zx("'>\n"));
    text = zxv_concat(text, error_line(zx_get(task, "$value")));
    char *bytes = py_cstr(zxv_concat(text, zx("\n")), NULL);
    fputs(bytes, stderr);
    free(bytes);
  }
}

/* A failed result transfers its original traceback to the first caller.
 * Later calls raise the same exception again from a fresh call site. */
static Value outcome_value(Value self, int state) {
  Value value = zx_get(self, "$value");
  if (state != FAILED) {
    return value;
  }
  Value trace = zx_get(self, "$savedTrace");
  if (!zx_equal(trace, zx_undefined())) {
    Value raised = zx_get(value, "$raised");
    if (py_absent(raised)) {
      raised = zx_object();
      zx_set(value, "$raised", raised);
    }
    zx_set(raised, "calls", zx_array());
    zx_set(raised, "prior", trace);
    zx_set(value, "__traceback__", trace);
    zx_set(self, "$savedTrace", zx_null());
  }
  return value;
}

/* Continues the task that waited for a future, unless it was cancelled. */
static void wake(Value wait, Value ignored) {
  (void)ignored;
  Value future = zx_get(wait, "future"), task = zx_get(wait, "task");
  int state = state_of(future);
  Value value = outcome_value(future, state);
  mark_retrieved(future);
  if (!py_absent(task)) {
    zx_set(task, "$waiter", zx_null());
    if (zx_truth(zx_get(task, "$must_cancel"))) {
      zx_set(task, "$must_cancel", zx_bool(0));
      if (state != CANCELLED) {
        value = error("CancelledError", zx_get(task, "$message"));
        state = CANCELLED;
      }
    }
  }
  zxv_call1(zx_get(wait, state == DONE ? "resolve" : "reject"), value);
}

/* The "then" method, for awaiting.c and for JavaScript's `await`. The program's
 * current task waits. */
static Value wait_for(Value self, Value args) {
  Value resolve = zx_get(args, 0), reject = zx_get(args, 1);
  int state = state_of(self);
  if (state != PENDING) {
    mark_retrieved(self);
    zxv_call1(state == DONE ? resolve : reject, outcome_value(self, state));
    return zx_undefined();
  }
  Value task = zxv_async_get(zx_get(self, "$loop"));
  if (!py_absent(task) && !py_absent(zx_get(self, "$owner"))) {
    zxv_call1(reject, error("RuntimeError", zx("Future attached to a different loop")));
    return zx_undefined();
  }
  if (zx_equal(task, self)) {
    Value name = zx_get(self, "$name");
    zxv_call1(reject, error("RuntimeError",
                            zxv_concat(zx("Task cannot await on itself: "), name)));
    return zx_undefined();
  }
  Value wait =
      zx_props("future", self, "task", task, "resolve", resolve, "reject", reject);
  zxv_append(zx_get(self, "$callbacks"),
             zx_list(zxv_callback(wake), wait, zx_undefined()));
  if (!py_absent(task)) {
    zx_set(task, "$waiter", self);
    if (zx_truth(zx_get(task, "$must_cancel")) &&
        zx_truth(cancel(self, zx_get(task, "$message")))) {
      zx_set(task, "$must_cancel", zx_bool(0));
    }
  }
  return zx_undefined();
}

static Value is_done(Value self, Value args) {
  (void)args;
  return zx_bool(state_of(self) != PENDING);
}

static Value is_cancelled(Value self, Value args) {
  (void)args;
  return zx_bool(state_of(self) == CANCELLED);
}

static Value result(Value self, Value args) {
  (void)args;
  int state = state_of(self);
  if (state == PENDING) {
    zxv_throw(error("InvalidStateError", zx("Result is not set.")));
  }
  mark_retrieved(self);
  if (state != DONE) {
    zxv_throw(outcome_value(self, state));
  }
  return zx_get(self, "$value");
}

static Value exception(Value self, Value args) {
  (void)args;
  int state = state_of(self);
  if (state == PENDING) {
    zxv_throw(error("InvalidStateError", zx("Exception is not set.")));
  }
  mark_retrieved(self);
  if (state == CANCELLED) {
    zxv_throw(zx_get(self, "$value"));
  }
  return state == FAILED ? zx_get(self, "$value") : zx_null();
}

static Value capture_context(Value loop, Value context) {
  Value snapshot = zx_get(loop, "$copy_context");
  return py_absent(context) && !py_absent(snapshot) ? zxv_call0(snapshot) : context;
}

static void run_callback(Value callback, Value registration) {
  Value self = zx_get(registration, 0), context = zx_get(registration, 1);
  Value loop = zx_get(self, "$loop");
  /* A public completion callback runs outside the task that resolved the
   * future, in the context saved when the callback was registered. */
  if (py_absent(context)) {
    zxv_async_run(loop, zx_null(), callback, zx_list(self));
  } else {
    zxv_async_run(loop, zx_null(), zx_get(context, "run"), zx_list(callback, self));
  }
}

static Value add_done_callback(Value self, Value args) {
  const char *names[] = {"context"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n != 1) {
    py_throw("TypeError", "add_done_callback() requires one positional argument");
  }
  py_validate_keywords(kw, 0, names, 1);
  Value context = capture_context(zx_get(self, "$loop"),
                                  py_arg(args, n, 1, kw, "context", zx_null()));
  /* The fourth field distinguishes public registrations from internal wake-ups. */
  Value call = zx_list(zxv_callback(run_callback), zx_get(args, 0),
                       zx_list(self, context), zx_bool(1));
  if (state_of(self) == PENDING) {
    zxv_append(zx_get(self, "$callbacks"), call);
  } else {
    schedule_callback(self, call);
  }
  return zx_null();
}

/* A task that waits passes the request on. Any other task gets the error as soon
 * as it continues, and gather passes it on to everything it waits for. */
static Value cancel(Value self, Value message) {
  if (state_of(self) != PENDING) {
    return zx_bool(0);
  }
  if (!py_absent(zx_get(self, "$coroutine"))) {
    Value waiter = zx_get(self, "$waiter");
    zx_set(self, "$requests", zx_number(zx_get(self, "$requests")) + 1);
    if (py_absent(waiter) || !zx_truth(cancel(waiter, message))) {
      zx_set(self, "$must_cancel", zx_bool(1));
      zx_set(self, "$message", message);
    }
    return zx_bool(1);
  }
  Value children = zx_get(self, "$children");
  if (!py_absent(children)) {
    int any = 0;
    for (int i = 0; i < zx_length(children); i++) {
      any |= zx_truth(cancel(zx_get(children, i), message));
    }
    if (any) {
      zx_set(self, "$requested", zx_bool(1));
    }
    return zx_bool(any);
  }
  Value timer = zx_get(self, "$timer");
  finish(self, CANCELLED, error("CancelledError", message));
  if (!py_absent(timer)) {
    zxv_awaitable_settle(timer, zx_undefined(), 0);
  }
  return zx_bool(1);
}

static Value cancel_method(Value self, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  return cancel(self, py_arg(args, n, 0, kw, "msg", zx_null()));
}

static Value remove_done_callback(Value self, Value args) {
  Value callback = zx_get(args, 0), calls = zx_get(self, "$callbacks");
  Value remaining = zx_array();
  for (int i = 0; i < zx_length(calls); i++) {
    Value call = zx_get(calls, i);
    /* A Future also queues internal wake-ups and gather continuations. Only
     * explicit callback registrations may be removed. */
    if (zx_length(call) != 4 || !zx_equal(zx_get(call, 1), callback)) {
      zxv_append(remaining, call);
    }
  }
  zx_set(self, "$callbacks", remaining);
  return zx(zx_length(calls) - zx_length(remaining));
}

static Value set_exception(Value self, Value args) {
  if (!py_absent(zx_get(self, "$coroutine"))) {
    py_throw("RuntimeError", "Task does not support set_exception operation");
  }
  if (state_of(self) != PENDING) {
    zxv_throw(error("InvalidStateError", zx("invalid state")));
  }
  Value value = zx_get(args, 0);
  Value registry = zx_import("./exception_registry.c", "registry");
  Value types = zx_get(registry, "types");
  if (!zx_truth(
          zx_method(registry, "matches", value, zx_get(types, "BaseException")))) {
    py_throw("TypeError", "invalid exception object");
  }
  if (zx_equal(zxv_typeof(value), "function")) {
    value = zxv_call0(value);
  }
  if (zx_truth(zx_method(registry, "matches", value, zx_get(types, "StopIteration")))) {
    Value failure =
        error("RuntimeError", zx("StopIteration interacts badly with generators and "
                                 "cannot be raised into a Future"));
    zx_set(failure, "__cause__", value);
    zx_set(failure, "__context__", value);
    value = failure;
  }
  finish(self, FAILED, value);
  add_failed(zx_get(self, "$loop"), self);
  return zx_null();
}

static Value get_loop(Value self, Value args) {
  (void)args;
  Value owner = zx_get(self, "$owner");
  return py_absent(owner) ? zx_get(self, "$loop") : owner;
}

static Value get_coro(Value self, Value args) {
  (void)args;
  return zx_get(self, "$coroutine");
}

/* Inspect the stored error directly. exception() would mark it retrieved. */
static Value get_stack(Value self, Value args) {
  Value kw;
  if (py_split_args(args, &kw)) {
    py_throw("TypeError", "get_stack() takes no positional arguments");
  }
  if (!py_absent(kw)) {
    Value keys = zxv_keys(kw);
    for (int i = 0; i < zx_length(keys); i++) {
      Value key = zx_get(keys, i);
      if (!zx_equal(key, "limit")) {
        py_throw_val("TypeError",
                     zxv_concat(zx("get_stack() got an unexpected keyword argument '"),
                                zxv_concat(key, zx("'"))));
      }
    }
  }
  Value limit = py_arg(args, 0, 0, kw, "limit", zx_null());
  Value frames = zx_array(), cursor = zx_null();
  int state = state_of(self);
  if (state == PENDING) {
    Value coro = zx_get(self, "$stackCoro");
    cursor = zx_get(coro, "cr_frame");
    if (zx_equal(cursor, zx_undefined())) {
      cursor = zx_get(coro, "gi_frame");
    }
    if (zx_equal(cursor, zx_undefined())) {
      cursor = zx_get(coro, "ag_frame");
    }
  } else if (state == FAILED) {
    cursor = zx_get(zx_get(self, "$value"), "__traceback__");
  }
  double remaining = INFINITY;
  if (!py_absent(cursor) && !py_absent(limit)) {
    if (!py_is_real(limit) && !zx_equal(zxv_typeof(limit), "bigint")) {
      py_throw_val("TypeError",
                   zxv_concat(zx("'<=' not supported between instances of '"),
                              zxv_concat(py_type_name(limit), zx("' and 'int'"))));
    }
    remaining = zx_number(limit);
  }
  while (!py_absent(cursor) && !(remaining <= 0)) {
    zxv_append(frames, state == FAILED ? zx_get(cursor, "tb_frame") : cursor);
    cursor = zx_get(cursor, state == FAILED ? "tb_next" : "f_back");
    remaining--;
  }
  if (state == PENDING && zx_length(frames) > 1) {
    zx_method(frames, "reverse");
  }
  return frames;
}

static Value set_result(Value self, Value args) {
  if (!py_absent(zx_get(self, "$coroutine"))) {
    py_throw("RuntimeError", "Task does not support set_result operation");
  }
  if (state_of(self) != PENDING) {
    zxv_throw(error("InvalidStateError", zx("invalid state")));
  }
  finish(self, DONE, zx_get(args, 0));
  return zx_null();
}

static Value itself(Value self, Value args) {
  (void)args;
  return self;
}

static Value initialize_future(Value self, Value loop) {
  zx_set(self, "$loop", loop);
  zx_set(self, "$state", PENDING);
  zx_set(self, "$callbacks", zx_array());
  zx_set(self, "$awaits", 1);
  zx_set(self, "then", zxv_bind(wait_for, self));
  zx_set(self, "__await__", zxv_bind(itself, self));
  zx_set(self, "done", zxv_bind(is_done, self));
  zx_set(self, "cancelled", zxv_bind(is_cancelled, self));
  zx_set(self, "result", zxv_bind(result, self));
  zx_set(self, "exception", zxv_bind(exception, self));
  zx_set(self, "set_result", zxv_bind(set_result, self));
  zx_set(self, "set_exception", zxv_bind(set_exception, self));
  zx_set(self, "get_loop", zxv_bind(get_loop, self));
  zx_set(self, "remove_done_callback", zxv_bind(remove_done_callback, self));
  zx_set(self, "add_done_callback", zxv_bind(add_done_callback, self));
  zx_set(self, "cancel", zxv_bind(cancel_method, self));
  return self;
}

static Value new_future(Value loop) {
  return initialize_future(zx_object(), loop);
}

/* Tasks: the loop keeps those that aren't finished in a list, oldest first. */

static void end_task(Value self, int state, Value value) {
  Value loop = zx_get(self, "$loop");
  Value before = zx_get(self, "$before"), after = zx_get(self, "$after");
  zx_set(py_absent(before) ? loop : before, "$after", after);
  zx_set(py_absent(after) ? loop : after, "$before", before);
  finish(self, state, value);
}

static void returned(Value self, Value value) {
  if (zx_truth(zx_get(self, "$must_cancel"))) {
    end_task(self, CANCELLED, error("CancelledError", zx_get(self, "$message")));
  } else {
    end_task(self, DONE, value);
  }
}

static void raised(Value self, Value value) {
  int stopped = !py_absent(value) && zx_equal(zx_get(value, "kind"), "CancelledError");
  if (!stopped) {
    add_failed(zx_get(self, "$loop"), self);
  }
  end_task(self, stopped ? CANCELLED : FAILED, value);
}

/* Promises of another language */

static int is_promise(Value value) {
  return zxv_value_type(value) == ZXV_USERDATA &&
         zx_equal(zxv_userdata_class(value), "Promise");
}

static void settled(Value self, Value value) {
  finish(self, DONE, value);
}

static void failed(Value self, Value error) {
  finish(self, FAILED, error);
}

/* The task that waits for VALUE can be cancelled even if a promise never settles. */
static Value cancellable(Value loop, Value value) {
  if (!is_promise(value) || py_absent(zxv_async_get(loop))) {
    return value;
  }
  Value self = new_future(loop);
  zxv_awaitable_react(value, zxv_callback(settled), zxv_callback(failed), self);
  return self;
}

static Value cancellable_value(Value loop, Value args) {
  return cancellable(loop, zx_get(args, 0));
}

static Value open_task(Value self, Value unused) {
  Value coroutine = cancellable(zx_get(self, "$loop"), zx_get(self, "$coroutine"));
  Value wait = zxv_call1(zx_import("./awaiting.c", "awaitable"), coroutine);
  zxv_awaitable_react(wait, zxv_callback(returned), zxv_callback(raised), self);
  return unused;
}

static Value run_task(Value self) {
  Value outcome = zx_protect(zxv_callback(open_task), self, zx_undefined());
  if (!zx_truth(zx_get(outcome, 0))) {
    raised(self, zx_get(outcome, 1));
  }
  return zx_undefined();
}

static void start(Value self, Value ignored) {
  (void)ignored;
  if (zx_truth(zx_get(self, "$must_cancel"))) {
    returned(self, zx_undefined());
    return;
  }
  Value context = zx_get(self, "$context"), loop = zx_get(self, "$loop");
  if (py_absent(context)) {
    zxv_async_run(loop, self, zxv_callback(run_task), zx_list(self));
  } else {
    zxv_async_run(loop, self, zx_get(context, "run"),
                  zx_list(zxv_callback(run_task), self));
  }
}

static Value get_context(Value self, Value args) {
  if (zx_length(args)) {
    py_throw("TypeError", "Task.get_context() takes no arguments");
  }
  return zx_get(self, "$context");
}

static Value get_name(Value self, Value args) {
  (void)args;
  return zx_get(self, "$name");
}

static Value set_name(Value self, Value args) {
  zx_set(self, "$name", zx_get(args, 0));
  return zx_null();
}

/* How many requests to cancel the task nobody has dealt with yet. */
static Value cancelling(Value self, Value args) {
  (void)args;
  return zx_get(self, "$requests");
}

static Value uncancel(Value self, Value args) {
  (void)args;
  double left = zx_number(zx_get(self, "$requests"));
  if (left > 0) {
    left--;
    zx_set(self, "$requests", left);
    if (left == 0) {
      zx_set(self, "$must_cancel", zx_bool(0));
    }
  }
  return zx(left);
}

static void ignore(Value unused, Value value) {
  (void)unused;
  (void)value;
}

static Value initialize_task(Value self, Value loop, Value coroutine, Value name,
                             Value context) {
  if (is_promise(coroutine)) {
    /* The task takes its error, but only once the task runs. */
    zxv_awaitable_react(coroutine, zxv_callback(ignore), zxv_callback(ignore),
                        zx_undefined());
  }
  if (py_absent(name)) {
    double number = zx_number(zx_get(loop, "$named")) + 1;
    zx_set(loop, "$named", number);
    name = zxv_concat(zx("Task-"), zxv_to_string(zx(number)));
  }
  /* Snapshot at creation, before the parent can mutate its bindings or
   * another task can start. An explicitly shared context keeps its identity. */
  context = capture_context(loop, context);
  if (!py_absent(context)) {
    zx_set(self, "$context", context);
    zx_set(self, "get_context", zxv_bind(get_context, self));
  }
  zx_set(self, "$coroutine", coroutine);
  zx_set(self, "$name", name);
  zx_set(self, "get_name", zxv_bind(get_name, self));
  zx_set(self, "get_coro", zxv_bind(get_coro, self));
  zx_set(self, "$stackCoro", coroutine);
  zx_set(self, "get_stack", zxv_bind(get_stack, self));
  zx_set(self, "set_name", zxv_bind(set_name, self));
  zx_set(self, "$requests", 0);
  zx_set(self, "cancelling", zxv_bind(cancelling, self));
  zx_set(self, "uncancel", zxv_bind(uncancel, self));
  Value last = zx_get(loop, "$before");
  zx_set(self, "$before", last);
  zx_set(py_absent(last) ? loop : last, "$after", self);
  zx_set(loop, "$before", self);
  next_turn(zxv_callback(start), self);
  return self;
}

static Value new_task(Value loop, Value coroutine, Value name, Value context) {
  Value self = new_future(loop);
  Value future = zx_get(loop, "create_future");
  if (!py_absent(future)) {
    Value type = zx_get(future, "_task_type");
    if (!py_absent(type)) {
      zx_set(self, "$type", type);
    }
  }
  return initialize_task(self, loop, coroutine, name, context);
}

static int is_object(Value value) {
  return !py_absent(value) && zx_equal(zxv_typeof(value), "object");
}

static int is_future(Value value) {
  return is_object(value) && !py_absent(zx_get(value, "$loop"));
}

static int is_coroutine(Value value) {
  return is_promise(value) ||
         (is_object(value) && !is_future(value) && zx_truth(zx_get(value, "$awaits")));
}

static void require_loop(Value loop) {
  if (!zx_truth(zx_get(loop, "$running"))) {
    py_throw("RuntimeError", "no running event loop");
  }
}

static Value running_loop(Value loop, Value args) {
  (void)args;
  require_loop(loop);
  return loop;
}

static Value all_tasks(Value loop, Value args) {
  (void)args;
  require_loop(loop);
  Value tasks = zx_array();
  for (Value task = zx_get(loop, "$after"); !py_absent(task);
       task = zx_get(task, "$after")) {
    zxv_append(tasks, task);
  }
  return tasks;
}

static Value future_check(Value unused, Value args) {
  (void)unused;
  return zx_bool(is_future(zx_get(args, 0)));
}

static Value coroutine_check(Value unused, Value args) {
  (void)unused;
  return zx_bool(is_coroutine(zx_get(args, 0)));
}

static Value ensure_future(Value loop, Value args) {
  static const char *const names[] = {"coro_or_future", "loop"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 1) {
    py_throw("TypeError", "ensure_future() takes 1 positional argument");
  }
  py_validate_keywords(kw, n, names, 2);
  Value object = py_require_arg(args, n, 0, kw, "coro_or_future");
  Value owner = py_arg(args, n, 1, kw, "loop", zx_null());
  int future = is_future(object);
  if (!future && !is_coroutine(object) &&
      (!is_object(object) || py_absent(zx_get(object, "__await__")))) {
    py_throw("TypeError", "An asyncio.Future, a coroutine or an awaitable is required");
  }
  Value actual = future ? get_loop(object, zx_null()) : loop;
  if (!py_absent(owner) && !zx_equal(owner, actual)) {
    py_throw("ValueError", "The future belongs to a different loop than the one "
                           "specified as the loop argument");
  }
  if (future) {
    return object;
  }
  require_loop(loop);
  return new_task(loop, object, zx_null(), zx_null());
}

static Value create_task(Value loop, Value args) {
  static const char *const names[] = {"coro", "name", "context"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 1) {
    py_throw("TypeError", "create_task() takes 1 positional argument");
  }
  py_validate_keywords(kw, n, names, 3);
  Value coroutine = py_require_arg(args, n, 0, kw, "coro");
  require_loop(loop);
  require_coroutine(is_coroutine(coroutine), "TypeError", coroutine);
  Value name = py_arg(args, n, 1, kw, "name", zx_null());
  return new_task(loop, coroutine, name, py_arg(args, n, 2, kw, "context", zx_null()));
}

/* sleep */

static void start_timer(Value self);

static void timer_ended(Value self, Value ignored) {
  (void)ignored;
  if (state_of(self) != PENDING) {
    return;
  }
  if (zx_number(zx_get(self, "$left")) > 0) {
    start_timer(self);
    return;
  }
  Value call = zx_get(self, "$call");
  finish(self, DONE, zx_get(self, "$result"));
  if (!py_absent(call)) {
    zxv_call0(call);
  }
}

static void start_timer(Value self) {
  double left = zx_number(zx_get(self, "$left"));
  double now = left < LONGEST_DELAY ? left : LONGEST_DELAY;
  Value timer = zxv_delay(zx(now));
  zx_set(self, "$left", left - now);
  zx_set(self, "$timer", timer);
  zxv_awaitable_react(timer, zxv_callback(timer_ended), zxv_callback(timer_ended),
                      self);
}

/* Calls a function later. cancel() on the result prevents it. */
static Value call_later(Value loop, Value args) {
  Value self = new_future(loop);
  double seconds = zx_number(zx_get(args, 0));
  zx_set(self, "$call", zx_get(args, 1));
  zx_set(self, "$left", seconds > 0 ? seconds * 1000 : 0);
  if (seconds > 0) {
    start_timer(self);
  } else {
    next_turn(zxv_callback(timer_ended), self);
  }
  return self;
}

/* Both event-loop and explicit coroutine steps validate on first entry. */
static Value sleep_error(Value sleep) {
  Value delay = zx_get(sleep, "$delay");
  if (zx_truth(zx_get(sleep, "$used"))) {
    return error("RuntimeError", zx("cannot reuse already awaited coroutine"));
  }
  if (!py_is_real(delay)) {
    Value kinds = zxv_concat(py_type_name(delay), zx("' and 'int'"));
    return error("TypeError",
                 zxv_concat(zx("'<=' not supported between instances of '"), kinds));
  }
  double seconds = zx_number(delay);
  if (seconds != seconds) {
    return error("ValueError", zx("Invalid delay: NaN (not a number)"));
  }
  return zx_undefined();
}

static Value start_sleep(Value sleep, Value args) {
  Value loop = zx_get(sleep, "$owner"), failure = sleep_error(sleep);
  zx_set(sleep, "$used", zx_bool(1));
  if (!py_absent(failure)) {
    zxv_call1(zx_get(args, 1), failure);
    return zx_undefined();
  }
  if (zx_truth(zx_get(sleep, "$paused"))) {
    Value waiting = zx_get(sleep, "$waiting");
    if (!py_absent(waiting)) {
      return wait_for(waiting, args);
    }
    zxv_call1(zx_get(args, 0), zx_get(sleep, "$result"));
    return zx_undefined();
  }
  double seconds = zx_number(zx_get(sleep, "$delay"));
  if (seconds > 0) {
    Value self = new_future(loop);
    zx_set(self, "$result", zx_get(sleep, "$result"));
    zx_set(self, "$left", seconds * 1000);
    start_timer(self);
    return wait_for(self, args);
  }
  /* A bare yield never exposes a Future. Keep the completed outcome for
   * wake's normal cancellation check without binding the Future API. */
  Value outcome = zx_props("$state", DONE, "$value", zx_get(sleep, "$result"));
  next_turn(zxv_callback(wake),
            zx_props("future", outcome, "task", zxv_async_get(loop), "resolve",
                     zx_get(args, 0), "reject", zx_get(args, 1)));
  return zx_undefined();
}

/* sleep(0) delegates to a bare yield. With a positive delay, the caller can
 * retain the yielded Future after close cancels the timer handle. */
static Value wake_sleep(Value waiting, Value args) {
  (void)args;
  finish(waiting, DONE, zx_get(waiting, "$result"));
  return zx_null();
}

static void finish_sleep(Value sleep) {
  zx_set(sleep, "$used", zx_bool(1));
  Value unschedule = zx_get(sleep, "$unschedule");
  if (!py_absent(unschedule)) {
    zxv_call0(unschedule);
    zx_set(sleep, "$unschedule", zx_null());
    zx_set(sleep, "$waiting", zx_null());
  }
  Value timer = zx_get(sleep, "$handle");
  if (!py_absent(timer)) {
    cancel(timer, zx_null());
    zx_set(sleep, "$handle", zx_null());
    zx_set(sleep, "$waiting", zx_null());
  }
}

static Value resume_sleep(Value sleep, Value args) {
  Value method = zx_get(args, 0), value = zx_get(args, 1);
  if (zx_equal(method, "close")) {
    finish_sleep(sleep);
    return zx_null();
  }
  if (zx_truth(zx_get(sleep, "$used"))) {
    py_throw("RuntimeError", "cannot reuse already awaited coroutine");
  }
  int paused = zx_truth(zx_get(sleep, "$paused"));
  if (zx_equal(method, "throw")) {
    finish_sleep(sleep);
    if (paused && zx_number(zx_get(sleep, "$delay")) <= 0 &&
        zx_equal(zx_get(value, "kind"), "StopIteration")) {
      Value failure = error("RuntimeError", zx("generator raised StopIteration"));
      zx_set(failure, "__cause__", value);
      zx_set(failure, "__context__", value);
      zxv_throw(failure);
    }
    zxv_throw(value);
  }
  if (!paused && !py_absent(value)) {
    py_throw("TypeError", "can't send non-None value to a just-started coroutine");
  }
  Value failure = sleep_error(sleep);
  if (!py_absent(failure)) {
    finish_sleep(sleep);
    zxv_throw(failure);
  }
  if (paused) {
    Value waiting = zx_get(sleep, "$waiting");
    int early = !py_absent(waiting) && state_of(waiting) == PENDING;
    finish_sleep(sleep);
    if (early) {
      py_throw("RuntimeError", "await wasn't used with future");
    }
    Value returned =
        py_absent(waiting) ? zx_get(sleep, "$result") : result(waiting, zx_undefined());
    zxv_throw(error("StopIteration", returned));
  }
  zx_set(sleep, "$paused", zx_bool(1));
  double seconds = zx_number(zx_get(sleep, "$delay"));
  if (seconds <= 0) {
    return zx_null();
  }
  Value loop = zx_get(sleep, "$owner");
  if (!zx_truth(zx_get(loop, "$running"))) {
    Value schedule = zx_get(loop, "$explicit_sleep");
    if (!py_absent(schedule)) {
      Value pair = zxv_call2(schedule, zx(seconds), zx_get(sleep, "$result"));
      if (!py_absent(pair)) {
        zx_set(sleep, "$waiting", zx_get(pair, 0));
        zx_set(sleep, "$unschedule", zx_get(pair, 1));
        return zx_get(pair, 0);
      }
    }
    finish_sleep(sleep);
    py_throw("RuntimeError", "no running event loop");
  }
  Value waiting = new_future(loop);
  zx_set(waiting, "$result", zx_get(sleep, "$result"));
  zx_set(sleep, "$waiting", waiting);
  zx_set(sleep, "$handle",
         call_later(loop, zx_list(seconds, zxv_bind(wake_sleep, waiting))));
  return waiting;
}

static Value sleep_for(Value loop, Value args) {
  static const char *const names[] = {"delay", "result"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 2) {
    py_throw("TypeError", "sleep() takes from 1 to 2 positional arguments");
  }
  py_validate_keywords(kw, n, names, 2);
  Value sleep =
      zx_props("$owner", loop, "$delay", py_require_arg(args, n, 0, kw, "delay"),
               "$result", py_arg(args, n, 1, kw, "result", zx_null()), "$awaits", 1);
  coroutine_methods(sleep, zxv_bind(resume_sleep, sleep));
  zx_set(sleep, "then", zxv_bind(start_sleep, sleep));
  zx_set(sleep, "__await__", zxv_bind(itself, sleep));
  return sleep;
}

/* gather */

static void child_ended(Value outer, Value child) {
  double left = zx_number(zx_get(outer, "$left")) - 1;
  int keep = zx_truth(zx_get(outer, "$keep")), state = state_of(child);
  zx_set(outer, "$left", left);
  mark_retrieved(child);
  if (state != DONE && !keep) {
    finish(outer, state == CANCELLED ? FAILED : state, zx_get(child, "$value"));
    return;
  }
  if (left > 0 || state_of(outer) != PENDING) {
    return;
  }
  if (zx_truth(zx_get(outer, "$requested"))) {
    finish(outer, FAILED, error("CancelledError", zx_null()));
    return;
  }
  Value children = zx_get(outer, "$children"), results = zx_array();
  for (int i = 0; i < zx_length(children); i++) {
    Value child = zx_get(children, i), value = zx_get(child, "$value");
    if (state_of(child) == CANCELLED) {
      Value given = zx_get(value, "args");
      value = error("CancelledError", zx_length(given) ? zx_get(given, 0) : zx(""));
    }
    zxv_append(results, value);
  }
  finish(outer, DONE, results);
}

/* Waits for FUTURES. KEEP puts errors into the list instead of raising the first. */
static Value gather_futures(Value loop, Value futures, int keep) {
  Value outer = new_future(loop), seen = zx_array();
  zx_set(outer, "$keep", zx_bool(keep));
  zx_set(outer, "$children", futures);
  for (int i = 0; i < zx_length(futures); i++) {
    Value child = zx_get(futures, i);
    if (zx_equal(zx_get(child, "$outer"), outer)) {
      continue;
    }
    zx_set(child, "$outer", outer);
    zxv_append(seen, child);
  }
  zx_set(outer, "$left", zx_length(seen));
  for (int i = 0; i < zx_length(seen); i++) {
    Value child = zx_get(seen, i);
    Value call = zx_list(zxv_callback(child_ended), outer, child);
    if (state_of(child) == PENDING) {
      zxv_append(zx_get(child, "$callbacks"), call);
    } else {
      call_soon(call);
    }
  }
  if (!zx_length(seen)) {
    finish(outer, DONE, zx_array());
  }
  return outer;
}

static Value gather(Value loop, Value args) {
  static const char *const names[] = {"return_exceptions"};
  Value kw, futures = zx_array();
  size_t n = py_split_args(args, &kw);
  py_validate_keywords(kw, 0, names, 1);
  require_loop(loop);
  for (size_t i = 0; i < n; i++) {
    Value item = zx_get(args, i);
    if (!is_future(item) && !is_coroutine(item) &&
        (!is_object(item) || py_absent(zx_get(item, "__await__")))) {
      py_throw("TypeError",
               "An asyncio.Future, a coroutine or an awaitable is required");
    }
    int first = (int)zxv_index(args, item, 0);
    zxv_append(futures, is_future(item)  ? item
                        : first < (int)i ? zx_get(futures, first)
                                         : new_task(loop, item, zx_null(), zx_null()));
  }
  return gather_futures(
      loop, futures, zx_truth(py_arg(args, n, n, kw, "return_exceptions", zx_bool(0))));
}

/* run */

static void end_run(Value run, Value ignored) {
  (void)ignored;
  Value task = zx_get(run, "task");
  mark_retrieved(task);
  Value callbacks = zx_get(zx_get(run, "loop"), "$close_callbacks");
  if (!py_absent(callbacks)) {
    zxv_call0(callbacks);
  }
  zx_set(zx_get(run, "loop"), "$running", zx_bool(0));
  report_failed(zx_get(run, "loop"));
  zxv_awaitable_settle(zx_get(run, "ended"), zx_get(task, "$value"),
                       state_of(task) != DONE);
}

/* The tasks that are left when the main task ends are cancelled. */
static void main_ended(Value run, Value ignored) {
  Value loop = zx_get(run, "loop"), left = zx_array();
  for (Value task = zx_get(loop, "$after"); !py_absent(task);
       task = zx_get(task, "$after")) {
    zxv_append(left, task);
  }
  for (int i = 0; i < zx_length(left); i++) {
    cancel(zx_get(left, i), zx_null());
  }
  if (!zx_length(left)) {
    end_run(run, ignored);
    return;
  }
  zxv_append(zx_get(gather_futures(loop, left, 1), "$callbacks"),
             zx_list(zxv_callback(end_run), run, zx_undefined()));
}

static Value run_main(Value loop, Value args) {
  static const char *const names[] = {"main", "debug", "loop_factory"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n > 1) {
    py_throw("TypeError", "run() takes 1 positional argument");
  }
  py_validate_keywords(kw, n, names, 3);
  Value coroutine = py_require_arg(args, n, 0, kw, "main");
  if (zx_truth(zx_get(loop, "$running"))) {
    py_throw("RuntimeError",
             "asyncio.run() cannot be called from a running event loop");
  }
  require_coroutine(is_coroutine(coroutine), "ValueError", coroutine);
  zx_set(loop, "$running", zx_bool(1));
  Value task = new_task(loop, coroutine, zx_null(), zx_null()),
        ended = zxv_awaitable_new();
  zxv_append(zx_get(task, "$callbacks"),
             zx_list(zxv_callback(main_ended),
                     zx_props("loop", loop, "task", task, "ended", ended),
                     zx_undefined()));
  return ended;
}

static Value create_future(Value loop, Value args) {
  (void)args;
  return new_future(loop);
}

/* A public Future has a Python prototype, including any subclass methods.
 * The loop's internal waiters use the same operations on plain objects. */
static Value init_future(Value loop, Value args) {
  Value self = initialize_future(zx_get(args, 0), loop);
  Value owner = zx_get(args, 1);
  if (zx_length(args) == 6) {
    return initialize_task(self, loop, zx_get(args, 3), zx_get(args, 4),
                           zx_get(args, 5));
  }
  if (zx_length(args) == 4 && !py_absent(zx_get(args, 3))) {
    zx_set(self, "$stackCoro", zx_get(args, 3));
    zx_set(self, "get_stack", zxv_bind(get_stack, self));
  }
  if (!py_absent(owner) && !zx_equal(owner, loop)) {
    zx_set(self, "$owner", owner);
    zx_set(self, "$enqueue", zx_get(args, 2));
  }
  return zx_null();
}

static Value register_future(Value loop, Value args) {
  Value type = zx_get(args, 0);
  zx_set(loop, "create_future", type);
  Value callbacks = zx_get(args, 2);
  if (!py_absent(callbacks)) {
    zx_set(loop, "time", zx_get(args, 1));
    zx_set(loop, "$close_callbacks", zx_get(args, 6));
    zx_set(loop, "$copy_context", zx_get(args, 7));
    zx_set(loop, "$explicit_sleep", zx_get(args, 8));
    zx_set(loop, "call_soon", zx_get(args, 2));
    zx_set(loop, "call_later", zx_get(args, 3));
    zx_set(loop, "call_at", zx_get(args, 4));
    zx_set(loop, "_timer_handle_cancelled", zx_get(args, 5));
  }
  return type;
}

static Value current_task(Value loop, Value args) {
  (void)args;
  require_loop(loop);
  Value task = zxv_async_get(loop);
  return py_absent(task) ? zx_null() : task;
}

static void zx_module_init(void) {
  Value loop = zx_props("$named", 0, "$failed", zx_array());
  Value errors = zx_get(zx_import("./exception_registry.c", "registry"), "types");
  zxv_export("init_future", zxv_bind(init_future, loop));
  zxv_export("register_future", zxv_bind(register_future, loop));
  zx_set(loop, "create_task", zxv_bind(create_task, loop));
  zxv_export("run", zxv_bind(run_main, loop));
  /* sleep_for creates a deferred coroutine. No timer starts during inspection. */
  zxv_type_source("export declare function sleep(...args: any[]): any;\n");
  Value sleep = zxv_bind(sleep_for, loop);
  zx_set(sleep, "$pythonCoroutine", zx_bool(1));
  zxv_export("sleep", sleep);
  zxv_export("gather", zxv_bind(gather, loop));
  zxv_export("create_task", zxv_bind(create_task, loop));
  zxv_export("create_future", zxv_bind(create_future, loop));
  zxv_export("current_task", zxv_bind(current_task, loop));
  zxv_export("get_running_loop", zxv_bind(running_loop, loop));
  zxv_export("pending_tasks", zxv_bind(all_tasks, loop));
  zxv_export("isfuture", zxv_bind(future_check, loop));
  zxv_export("iscoroutine", zxv_bind(coroutine_check, loop));
  zxv_export("ensure_future", zxv_bind(ensure_future, loop));
  zxv_export("cancellable", zxv_bind(cancellable_value, loop));
  zxv_export("call_later", zxv_bind(call_later, loop));
  zxv_export("CancelledError", zx_get(errors, "CancelledError"));
  zxv_export("InvalidStateError", zx_get(errors, "InvalidStateError"));
  zxv_export("TimeoutError", zx_get(errors, "TimeoutError"));
}
