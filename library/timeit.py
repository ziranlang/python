"""Measure callable statements in compiled Python programs on ZX."""
import time

__all__ = ['Timer', 'timeit', 'repeat', 'default_timer']
default_timer = time.perf_counter
default_number = 1000000
default_repeat = 5


def _action(value, name):
    if isinstance(value, str):
        if value.strip() == 'pass' or not value.strip():
            return None
        raise NotImplementedError('ZX cannot compile timeit source strings at runtime')
    if not callable(value):
        raise ValueError(name + ' is neither a string nor callable')
    return value


class Timer:
    def __init__(self, stmt='pass', setup='pass', timer=default_timer, globals=None):
        self.timer = timer
        self._setup = _action(setup, 'setup')
        self._stmt = _action(stmt, 'stmt')

    def timeit(self, number=default_number):
        iterations = range(number)
        setup, stmt, timer = self._setup, self._stmt, self.timer
        if setup is not None:
            setup()
        start = timer()
        if stmt is None:
            for _ in iterations:
                pass
        else:
            for _ in iterations:
                stmt()
        return timer() - start

    def repeat(self, repeat=default_repeat, number=default_number):
        return [self.timeit(number) for _ in range(repeat)]

    def autorange(self, callback=None):
        scale = 1
        while True:
            for factor in (1, 2, 5):
                number = scale * factor
                elapsed = self.timeit(number)
                if callback:
                    callback(number, elapsed)
                if elapsed >= 0.2:
                    return number, elapsed
            scale *= 10


def timeit(stmt='pass', setup='pass', timer=default_timer,
           number=default_number, globals=None):
    return Timer(stmt, setup, timer, globals).timeit(number)


def repeat(stmt='pass', setup='pass', timer=default_timer,
           repeat=default_repeat, number=default_number, globals=None):
    return Timer(stmt, setup, timer, globals).repeat(repeat, number)
