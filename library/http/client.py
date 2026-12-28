"""HTTP connection operations used by xmlrpc.client, via the ZX HTTP service.

The connection interface follows CPython 3.13.5 Lib/http/client.py (PSF license).
Host providers own sockets, TLS verification, framing and content decoding.
"""

from http import HTTPStatus
from io import BytesIO
from types import SimpleNamespace
from ziran.http.text import executeBinary as _execute


class HTTPException(Exception):
    pass


class InvalidURL(HTTPException):
    pass


class CannotSendRequest(HTTPException):
    pass


class CannotSendHeader(HTTPException):
    pass


class ResponseNotReady(HTTPException):
    pass


class HTTPResponse:
    def __init__(self, reply):
        self.status = reply.status
        try:
            self.reason = HTTPStatus(self.status).phrase
        except ValueError:
            self.reason = ''
        self._body = BytesIO(bytes(reply.bytes))
        # A provider delivers the decoded bytes, so consumers must not
        # decompress the payload a second time.
        self._headers = [(h.name, h.value) for h in reply.headers
                         if h.name.lower() != 'content-encoding']

    def read(self, amt=None):
        return self._body.read(amt)

    def getheader(self, name, default=None):
        values = [v for k, v in self._headers if k.lower() == name.lower()]
        return ', '.join(values) if values else default

    def getheaders(self):
        return list(self._headers)

    def close(self):
        self._body.close()


class HTTPConnection:
    default_port = 80
    _scheme = 'http'
    debuglevel = 0

    def __init__(self, host, port=None, timeout=None):
        if port is None and host.rfind(':') > host.rfind(']'):
            host, _, text = host.rpartition(':')
            if text:
                try:
                    port = int(text)
                except ValueError:
                    raise InvalidURL('nonnumeric port: %r' % text)
        if any(ord(c) <= 32 or ord(c) == 127 or c in '/?#@\\' for c in host):
            raise InvalidURL('invalid host')
        self.host = host[1:-1] if host.startswith('[') and host.endswith(']') else host
        self.port = self.default_port if port is None else port
        self.timeout = timeout
        self._request = None
        self._response = None

    def set_debuglevel(self, level):
        self.debuglevel = level

    def putrequest(self, method, url, skip_host=False, skip_accept_encoding=False):
        if self._request is not None or self._response is not None:
            raise CannotSendRequest()
        host = '[' + self.host + ']' if ':' in self.host else self.host
        if not url.startswith('/') or any(ord(c) <= 32 or ord(c) == 127 for c in url):
            raise InvalidURL('invalid request path')
        address = self._scheme + '://' + host + ':' + str(self.port) + url
        timeout = 120000 if self.timeout is None else int(self.timeout * 1000)
        self._request = SimpleNamespace(url=address, method=method, headers=[],
                                        timeout=timeout, maxBytes=33554448)
        self._length = None

    def putheader(self, header, value):
        if self._request is None:
            raise CannotSendHeader()
        name = header.lower()
        if name == 'content-length':
            self._length = int(value)
        elif name != 'accept-encoding':
            self._request.headers.append(SimpleNamespace(name=header, value=value))

    def endheaders(self, message_body=None):
        request = self._request
        if request is None:
            raise CannotSendHeader()
        self._request = None
        request.body = [] if message_body is None else list(message_body)
        if self._length is not None and len(request.body) != self._length:
            raise ValueError('Content-Length does not match request body')
        reply = _execute(request)
        if reply.state != 'done':
            if reply.error == 'timeout':
                raise TimeoutError('timed out')
            raise OSError('HTTP request failed: ' + reply.error)
        self._response = HTTPResponse(reply)

    def getresponse(self):
        if self._response is None:
            raise ResponseNotReady()
        response = self._response
        self._response = None
        return response

    def close(self):
        self._request = None
        if self._response is not None:
            self._response.close()
            self._response = None


class HTTPSConnection(HTTPConnection):
    default_port = 443
    _scheme = 'https'

    def __init__(self, host, port=None, timeout=None, *, context=None):
        if context is not None:
            raise NotImplementedError('the HTTP provider cannot use a custom TLS context')
        super().__init__(host, port, timeout)
