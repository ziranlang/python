"""The results of the running tests. A program can't take over control-C."""
__unittest = True

_results = []


def registerResult(result):
    _results.append(result)


def removeResult(result):
    if result in _results:
        _results.remove(result)
        return True
    return False


def installHandler():
    raise NotImplementedError("a program can't handle control-C")


def removeHandler(method=None):
    return method
