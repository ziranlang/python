# The parts of asyncio that are written with its futures and tasks. A program gets
# this file only when it uses one of them. asyncio.c has the loop itself.
from heapq import heappop, heappush
from time import time

from _asyncio import (
    CancelledError,
    InvalidStateError,
    TimeoutError,
    call_later,
    cancellable,
    create_future,
    create_task,
    current_task,
    gather,
    run,
    sleep,
)


def _wake_next(waiters):
    while waiters:
        waiter = waiters.pop(0)
        if not waiter.done():
            waiter.set_result(None)
            return


class Lock:
    def __init__(self):
        self._locked = False
        self._waiters = []

    def locked(self):
        return self._locked

    async def acquire(self):
        if self._locked or not all(waiter.cancelled() for waiter in self._waiters):
            waiter = create_future()
            self._waiters.append(waiter)
            try:
                try:
                    await waiter
                finally:
                    self._waiters.remove(waiter)
            except CancelledError:
                if not self._locked:
                    self._wake_first()
                raise
        self._locked = True
        return True

    def release(self):
        if not self._locked:
            raise RuntimeError("Lock is not acquired.")
        self._locked = False
        self._wake_first()

    # The first waiter stays in the list until it runs, so nobody overtakes it.
    def _wake_first(self):
        if self._waiters and not self._waiters[0].done():
            self._waiters[0].set_result(True)

    async def __aenter__(self):
        await self.acquire()

    async def __aexit__(self, kind, error, trace):
        self.release()


class Event:
    def __init__(self):
        self._set = False
        self._waiters = []

    def is_set(self):
        return self._set

    def set(self):
        if not self._set:
            self._set = True
            for waiter in self._waiters:
                if not waiter.done():
                    waiter.set_result(True)

    def clear(self):
        self._set = False

    async def wait(self):
        if not self._set:
            waiter = create_future()
            self._waiters.append(waiter)
            try:
                await waiter
            finally:
                self._waiters.remove(waiter)
        return True


class QueueEmpty(Exception):
    pass


class QueueFull(Exception):
    pass


class QueueShutDown(Exception):
    pass


class Queue:
    def __init__(self, maxsize=0):
        self._maxsize = maxsize
        self._shutdown = False
        self._items = []
        self._getters = []
        self._putters = []
        self._unfinished = 0
        self._finished = Event()
        self._finished.set()

    @property
    def maxsize(self):
        return self._maxsize

    def qsize(self):
        return len(self._items)

    def empty(self):
        return not self._items

    def full(self):
        return 0 < self._maxsize <= len(self._items)

    # Waits for a place or an item. Somebody who is cancelled after being woken
    # passes the turn on.
    async def _wait(self, waiters, blocked):
        waiter = create_future()
        waiters.append(waiter)
        try:
            await waiter
        except BaseException:
            waiter.cancel()
            if waiter in waiters:
                waiters.remove(waiter)
            if not blocked() and not waiter.cancelled():
                _wake_next(waiters)
            raise

    def _put(self, item):
        self._items.append(item)

    def _get(self):
        return self._items.pop(0)

    def shutdown(self, immediate=False):
        self._shutdown = True
        if immediate:
            # Only queued work is discarded. Consumers still own anything
            # already returned by get(), and join must wait for them.
            while self._items:
                self._get()
                if self._unfinished:
                    self.task_done()
        for waiting in (self._getters, self._putters):
            while waiting:
                _wake_next(waiting)

    async def put(self, item):
        while self.full():
            if self._shutdown:
                raise QueueShutDown
            await self._wait(self._putters, self.full)
        self.put_nowait(item)

    def put_nowait(self, item):
        if self._shutdown:
            raise QueueShutDown
        if self.full():
            raise QueueFull
        self._put(item)
        self._unfinished += 1
        self._finished.clear()
        _wake_next(self._getters)

    async def get(self):
        while self.empty():
            if self._shutdown:
                raise QueueShutDown
            await self._wait(self._getters, self.empty)
        return self.get_nowait()

    def get_nowait(self):
        if self.empty():
            if self._shutdown:
                raise QueueShutDown
            raise QueueEmpty
        item = self._get()
        _wake_next(self._putters)
        return item

    def task_done(self):
        if self._unfinished <= 0:
            raise ValueError("task_done() called too many times")
        self._unfinished -= 1
        if self._unfinished == 0:
            self._finished.set()

    async def join(self):
        if self._unfinished > 0:
            await self._finished.wait()


class LifoQueue(Queue):
    def _get(self):
        return self._items.pop()


class PriorityQueue(Queue):
    def _put(self, item):
        heappush(self._items, item)

    def _get(self):
        return heappop(self._items)


class Timeout:
    def __init__(self, when):
        self._when = when
        self._state = "created"
        self._timer = None
        self._task = None
        self._requests = 0

    def when(self):
        return self._when

    def expired(self):
        return self._state in ("expiring", "expired")

    def reschedule(self, when):
        if self._state != "active":
            if self._state == "created":
                raise RuntimeError("Timeout has not been entered")
            raise RuntimeError(f"Cannot change state of {self._state} Timeout")
        self._when = when
        if self._timer is not None:
            self._timer.cancel()
        self._timer = (
            None if when is None else call_later(when - time(), self._expire)
        )

    def _expire(self):
        self._task.cancel()
        self._state = "expiring"
        self._timer = None

    async def __aenter__(self):
        if self._state != "created":
            raise RuntimeError("Timeout has already been entered")
        task = current_task()
        if task is None:
            raise RuntimeError("Timeout should be used inside a task")
        self._state = "active"
        self._task = task
        self._requests = task.cancelling()
        self.reschedule(self._when)
        return self

    async def __aexit__(self, kind, error, trace):
        if self._timer is not None:
            self._timer.cancel()
            self._timer = None
        if self._state == "expiring":
            self._state = "expired"
            # Another request to cancel the task has to go on.
            if self._task.uncancel() <= self._requests and isinstance(
                error, CancelledError
            ):
                raise TimeoutError from error
        elif self._state == "active":
            self._state = "finished"
        return None


# Images have no monotonic clock. The wall clock only counts between here and the
# start of the block, where the timer takes over.
def timeout(delay):
    return Timeout(None if delay is None else time() + delay)


async def wait_for(fut, timeout):
    if timeout is None or timeout > 0:
        async with Timeout(None if timeout is None else time() + timeout):
            return await cancellable(fut)
    if not hasattr(fut, "add_done_callback"):
        fut = create_task(fut)
    if not fut.done():
        ended = create_future()
        fut.add_done_callback(lambda _: ended.done() or ended.set_result(None))
        fut.cancel()
        await ended
    elif not fut.cancelled():
        return fut.result()
    try:
        return fut.result()
    except CancelledError as error:
        raise TimeoutError from error


class TaskGroup:
    def __init__(self):
        self._entered = False
        self._exiting = False
        self._aborting = False
        self._parent = None
        self._parent_cancelled = False
        self._tasks = []
        self._errors = []
        self._base_error = None
        self._ended = None

    def __repr__(self):
        info = "<TaskGroup"
        if self._tasks:
            info += f" tasks={len(self._tasks)}"
        if self._errors:
            info += f" errors={len(self._errors)}"
        if self._aborting:
            info += " cancelling"
        elif self._entered:
            info += " entered"
        return info + ">"

    async def __aenter__(self):
        if self._entered:
            raise RuntimeError(f"TaskGroup {self!r} has already been entered")
        self._parent = current_task()
        if self._parent is None:
            raise RuntimeError(f"TaskGroup {self!r} cannot determine the parent task")
        self._entered = True
        return self

    def create_task(self, coro, *, name=None):
        if not self._entered:
            raise RuntimeError(f"TaskGroup {self!r} has not been entered")
        if self._exiting and not self._tasks:
            raise RuntimeError(f"TaskGroup {self!r} is finished")
        if self._aborting:
            raise RuntimeError(f"TaskGroup {self!r} is shutting down")
        task = create_task(coro, name=name)
        self._tasks.append(task)
        task.add_done_callback(self._task_done)
        return task

    def _abort(self):
        self._aborting = True
        for task in list(self._tasks):
            if not task.done():
                task.cancel()

    def _task_done(self, task):
        self._tasks.remove(task)
        if self._ended is not None and not self._tasks and not self._ended.done():
            self._ended.set_result(True)
        if task.cancelled():
            return
        error = task.exception()
        if error is None:
            return
        self._errors.append(error)
        self._keep_base(error)
        # The first error cancels the other tasks, and the code inside the group.
        if (
            not self._parent.done()
            and not self._aborting
            and not self._parent_cancelled
        ):
            self._abort()
            self._parent_cancelled = True
            self._parent.cancel()

    # These end the program, so they leave the group as they are.
    def _keep_base(self, error):
        if self._base_error is None and isinstance(
            error, (SystemExit, KeyboardInterrupt)
        ):
            self._base_error = error

    async def __aexit__(self, kind, error, trace):
        self._exiting = True
        cancelled = error if isinstance(error, CancelledError) else None
        if error is not None:
            self._keep_base(error)
            if not self._aborting:
                self._abort()
        # The parent task can be cancelled several times while it waits.
        while self._tasks:
            if self._ended is None:
                self._ended = create_future()
            try:
                await self._ended
            except CancelledError as request:
                if not self._aborting:
                    cancelled = request
                    self._abort()
            self._ended = None
        if self._base_error is not None:
            raise self._base_error
        if self._parent_cancelled and self._parent.uncancel() == 0:
            cancelled = None
        if cancelled is not None and not self._errors:
            raise cancelled
        if error is not None and not isinstance(error, CancelledError):
            self._errors.append(error)
        if self._errors:
            # Somebody else cancelled the parent too: that request must stay.
            if self._parent.cancelling():
                self._parent.uncancel()
                self._parent.cancel()
            errors, self._errors = self._errors, []
            raise BaseExceptionGroup("unhandled errors in a TaskGroup", errors)
