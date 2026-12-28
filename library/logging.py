"""Logging for portable Python images. See RESEARCH.md and LICENSE-CPython.txt."""
import os
import re
import sys
import time
import traceback
from string import Formatter as _Fields, Template

raiseExceptions = True

NOTSET = 0
DEBUG = 10
INFO = 20
WARNING = WARN = 30
ERROR = 40
CRITICAL = FATAL = 50
_levelToName = {0: 'NOTSET', 10: 'DEBUG', 20: 'INFO', 30: 'WARNING', 40: 'ERROR', 50: 'CRITICAL'}
_nameToLevel = {name: level for level, name in _levelToName.items()}
_nameToLevel.update(WARN=WARN, FATAL=FATAL)
_started = time.time_ns()
BASIC_FORMAT = '%(levelname)s:%(name)s:%(message)s'
_formats = {'%': BASIC_FORMAT, '{': '{levelname}:{name}:{message}', '$': '${levelname}:${name}:${message}'}


def getLevelNamesMapping():
    return _nameToLevel.copy()


def getLevelName(level):
    if level in _levelToName:
        return _levelToName[level]
    if level in _nameToLevel:
        return _nameToLevel[level]
    return 'Level ' + str(level)


def addLevelName(level, levelName):
    _levelToName[level] = levelName
    _nameToLevel[levelName] = level


def _checkLevel(level):
    if isinstance(level, int):
        return level
    if not isinstance(level, str):
        raise TypeError('Level not an integer or a valid string: ' + repr(level))
    if level not in _nameToLevel:
        raise ValueError('Unknown level: ' + repr(level))
    return _nameToLevel[level]


class LogRecord:
    def __init__(self, name, level, pathname, lineno, msg, args, exc_info, func=None, sinfo=None, **kwargs):
        now = time.time_ns()
        self.name = name
        self.levelno = level
        self.levelname = getLevelName(level)
        self.pathname = pathname
        self.filename = os.path.basename(pathname)
        self.module = os.path.splitext(self.filename)[0]
        self.lineno = lineno
        self.funcName = func
        self.msg = msg
        if args and len(args) == 1 and isinstance(args[0], dict) and args[0]:
            args = args[0]
        self.args = args
        self.exc_info = exc_info
        self.exc_text = None
        self.stack_info = sinfo
        self.created = now / 1000000000
        self.msecs = (now // 1000000) % 1000 + 0.0
        self.relativeCreated = (now - _started) / 1000000

    def getMessage(self):
        text = str(self.msg)
        return text % self.args if self.args else text

    def __repr__(self):
        return '<LogRecord: %s, %s, %s, %s, "%s">' % (self.name, self.levelno, self.pathname, self.lineno, self.msg)


_record_factory = LogRecord


def getLogRecordFactory():
    return _record_factory


def setLogRecordFactory(factory):
    global _record_factory
    _record_factory = factory


def makeLogRecord(dict):
    record = _record_factory(None, None, '', 0, '', (), None, None)
    for key, value in dict.items():
        setattr(record, key, value)
    return record


class Formatter:
    default_time_format = '%Y-%m-%d %H:%M:%S'
    default_msec_format = '%s,%03d'

    def __init__(self, fmt=None, datefmt=None, style='%', validate=True, *, defaults=None):
        if style not in _formats:
            raise ValueError('Style must be one of: %,{,$')
        self._style = style
        self._fmt = fmt or {'%': '%(message)s', '{': '{message}', '$': '${message}'}[style]
        self.datefmt = datefmt
        self._defaults = defaults
        if validate:
            self._validate()

    def _validate(self):
        if self._style == '%':
            if not re.search(r'%\(\w+\)[#0+ -]*(\*|\d+)?(\.(\*|\d+))?[diouxefgcrsa%]', self._fmt, re.I):
                raise ValueError("Invalid format '" + self._fmt + "' for '%' style")
            return
        if self._style == '$':
            template = Template(self._fmt)
            if not template.is_valid():
                raise ValueError("invalid format: bare '$' not allowed")
            if template.get_identifiers():
                return
        else:
            found = False
            try:
                for _, name, spec, conversion in _Fields().parse(self._fmt):
                    if name:
                        if not re.fullmatch(r'\w+(\.\w+|\[[^]]+\])*', name):
                            raise ValueError('invalid field name/expression: ' + repr(name))
                        found = True
                    if conversion and conversion not in 'rsa':
                        raise ValueError('invalid conversion: ' + repr(conversion))
                    if spec and not re.fullmatch(r'(.?[<>=^])?[+ -]?#?0?(\d+|\{\w+\})?[,_]?(\.(\d+|\{\w+\}))?[bcdefgnosx%]?', spec, re.I):
                        raise ValueError('bad specifier: ' + repr(spec))
            except ValueError as error:
                raise ValueError('invalid format: ' + str(error))
            if found:
                return
        raise ValueError('invalid format: no fields')

    def usesTime(self):
        return {'%': '%(asctime)', '{': '{asctime', '$': '${asctime}'}[self._style] in self._fmt or (
            self._style == '$' and '$asctime' in self._fmt)

    def formatTime(self, record, datefmt=None):
        stamp = time.localtime(record.created)
        text = time.strftime(datefmt or self.default_time_format, stamp)
        if not datefmt and self.default_msec_format:
            text = self.default_msec_format % (text, record.msecs)
        return text

    def formatMessage(self, record):
        fields = dict(self._defaults or {})
        fields.update(record.__dict__)
        try:
            if self._style == '%':
                return self._fmt % fields
            if self._style == '{':
                return self._fmt.format_map(fields)
            return Template(self._fmt).substitute(fields)
        except KeyError as error:
            raise ValueError('Formatting field not found in record: ' + str(error))

    def formatException(self, ei):
        return ''.join(traceback.format_exception(*ei)).rstrip('\n')

    def formatStack(self, stack_info):
        return stack_info

    def format(self, record):
        record.message = record.getMessage()
        if self.usesTime():
            record.asctime = self.formatTime(record, self.datefmt)
        text = self.formatMessage(record)
        if record.exc_info and not record.exc_text:
            record.exc_text = self.formatException(record.exc_info)
        if record.exc_text:
            text += ('' if text.endswith('\n') else '\n') + record.exc_text
        if record.stack_info:
            text += ('' if text.endswith('\n') else '\n') + self.formatStack(record.stack_info)
        return text


_defaultFormatter = Formatter()


class Filter:
    def __init__(self, name=''):
        self.name = name
        self.nlen = len(name)

    def filter(self, record):
        return not self.name or record.name == self.name or record.name.startswith(self.name + '.')


class Filterer:
    def __init__(self):
        self.filters = []

    def addFilter(self, filter):
        if filter not in self.filters:
            self.filters.append(filter)

    def removeFilter(self, filter):
        if filter in self.filters:
            self.filters.remove(filter)

    def filter(self, record):
        for test in self.filters:
            result = test.filter(record) if hasattr(test, 'filter') else test(record)
            if not result:
                return False
            if isinstance(result, LogRecord):
                record = result
        return record


class Handler(Filterer):
    def __init__(self, level=NOTSET):
        super().__init__()
        self.level = _checkLevel(level)
        self.formatter = None
        self._closed = False

    def setFormatter(self, fmt):
        self.formatter = fmt

    def setLevel(self, level):
        self.level = _checkLevel(level)

    def format(self, record):
        return (self.formatter or _defaultFormatter).format(record)

    def handle(self, record):
        result = self.filter(record)
        if result:
            self.emit(result if isinstance(result, LogRecord) else record)
        return result

    def emit(self, record):
        raise NotImplementedError('emit must be implemented by Handler subclasses')

    def handleError(self, record):
        if raiseExceptions and sys.stderr:
            sys.stderr.write('--- Logging error ---\n')
            traceback.print_exception(*sys.exc_info(), file=sys.stderr)
            sys.stderr.write('Call stack:\n')
            traceback.print_stack(file=sys.stderr)
            sys.stderr.write('Message: %r\nArguments: %s\n' % (record.msg, record.args))

    def close(self):
        self._closed = True


class NullHandler(Handler):
    def handle(self, record):
        pass

    def emit(self, record):
        pass


class StreamHandler(Handler):
    terminator = '\n'

    def __init__(self, stream=None):
        super().__init__()
        self.stream = sys.stderr if stream is None else stream

    def setStream(self, stream):
        if stream is not self.stream:
            old = self.stream
            self.flush()
            self.stream = stream
            return old

    def flush(self):
        if self.stream and hasattr(self.stream, 'flush'):
            self.stream.flush()

    def emit(self, record):
        try:
            text = self.format(record)
            self.stream.write(text + self.terminator)
            self.flush()
        except RecursionError:
            raise
        except Exception:
            self.handleError(record)


class _StderrHandler(StreamHandler):
    def __init__(self):
        Handler.__init__(self, WARNING)

    @property
    def stream(self):
        return sys.stderr


lastResort = _StderrHandler()


class _LogMethods:
    def debug(self, msg, *args, **kwargs):
        self.log(DEBUG, msg, *args, **kwargs)

    def info(self, msg, *args, **kwargs):
        self.log(INFO, msg, *args, **kwargs)

    def warning(self, msg, *args, **kwargs):
        self.log(WARNING, msg, *args, **kwargs)

    def error(self, msg, *args, **kwargs):
        self.log(ERROR, msg, *args, **kwargs)

    def critical(self, msg, *args, **kwargs):
        self.log(CRITICAL, msg, *args, **kwargs)

    fatal = critical

    def exception(self, msg, *args, exc_info=True, **kwargs):
        self.error(msg, *args, exc_info=exc_info, **kwargs)


class Logger(Filterer, _LogMethods):
    def __init__(self, name, level=NOTSET):
        super().__init__()
        self.name = name
        self.level = _checkLevel(level)
        self.parent = None
        self.handlers = []
        self.propagate = True
        self.disabled = False

    def __repr__(self):
        return '<%s %s (%s)>' % (type(self).__name__, self.name, getLevelName(self.getEffectiveLevel()))

    def setLevel(self, level):
        self.level = _checkLevel(level)

    def getEffectiveLevel(self):
        current = self
        while current is not None:
            if current.level:
                return current.level
            current = current.parent
        return NOTSET

    def isEnabledFor(self, level):
        return not self.disabled and level > self.manager.disable and level >= self.getEffectiveLevel()

    def getChild(self, suffix):
        return self.manager.getLogger(suffix if self is self.root else self.name + '.' + suffix)

    def getChildren(self):
        depth = 0 if self is self.root else self.name.count('.') + 1
        children = set()
        for candidate in self.manager.loggerDict.values():
            if candidate.parent is self and candidate.name.count('.') == depth:
                children.add(candidate)
        return children

    def addHandler(self, hdlr):
        if hdlr not in self.handlers:
            self.handlers.append(hdlr)

    def removeHandler(self, hdlr):
        if hdlr in self.handlers:
            self.handlers.remove(hdlr)

    def hasHandlers(self):
        current = self
        while current is not None:
            if current.handlers:
                return True
            current = current.parent if current.propagate else None
        return False

    def findCaller(self, stack_info=False, stacklevel=1):
        # SDK library functions have no user positions. The first visible
        # frame already belongs to the caller, as it does for warnings.
        frame = sys._getframe()
        while stacklevel > 1 and frame.f_back is not None:
            frame = frame.f_back
            stacklevel -= 1
        info = None
        if stack_info:
            info = 'Stack (most recent call last):\n' + ''.join(traceback.format_stack(frame)).rstrip('\n')
        return frame.f_code.co_filename, frame.f_lineno, frame.f_code.co_name, info

    def makeRecord(self, name, level, fn, lno, msg, args, exc_info, func=None, extra=None, sinfo=None):
        record = _record_factory(name, level, fn, lno, msg, args, exc_info, func, sinfo)
        if extra is not None:
            for key in extra:
                if key in ('message', 'asctime') or key in record.__dict__:
                    raise KeyError('Attempt to overwrite %r in LogRecord' % key)
                setattr(record, key, extra[key])
        return record

    def log(self, level, msg, *args, **kwargs):
        if not isinstance(level, int):
            raise TypeError('level must be an integer')
        if self.isEnabledFor(level):
            self._log(level, msg, args, **kwargs)

    def _log(self, level, msg, args, exc_info=None, extra=None, stack_info=False, stacklevel=1):
        filename, line, func, stack = self.findCaller(stack_info, stacklevel)
        if isinstance(exc_info, BaseException):
            exc_info = (type(exc_info), exc_info, exc_info.__traceback__)
        elif exc_info and not isinstance(exc_info, tuple):
            exc_info = sys.exc_info()
        record = self.makeRecord(self.name, level, filename, line, msg, args, exc_info, func, extra, stack)
        self.handle(record)

    def handle(self, record):
        if not self.disabled:
            result = self.filter(record)
            if result:
                self.callHandlers(result if isinstance(result, LogRecord) else record)

    def callHandlers(self, record):
        # Ancestor handlers apply their own thresholds. Parent logger filters
        # and levels are only consulted for records originating at that parent.
        current = self
        found = False
        while current is not None:
            for handler in current.handlers:
                found = True
                if record.levelno >= handler.level:
                    handler.handle(record)
            current = current.parent if current.propagate else None
        if not found and lastResort is not None and record.levelno >= lastResort.level:
            lastResort.handle(record)


class RootLogger(Logger):
    def __init__(self, level):
        super().__init__('root', level)


class Manager:
    def __init__(self, rootnode):
        self.root = rootnode
        self.loggerDict = {}
        self.disable = NOTSET
        self.loggerClass = None

    def getLogger(self, name):
        if not isinstance(name, str):
            raise TypeError('A logger name must be a string')
        if name in self.loggerDict:
            return self.loggerDict[name]
        logger = (self.loggerClass or _logger_class)(name)
        logger.manager = self
        prefix = name.rpartition('.')[0]
        while prefix and prefix not in self.loggerDict:
            prefix = prefix.rpartition('.')[0]
        logger.parent = self.loggerDict.get(prefix, self.root)
        # A new intermediate logger takes over just the descendants that
        # previously reported to its own parent. Deeper branches stay intact.
        for child in self.loggerDict.values():
            if child.parent is logger.parent and child.name.startswith(name + '.'):
                child.parent = logger
        self.loggerDict[name] = logger
        return logger


_logger_class = Logger
root = RootLogger(WARNING)
Logger.root = root
Logger.manager = Manager(root)


def getLoggerClass():
    return _logger_class


def setLoggerClass(klass):
    global _logger_class
    if not issubclass(klass, Logger):
        raise TypeError('logger not derived from logging.Logger: ' + klass.__name__)
    _logger_class = klass


def getLogger(name=None):
    return root if not name or name == root.name else Logger.manager.getLogger(name)


def disable(level=CRITICAL):
    root.manager.disable = _checkLevel(level)


class LoggerAdapter(_LogMethods):
    def __init__(self, logger, extra=None, merge_extra=False):
        self.logger = logger
        self.extra = extra
        self.merge_extra = merge_extra

    @property
    def name(self):
        return self.logger.name

    def setLevel(self, level):
        self.logger.setLevel(level)

    def getEffectiveLevel(self):
        return self.logger.getEffectiveLevel()

    def isEnabledFor(self, level):
        return self.logger.isEnabledFor(level)

    def hasHandlers(self):
        return self.logger.hasHandlers()

    def process(self, msg, kwargs):
        if self.merge_extra and 'extra' in kwargs:
            combined = dict(self.extra or {})
            combined.update(kwargs['extra'])
            kwargs['extra'] = combined
        else:
            kwargs['extra'] = self.extra
        return msg, kwargs

    def log(self, level, msg, *args, **kwargs):
        if self.isEnabledFor(level):
            msg, kwargs = self.process(msg, kwargs)
            self.logger.log(level, msg, *args, **kwargs)


class FileHandler(StreamHandler):
    def __init__(self, filename, mode='a', encoding=None, delay=False, errors=None):
        self.baseFilename = os.path.abspath(os.fspath(filename))
        self.mode = mode
        self.encoding = encoding
        self.errors = errors
        self.delay = delay
        if delay:
            Handler.__init__(self)
            self.stream = None
        else:
            super().__init__(self._open())

    def _open(self):
        return open(self.baseFilename, self.mode, encoding=self.encoding, errors=self.errors)

    def emit(self, record):
        if self.stream is None:
            if self.mode == 'w' and self._closed:
                return
            self.stream = self._open()
        super().emit(record)

    def close(self):
        try:
            if self.stream is not None:
                try:
                    self.flush()
                finally:
                    stream = self.stream
                    self.stream = None
                    stream.close()
        finally:
            super().close()


def basicConfig(**kwargs):
    if kwargs.pop('force', False):
        for handler in root.handlers[:]:
            root.removeHandler(handler)
            handler.close()
    if root.handlers:
        return
    encoding = kwargs.pop('encoding', None)
    errors = kwargs.pop('errors', 'backslashreplace')
    handlers = kwargs.pop('handlers', None)
    if handlers is None:
        if 'stream' in kwargs and 'filename' in kwargs:
            raise ValueError("'stream' and 'filename' should not be specified together")
        filename = kwargs.pop('filename', None)
        mode = kwargs.pop('filemode', 'a')
        if filename:
            handlers = [FileHandler(filename, mode, encoding, errors=None if 'b' in mode else errors)]
        else:
            handlers = [StreamHandler(kwargs.pop('stream', None))]
    elif 'stream' in kwargs or 'filename' in kwargs:
        raise ValueError("'stream' or 'filename' should not be specified together with 'handlers'")
    style = kwargs.pop('style', '%')
    if style not in _formats:
        raise ValueError('Style must be one of: %,{,$')
    formatter = Formatter(kwargs.pop('format', _formats[style]), kwargs.pop('datefmt', None), style)
    for handler in handlers:
        if handler.formatter is None:
            handler.setFormatter(formatter)
        root.addHandler(handler)
    level = kwargs.pop('level', None)
    if level is not None:
        root.setLevel(level)
    if kwargs:
        raise ValueError('Unrecognised argument(s): ' + ', '.join(kwargs))


def log(level, msg, *args, **kwargs):
    if not root.handlers:
        basicConfig()
    root.log(level, msg, *args, **kwargs)


def debug(msg, *args, **kwargs):
    log(DEBUG, msg, *args, **kwargs)


def info(msg, *args, **kwargs):
    log(INFO, msg, *args, **kwargs)


def warning(msg, *args, **kwargs):
    log(WARNING, msg, *args, **kwargs)


def error(msg, *args, **kwargs):
    log(ERROR, msg, *args, **kwargs)


def critical(msg, *args, **kwargs):
    log(CRITICAL, msg, *args, **kwargs)


fatal = critical


def exception(msg, *args, exc_info=True, **kwargs):
    error(msg, *args, exc_info=exc_info, **kwargs)
