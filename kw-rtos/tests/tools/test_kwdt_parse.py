#!/usr/bin/env python3
"""Tests of the devicetree generator, part 1: accepted grammar, expressions, standard properties, and every
rejected construct with its exact message (kwdt_messages.txt). Run with --list to print the messages."""
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'scripts'))
from kwdt import DtError, stdprops as sp
from kwdt.model import Generator
from kwdt.parser import MAX_DEPTH, parse_files, parse_text
from kwdt.source import expand_includes

HEAD = '/dts-v1/;\n'


def tree(text):
    return parse_text(HEAD + text, 't.dts')


def cells(node, name):
    return node.props[name].ints()


class Accepted(unittest.TestCase):
    def test_values(self):
        r = tree('''/ { a = <1 0x10 (2 + 3 * 4) (1 << 4 | 1) (-1) 7U 0x8UL>;
                       b = "x", "y z"; c = [00 ff a5]; d = [0a0b]; e; f = <1>, "s", [01];
                       g = /bits/ 8 <1 2 (-1)>; h = /bits/ 64 <0x100000000>; i = /bits/ 16 <0xffff>;
                       j = "a \\"q\\" \\\\"; };''')
        p = r.props
        self.assertEqual(p['a'].ints(), [1, 16, 14, 17, 0xFFFFFFFF, 7, 8])
        self.assertEqual(p['b'].strings(), ['x', 'y z'])
        self.assertEqual(p['c'].comps, [('bytes', b'\x00\xff\xa5')])
        self.assertEqual(p['d'].comps, [('bytes', b'\x0a\x0b')])
        self.assertEqual(p['e'].comps, [])
        self.assertEqual([c[0] for c in p['f'].comps], ['cells', 'str', 'bytes'])
        self.assertEqual(p['g'].comps, [('cells', 8, [1, 2, 0xFF])])
        self.assertEqual(p['h'].comps, [('cells', 64, [0x100000000])])
        self.assertEqual(p['j'].string(), 'a "q" \\')

    def test_expressions_like_dtc(self):
        r = tree('''/ { a = <(1 ? 2 : 3) (0 ? 2 : 3) (5 > 3) (5 < 3) (3 == 3) (3 != 3) (!0) (~0 & 0xff)
                            (7 / 2) (7 % 4) (1 && 0) (1 || 0) (6 ^ 3) (10 - 3 - 2) (2 * 3 + 4) (2 + 3 * 4)
                            (1 << 2 << 3) (0x80000000 >> 31) ((1 << 64) == 0) (-1 > 0) (2 >= 2) (1 <= 0)>; };''')
        self.assertEqual(cells(r, 'a'), [2, 3, 1, 0, 1, 0, 1, 0xFF, 3, 3, 0, 1, 5, 5, 10, 14, 32, 1, 1, 1, 1, 0])

    def test_precedence_of_the_operators(self):
        r = tree('''/ { a = <(1 & 2 == 2) (2 | 1 ^ 1) (3 ^ 1 & 2) (1 << 1 < 1) (1 + 1 << 2) (1 || 0 && 0) (4 == 1 < 5) (0 && 0 | 1)>; };''')
        self.assertEqual(cells(r, 'a'), [1 & (2 == 2), 2 | (1 ^ 1), 3 ^ (1 & 2), (1 << 1) < 1, (1 + 1) << 2, 1, 4 == (1 < 5), 0])

    def test_nesting(self):
        """As deep as is allowed; REJECTED has one more. The parser calls itself for each level."""
        n = MAX_DEPTH
        self.assertEqual(cells(tree('/ { a = <%s7%s>; };' % ('(' * (n - 1), ')' * (n - 1))), 'a'), [7])
        tree('/ { %s %s };' % ('n { ' * (n - 1), '}; ' * (n - 1)))
        r = tree('/ { a = <%s>; };' % ' '.join(['(1 + 2)'] * 200) + '/ { n { }; };' * 200)       # one after the other: no nesting
            # 차례로 처리하며 중첩하지 않는다.
        self.assertEqual(len(cells(r, 'a')), 200)

    def test_ends_of_the_ranges(self):
        r = tree('/ { a = <(-0x80000000) 0xffffffff (1 << 63 >> 63) (1 << 64)>; b = /bits/ 64 <0xffffffffffffffff>; c = /bits/ 8 <(-128) 255>; };')
        self.assertEqual(cells(r, 'a'), [0x80000000, 0xFFFFFFFF, 1, 0])
        self.assertEqual((r.props['b'].comps, r.props['c'].comps), ([('cells', 64, [(1 << 64) - 1])], [('cells', 8, [128, 255])]))
        for text in ('<(-0x80000001)>', '/bits/ 8 <(-129)>', '/bits/ 8 <256>'):
            with self.assertRaisesRegex(DtError, 'does not fit in'):
                tree('/ { a = %s; };' % text)

    def test_include_in_a_comment_or_a_string_is_text(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, 'b.dts')
            text = '/dts-v1/;\n/* /include/ "none" " */ // /include/ "none" "\n/ { a = "/include/ ", "x \\" /include/ \\"y\\" ", "z"; };\n// /include/ "none"'
            with open(path, 'w', encoding='utf-8') as f:
                f.write(text)
            self.assertEqual(parse_files([path], []).props['a'].strings(), ['/include/ ', 'x " /include/ "y" ', 'z'])

    def test_labels_refs_merge_delete(self):
        r = tree('''/ { #address-cells = <1>; #size-cells = <1>;
                       x: y: n@10 { reg = <0x10 4>; p = <1>; q = <2>; c1 { }; c2 { }; };
                       m { r1 = <&x 5 &{/n@10}>; r2 = &y; r3 = &{/n@10}; }; };
                    / { n@10 { p = <9>; z; }; };
                    &x { /delete-property/ q; s = "t"; /delete-node/ c1; };
                    z: &y { w; };
                    &{/m} { v; };''')
        n = r.children['n@10']
        self.assertEqual(sorted(n.props), ['p', 'reg', 's', 'w', 'z'])
        self.assertEqual(n.props['p'].u32(), 9)
        self.assertEqual(list(n.children), ['c2'])
        self.assertEqual(n.labels, ['x', 'y', 'z'])
        m = r.children['m']
        self.assertIs(m.props['r1'].cells()[0].node, n)
        self.assertIs(m.props['r2'].target(), n)
        self.assertIn('v', m.props)

    def test_delete_node_by_ref_removes_labels(self):
        with self.assertRaises(DtError) as e:
            tree('/ { a: n { }; }; /delete-node/ &a; / { p = <&a>; };')
        self.assertIn("label 'a' is not defined", str(e.exception))
        for gone in ('/delete-node/ &a;', '/ { /delete-node/ n; };'):       # and those of the nodes below it
            # 그 아래 노드의 것도 포함한다.
            with self.assertRaisesRegex(DtError, "label 'c' is not defined"):
                tree('/ { a: n { b { c: d { }; }; }; }; ' + gone + ' / { p = <&c>; };')

    def test_only_the_references_that_are_left_are_resolved(self):
        """A derived chip or board deletes what its base has named, in any order."""
        gone = '/ { a: n { }; b: m { }; u { p = <&a>; q = "x"; }; aliases { x = &a; }; chosen { c = &a; }; };'
        for what, text in (
                ('property deleted, then the node', '/ { u { /delete-property/ p; }; aliases { /delete-property/ x; };'
                                                    ' chosen { /delete-property/ c; }; }; /delete-node/ &a;'),
                ('node deleted first', '/delete-node/ &a; / { u { /delete-property/ p; }; aliases { /delete-property/ x; };'
                                       ' chosen { /delete-property/ c; }; };'),
                ('references overridden', '/delete-node/ &a; / { u { p = <&b>; }; aliases { x = &b; }; chosen { c = &{/m}; }; };'),
                ('nodes that refer deleted', '/ { /delete-node/ u; /delete-node/ aliases; /delete-node/ chosen; }; /delete-node/ &a;')):
            with self.subTest(what):
                self.assertNotIn('n', tree(gone + text).children)
        r = tree(gone + '/delete-node/ &a; / { a: new { }; };')         # deleted and written again under the same label
            # 삭제한 뒤 같은 레이블로 다시 썼다.
        for node, prop in (('u', 'p'), ('aliases', 'x'), ('chosen', 'c')):
            self.assertIs(r.children[node].props[prop].target(), r.children['new'])
        with self.assertRaises(DtError) as e:                           # a reference that is left is an error at its place
            # 남은 참조는 해당 위치에서 오류가 된다.
            tree(gone + '\n/delete-node/ &a;')
        self.assertEqual(str(e.exception), "t.dts:2: error: label 'a' is not defined")

    def test_places_in_included_files(self):
        """/include/ inside preprocessed text: the place is that of the file somebody wrote."""
        with tempfile.TemporaryDirectory() as d:
            files = {'board.dts': '/dts-v1/;\n/include/ "sub.dtsi"\n/ { x = <1; };\n', 'sub.dtsi': '/ { s; };\n',
                     'b.pre': '# 1 "%s/board.dts"\n/dts-v1/;\n\n\n# 7 "%s/board.dts"\n/include/ "sub.dtsi" / { y = <1; };\n' % (d, d),
                     'c.pre': '# 5 "%s/board.dts"\n\n/include/ "none.dtsi"\n' % d}
            for name, text in files.items():
                with open(os.path.join(d, name), 'w', encoding='utf-8') as f:
                    f.write(text)
            for name, where in (('board.dts', 'board.dts:3: error: '), ('b.pre', 'board.dts:7: error: '),
                                ('c.pre', 'board.dts:6: error: /include/ "none.dtsi": file not found')):
                with self.subTest(name), self.assertRaises(DtError) as e:
                    parse_files([os.path.join(d, name)])
                self.assertIn(os.path.join(d, where), str(e.exception))
            with open(os.path.join(d, 'l.dts'), 'wb') as f:
                f.write(b'/dts-v1/;\n\n/ { a = "\xe9"; };\n')
            with open(os.path.join(d, 'l.pre'), 'wb') as f:
                f.write(b'# 1 "%s/l.dts"\n/dts-v1/;\n# 3 "%s/l.dts"\n/ { a = "\xe9"; };\n' % (d.encode(), d.encode()))
            with self.assertRaises(DtError) as e:
                parse_files([os.path.join(d, 'l.pre')])
            self.assertEqual(str(e.exception), os.path.join(d, 'l.dts') + ':3: error: not UTF-8 text (byte 0xe9 at offset 20)')
            with open(os.path.join(d, 'twice.dts'), 'w', encoding='utf-8') as f:
                f.write('/include/ "sub.dtsi"\n/include/ "sub.dtsi"\n')            # twice is no loop
                    # 두 번 나온다고 순환은 아니다.
            self.assertEqual(expand_includes(os.path.join(d, 'twice.dts'), ()).count('s;'), 2)

    def test_file_names_in_line_markers(self):
        r"""The preprocessor writes a name that is not ASCII as \ooo."""
        with self.assertRaises(DtError) as e:
            parse_text(HEAD + '# 3 "d/\\355\\225\\234 \\"x\\".dts"\n/ { a = <1 };\n', 't.dts')
        self.assertTrue(str(e.exception).startswith('d/\ud55c "x".dts:3: error: '), str(e.exception))

    def test_only_a_line_feed_ends_a_line(self):
        with self.assertRaises(DtError) as e:
            tree('/* \x0b \x0c \u2028 */\r\n/ { a = <1 };')
        self.assertTrue(str(e.exception).startswith('t.dts:3: '), str(e.exception))

    def test_line_markers(self):
        text = HEAD + '# 1 "soc.dtsi" 1\n/ {\n\tbad = <1\n};\n# 9 "board.dts" 2\n'
        with self.assertRaises(DtError) as e:
            parse_text(text, 'board.dts')
        self.assertTrue(str(e.exception).startswith('soc.dtsi:3: error:'), str(e.exception))

    def test_standard_properties(self):
        r = tree('''/ { #address-cells = <1>; #size-cells = <1>;
            ic: intc@100 { reg = <0x100 0x10>; interrupt-controller; #interrupt-cells = <2>; };
            ck: clk@200 { reg = <0x200 0x10>; #clock-cells = <1>; };
            osc: osc { #clock-cells = <0>; };
            bus { #address-cells = <1>; #size-cells = <1>; ranges; interrupt-parent = <&ic>;
                  d: dev@1000 { reg = <0x1000 0x100>, <0x2000 0x10>; reg-names = "a", "b";
                                interrupts = <5 1>, <6 2>; interrupt-names = "rx", "tx";
                                clocks = <&ck 3>, <&osc>, <&ck 4>; clock-names = "x", "y", "z"; };
                  i2c@3000 { reg = <0x3000 0x100>; #address-cells = <1>; #size-cells = <0>;
                             t: t@50 { reg = <0x50>; }; }; };
            big { #address-cells = <2>; #size-cells = <2>; e: e@100000000 { reg = <0x1 0x0 0x2 0x0>; }; }; };''')
        lab = {}
        for n in r.walk():
            for l in n.labels:
                lab[l] = n
        d, t, e = lab['d'], lab['t'], lab['e']
        self.assertEqual(sp.reg_entries(d), [(0x1000, 0x100), (0x2000, 0x10)])
        self.assertEqual(sp.cpu_address(d, 0x1000), 0x1000)
        self.assertEqual(sp.reg_entries(t), [(0x50, 0)])
        self.assertIsNone(sp.cpu_address(t, 0x50))
        self.assertEqual(sp.reg_entries(e), [(0x100000000, 0x200000000)])
        self.assertEqual(sp.interrupt_list(d), [[5, 1], [6, 2]])
        spec = sp.specifier_list(d, 'clocks')
        self.assertEqual([(n.name, c) for n, c in spec], [('clk@200', [3]), ('osc', []), ('clk@200', [4])])
        self.assertEqual(sp.index_of(d, 'clocks', 'z', 3), 2)
        self.assertEqual(sp.index_of(d, 'reg', 'b', 2), 1)

    def test_no_board_file(self):
        root = parse_files([])
        self.assertEqual((root.children, root.props, root.created), ({}, {}, []))


# (what is wrong, source text after the /dts-v1/; line)
# (잘못된 점, /dts-v1/; 줄 뒤의 소스 텍스트) 순이다.
REJECTED = [
    ('no /dts-v1/', None),
    ('preprocessor directive left in the input', '#include "soc.dtsi"\n/ { };'),
    ('/memreserve/', '/memreserve/ 0x1000 0x100;\n/ { };'),
    ('/plugin/', '/plugin/;\n/ { };'),
    ('/omit-if-no-ref/', '/ { /omit-if-no-ref/ n { }; };'),
    ('/incbin/', '/ { a = /incbin/("f.bin"); };'),
    ('property after a child node', '/ { n { }; a = <1>; };'),
    ('label on a property', '/ { l: a = <1>; };'),
    ('label inside a value', '/ { a = <1 l: 2>; };'),
    ('character literal', "/ { a = <'a'>; };"),
    ('octal-looking number', '/ { a = <010>; };'),
    ('negative number without parentheses', '/ { a = <-1>; };'),
    ('undefined macro in cells', '/ { a = <CLK_UART0>; };'),
    ('undefined macro in an expression', '/ { a = <(BASE + 4)>; };'),
    ('value too large for a cell', '/ { a = <0x100000000>; };'),
    ('division by zero', '/ { a = <(1 / 0)>; };'),
    ('reference in a non-32-bit array', '/ { a = /bits/ 16 <&n>; n: n { }; };'),
    ('/bits/ with a bad width', '/ { a = /bits/ 12 <1>; };'),
    ('string escape other than \\" and \\\\', '/ { a = "x\\n"; };'),
    ('unterminated string', '/ { a = "x;\n};'),
    ('odd byte string', '/ { a = [0a b]; };'),
    ('unknown label', '/ { a = <&uart1>; uart0: u { }; };'),
    ('unknown path', '/ { a = <&{/sok/x}>; soc { }; };'),
    ('duplicate label', '/ { a: x { }; a: y { }; };'),
    ('duplicate property in one block', '/ { a = <1>; a = <2>; };'),
    ('duplicate node in one block', '/ { n { }; n { }; };'),
    ('delete of a missing property', '/ { n { }; }; / { n { /delete-property/ q; }; };'),
    ('delete of a missing node', '/ { /delete-node/ q; };'),
    ('bad node name', '/ { 9n { }; };'),
    ('bad property name', '/ { a*b = <1>; };'),
    ('missing semicolon', '/ { a = <1> };'),
    ('missing closing brace', '/ { n { a; };'),
    ('second /dts-v1/ after a node', '/ { };\n/dts-v1/;'),
    ('unterminated comment', '/ { }; /* x'),
    ('path without its first slash', '/ { a = <&{soc}>; };'),
    ('path that is not closed', '/ { a = <&{/soc\n>; };'),
    ('reference to nothing', '/ { a = <& 1>; };'),
    ('no root node', '/dts-v1/;'),
    ('word at file level', 'soc { };'),
    ('root without a body', '/ soc { };'),
    ('reference without a body', '/ { a: n { }; }; &a = <1>;'),
    ('/delete-node/ at file level with a name', '/ { n { }; }; /delete-node/ n;'),
    ('/delete-node/ of the root', '/delete-node/ &{/};'),
    ('/delete-property/ at file level', '/ { }; /delete-property/ a;'),
    ('/delete-property/ after a child node', '/ { a; n { }; /delete-property/ a; };'),
    ('/include/ inside of a value', '/ { a = <1 /include/ x>; };'),
    ('/bits/ at the place of a name', '/ { /bits/ 8 <1>; };'),
    ('/bits/ without a list', '/ { a = /bits/ 8 "x"; };'),
    ('label that is no identifier', '/ { 9a: n { }; };'),
    ('label too long', '/ { a2345678901234567890123456789012: n { }; };'),
    ('bad unit address', '/ { n@#1 { }; };'),
    ('name without a value or a body', '/ { a b; };'),
    ('no name', '/ { = 1; };'),
    ('undefined macro as a value', '/ { a = CPU; };'),
    ('character literal as a value', "/ { a = 'x'; };"),
    ('label before a value', '/ { a = l: <1>; };'),
    ('something else as a value', '/ { a = 5; };'),
    ('list that is not closed', '/ { a = <1'),
    ('odd character in a list', '/ { a = <1 !>; };'),
    ('malformed number', '/ { a = <0x>; };'),
    ('number of more than 64 bits', '/ { a = /bits/ 64 <0x10000000000000000>; };'),
    ('string with a character that is not ASCII', '/ { a = "\u00e9"; };'),
    ('parentheses inside each other', '/ { a = <%s1%s>; };' % ('(' * 2000, ')' * 2000)),
    ('signs behind each other', '/ { a = <(%s1)>; };' % ('-' * 2000)),
    ('nodes inside each other', '/ { %s %s };' % ('n { ' * 1500, '}; ' * 1500)),
    ('expression that ends early', '/ { a = <(1 +)>; };'),
    ('?: without its second half', '/ { a = <(1 ? 2)>; };'),
]

SEMANTIC = [
    ('bad status value', '/ { n { status = "ok"; }; };'),
    ('reg without unit address', '/ { #address-cells = <1>; #size-cells = <1>; n { reg = <0 1>; }; };'),
    ('unit address without reg', '/ { n@0 { }; };'),
    ('unit address differs from reg', '/ { #address-cells = <1>; #size-cells = <1>; n@10 { reg = <0x20 1>; }; };'),
    ('unit address format', '/ { #address-cells = <1>; #size-cells = <1>; n@0x10 { reg = <0x10 1>; }; };'),
    ('parent without #address-cells', '/ { n@0 { reg = <0 1>; }; };'),
    ('three address cells', '/ { #address-cells = <3>; #size-cells = <1>; n@0 { reg = <0 0 0 1>; }; };'),
    ('reg cell count', '/ { #address-cells = <1>; #size-cells = <1>; n@0 { reg = <0 1 2>; }; };'),
]


# Mistakes of whole files: (what is wrong, {file name: bytes}). The first file is the input.
# 파일 전체의 오류는 (잘못된 점, {파일 이름: 바이트}) 순이다. 첫 파일이 입력이다.
FILES = [
    ('input that is not UTF-8', {'t.dts': b'/dts-v1/;\n/ { a = \xbf; };\n'}),
    ('preprocessed input that is not UTF-8', {'t.pre': b'# 1 "t.dts"\n/dts-v1/;\n# 5 "t.dts"\n/ { a = "\xff"; };\n'}),
    ('file that includes itself', {'loop.dts': b'/dts-v1/;\n/include/ "./loop.dts"\n'}),
    ('file that includes itself through another one', {'a.dts': b'/dts-v1/;\n/include/ "b.dtsi"\n', 'b.dtsi': b'\n\n/include/ "a.dts"\n'}),
    ('/include/ of a file that does not exist', {'t.dts': b'/dts-v1/;\n/include/ "x.dtsi"\n'}),
    ('/include/ without a name', {'t.dts': b'/dts-v1/;\n/include/ x.dtsi\n'}),
    ('no such file', {}),
]


def file_message(files):
    with tempfile.TemporaryDirectory() as d:
        d = os.path.realpath(d)
        for name, data in files.items():
            with open(os.path.join(d, name), 'wb') as f:
                f.write(data)
        try:
            parse_files([os.path.join(d, next(iter(files), 'none.dts'))])
        except DtError as e:
            return str(e).replace(d + os.sep, '').replace(d, '<dir>')
    return None


def message(text):
    try:
        root = parse_text((HEAD + text) if text is not None else '/ { };', 't.dts')
        Generator(root, {}, {}).validate()
    except DtError as e:
        return str(e)
    return None


class Rejected(unittest.TestCase):
    def test_every_case_is_an_error_with_a_location(self):
        for what, text in REJECTED + SEMANTIC:
            msg = message(text)
            self.assertIsNotNone(msg, 'accepted: ' + what)
            self.assertRegex(msg, r'^t\.dts:\d+: error: ', what)

    def test_messages_are_the_pinned_ones(self):
        with open(os.path.join(HERE, 'kwdt_messages.txt'), encoding='utf-8') as f:
            pinned = f.read().split('\n\n')
        self.maxDiff = None
        self.assertEqual(listing().split('\n\n'), [pinned[0].strip(), pinned[3].strip()])


def listing():
    return ('\n'.join('%s | %s' % (what, message(text)) for what, text in REJECTED + SEMANTIC) + '\n\n'
            + '\n'.join('%s | %s' % (what, file_message(files)) for what, files in FILES))


if __name__ == '__main__':
    if '--list' in sys.argv:
        print(listing())
    else:
        unittest.main()
