"""Future and executor interfaces for application-provided executors."""
from ._base import (ALL_COMPLETED, FIRST_COMPLETED, FIRST_EXCEPTION,
                    BrokenExecutor, CancelledError, Executor, Future,
                    InvalidStateError, TimeoutError, as_completed, wait)
