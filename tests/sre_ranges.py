"""Differential output for case folding, group flattening and tokenizer positions."""
import re
import warnings

with warnings.catch_warnings():
    warnings.simplefilter('ignore', DeprecationWarning)
    import sre_compile as compiler
    import sre_parse as parser


def check(pattern):
    tree = parser.parse(pattern)
    print(pattern, tree, tree.getwidth(), [int(w) for w in compiler._code(tree, 0)])


for span in ('0-9', '@-A', 'A-Z', 'I-I', 'S-T', 'Z-_', r'\x5b-`', '_-a', 'a-z',
             'i-s', 'z-~', 'A-z', r'\x00-\x7f', r'\x7f-\x80', 'A-Fg-mS-Z'):
    for flags in ('(?i)', '(?ai)'):
        check(flags + '[^!' + span + ']x')
    check(('(?i)[' + span + ']+').encode('ascii'))

for pattern in (r'(?:abc)(?:de)(?:f)+', r'(?:(?:ab)|(?:ac))(?i:xy)',
                r'(?P<name>\w+)(?:\s*)(?P=name)', r'a{2,x}b', b'(?:ab){2,3}?'):
    check(pattern)

for invalid in ('abc\\', b'\\', '(?:a)(?:b', r'(?P<abc', '[a-'):
    try:
        parser.parse(invalid)
    except re.PatternError as exc:
        print(exc.msg, exc.pos)
    else:
        raise AssertionError(invalid)
