"""Declaration scanner for HTML and XHTML parser subclasses.

Adapted from CPython 3.13.5 Lib/_markupbase.py, PSF License Version 2.
See LICENSE-CPython.txt.
"""
import re

_name = re.compile(r'[a-zA-Z][-_.a-zA-Z0-9]*\s*')
_literal = re.compile(r'''('[^']*'|"[^"]*")\s*''')
_comment = re.compile(r'--\s*>')
_section = re.compile(r'\]\s*\]\s*>')
_office = re.compile(r'\]\s*>')
_letters = 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ'


class ParserBase:
    _decl_otherchars = ''

    def __init__(self):
        if type(self) is ParserBase:
            raise RuntimeError('_markupbase.ParserBase must be subclassed')

    def reset(self):
        self.lineno = 1
        self.offset = 0

    def getpos(self):
        return self.lineno, self.offset

    def updatepos(self, i, j):
        if i < j:
            lines = self.rawdata.count('\n', i, j)
            if lines:
                self.lineno += lines
                self.offset = j - self.rawdata.rindex('\n', i, j) - 1
            else:
                self.offset += j - i
        return j

    def _scan_name(self, i, declstartpos):
        text = self.rawdata
        if i == len(text):
            return None, -1
        match = _name.match(text, i)
        if not match:
            self.updatepos(declstartpos, i)
            raise AssertionError('expected name token at %r' % text[declstartpos:declstartpos + 20])
        if match.end() == len(text):
            return None, -1
        return match.group().strip().lower(), match.end()

    def parse_comment(self, i, report=1):
        if self.rawdata[i:i + 4] != '<!--':
            raise AssertionError('unexpected call to parse_comment()')
        end = _comment.search(self.rawdata, i + 4)
        if not end:
            return -1
        if report:
            self.handle_comment(self.rawdata[i + 4:end.start()])
        return end.end()

    def parse_marked_section(self, i, report=1):
        assert self.rawdata[i:i + 3] == '<![', 'unexpected call to parse_marked_section()'
        name, j = self._scan_name(i + 3, i)
        if j < 0:
            return -1
        if name in ('temp', 'cdata', 'ignore', 'include', 'rcdata'):
            end = _section.search(self.rawdata, i + 3)
        elif name in ('if', 'else', 'endif'):
            end = _office.search(self.rawdata, i + 3)
        else:
            raise AssertionError('unknown status keyword %r in marked section' % self.rawdata[i + 3:j])
        if not end:
            return -1
        if report:
            self.unknown_decl(self.rawdata[i + 3:end.start()])
        return end.end()

    def parse_declaration(self, i):
        text = self.rawdata
        assert text[i:i + 2] == '<!', 'unexpected call to parse_declaration'
        j = i + 2
        first = text[j:j + 1]
        if first == '>':
            return j + 1
        # The 3.13 declaration entry point leaves comments to parse_comment.
        if not first or first == '-':
            return -1
        if first == '[':
            return self.parse_marked_section(i)
        kind, j = self._scan_name(j, i)
        if kind == 'doctype':
            self._decl_otherchars = ''
        while 0 <= j < len(text):
            c = text[j]
            if c == '>':
                if kind == 'doctype':
                    self.handle_decl(text[i + 2:j])
                else:
                    self.unknown_decl(text[i + 2:j])
                return j + 1
            if c in "'\"":
                match = _literal.match(text, j)
                if not match:
                    return -1
                j = match.end()
            elif c in _letters:
                name, j = self._scan_name(j, i)
            elif c in self._decl_otherchars:
                j += 1
            elif c == '[':
                if kind == 'doctype':
                    j = self._parse_doctype_subset(j + 1, i)
                elif kind in ('attlist', 'linktype', 'link', 'element'):
                    raise AssertionError("unsupported '[' char in %s declaration" % kind)
                else:
                    raise AssertionError("unexpected '[' char in declaration")
            else:
                raise AssertionError('unexpected %r char in declaration' % c)
        return -1

    def _parse_doctype_subset(self, i, declstartpos):
        text = self.rawdata
        j = i
        while 0 <= j < len(text):
            c = text[j]
            if c == '<':
                prefix = text[j:j + 2]
                if prefix == '<':
                    return -1
                if prefix != '<!':
                    self.updatepos(declstartpos, j + 1)
                    raise AssertionError('unexpected char in internal subset (in %r)' % prefix)
                if j + 4 > len(text):
                    return -1
                if text[j:j + 4] == '<!--':
                    j = self.parse_comment(j, report=0)
                    continue
                name, j = self._scan_name(j + 2, declstartpos)
                if j < 0:
                    return -1
                if name not in ('attlist', 'element', 'entity', 'notation'):
                    self.updatepos(declstartpos, j + 2)
                    raise AssertionError('unknown declaration %r in internal subset' % name)
                handler = getattr(self, '_parse_doctype_' + name)
                j = handler(j, declstartpos)
            elif c == '%':
                name, j = self._scan_name(j + 1, declstartpos)
                if j >= 0 and text[j] == ';':
                    j += 1
            elif c == ']':
                j += 1
                while j < len(text) and text[j].isspace():
                    j += 1
                if j == len(text):
                    return -1
                if text[j] == '>':
                    return j
                self.updatepos(declstartpos, j)
                raise AssertionError('unexpected char after internal subset')
            elif c.isspace():
                j += 1
            else:
                self.updatepos(declstartpos, j)
                raise AssertionError('unexpected char %r in internal subset' % c)
        return -1

    def _parse_doctype_element(self, i, declstartpos):
        name, j = self._scan_name(i, declstartpos)
        if j < 0:
            return -1
        end = self.rawdata.find('>', j)
        return end + 1 if end >= 0 else -1

    def _parse_doctype_entity(self, i, declstartpos):
        if self.rawdata[i:i + 1] == '%':
            i += 1
            while self.rawdata[i:i + 1].isspace():
                i += 1
        return self._parse_external_id(i, declstartpos)

    def _parse_doctype_notation(self, i, declstartpos):
        return self._parse_external_id(i, declstartpos)

    def _parse_external_id(self, i, declstartpos):
        text = self.rawdata
        name, j = self._scan_name(i, declstartpos)
        while 0 <= j < len(text):
            if text[j] == '>':
                return j + 1
            if text[j] in "'\"":
                match = _literal.match(text, j)
                if not match:
                    return -1
                j = match.end()
            else:
                name, j = self._scan_name(j, declstartpos)
        return -1

    def _parse_doctype_attlist(self, i, declstartpos):
        text = self.rawdata
        name, j = self._scan_name(i, declstartpos)
        while 0 <= j < len(text):
            if text[j] == '>':
                return j + 1
            name, j = self._scan_name(j, declstartpos)
            if j < 0:
                return -1
            if text[j] == '(':
                end = text.find(')', j)
                if end < 0:
                    return -1
                j = end + 1
                while text[j:j + 1].isspace():
                    j += 1
            else:
                name, j = self._scan_name(j, declstartpos)
            if j < 0 or j == len(text):
                return -1
            if text[j] in "'\"":
                match = _literal.match(text, j)
                if not match:
                    return -1
                j = match.end()
            if text[j:j + 1] == '#':
                name, j = self._scan_name(j + 1, declstartpos)
        return -1

    def unknown_decl(self, data):
        pass
