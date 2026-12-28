"""Expose the shared C99 URL parser through the urllib package."""

from _urllib_parse import (
    quote, quote_plus, unquote, unquote_plus, quote_from_bytes, unquote_to_bytes,
    parse_qsl, parse_qs, urlencode, urlparse, urlsplit, urlunparse, urlunsplit,
    urljoin, urldefrag, ParseResult, SplitResult, DefragResult, ParseResultBytes,
    SplitResultBytes, DefragResultBytes, idna_ascii, idna_unicode, uri_valid,
    url_valid, uri_resolve,
)
