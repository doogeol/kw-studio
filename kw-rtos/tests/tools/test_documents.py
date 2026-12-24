#!/usr/bin/env python3
"""The hand-written documents against the tree: names of the code, options, targets, presets, files, links and copied sources.
A document that names something that does not exist sends its reader the wrong way, and nothing else notices it."""
import json
import os
import re
import unittest

from tooltest import ROOT

GENERATED = ('doc/SIZES.md', 'doc/OPTIONS.md', 'doc/COMMANDS.md', 'doc/generated')
TEXT = ('.c', '.h', '.S', '.py', '.cmake', '.txt', '.in', '.ld', '.dts', '.dtsi', '.json', '.yaml', '.conf', '')
# Made-up names of the examples that are not written down as code in the same document.
EXAMPLES = r'KW_CLASS_DIGEST|KW_DRIVERS_DIGEST_H|kw_digest_\w+|KW_DTCFG_\w+|KW_DT_\w+'         # KW_DT_: made by the generator


def files():
    for folder, folders, names in os.walk(ROOT):
        folders[:] = [d for d in folders if d not in ('__pycache__', '.git', 'third_party') and not (d == 'build' and folder == ROOT)]
        for name in names:
            path = os.path.join(folder, name)
            yield os.path.relpath(path, ROOT), path


def read(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.read()


class Documents(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.docs, cls.words, cls.build = {}, set(), []
        for name, path in files():
            if name.endswith('.md'):
                if not name.startswith(GENERATED):
                    cls.docs[name] = read(path)
            elif os.path.splitext(name)[1] in TEXT and name != os.path.relpath(__file__, ROOT):
                text = read(path)
                cls.words.update(re.findall(r'[A-Za-z_]\w*', text))
                if name.endswith(('CMakeLists.txt', '.cmake')):
                    cls.build.append(text)
        # every "kw_mutex_" of kw_mutex_lock: a document may name a family of functions by what they share
        cls.starts = {w[:m.end()] for w in cls.words if w[:3].lower() == 'kw_' for m in re.finditer('_', w)}
        cls.build = '\n'.join(cls.build)

    def each(self, pattern, group=0):
        """(place, match) of a pattern in every document."""
        for name, text in self.docs.items():
            for m in re.finditer(pattern, text):
                yield f'{name}:{text.count(chr(10), 0, m.start()) + 1}: {m.group(group)}', m

    def check(self, bad):
        self.assertEqual(sorted(set(bad)), [], 'in no source of this tree')

    def test_documents_were_found(self):
        self.assertGreater(len(self.docs), 10)
        self.assertIn('README.md', self.docs)

    def test_names_of_the_code(self):
        """Functions, macros and options. `kw_sem_` and `kw_fifo` stand for all names that begin so."""
        options = set(re.findall(r'@kwopt (KW_CFG_\w+)', read(os.path.join(ROOT, 'include', 'kw', 'kw_config.h'))))
        options |= {'KW_CFG_X'} | {w[:m.end()] for w in options for m in re.finditer('_', w)}
        bad = []
        for place, m in self.each(r'(?<![\w<>./-])(?:(?:kw|KW)_\w+|\w+_(?:IRQ)?Handler\b)'):
            word = m.group()
            if word.startswith('KW_CFG_') and word not in options:                  # a test may name one that does not exist
                bad.append(place)
                continue
            if word in self.words or word in self.starts or word + '_' in self.starts or re.fullmatch(EXAMPLES, word):
                continue
            if word.startswith('KW_SOC_') and re.search(rf'#define {word}\b', m.string):          # the header of an example
                continue
            if any(w.startswith(word) for w in self.words) and m.string[m.end():m.end() + 1] == '*':           # kw_reg_poll*()
                continue
            bad.append(place)
        self.check(bad)

    def test_targets_and_presets(self):
        targets = set(re.findall(r'add_custom_target\((\w[\w-]*)', self.build)) | {'all', 'clean', 'test'}
        words = '\n'.join((self.build, *self.docs.values()))          # an example may build what it has shown how to add
        images = set(re.findall(r'(?:kw_add_image|kw_add_module)\((\w+)', words))
        areas = set(re.findall(r'kw_add_host_test\((\w+)', self.build))
        presets = {p['name'] for p in json.loads(read(os.path.join(ROOT, 'CMakePresets.json')))['configurePresets']}
        bad, count = [], 0
        for place, m in self.each(r'--(?:target|preset)((?:[ =][a-z]\w*(?:[-.]\w+)*)+)'):
            for word in re.split('[ =]', m.group(1).strip()):
                count += 1
                test = re.fullmatch(r't_(\w+)_\w+', word)
                if m.group().startswith('--preset'):
                    good = word in presets
                else:
                    good = word in targets or word.removesuffix('.sdk') in images or test and test.group(1) in areas or self.of_a_list(word)
                if not good:
                    bad.append(f'{place} ({word})')
        self.assertGreater(count, 20)
        self.check(bad)

    def of_a_list(self, word):
        """drvmod_1 of kw_add_module(drvmod_${n} ...) or kw_add_image(${name} ...): the word or its stem is in a build file."""
        return re.search(rf'(?<![\w-]){re.escape(word)}(?![\w-])|(?<![\w-]){re.escape(word.rpartition("_")[0] or word)}_\$', self.build)

    def test_paths(self):
        bad = [place for place, m in self.each(
            r'`((?:arch|boards|cmake|doc|drivers|dts|include|kernel|lib|samples|scripts|soc|subsys|tests)/[\w./-]*\w/?)`', 1)
            if not os.path.exists(os.path.join(ROOT, m.group(1)))]
        self.check(bad)

    def test_links(self):
        def anchors(text):
            plain = re.sub(r'(?ms)^```.*?^```', '', text)
            return {re.sub(r'[^\w\- ]', '', h.strip().lower()).replace(' ', '-') for h in re.findall(r'(?m)^#+ (.*)', plain)}
        bad = []
        for place, m in self.each(r'\]\(([^)#:\s]*)(?:#([^)\s]*))?\)'):
            name = place.partition(':')[0]
            target = os.path.normpath(os.path.join(ROOT, os.path.dirname(name), m.group(1))) if m.group(1) else os.path.join(ROOT, name)
            if not os.path.exists(target) or m.group(2) and m.group(2) not in anchors(read(target)):
                bad.append(place)
        self.check(bad)

    def test_copied_source(self):
        """doc/applications.md shows the whole of samples/native/hello.c: the same code, comments aside."""
        def code(text):
            return re.sub(r'/\*.*?\*/', '', text, flags=re.S).split()
        shown = re.search(r'`samples/native/hello.c`.*?```c\n(.*?)```', self.docs['doc/applications.md'], re.S)
        self.assertIsNotNone(shown)
        self.assertEqual(code(shown.group(1)), code(read(os.path.join(ROOT, 'samples/native/hello.c'))))

    def test_no_number_of_checks(self):
        """Every new check makes such a number wrong."""
        self.check([place for place, _ in self.each(r'\b\d[\d,]* checks\b')])


if __name__ == '__main__':
    unittest.main()
