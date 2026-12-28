"""Search path operations adapted from CPython 3.13.5 Lib/site.py.

See LICENSE-CPython.txt for license and attribution.
"""

import os
import sys


def makepath(*paths):
    path = os.path.join(*paths)
    try:
        path = os.path.abspath(path)
    except OSError:
        pass
    return path, os.path.normcase(path)


def removeduppaths():
    """Make the search paths absolute and keep their first occurrence."""
    unique = []
    known = set()
    for item in sys.path:
        path, key = makepath(item)
        if key not in known:
            unique.append(path)
            known.add(key)
    sys.path[:] = unique
    return known


def _init_pathinfo():
    """Return normalized keys for existing search path entries."""
    known = set()
    for item in sys.path:
        try:
            if os.path.exists(item):
                _, key = makepath(item)
                known.add(key)
        except TypeError:
            continue
    return known


def setquit():
    """Install fresh quit and exit helpers in the builtins namespace."""
    import builtins
    import _sitebuiltins
    builtins.quit = _sitebuiltins._quitter('quit')
    builtins.exit = _sitebuiltins._quitter('exit')


def setcopyright():
    """Install fresh notices using the license packaged with the application."""
    import builtins
    import _sitebuiltins
    builtins.copyright = _sitebuiltins._Printer('copyright', sys.copyright)
    builtins.credits = _sitebuiltins._credits()
    builtins.license = _sitebuiltins._Printer('license', _sitebuiltins._license_text)
