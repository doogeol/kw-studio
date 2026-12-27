"""The first part of scripts/check_alone.py: which paths leave the project folder.  The second part, the build of a copy, is
the test "tools.alone" itself."""
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'scripts'))
import check_alone                                              # noqa: E402

UP = '.' * 2                            # written apart, or the check would find the bad examples in this file
                                        # 이 파일 안의 잘못된 예제까지 검사에 걸리지 않도록 나눠 쓴다.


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
        for path, text in (('soc/a/kw_soc.h', '#include "%s/b/kw_soc.h"\n' % UP),
                           ('tests/tools/t.py', "sys.path.insert(0, os.path.join(HERE, '%s', '%s', 'scripts'))\n" % (UP, UP)),
                           ('cmake/kw_chain.cmake', 'get_filename_component(R "${CMAKE_CURRENT_LIST_DIR}/%s" ABSOLUTE)\n' % UP),
                           ('lib/a.c', '/* slots 0%s4, %s and so on: %s */\n' % (UP, UP, UP)),
                           ('scripts/a.py', '#!/' + 'usr/bin/env python3\n'),
                           ('README.md', 'the project kw-' + 'rom loads it; cmake -B build/x\n')):
            self.assertEqual(self.errors(path, text), [], path)

    def test_wrong(self):
        for path, text, line in (('CMakeLists.txt', '\n\nadd_subdirectory(%s/kw)\n' % UP, 3),
                                 ('lib/a.c', '#include "%s/%s/x.h"\n' % (UP, UP), 1),
                                 ('scripts/a.py', "#!/x\nos.path.join(HERE, '%s', '%s', 'x')\n" % (UP, UP), 2),
                                 ('scripts/b.py', "HERE + '/%s/%s'\n" % (UP, UP), 1),
                                 ('lib/b.c', '#include "/' + 'Users/me/x.h"\n', 1),
                                 ('cmake/a.cmake', 'set(X /' + 'opt/gcc)\n', 1),
                                 ('doc/a.md', 'see `kw-' + 'rtos/include`\n', 1)):
            errors = self.errors(path, text)
            self.assertEqual(len(errors), 1, (path, errors))
            self.assertTrue(errors[0].startswith('%s:%d: ' % (path, line)), errors)

    def test_links(self):
        with tempfile.TemporaryDirectory() as top:
            root = os.path.join(top, 'kw')
            os.makedirs(os.path.join(root, 'lib'))
            with open(os.path.join(root, 'lib', 'a.c'), 'w'):
                pass
            os.symlink('lib/a.c', os.path.join(root, 'inside'))
            self.assertEqual(check_alone.check_paths(root), (2, []))
            os.symlink(top, os.path.join(root, 'lib', 'outside'))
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
