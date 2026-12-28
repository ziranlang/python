# Adapted from CPython 3.13.5 Lib/xml/sax/__init__.py (PSF, see LICENSE-CPython.txt).
from .xmlreader import InputSource
from .handler import ContentHandler, ErrorHandler
from ._exceptions import SAXException, SAXNotRecognizedException, \
                        SAXParseException, SAXNotSupportedException, \
                        SAXReaderNotAvailable


def parse(source, handler, errorHandler=ErrorHandler()):
    parser = make_parser()
    parser.setContentHandler(handler)
    parser.setErrorHandler(errorHandler)
    parser.parse(source)


def parseString(string, handler, errorHandler=ErrorHandler()):
    import io
    if errorHandler is None:
        errorHandler = ErrorHandler()
    parser = make_parser()
    parser.setContentHandler(handler)
    parser.setErrorHandler(errorHandler)
    inpsrc = InputSource()
    if isinstance(string, str):
        inpsrc.setCharacterStream(io.StringIO(string))
    else:
        inpsrc.setByteStream(io.BytesIO(string))
    parser.parse(inpsrc)

default_parser_list = ['xml.sax.expatreader']


def make_parser(parser_list=()):
    for driver in list(parser_list) + default_parser_list:
        if driver == 'xml.sax.expatreader':
            from . import expatreader
            return expatreader.create_parser()
    raise SAXReaderNotAvailable('No parsers found', None)
