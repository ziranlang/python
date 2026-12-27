"""Line-oriented command dispatch for Python programs.

Adapted from CPython 3.13.5 Lib/cmd.py and inspect.cleandoc.
See ../LICENSE-CPython.txt. Streams and input use the Python I/O adapters.
"""
import string
import sys

__all__ = ['Cmd']
PROMPT = '(Cmd) '
IDENTCHARS = string.ascii_letters + string.digits + '_'


def _clean_help(doc):
    lines = doc.expandtabs().split('\n')
    lines[0] = lines[0].lstrip(' ')
    indents = [len(line) - len(line.lstrip(' ')) for line in lines[1:] if line.lstrip(' ')]
    if indents:
        margin = min(indents)
        lines = [lines[0]] + [line[margin:] for line in lines[1:]]
    while lines and not lines[-1]:
        lines.pop()
    while lines and not lines[0]:
        lines.pop(0)
    return '\n'.join(lines)


class Cmd:
    """Dispatch a line to a do_* method on a command interpreter."""
    prompt = PROMPT
    identchars = IDENTCHARS
    lastcmd = ''
    intro = None
    ruler = '='
    doc_leader = ''
    doc_header = 'Documented commands (type help <topic>):'
    misc_header = 'Miscellaneous help topics:'
    undoc_header = 'Undocumented commands:'
    nohelp = '*** No help on %s'
    use_rawinput = 1

    def __init__(self, completekey='tab', stdin=None, stdout=None):
        self.stdin = sys.stdin if stdin is None else stdin
        self.stdout = sys.stdout if stdout is None else stdout
        self.cmdqueue = []
        self.completekey = completekey

    def preloop(self):
        pass

    def postloop(self):
        pass

    def precmd(self, line):
        return line

    def postcmd(self, stop, line):
        return stop

    def cmdloop(self, intro=None):
        self.preloop()
        if self.use_rawinput and self.completekey:
            import readline
            self.old_completer = readline.get_completer()
            readline.set_completer(self.complete)
            if readline.backend == 'editline':
                key = '^I' if self.completekey == 'tab' else self.completekey
                readline.parse_and_bind(f'bind {key} rl_complete')
            else:
                readline.parse_and_bind(f'{self.completekey}: complete')
        try:
            if intro is not None:
                self.intro = intro
            if self.intro:
                self.stdout.write(str(self.intro) + '\n')
            stop = None
            while not stop:
                if self.cmdqueue:
                    line = self.cmdqueue.pop(0)
                elif self.use_rawinput:
                    try:
                        line = input(self.prompt)
                    except EOFError:
                        line = 'EOF'
                else:
                    self.stdout.write(self.prompt)
                    self.stdout.flush()
                    line = self.stdin.readline()
                    line = line.rstrip('\r\n') if line else 'EOF'
                line = self.precmd(line)
                stop = self.postcmd(self.onecmd(line), line)
            self.postloop()
        finally:
            if self.use_rawinput and self.completekey:
                readline.set_completer(self.old_completer)

    def parseline(self, line):
        line = line.strip()
        if not line:
            return None, None, line
        if line.startswith('?'):
            line = 'help ' + line[1:]
        elif line.startswith('!'):
            if not hasattr(self, 'do_shell'):
                return None, None, line
            line = 'shell ' + line[1:]
        end = 0
        while end < len(line) and line[end] in self.identchars:
            end += 1
        return line[:end], line[end:].strip(), line

    def onecmd(self, line):
        command, argument, line = self.parseline(line)
        if not line:
            return self.emptyline()
        if command is None:
            return self.default(line)
        self.lastcmd = '' if line == 'EOF' else line
        method = getattr(self, 'do_' + command, None) if command else None
        if method is None:
            return self.default(line)
        return method(argument)

    def emptyline(self):
        if self.lastcmd:
            return self.onecmd(self.lastcmd)

    def default(self, line):
        self.stdout.write('*** Unknown syntax: %s\n' % line)

    def get_names(self):
        return dir(self.__class__)

    def completedefault(self, *ignored):
        return []

    def completenames(self, text, *ignored):
        return [name[3:] for name in self.get_names() if name.startswith('do_' + text)]

    def complete_help(self, *args):
        matches = set(self.completenames(*args))
        for name in self.get_names():
            if name.startswith('help_' + args[0]):
                matches.add(name[5:])
        return list(matches)

    def complete(self, text, state):
        if state == 0:
            import readline
            raw = readline.get_line_buffer()
            line = raw.lstrip()
            removed = len(raw) - len(line)
            start = readline.get_begidx() - removed
            end = readline.get_endidx() - removed
            match = self.completenames
            if start > 0:
                name = self.parseline(line)[0]
                match = self.completedefault
                if name:
                    match = getattr(self, 'complete_' + name, self.completedefault)
            self.completion_matches = match(text, line, start, end)
        try:
            return self.completion_matches[state]
        except IndexError:
            return None

    def do_help(self, arg):
        'List available commands with "help" or detailed help with "help cmd".'
        if arg:
            help_method = getattr(self, 'help_' + arg, None)
            if help_method is not None:
                help_method()
                return
            method = getattr(self, 'do_' + arg, None)
            doc = _clean_help(method.__doc__) if method and method.__doc__ else ''
            self.stdout.write((doc or self.nohelp % arg) + '\n')
            return
        names = sorted(set(self.get_names()))
        topics = {name[5:] for name in names if name.startswith('help_')}
        documented = []
        undocumented = []
        for name in names:
            if name.startswith('do_'):
                command = name[3:]
                if command in topics:
                    topics.remove(command)
                    documented.append(command)
                elif getattr(self, name).__doc__:
                    documented.append(command)
                else:
                    undocumented.append(command)
        self.stdout.write(str(self.doc_leader) + '\n')
        self.print_topics(self.doc_header, documented, 15, 80)
        self.print_topics(self.misc_header, sorted(topics), 15, 80)
        self.print_topics(self.undoc_header, undocumented, 15, 80)

    def print_topics(self, header, cmds, cmdlen, maxcol):
        if cmds:
            self.stdout.write(str(header) + '\n')
            if self.ruler:
                self.stdout.write(self.ruler * len(header) + '\n')
            self.columnize(cmds, maxcol - 1)
            self.stdout.write('\n')

    def columnize(self, list, displaywidth=80):
        if not list:
            self.stdout.write('<empty>\n')
            return
        invalid = [str(i) for i in range(len(list)) if not isinstance(list[i], str)]
        if invalid:
            raise TypeError('list[i] not a string for i in ' + ', '.join(invalid))
        # Try the fewest rows first. Each column is a consecutive slice.
        size = len(list)
        for rows in range(1, size + 1):
            widths = []
            width = -2
            for start in range(0, size, rows):
                widest = max(len(item) for item in list[start:start + rows])
                widths.append(widest)
                width += widest + 2
                if width > displaywidth:
                    break
            if rows == size:
                widths = [0]
                break
            if width <= displaywidth:
                break
        for row in range(rows):
            cells = list[row::rows]
            while cells and not cells[-1]:
                cells.pop()
            padded = [cells[i].ljust(widths[i]) for i in range(len(cells))]
            self.stdout.write('  '.join(padded) + '\n')
