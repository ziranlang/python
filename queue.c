#include "py_common.h"
#include <zx.h>

enum { SIMPLE, FIFO, LIFO, PRIORITY };

static Value size(Value self, Value args) {
  (void)args;
  return zx(zx_length(zx_get(self, "$items")));
}

static Value empty(Value self, Value args) {
  return zx_bool(!zx_truth(size(self, args)));
}

static Value full(Value self, Value args) {
  double limit = zx_number(zx_get(self, "maxsize"));
  return zx_bool(limit > 0 && zx_number(size(self, args)) >= limit);
}

/* Blocking on an empty queue or unavailable slot requires a scheduler.
 * Never report a timeout or successful operation without one. */
static void unavailable(Value args, size_t index, const char *kind) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value block = py_arg(args, n, index, kw, "block", zx_bool(1));
  Value timeout = py_arg(args, n, index + 1, kw, "timeout", zx_null());
  if (!zx_truth(block) || zx_equal(timeout, 0)) {
    py_throw(kind, "");
  }
  if (!py_absent(timeout) && zx_number(timeout) < 0) {
    py_throw("ValueError", "timeout must be non-negative");
  }
  py_throw("NotImplementedError", "blocking queue waits require a scheduler");
}

static Value enqueue(Value self, Value args) {
  if (zx_truth(zx_get(self, "is_shutdown"))) {
    py_throw("ShutDown", "");
  }
  if (zx_truth(full(self, args))) {
    unavailable(args, 1, "Full");
  }
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value item = py_require_arg(args, n, 0, kw, "item");
  Value data = zx_get(self, "$items");
  int mode = (int)zx_number(zx_get(self, "$mode"));
  if (mode == PRIORITY) {
    zxv_call2(zxv_import("./heapq.c", "heappush"), data, item);
  } else {
    zx_method(data, "push", item);
  }
  if (mode != SIMPLE) {
    zx_set(self, "unfinished_tasks", zx_number(zx_get(self, "unfinished_tasks")) + 1);
  }
  return zx_null();
}

static Value dequeue(Value self, Value args) {
  Value data = zx_get(self, "$items");
  if (!zx_length(data)) {
    if (zx_truth(zx_get(self, "is_shutdown"))) {
      py_throw("ShutDown", "");
    }
    unavailable(args, 0, "Empty");
  }
  int mode = (int)zx_number(zx_get(self, "$mode"));
  if (mode == PRIORITY) {
    return zxv_call1(zxv_import("./heapq.c", "heappop"), data);
  }
  return mode == LIFO ? zx_method(data, "pop") : zx_method(data, "shift");
}

static Value put_nowait(Value self, Value args) {
  if (zx_length(args) != 1) {
    py_throw("TypeError", "put_nowait expects an item");
  }
  return enqueue(self, zx_list(zx_get(args, 0), zx_bool(0)));
}

static Value get_nowait(Value self, Value args) {
  (void)args;
  return dequeue(self, zx_list(zx_bool(0)));
}

static Value task_done(Value self, Value args) {
  (void)args;
  double n = zx_number(zx_get(self, "unfinished_tasks"));
  if (n <= 0) {
    py_throw("ValueError", "task_done() called too many times");
  }
  zx_set(self, "unfinished_tasks", n - 1);
  return zx_null();
}

static Value join_queue(Value self, Value args) {
  (void)args;
  if (zx_truth(zx_get(self, "unfinished_tasks"))) {
    py_throw("NotImplementedError", "blocking join requires a scheduler");
  }
  return zx_null();
}

static Value shutdown_queue(Value self, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  zx_set(self, "is_shutdown", zx_bool(1));
  if (zx_truth(py_arg(args, n, 0, kw, "immediate", zx_bool(0)))) {
    double pending =
        zx_number(zx_get(self, "unfinished_tasks")) - zx_length(zx_get(self, "$items"));
    zx_set(self, "unfinished_tasks", pending < 0 ? 0 : pending);
    zx_set(self, "$items", zx_array());
  }
  return zx_null();
}

static Value create_queue(Value mode, Value args) {
  Value self = zx_props("$mode", mode, "$items", zx_array());
  zx_set(self, "put", zxv_bind(enqueue, self));
  zx_set(self, "get", zxv_bind(dequeue, self));
  zx_set(self, "put_nowait", zxv_bind(put_nowait, self));
  zx_set(self, "get_nowait", zxv_bind(get_nowait, self));
  zx_set(self, "empty", zxv_bind(empty, self));
  zx_set(self, "qsize", zxv_bind(size, self));
  if (zx_equal(mode, SIMPLE)) {
    if (zx_length(args)) {
      py_throw("TypeError", "SimpleQueue takes no arguments");
    }
  } else {
    Value kw;
    size_t n = py_split_args(args, &kw);
    zx_set(self, "maxsize", py_arg(args, n, 0, kw, "maxsize", zx(0)));
    zx_set(self, "unfinished_tasks", 0);
    zx_set(self, "is_shutdown", zx_bool(0));
    zx_set(self, "full", zxv_bind(full, self));
    zx_set(self, "task_done", zxv_bind(task_done, self));
    zx_set(self, "join", zxv_bind(join_queue, self));
    zx_set(self, "shutdown", zxv_bind(shutdown_queue, self));
  }
  return self;
}

static Value construct_error(Value name, Value args) {
  return zx_props("kind", name, "args", py_tuple_from_array(py_to_array(args)),
                  "message", zx_length(args) ? zx_get(args, 0) : zx(""));
}

static Value exception(const char *name) {
  Value type = zxv_bind(construct_error, zx(name));
  zx_set(type, "kind", name);
  zx_set(type, "__name__", name);
  return type;
}

static void zx_module_init(void) {
  zxv_export("Empty", exception("Empty"), "(...args: any[]) => any");
  zxv_export("Full", exception("Full"), "(...args: any[]) => any");
  zxv_export("ShutDown", exception("ShutDown"), "(...args: any[]) => any");
  zxv_export("SimpleQueue", zxv_bind(create_queue, zx(SIMPLE)), "() => any");
  zxv_export("Queue", zxv_bind(create_queue, zx(FIFO)), "(maxsize?: number) => any");
  zxv_export("LifoQueue", zxv_bind(create_queue, zx(LIFO)),
             "(maxsize?: number) => any");
  zxv_export("PriorityQueue", zxv_bind(create_queue, zx(PRIORITY)),
             "(maxsize?: number) => any");
}
