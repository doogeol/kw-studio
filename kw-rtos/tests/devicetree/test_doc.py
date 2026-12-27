#!/usr/bin/env python3
"""doc/devicetree.md is true: its examples run as they are written, and its tables explain every message.

In a copy of the tree, in the order of the text: a block marked sh is run with "sh -e"; of a block marked console the lines
that begin with "$ " are run and must print the lines below them. Needs cmake and arm-none-eabi-gcc; without them only the
tables are checked and the exit status is 77 (skipped)."""
import os
import re
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(HERE)), 'scripts'))
import dt_run
from dt_run import ROOT
from kwdt import binding, model

with open(os.path.join(ROOT, 'doc', 'devicetree.md'), encoding='utf-8') as doc:
    TEXT = doc.read()
READY = all(shutil.which(tool) for tool in ('cc', 'cmake', 'make', 'arm-none-eabi-gcc'))
# Raised for input that no unit test pins, because its cause is a hash or a tree that a file cannot give.
# 원인이 해시나 파일로 표현할 수 없는 트리여서 단위 테스트로 고정할 수 없는 입력에 대해 발생한다.
UNPINNED = ('compatible ids collide', 'the id of driver', 'binding directory')


class Doc(unittest.TestCase):
    def test_every_message_is_explained(self):
        rows = re.findall(r'(?m)^\| `(.+?)` \|', TEXT[TEXT.index('\n## 메시지'):])
        self.assertEqual(len(rows), len(set(rows)))
        patterns = {row: re.compile('.*?'.join(re.escape(part) for part in row.split('…')) + r'(?s:.*)\Z' if row.endswith('…')
                                    else '.*?'.join(re.escape(part) for part in row.split('…'))) for row in rows}
        used, unknown = set(), []
        with open(os.path.join(ROOT, 'tests', 'tools', 'kwdt_messages.txt'), encoding='utf-8') as f:
            pinned = [line.split('error: ', 1)[1] for line in f.read().split('\n') if ' | ' in line]
        self.assertGreater(len(pinned), 250)
        for message in pinned:
            short = re.sub(r'^\S+\.json: ', '', message)
            hits = [row for row in rows if any(patterns[row].match(text) for text in (message, short))]
            used.update(hits)
            if not hits:
                unknown.append(message)
        self.assertEqual(unknown, [], 'messages without a row')
        self.assertEqual([row for row in rows if row not in used and not row.startswith(UNPINNED)], [], 'rows without a message')

    def test_every_key_of_a_binding_is_explained(self):
        def code(text):
            return ' '.join(re.findall(r'`([^`\n]+)`', re.sub(r'(?ms)^```.*?^```$', '', text)))
        words = set(re.findall(r'[\w-]+', code(TEXT[TEXT.index('\n## 바인딩'):TEXT.index('\n## 생성되는 파일')])))
        keys = set(binding.BINDING_KEYS) | set(binding.FIELD_TYPES) | set(binding.CLASS_KEYS) | set(binding.INT_TYPES) \
            | set(binding.PTR_TYPES) | set(binding.ARRAY_TYPES)
        self.assertEqual(keys - words, set())
        names = set(model.ROOT_PROPS) | set(model.CONTROLLERS) | set(model.CONTROLLER_PROPS) | set(model.MEM_REGIONS) \
            | set(model.CHOSEN_NUMBERS) | set(model.CHOSEN_DEVICES) | set(model.PARTITION_PROPS) | set(model.STRUCTURAL) \
            | set(model.ALWAYS_OK)
        self.assertEqual([n for n in sorted(names) if n not in code(TEXT)], [])

    @unittest.skipUnless(READY, 'needs cc, cmake, make and arm-none-eabi-gcc')
    def test_examples(self):
        with tempfile.TemporaryDirectory(prefix='kwdoc-') as d:
            tree = os.path.join(os.path.realpath(d), 'kw-rtos')
            shutil.copytree(ROOT, tree, ignore=lambda folder, names: [
                n for n in names if n in ('__pycache__', '.git') or (n == 'build' and folder == ROOT)])
            os.mkdir(os.path.join(tree, 'build'))
            blocks = re.findall(r'(?ms)^```(sh|console)\n(.*?)^```$', TEXT)
            self.assertGreater(len(blocks), 8)
            for kind, text in blocks:
                steps = [(text, None)] if kind == 'sh' else [
                    (m.group(1), m.group(2)) for m in re.finditer(r'(?m)^\$ (.*)\n((?:(?!\$ ).*\n)*)', text)]
                for script, want in steps:
                    status, out = dt_run.run(['sh', '-ec', 'cd "$0"\n' + script, tree])
                    self.assertEqual(status, 0, script[:300] + '\n' + out[-2000:])
                    if want is not None:
                        self.assertEqual(out, want, script)


if __name__ == '__main__':
    result = unittest.main(exit=False).result
    sys.exit(1 if not result.wasSuccessful() else 0 if READY else 77)
