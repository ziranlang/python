"""XML-RPC transport hooks and proxy semantics from CPython 3.13.5.

Adapted from Lib/xmlrpc/client.py under the PSF license. See LICENSE-CPython.txt.
The XML codec, gzip streams and URL parser are shared with the public modules.
"""

from errno import ECONNABORTED, ECONNRESET, EPIPE
from urllib.parse import unquote_to_bytes, urlsplit, urlunsplit
import http.client as _http
import xmlrpc.client as _rpc


class Transport:
    __module__ = 'xmlrpc.client'
    user_agent = 'Python-xmlrpc/%d.%d' % _rpc.sys.version_info[:2]
    accept_gzip_encoding = True
    encode_threshold = None

    def __init__(self, use_datetime=False, use_builtin_types=False, *, headers=()):
        self._use_datetime = use_datetime
        self._use_builtin_types = use_builtin_types
        self._connection = (None, None)
        self._headers = list(headers)
        self._extra_headers = []

    def get_host_info(self, host):
        options = {}
        if isinstance(host, tuple):
            host, options = host
        user, _, address = host.rpartition('@')
        headers = []
        if user:
            token = _rpc.base64.b64encode(unquote_to_bytes(user)).decode('ascii')
            headers.append(('Authorization', 'Basic ' + token))
        return address, headers, options

    def getparser(self):
        return _rpc.getparser(self._use_datetime, self._use_builtin_types)

    def parse_response(self, response):
        stream = response
        if hasattr(response, 'getheader') and response.getheader('Content-Encoding', '') == 'gzip':
            stream = _rpc.GzipDecodedResponse(response)
        parser, result = self.getparser()
        while True:
            chunk = stream.read(1024)
            if not chunk:
                break
            if self.verbose:
                print('body:', repr(chunk))
            parser.feed(chunk)
        if stream is not response:
            stream.close()
        parser.close()
        return result.close()

    def close(self):
        host, connection = self._connection
        if connection:
            self._connection = (None, None)
            connection.close()

    def send_headers(self, connection, headers):
        for key, value in headers:
            connection.putheader(key, value)

    def send_content(self, connection, request_body):
        if self.encode_threshold is not None and len(request_body) > self.encode_threshold:
            connection.putheader('Content-Encoding', 'gzip')
            request_body = _rpc.gzip_encode(request_body)
        connection.putheader('Content-Length', str(len(request_body)))
        connection.endheaders(request_body)

    def make_connection(self, host):
        if self._connection and self._connection[0] == host:
            return self._connection[1]
        address, self._extra_headers, options = self.get_host_info(host)
        connection = self._connect(address, options)
        self._connection = (host, connection)
        return connection

    def _connect(self, address, options):
        return _http.HTTPConnection(address)

    def send_request(self, host, handler, request_body, debug):
        connection = self.make_connection(host)
        headers = self._headers + self._extra_headers
        if debug:
            connection.set_debuglevel(1)
        if self.accept_gzip_encoding:
            connection.putrequest('POST', handler, skip_accept_encoding=True)
            headers.append(('Accept-Encoding', 'gzip'))
        else:
            connection.putrequest('POST', handler)
        headers.append(('Content-Type', 'text/xml'))
        headers.append(('User-Agent', self.user_agent))
        self.send_headers(connection, headers)
        self.send_content(connection, request_body)
        return connection

    def single_request(self, host, handler, request_body, verbose=False):
        try:
            connection = self.send_request(host, handler, request_body, verbose)
            response = connection.getresponse()
            if response.status == 200:
                self.verbose = verbose
                return self.parse_response(response)
        except _rpc.Fault:
            raise
        except Exception:
            self.close()
            raise
        if response.getheader('content-length', ''):
            response.read()
        raise _rpc.ProtocolError(host + handler, response.status, response.reason,
                                 dict(response.getheaders()))

    def request(self, host, handler, request_body, verbose=False):
        # A server can close a reusable connection between requests.
        try:
            return self.single_request(host, handler, request_body, verbose)
        except OSError as error:
            if error.errno not in (ECONNRESET, ECONNABORTED, EPIPE):
                raise
        return self.single_request(host, handler, request_body, verbose)


class SafeTransport(Transport):
    __module__ = 'xmlrpc.client'

    def __init__(self, use_datetime=False, use_builtin_types=False, *, headers=(), context=None):
        super().__init__(use_datetime, use_builtin_types, headers=headers)
        self.context = context

    def _connect(self, address, options):
        return _http.HTTPSConnection(address, context=self.context, **(options or {}))


class _Method:
    def __init__(self, send, name):
        self._send = send
        self._name = name

    def __getattr__(self, part):
        return _Method(self._send, self._name + '.' + part)

    def __call__(self, *args):
        return self._send(self._name, args)


class ServerProxy:
    __module__ = 'xmlrpc.client'

    def __init__(self, uri, transport=None, encoding=None, verbose=False,
                 allow_none=False, use_datetime=False, use_builtin_types=False,
                 *, headers=(), context=None):
        parts = urlsplit(uri)
        if parts.scheme not in ('http', 'https'):
            raise OSError('unsupported XML-RPC protocol')
        self.__host = parts.netloc
        self.__handler = urlunsplit(('', '', parts.path, parts.query, parts.fragment)) or '/RPC2'
        if transport is None:
            if parts.scheme == 'https':
                transport = SafeTransport(use_datetime, use_builtin_types, headers=headers, context=context)
            else:
                transport = Transport(use_datetime, use_builtin_types, headers=headers)
        self.__transport = transport
        self.__encoding = encoding or 'utf-8'
        self.__verbose = verbose
        self.__allow_none = allow_none

    def __request(self, name, args):
        packet = _rpc.dumps(args, name, encoding=self.__encoding, allow_none=self.__allow_none)
        body = packet.encode(self.__encoding, 'xmlcharrefreplace')
        reply = self.__transport.request(self.__host, self.__handler, body, verbose=self.__verbose)
        if len(reply) == 1:
            return reply[0]
        return reply

    def __repr__(self):
        return '<%s for %s%s>' % (type(self).__name__, self.__host, self.__handler)

    def __getattr__(self, name):
        return _Method(self.__request, name)

    def __close(self):
        self.__transport.close()

    def __call__(self, attr):
        if attr == 'close':
            return self.__close
        if attr == 'transport':
            return self.__transport
        raise AttributeError('Attribute %r not found' % (attr,))

    def __enter__(self):
        return self

    def __exit__(self, *args):
        self.__close()
