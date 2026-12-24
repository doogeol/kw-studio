#!/usr/bin/env python3
"""third_party/tlsf is the library of its commit but for the edits that KW-CHANGES.md prints: they are taken back here, and the
sum of the file must be the one of the source."""
import hashlib
import os
import re
import sys
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HERE = os.path.join(ROOT, 'third_party', 'tlsf')


def read(name):
    with open(os.path.join(HERE, name), 'rb') as f:
        return f.read()


def take_back(text, diff):
    """The text before a unified diff was applied, whose lines are given without their line ends (CR LF here)."""
    for hunk in re.split(r'^@@.*@@$\n', diff, flags=re.M)[1:]:
        lines = hunk.rstrip('\n').split('\n')
        new = ''.join(x[1:] + '\r\n' for x in lines if x[:1] != '-')
        old = ''.join(x[1:] + '\r\n' for x in lines if x[:1] != '+')
        assert text.count(new) == 1, f'the edit is not in the file: {hunk[:80]!r}'
        text = text.replace(new, old)
    return text


class Library(unittest.TestCase):
    def test_edits(self):
        notes = read('KW-CHANGES.md').decode()
        want = re.search(r'SHA-256 of the untouched `tlsf\.c`: `([0-9a-f]{64})`', notes)[1]
        diff = re.search(r'```diff\n(.*?)```', notes, re.S)[1]
        text = read('tlsf.c').decode()
        self.assertEqual(hashlib.sha256(take_back(text, diff).encode()).hexdigest(), want)
        self.assertNotEqual(hashlib.sha256(text.encode()).hexdigest(), want)

    def test_files(self):
        """The licence is there, and the untouched files have kept the line ends of the source."""
        self.assertRegex(read('COMMIT').decode().strip(), r'^[0-9a-f]{40}$')
        head = read('tlsf.h')
        self.assertEqual(hashlib.sha256(head).hexdigest(), 'de0d23e8c87a0a8e65fb5c4b7230978040192d41e5eed406a9a3ba34af883da5')
        self.assertEqual(hashlib.sha256(read('README.md')).hexdigest(), '4659a1a53d04ff491f21ef34a4810d07f0e3f32646d8481d167f214393e05a34')
        self.assertIn(b'Redistribution and use in source and binary forms', head)
        for name in ('assert.h', 'stdio.h', 'stdlib.h'):
            with open(os.path.join(HERE, 'libc', name), encoding='utf-8') as f:
                self.assertEqual(re.sub(r'/\*.*?\*/', '', f.read(), flags=re.S).strip(), '', name)


if __name__ == '__main__':
    sys.exit(unittest.main())
