"""Linux process resource limits and accounting for the current image."""
import operator as _operator
import os as _os

error = OSError
RLIM_INFINITY = -1
RLIMIT_CPU = 0
RLIMIT_FSIZE = 1
RLIMIT_DATA = 2
RLIMIT_STACK = 3
RLIMIT_CORE = 4
RLIMIT_RSS = 5
RLIMIT_NPROC = 6
RLIMIT_NOFILE = RLIMIT_OFILE = 7
RLIMIT_MEMLOCK = 8
RLIMIT_AS = 9
RLIMIT_SIGPENDING = 11
RLIMIT_MSGQUEUE = 12
RLIMIT_NICE = 13
RLIMIT_RTPRIO = 14
RLIMIT_RTTIME = 15
RUSAGE_SELF = 0
RUSAGE_CHILDREN = -1
RUSAGE_THREAD = 1


def _key(resource):
    key = _operator.index(resource)
    if key < -2147483648 or key > 2147483647:
        raise OverflowError('Python int too large to convert to C int')
    if key < 0 or key > RLIMIT_RTTIME:
        raise ValueError('invalid resource specified')
    return key


def _limit(value):
    limit = _operator.index(value)
    if not -(1 << 63) <= limit < 1 << 63:
        raise OverflowError('Python int too large to convert to C long')
    if limit < -1:
        limit += 1 << 64
    return limit


def _pair(limits):
    pair = tuple(limits)
    if len(pair) != 2:
        raise ValueError('expected a tuple of 2 integers')
    return _limit(pair[0]), _limit(pair[1])


def getrlimit(resource, /):
    return _os._prlimit(0, _key(resource), None)


def setrlimit(resource, limits, /):
    _os._prlimit(0, _key(resource), _pair(limits))


def prlimit(pid, resource, limits=None, /):
    pid = _operator.index(pid)
    key = _key(resource)
    return _os._prlimit(pid, key, None if limits is None else _pair(limits))


def getpagesize():
    return _os.sysconf('SC_PAGESIZE')


_fields = ('ru_utime', 'ru_stime', 'ru_maxrss', 'ru_ixrss', 'ru_idrss', 'ru_isrss',
           'ru_minflt', 'ru_majflt', 'ru_nswap', 'ru_inblock', 'ru_oublock',
           'ru_msgsnd', 'ru_msgrcv', 'ru_nsignals', 'ru_nvcsw', 'ru_nivcsw')


_missing = object()


class struct_rusage(tuple):
    n_fields = n_sequence_fields = 16
    n_unnamed_fields = 0

    def __new__(cls, sequence, dict=_missing):
        if dict is not _missing and not isinstance(dict, type({})):
            raise TypeError('resource.struct_rusage() takes a dict as second arg, if any')
        try:
            values = tuple(sequence)
        except TypeError:
            raise TypeError('constructor requires a sequence') from None
        if len(values) != 16:
            raise TypeError(f'resource.struct_rusage() takes a 16-sequence ({len(values)}-sequence given)')
        if dict is not _missing and dict:
            raise TypeError('resource.struct_rusage() got duplicate or unexpected field name(s)')
        return super().__new__(cls, values)

    def __repr__(self):
        fields = (key + '=' + repr(value) for key, value in zip(_fields, self))
        return 'resource.struct_rusage(' + ', '.join(fields) + ')'

    __str__ = __repr__
    ru_utime = property(_operator.itemgetter(0))
    ru_stime = property(_operator.itemgetter(1))
    ru_maxrss = property(_operator.itemgetter(2))
    ru_ixrss = property(_operator.itemgetter(3))
    ru_idrss = property(_operator.itemgetter(4))
    ru_isrss = property(_operator.itemgetter(5))
    ru_minflt = property(_operator.itemgetter(6))
    ru_majflt = property(_operator.itemgetter(7))
    ru_nswap = property(_operator.itemgetter(8))
    ru_inblock = property(_operator.itemgetter(9))
    ru_oublock = property(_operator.itemgetter(10))
    ru_msgsnd = property(_operator.itemgetter(11))
    ru_msgrcv = property(_operator.itemgetter(12))
    ru_nsignals = property(_operator.itemgetter(13))
    ru_nvcsw = property(_operator.itemgetter(14))
    ru_nivcsw = property(_operator.itemgetter(15))


def getrusage(who, /):
    raw = _os._getrusage(who)
    user = raw[0] + raw[1] / 1000000.0
    system = raw[2] + raw[3] / 1000000.0
    return struct_rusage((float(user), float(system)) + tuple(raw[4:]))
