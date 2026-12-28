"""URL requests and local URL handlers. Adapted from CPython 3.13 (PSF)."""

import base64
import io
import mimetypes
import os
import tempfile
import time
from urllib.parse import quote_from_bytes, unquote, unquote_to_bytes, urlparse
from urllib.response import addinfourl
from urllib.error import URLError, ContentTooShortError


def url2pathname(pathname):
    if pathname.startswith('///'):
        pathname = pathname[2:]
    elif pathname.startswith('//localhost/'):
        pathname = pathname[11:]
    return os.fsdecode(unquote_to_bytes(pathname))


def pathname2url(pathname):
    if pathname.startswith('//'):
        pathname = '//' + pathname
    return quote_from_bytes(os.fsencode(pathname))


def request_host(request):
    host = urlparse(request.full_url)[1] or request.get_header('Host', '')
    name, sep, port = host.rpartition(':')
    if sep and port.isascii() and port.isdigit():
        host = name
    return host.lower()


class Request:
    def __init__(self, url, data=None, headers={}, origin_req_host=None,
                 unverifiable=False, method=None):
        self.full_url = url
        self.headers = {}
        self.unredirected_hdrs = {}
        self._data = None
        self.data = data
        self._tunnel_host = None
        for key, value in headers.items():
            self.add_header(key, value)
        self.origin_req_host = request_host(self) if origin_req_host is None else origin_req_host
        self.unverifiable = unverifiable
        if method:
            self.method = method

    @property
    def full_url(self):
        if self.fragment:
            return self._full_url + '#' + self.fragment
        return self._full_url

    @full_url.setter
    def full_url(self, url):
        url = str(url).strip()
        if url.startswith('<') and url.endswith('>'):
            url = url[1:-1].strip()
        if url.startswith('URL:'):
            url = url[4:].strip()
        path, tag, fragment = url.rpartition('#')
        self._full_url = path if tag else url
        self.fragment = fragment if tag else None
        self._parse()

    @full_url.deleter
    def full_url(self):
        self._full_url = self.fragment = None
        self.selector = ''

    def _parse(self):
        scheme, sep, rest = self._full_url.partition(':')
        if not sep or not scheme or '/' in scheme:
            raise ValueError('unknown url type: %r' % self.full_url)
        self.type = scheme.lower()
        self.host = None
        if rest.startswith('//'):
            rest = rest[2:]
            end = len(rest)
            for separator in '/?#':
                index = rest.find(separator)
                if 0 <= index < end:
                    end = index
            self.host = unquote(rest[:end])
            rest = rest[end:]
            if rest and not rest.startswith('/'):
                rest = '/' + rest
        self.selector = rest

    @property
    def data(self):
        return self._data

    @data.setter
    def data(self, data):
        if data != self._data:
            self._data = data
            self.remove_header('Content-length')

    @data.deleter
    def data(self):
        self.data = None

    def get_method(self):
        return getattr(self, 'method', 'GET' if self.data is None else 'POST')

    def get_full_url(self):
        return self.full_url

    def set_proxy(self, host, type):
        if self.type == 'https' and not self._tunnel_host:
            self._tunnel_host = self.host
        else:
            self.type = type
            self.selector = self.full_url
        self.host = host

    def has_proxy(self):
        return self.selector == self.full_url

    def add_header(self, key, val):
        self.headers[key.capitalize()] = val

    def add_unredirected_header(self, key, val):
        self.unredirected_hdrs[key.capitalize()] = val

    def has_header(self, header_name):
        return header_name in self.headers or header_name in self.unredirected_hdrs

    def get_header(self, header_name, default=None):
        return self.headers.get(header_name, self.unredirected_hdrs.get(header_name, default))

    def remove_header(self, header_name):
        self.headers.pop(header_name, None)
        self.unredirected_hdrs.pop(header_name, None)

    def header_items(self):
        headers = self.unredirected_hdrs.copy()
        headers.update(self.headers)
        return list(headers.items())


class _Headers:
    """The MIME fields produced by local URL handlers, in transmission order."""
    def __init__(self, media, length, modified=None):
        self._fields = [('Content-type', media), ('Content-length', str(length))]
        if modified is not None:
            self._fields.append(('Last-modified', modified))

    def items(self):
        return self._fields.copy()

    def keys(self):
        return [name for name, value in self._fields]

    def values(self):
        return [value for name, value in self._fields]

    def __iter__(self):
        return iter(self.keys())

    def __len__(self):
        return len(self._fields)

    def get(self, name, failobj=None):
        for key, value in self._fields:
            if key.lower() == name.lower():
                return value
        return failobj

    def __getitem__(self, name):
        return self.get(name)

    def __contains__(self, name):
        return self.get(name) is not None

    def get_content_type(self):
        media = self.get('Content-type').partition(';')[0].strip().lower()
        return media if media.count('/') == 1 else 'text/plain'

    def get_content_charset(self, failobj=None):
        for parameter in self.get('Content-type').split(';')[1:]:
            key, sep, value = parameter.partition('=')
            if sep and key.strip().lower() == 'charset':
                charset = value.strip().strip('"')
                return charset.lower() if charset.isascii() else failobj
        return failobj


class BaseHandler:
    handler_order = 500

    def add_parent(self, parent):
        self.parent = parent

    def close(self):
        pass


class DataHandler(BaseHandler):
    def data_open(self, req):
        url = req.full_url
        media, payload = url.split(':', 1)[1].split(',', 1)
        for char in media:
            if ord(char) < 32 or ord(char) == 127:
                raise ValueError('Control characters not allowed in data: mediatype')
        body = unquote_to_bytes(payload)
        if media.endswith(';base64'):
            media = media[:-7]
            body = base64.decodebytes(body)
        headers = _Headers(media or 'text/plain;charset=US-ASCII', len(body))
        return addinfourl(io.BytesIO(body), headers, url)


class FileHandler(BaseHandler):
    def file_open(self, req):
        return self.open_local_file(req)

    def open_local_file(self, req):
        host = req.host or ''
        if host.lower() not in ('', 'localhost', '127.0.0.1'):
            raise URLError('file not on local host')
        path = url2pathname(req.selector)
        try:
            stat = os.stat(path)
            modified = time.strftime('%a, %d %b %Y %H:%M:%S GMT', time.gmtime(stat.st_mtime))
            media = mimetypes.guess_type(req.selector)[0] or 'text/plain'
            headers = _Headers(media, stat.st_size, modified)
            return addinfourl(open(path, 'rb'), headers, 'file://' + host + req.selector)
        except OSError as exc:
            raise URLError(exc)


class UnknownHandler(BaseHandler):
    def unknown_open(self, req):
        raise URLError('unknown url type: ' + req.type)


class OpenerDirector:
    def __init__(self):
        self.handlers = []

    def add_handler(self, handler):
        if not hasattr(handler, 'add_parent'):
            raise TypeError('expected BaseHandler instance, got %r' % type(handler))
        self.handlers.append(handler)
        self.handlers.sort(key=lambda item: item.handler_order)
        handler.add_parent(self)

    def _open(self, req):
        for method in ('default_open', req.type + '_open', 'unknown_open'):
            for handler in self.handlers:
                operation = getattr(handler, method, None)
                if operation is not None:
                    response = operation(req)
                    if response is not None:
                        return response

    def open(self, fullurl, data=None, timeout=None):
        req = Request(fullurl) if isinstance(fullurl, str) else fullurl
        if data is not None:
            req.data = data
        req.timeout = timeout
        protocol = req.type
        for handler in self.handlers:
            process = getattr(handler, protocol + '_request', None)
            if process is not None:
                req = process(req)
        response = self._open(req)
        for handler in self.handlers:
            process = getattr(handler, protocol + '_response', None)
            if process is not None:
                response = process(req, response)
        return response


def build_opener(*handlers):
    opener = OpenerDirector()
    custom = [h() if isinstance(h, type) else h for h in handlers]
    for cls in (UnknownHandler, FileHandler, DataHandler):
        if not any(isinstance(h, cls) for h in custom):
            opener.add_handler(cls())
    for handler in custom:
        opener.add_handler(handler)
    return opener


_opener = None


def install_opener(opener):
    global _opener
    _opener = opener


def urlopen(url, data=None, timeout=None, *, context=None):
    if context is not None:
        raise NotImplementedError('TLS contexts require an HTTPS handler')
    if _opener is None:
        install_opener(build_opener())
    return _opener.open(url, data, timeout)


_url_tempfiles = []


def urlretrieve(url, filename=None, reporthook=None, data=None):
    scheme, _, path = url.partition(':')
    with urlopen(url, data) as source:
        headers = source.info()
        if scheme.lower() == 'file' and not filename:
            return os.path.normpath(path), headers
        if filename:
            target = open(filename, 'wb')
        else:
            fd, filename = tempfile.mkstemp()
            _url_tempfiles.append(filename)
            target = os.fdopen(fd, 'wb')
        with target:
            size = int(headers.get('Content-Length', -1))
            received = 0
            blocks = 0
            while True:
                if reporthook:
                    reporthook(blocks, 8192, size)
                block = source.read(8192)
                if not block:
                    break
                received += len(block)
                target.write(block)
                blocks += 1
    if received < size:
        raise ContentTooShortError(
            'retrieval incomplete: got only %i out of %i bytes' % (received, size),
            (filename, headers))
    return filename, headers


def urlcleanup():
    for path in _url_tempfiles:
        try:
            os.unlink(path)
        except OSError:
            pass
    _url_tempfiles.clear()
    install_opener(None)
