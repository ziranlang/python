"""Compare the full SRE word stream, including page order and bit numbering."""
import warnings

with warnings.catch_warnings():
    warnings.simplefilter('ignore', DeprecationWarning)
    import sre_compile as compiler
    import sre_parse as parser

patterns = [
    '', 'ab|cd', '([a-z])', '(?i:[a-z])', '[a-z]*', r'[\d_]+', r'[\w$]x',
    r'[^\s]ab', r'(?i)[0-9]', r'(?i)[a-z]q', '[abc]xyz', b'[a-z]x',
    '[a-cd-f]', '[^a-cx-z0-9]', '[ΣЁ]', '[ÀЁΣx0-9]', '[ÿĀā]', '[aÿĀb]',
    '[ÿ-āĀ-ą]', '[\u0100\u0300\u0500]', '[\uffff\u0000\u2000]',
    '[\u0100-\u01ff\u0400-\u04ff\u0800]', '[\u00fe-\u0102\u01fe-\u0202x]',
    '[acx😀]', '[a-c\ufffe-𐀁𝄞]', '[😀-😄x-z]', r'[^\dΣЁa-z]',
    '(?i)[ips]', '(?i)[a-z]', '(?i)[ΣKᾀ]', '(?i)[πςσΣ]', '(?i)[𐐀-𐐈A-Z]',
    '(?a)[a-cx-z0-9]', b'[a-zA-Z0-9_]', '[abc][a-zA-Z0-9_]',
]
for pattern in patterns:
    print([int(word) for word in compiler._code(parser.parse(pattern), 0)])
