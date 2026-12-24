"""The first part of tools/check_alone.py: which paths leave the project folder.  The second part, the build of a copy, is
the test "tools.alone" itself."""
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
import check_alone                                              # noqa: E402

UP = '.' * 2                            # written apart, or the check would find the bad examples in this file


class Paths(unittest.TestCase):
    def errors(self, path, text):
        with tempfile.TemporaryDirectory() as root:
            full = os.path.join(root, path)
            os.makedirs(os.path.dirname(full), exist_ok=True)
            with open(full, 'w') as f:
                f.write(text)
            count, errors = check_alone.check_paths(root)
            self.assertEqual(count, 1)
            return errors

    def test_right(self):
        for path, text in (('chips/a/chip.h', '#include "%s/b/chip.h"\n' % UP),
                           ('tests/tools/t.py', "sys.path.insert(0, os.path.join(HERE, '%s', '%s', 'tools'))\n" % (UP, UP)),
                           ('cmake/chain.cmake', 'get_filename_component(R "${CMAKE_CURRENT_LIST_DIR}/%s" ABSOLUTE)\n' % UP),
                           ('src/a.c', '/* slots 0%s4, %s and so on: %s */\n' % (UP, UP, UP)),
                           ('tools/a.py', '#!/' + 'usr/bin/env python3\n'),
                           ('README.md', 'the project kw-' + 'rom loads it; cmake -B build/x\n')):
            self.assertEqual(self.errors(path, text), [], path)

    def test_wrong(self):
        for path, text, line in (('CMakeLists.txt', '\n\nadd_subdirectory(%s/kw)\n' % UP, 3),
                                 ('src/a.c', '#include "%s/%s/x.h"\n' % (UP, UP), 1),
                                 ('tools/a.py', "#!/x\nos.path.join(HERE, '%s', '%s', 'x')\n" % (UP, UP), 2),
                                 ('tools/b.py', "HERE + '/%s/%s'\n" % (UP, UP), 1),
                                 ('src/b.c', '#include "/' + 'Users/me/x.h"\n', 1),
                                 ('cmake/a.cmake', 'set(X /' + 'opt/gcc)\n', 1),
                                 ('docs/a.md', 'see `kw-' + 'rtos/include`\n', 1)):
            errors = self.errors(path, text)
            self.assertEqual(len(errors), 1, (path, errors))
            self.assertTrue(errors[0].startswith('%s:%d: ' % (path, line)), errors)

    def test_links(self):
        with tempfile.TemporaryDirectory() as top:
            root = os.path.join(top, 'kw')
            os.makedirs(os.path.join(root, 'src'))
            with open(os.path.join(root, 'src', 'a.c'), 'w'):
                pass
            os.symlink('src/a.c', os.path.join(root, 'inside'))
            self.assertEqual(check_alone.check_paths(root), (2, []))
            os.symlink(top, os.path.join(root, 'src', 'outside'))
            count, errors = check_alone.check_paths(root)
            self.assertEqual((count, len(errors)), (3, 1))

    def test_build_directories_do_not_count(self):
        with tempfile.TemporaryDirectory() as root:
            os.makedirs(os.path.join(root, 'build'))
            with open(os.path.join(root, 'build', 'a.d'), 'w') as f:
                f.write('/' + 'opt/x.h')
            self.assertEqual(check_alone.check_paths(root), (0, []))


if __name__ == '__main__':
    unittest.main()
