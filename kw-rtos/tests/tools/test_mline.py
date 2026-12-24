"""kwcli/mline.py: machine lines found in a console."""
import re
import unittest

import tooltest
from kwcli import mline
from kwcli.mline import Line, Text, build


class MLine(unittest.TestCase):
    def read(self, data, chunk=None):
        """(items, damaged) of a stream, in pieces of `chunk` bytes"""
        reader, items = mline.Reader(), []
        for i in range(0, len(data), chunk or len(data) or 1):
            items += reader.feed(data[i:i + (chunk or len(data))])
        return items, reader.damaged

    def test_as_the_device_writes(self):
        """The fixed lines of the host test of the C code: both sides agree without a common source."""
        with open(tooltest.ROOT + '/tests/subsys/diag/test_mline.c', encoding='utf-8') as f:
            fixed = [eval('b"' + s + '"') for s in re.findall(r'strcmp\(line_of\(&m\), "((?:[^"\\]|\\.)*)"\)', f.read())]
        self.assertEqual(len(fixed), 3)
        got = [self.read(s)[0] for s in fixed]
        want = [Line('X', ['0', '80']), Line('S', ['core', 'ffffffff', '10', Text('a "b"\\\n\ufffd')]), Line('Z', [])]
        self.assertEqual(got, [[w] for w in want])
        self.assertEqual(build('X', 0, 0x80), fixed[0])
        self.assertEqual(build('Z'), fixed[2])

    def test_text_around(self):
        one, two = build('S', 'core', 1), build('S', 'core', 2)
        for data, want in ((one + two, [Line('S', ['core', '1']), Line('S', ['core', '2'])]),
                           (b'kw> status\r\n' + one.replace(b'\n', b'\r\n') + b'kw> ', [b'kw> status\r\n', Line('S', ['core', '1'])]),
                           (b'kw> ' + one, [b'kw> ', Line('S', ['core', '1'])]),
                           (b'costs $5*1\n', [b'costs $5*1\n'])):
            for chunk in (None, 1, 7):
                self.assertEqual(self.read(data, chunk), (want, 0), (data, chunk))

    def test_line_inside_a_line(self):
        inner, outer = build('L', 5, 0x12, Text('hello')), build('S', 'thr', 1, 2, Text('idle'))
        for at in range(1, len(outer) - 1):
            items, damaged = self.read(outer[:at] + inner + outer[at:])
            found = [x for x in items if isinstance(x, Line)]
            self.assertEqual(found, [Line('L', ['5', '12', Text('hello')])], at)
            self.assertGreaterEqual(damaged, 1, at)

    def test_every_bit(self):
        """A line with one wrong bit is never taken for a line, and one of its neighbours is not lost."""
        line, after = build('X', 0x1234, 0x80), build('Z', 1)
        for i in range(len(line) - 1):
            for bit in range(8):
                bad = bytearray(line)
                bad[i] ^= 1 << bit
                found = [x for x in self.read(bytes(bad) + after)[0] if isinstance(x, Line)]
                if bad[i] != 10:
                    self.assertIn(found, ([Line('Z', ['1'])], []) if i == len(line) - 1 else ([Line('Z', ['1'])],), (i, bit))

    def test_damage_is_counted(self):
        good = build('Z', 1)
        self.assertEqual(self.read(good.replace(b'1*', b'2*')), ([], 1))
        self.assertEqual(self.read(good[:-3] + b'\n'), ([], 1))
        self.assertEqual(self.read(b'x' + good[:-3] + b'\n' + good), ([b'x', Line('Z', ['1'])], 1))
        self.assertEqual(self.read(good[4:]), ([], 1))

    def test_strings(self):
        for text in ('', 'a,b', '*0000', '$KX,1*', 'quote " and \\', '\x00\x1f\x7f', 'grün'):
            line = build('L', 1, Text(text))
            self.assertRegex(line, rb'^[\x20-\x7e]*\n$')
            self.assertEqual(self.read(line), ([Line('L', ['1', Text(text)])], 0))
        cut = Text('ab')
        cut.cut = True
        (line,), _ = self.read(build('L', cut))
        self.assertTrue(line.fields[0].cut)
        self.assertFalse(self.read(build('L', Text('ab')))[0][0].fields[0].cut)

    def test_numbers(self):
        line = Line('X', ['ff', 'core', Text('12'), '123456789'])
        self.assertEqual((line.number(0), line.number(9, 7), line.number(9)), (255, 7, None))
        for i in 1, 2, 3:
            with self.assertRaises(ValueError):
                line.number(i)
        self.assertEqual(Line('X', ['0', '10']).numbers(), [0, 16])

    def test_no_fields_of_ours(self):
        for body in (b'KX,"a"b', b'KX,"a', b'KX,a"b', b'KX,"\\zz"'):
            self.assertEqual(self.read(b'$' + body + b'*' + mline.check(body) + b'\n'), ([], 1), body)

    def test_no_end(self):
        reader = mline.Reader()
        items = [x for _ in range(40) for x in reader.feed(b'x' * 4096)]
        self.assertEqual(len(b''.join(items)) + len(reader.pending), 40 * 4096)
        self.assertLess(len(reader.pending), 2 * mline.LONGEST)
        self.assertEqual(mline.lines(b'text\n' + build('Z')[:-1]), [Line('Z', [])])


if __name__ == '__main__':
    unittest.main()
