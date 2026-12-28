"""Header exceptions from CPython 3.13.5 Lib/email/errors.py.

Copyright (C) 2001-2006 Python Software Foundation. See LICENSE-CPython.txt.
"""


class MessageError(Exception):
    """Base class for email errors."""


class MessageParseError(MessageError):
    """Error reading a message."""


class HeaderParseError(MessageParseError):
    """Error reading an encoded header."""
