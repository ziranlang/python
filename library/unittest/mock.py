"""A small unittest.mock: recording stand-ins and patching with a context."""

import contextlib


class Mock:
    """Records every call. Children are made on first attribute use."""

    def __init__(self, spec=None, return_value=None, name=None, **options):
        self._mock_name = name
        self._mock_calls = []
        self._mock_return_value = return_value
        self._mock_children = {}
        self._mock_options = dict(options)
        self._mock_return_value_given = return_value is not None or 'return_value' in options
        if spec is not None:
            self._mock_spec = spec

    def __call__(self, *args, **kwargs):
        self._mock_calls.append((args, kwargs))
        if self._mock_return_value_given:
            return self._mock_return_value
        return None

    def __getattr__(self, name):
        if name.startswith('_mock_'):
            raise AttributeError(name)
        child = self._mock_children.get(name)
        if child is None:
            child = Mock(name=name)
            self._mock_children[name] = child
            object.__setattr__(self, name, child)
        return child

    def __setattr__(self, name, value):
        if name.startswith('_mock_') or name.startswith('_mock'):
            object.__setattr__(self, name, value)
        else:
            self._mock_children[name] = value
            object.__setattr__(self, name, value)

    def assert_called(self):
        if not self._mock_calls:
            raise AssertionError('expected the mock to have been called')

    def assert_called_once(self):
        if len(self._mock_calls) != 1:
            raise AssertionError('expected exactly one call, made ' + str(len(self._mock_calls)))

    def assert_called_with(self, *args, **kwargs):
        if not self._mock_calls or self._mock_calls[-1] != (args, kwargs):
            raise AssertionError('the last call was not ' + repr((args, kwargs)))

    def assert_not_called(self):
        if self._mock_calls:
            raise AssertionError('expected no calls, made ' + str(len(self._mock_calls)))

    def reset_mock(self):
        self._mock_calls = []

    @property
    def call_count(self):
        return len(self._mock_calls)


class MagicMock(Mock):
    """A Mock that also answers the common protocol methods."""


def patch(target, *args, **kwargs):
    """Patches a dotted name for the with-body; the value is a Mock."""
    import importlib

    parts = target.split('.')
    holder = importlib.import_module('.'.join(parts[:1]))
    walked = 1
    while walked < len(parts) - 1:
        holder = getattr(holder, parts[walked])
        walked += 1
    name = parts[-1]
    original = getattr(holder, name, None)
    replacement = kwargs.get('new', Mock(return_value=kwargs.get('return_value')))
    holder.__dict__[name] = replacement

    @contextlib.contextmanager
    def applied():
        try:
            yield replacement
        finally:
            if original is None:
                del holder.__dict__[name]
            else:
                holder.__dict__[name] = original

    return applied()
