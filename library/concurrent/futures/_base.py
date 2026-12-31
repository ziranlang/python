"""Single-interpreter futures for executors that own their scheduling.

Adapted from CPython 3.13.5 Lib/concurrent/futures/_base.py, Brian Quinlan.
See LICENSE-CPython.txt. An executor must arrange for completion before a
blocking read on this interpreter. There is no background Python thread.
"""
from builtins import TimeoutError
from collections import deque, namedtuple
from time import monotonic, sleep
from types import GenericAlias

FIRST_COMPLETED = 'FIRST_COMPLETED'
FIRST_EXCEPTION = 'FIRST_EXCEPTION'
ALL_COMPLETED = 'ALL_COMPLETED'
DoneAndNotDoneFutures = namedtuple('DoneAndNotDoneFutures', 'done not_done')


class Error(Exception):
    pass


class CancelledError(Error):
    pass


class InvalidStateError(Error):
    pass


class BrokenExecutor(RuntimeError):
    pass


def _wait_pending(timeout):
    # A blocking call cannot pump an executor using this same event loop.
    if timeout is None:
        raise NotImplementedError('blocking on pending work requires a worker thread')
    if timeout > 0:
        sleep(timeout)


class Future:
    __class_getitem__ = classmethod(GenericAlias)

    def __init__(self):
        self._state = 'PENDING'
        self._result = None
        self._exception = None
        self._done_callbacks = []
        self._waiters = set()

    def __repr__(self):
        state = 'cancelled' if self.cancelled() else self._state.lower()
        if self._state == 'FINISHED':
            if self._exception is not None:
                state += ' raised ' + type(self._exception).__name__
            else:
                state += ' returned ' + type(self._result).__name__
        return f'<{type(self).__name__} at {id(self):#x} state={state}>'

    def _invoke(self, fn):
        try:
            fn(self)
        except Exception:
            import logging
            logging.getLogger('concurrent.futures').exception(
                'exception calling callback for %r', self)

    def add_done_callback(self, fn):
        if self.done():
            self._invoke(fn)
        else:
            self._done_callbacks.append(fn)

    def _notify_waiters(self):
        for notify in self._waiters:
            notify(self)
        self._waiters.clear()

    def _complete(self, state):
        self._state = state
        if state == 'FINISHED':
            self._notify_waiters()
        callbacks, self._done_callbacks = self._done_callbacks, []
        for fn in callbacks:
            self._invoke(fn)

    def cancel(self):
        if self._state == 'PENDING':
            self._complete('CANCELLED')
        return self.cancelled()

    def cancelled(self):
        return self._state in ('CANCELLED', 'CANCELLED_AND_NOTIFIED')

    def running(self):
        return self._state == 'RUNNING'

    def done(self):
        return self._state not in ('PENDING', 'RUNNING')

    def set_running_or_notify_cancel(self):
        if self._state == 'CANCELLED':
            self._state = 'CANCELLED_AND_NOTIFIED'
            self._notify_waiters()
            return False
        if self._state != 'PENDING':
            import logging
            logging.getLogger('concurrent.futures').critical(
                'Future %s in unexpected state: %s', id(self), self._state)
            raise RuntimeError('Future in unexpected state')
        self._state = 'RUNNING'
        return True

    def set_result(self, result):
        if self.done():
            raise InvalidStateError(f'{self._state}: {self!r}')
        self._result = result
        self._complete('FINISHED')

    def set_exception(self, exception):
        if self.done():
            raise InvalidStateError(f'{self._state}: {self!r}')
        self._exception = exception
        self._complete('FINISHED')

    def exception(self, timeout=None):
        if not self.done():
            _wait_pending(timeout)
        if self.cancelled():
            raise CancelledError()
        if self._state != 'FINISHED':
            raise TimeoutError()
        return self._exception

    def result(self, timeout=None):
        error = self.exception(timeout)
        if error is not None:
            raise error
        return self._result


def _notified(future):
    # A cancellation is visible to result() immediately. Group waits see it
    # when the executor acknowledges that it will skip the work.
    return future._state in ('FINISHED', 'CANCELLED_AND_NOTIFIED')


def wait(fs, timeout=None, return_when=ALL_COMPLETED):
    futures = set(fs)
    done = {f for f in futures if _notified(f)}
    pending = futures - done
    if pending:
        if return_when not in (FIRST_COMPLETED, FIRST_EXCEPTION, ALL_COMPLETED):
            raise ValueError(f'Invalid return condition: {return_when!r}')
        ready = ((return_when == FIRST_COMPLETED and done) or
                 (return_when == FIRST_EXCEPTION and any(
                     not f.cancelled() and f.exception() is not None for f in done)))
        if not ready:
            _wait_pending(timeout)
            done.update(f for f in pending if _notified(f))
            pending -= done
    return DoneAndNotDoneFutures(done, pending)


def as_completed(fs, timeout=None):
    end = None if timeout is None else monotonic() + timeout
    pending = set(fs)
    total = len(pending)
    ready = deque()

    def notify(future):
        ready.append(future)

    # While the iterator is suspended the caller can complete several more
    # futures. Record their completion order before invoking user callbacks.
    for future in pending:
        if _notified(future):
            ready.append(future)
        else:
            future._waiters.add(notify)
    try:
        while pending:
            if not ready:
                _wait_pending(None if end is None else end - monotonic())
                if not ready:
                    raise TimeoutError(f'{len(pending)} (of {total}) futures unfinished')
            future = ready.popleft()
            pending.remove(future)
            yield future
    finally:
        for future in pending:
            future._waiters.discard(notify)


class Executor:
    def submit(self, fn, /, *args, **kwargs):
        raise NotImplementedError()

    def map(self, fn, *iterables, timeout=None, chunksize=1):
        end = None if timeout is None else monotonic() + timeout
        futures = [self.submit(fn, *args) for args in zip(*iterables)]

        def results():
            futures.reverse()
            try:
                while futures:
                    future = futures.pop()
                    try:
                        result = future.result(None if end is None else end - monotonic())
                    finally:
                        future.cancel()
                    yield result
            finally:
                for future in futures:
                    future.cancel()

        return results()

    def shutdown(self, wait=True, *, cancel_futures=False):
        """Subclasses release any resources they own here."""

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc_value, traceback):
        self.shutdown(wait=True)
        return False
