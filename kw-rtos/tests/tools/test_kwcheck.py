import os
import re
import shutil
import unittest

from tooltest import ROOT, ToolTest

MAP = '''Archive member included

Discarded input sections

 .text          0x00000000        0x0 a.o
 .text.unused   0x00000000       0x10 a.o
 .kw_noinit     0x00000000       0x40 work.o
%s
Memory Configuration

Name             Origin
'''


class Check(ToolTest):
    def discarded(self, line, source=''):
        self.write('x.map', MAP % line)
        self.write('a.c', source)
        self.write('list', self.path('a.c') + '\n')
        return self.run_tool('kwcheck.py', 'discarded', self.path('x.map'), '--sources', self.path('list'), '-o', self.path('map.ok'))

    def test_discarded(self):
        self.expect(self.discarded(''), 0)
        with open(self.path('map.ok')) as f:
            self.assertIn('2 sections discarded', f.read())
        self.expect(self.discarded(' .kw_vectorz    0x00000000       0x04 a.o'), 1, r'\.kw_vectorz of a.o was thrown away')
        self.expect(self.discarded(' .kw_a_very_long_section_name\n                0x00000000       0x04 a.o'), 1, 'very_long')
        for section, status in (('.kw_logstr', 0), ('.kw_logstr.x', 0), ('.kw_logstring', 1), ('.kw_info', 1), ('.kw_todo', 1)):
            self.expect(self.discarded(f' {section:<15} 0x00000000       0x04 a.o'), status)
        self.expect(self.discarded(' .kw_empty      0x00000000       0x00 a.o'), 0)
        source = 'KW_USED void *kw_sched_swap(void *sp)\n{\n}\nKW_USED char shell_out[4096];\nstatic KW_USED int x = 1;\n'
        self.expect(self.discarded(' .bss.shell_out 0x00000000     0x1000 a.o', source), 1, 'shell_out is marked KW_USED')
        self.expect(self.discarded(' .text.kw_sched_swap\n                0x00000000       0x04 a.o', source), 1, 'kw_sched_swap is marked')
        self.expect(self.discarded(' .bss.x         0x00000000        0x4 a.o', source), 1, 'x is marked')
        source = 'KW_USED __attribute__((section(".kw_noinit"), aligned(8)))\nunsigned char pool[2][64];\nKW_USED void (*const table[2])(void) = { 0 };\n'
        self.expect(self.discarded(' .kw_noinit     0x00000000       0x80 a.o', source), 0)
        with open(self.path('map.ok')) as f:
            self.assertIn('KW_USED: pool table\n', f.read())
        self.expect(self.discarded(' .bss.pool      0x00000000       0x80 a.o', source), 1, 'pool is marked KW_USED')
        self.write('x.map', 'no map')
        self.expect(self.run_tool('kwcheck.py', 'discarded', self.path('x.map')), 2, 'not a GNU ld map')
        self.expect(self.discarded('', b'\xff'), 2, 'a.c: byte 0 is not UTF-8')
        self.write('x.map', MAP % '')
        self.write('list', self.path('none.c') + '\n')
        self.expect(self.run_tool('kwcheck.py', 'discarded', self.path('x.map'), '--sources', self.path('list')), 2, 'none.c')

    def test_drivers_of_an_image(self):
        """discarded --root: the gate map.ok of every image also asks its drivers, of this tree or of one outside, for their last check."""
        host = ('static int x_request(int n)\n{\n%s    kw_reg_write32(1, n);\n    return 0;\n}\n'
                'const struct kw_mmc_ops x_api = { .request = x_request };\n')
        dma = 'static int x_start(int n)\n{\n%s    kw_reg_write32(1, n);\n    return 0;\n}\nconst struct kw_dma_ops x_api = { .start = x_start };\n'
        spi = ('static int x_transfer(int n)\n{\n%s    kw_reg_write32(1, n);\n    return 0;\n}\n'
               'const struct kw_spi_ops x_api = { .transfer = x_transfer };\n')
        flash = 'static int x_probe(int n)\n{\n%s    return kw_spi_mem_owner(n);\n}\nconst struct kw_driver kw_drv_x = { .probe = x_probe };\n'
        ask = '    if (%s != KW_OK)\n        return KW_EGUARD;\n'
        self.write('x.map', MAP % '')
        os.makedirs(self.path('tree'))
        self.write('far/dts/bindings/mmc/x.json', '{"driver": "x", "sources": ["any/x.c"]}')
        self.write('far/dts/bindings/flash/x.json', '{"driver": "x", "on-bus": "spi", "sources": ["any/f.c"]}')

        def gate(path, text, *roots):
            self.write(path, text)
            self.write('list', self.path(path) + '\n')
            self.write('map.ok', 'of the build before')
            more = [w for r in roots for w in ('--root', self.path(r))]
            r = self.run_tool('kwcheck.py', 'discarded', self.path('x.map'), '--sources', self.path('list'), *more, '-o', self.path('map.ok'))
            self.assertEqual(os.path.exists(self.path('map.ok')), r.returncode == 0)
            return r

        for path, text, good, want in (
                ('drivers/any/x.c', host, ask % 'kw_mmc_pass(dev, 0u)', r'x\.c:1: emmc-commands: x_request\(\) has to ask kw_mmc_pass'),
                ('drivers/dma/x.c', dma, ask % 'KW_DMA_ISSUE(X, dev, 0, 0)', r'x\.c:1: dma-direct: x_start\(\) has to ask KW_DMA_ISSUE'),
                ('drivers/spi/x.c', spi, ask % 'KW_SPI_HELD(X, dev)' + ask % 'KW_SPI_ISSUE(X, dev, 0, 0)', r'x\.c:1: spi-flash-cs: x_transfer\(\) has to ask KW_SPI_HELD'),
                ('drivers/any/f.c', flash, ask % 'kw_spi_flash_life(dev, 0x102u)', r'f\.c:1: spi-flash-cs: x_probe\(\) has to ask kw_spi_flash_life')):
            with self.subTest(path=path):
                for root in 'far', 'tree':              # the binding may be in another tree than the driver
                                                        # 바인딩과 드라이버가 서로 다른 트리에 있을 수 있다.
                    self.expect(gate(f'{root}/{path}', text % '', 'tree', 'far'), 1, want)
                    self.expect(gate(f'{root}/{path}', text % good, 'tree', 'far'), 0)
        bad = host % ''
        self.expect(gate('tree/far/drivers/mmc/x.c', bad, 'tree', 'tree/far'), 1, 'emmc-commands')       # a tree inside the tree
            # 트리 안의 트리
        os.symlink(self.path('far'), self.path('link'))
        self.expect(gate('far/drivers/mmc/x.c', bad, 'link'), 1, 'emmc-commands')
        self.expect(gate('far/tests/x.c', bad, 'tree', 'far'), 0)                                    # a stand-in of a test
            # 테스트 대역
        self.expect(gate('far/drivers/mmc/x.c', bad), 0)                                             # nobody asked
            # 아무도 요청하지 않았다.
        self.expect(self.run_tool('kwcheck.py', 'discarded', self.path('x.map'), '--root', self.path('far')), 2, '--root needs --sources')

    def inventory(self, new, renames='', removed=''):
        old = 'static void test_a(void)\n{\n    CHECK(kw_port_x() == 1);\n    CHECK(strcmp(s, ")") == 0 &&\n          n == 5);\n    CHECK(n > 0);\n    CHECK(n > 0);\n}\n'
        base = self.run_tool('kwcheck.py', 'inventory', '--list', self.write('old.c', old))
        self.write('base.tsv', base.stdout)
        self.write('renames', renames)
        self.write('removed', removed)
        return self.run_tool('kwcheck.py', 'inventory', '--baseline', self.path('base.tsv'), '--renames', self.path('renames'), '--removed',
                             self.path('removed'), self.write('new.c', new if new is not None else old))

    def test_inventory(self):
        body = 'CHECK(%s() == 1); CHECK(strcmp(s, ")") == 0 && n == 5); CHECK(n > 0);'
        self.expect(self.inventory(None), 0, '4 baseline checks, 4 now, 0 missing')
        self.expect(self.inventory(body % 'kw_port_x'), 1, r'lost check, 1 x: CHECK\(n > 0\), baseline old.c:6 \(test_a\)')
        self.expect(self.inventory(body % 'kw_port_x', removed='n > 0\ttested twice\n'), 0)
        self.expect(self.inventory(body % 'kw_arch_x' + 'CHECK(n > 0);'), 1, 'kw_port_x')
        self.expect(self.inventory(body % 'kw_arch_x' + 'CHECK(n > 0);', renames='kw_port_x\tkw_arch_x\n'), 0)
        self.expect(self.inventory((body % 'kw_port_x').replace('n == 5', 'n >= 5') + 'CHECK(n > 0);'), 1, 'n == 5')
        self.expect(self.inventory(None, removed='n > 1\tno such check\n'), 1, 'not in the baseline')
        self.expect(self.inventory(None, removed='n > 0\n'), 2, r'removed:1: expected 2 columns separated by tabs \(condition, reason\)')
        self.expect(self.inventory(None, renames='# old\tnew\n\na\tb\tc\n'), 2, 'renames:3: expected 2 columns')
        self.expect(self.inventory('static void t(void)\n{\n    CHECK((n > 0);\n}\n'), 2, r'new.c:3: the parenthesis')

    def test_inventory_of_checks_that_are_switched_off(self):
        body = '    CHECK(a == 1);\n    CHECK(b == 2);\n'
        old = self.write('old.c', 'static void t(void)\n{\n' + body + '}\n')
        self.write('base.tsv', self.run_tool('kwcheck.py', 'inventory', '--list', old).stdout)

        def against(text):
            return self.run_tool('kwcheck.py', 'inventory', '--baseline', self.path('base.tsv'),
                                 self.write('new.c', 'static void t(void)\n{\n' + text + '}\n'))

        for text in ('    // CHECK(a == 1);\n', '    /* CHECK(a == 1); */\n', '    x(); /* one\n    CHECK(a == 1);\n    */\n', '#if 0\n    CHECK(a == 1);\n#endif\n',
                     '#if 0\n#ifdef X\n#endif\n    CHECK(a == 1);\n#endif\n', '#if 1\n#else\n    CHECK(a == 1);\n#endif\n', '    if (0) CHECK(a == 1);\n',
                     '    if (0 && f(x))\n        CHECK(a == 1);\n', '    if (0) {\n        g("}");\n        CHECK(a == 1);\n    }\n', '    while (0) CHECK(a == 1);\n',
                     '    f("CHECK(a == 1)"); // no check\n    /* CHECK(a == 1) */\n'):
            with self.subTest(text):
                self.expect(against(text + '    CHECK(b == 2);\n'), 1, r'lost check, 1 x: CHECK\(a == 1\)')
        for text in ('    CHECK(a == 1); // why\n', '#if N > 1\n    CHECK(a == 1);\n#endif\n', '#if 0\n    x();\n#else\n    CHECK(a == 1);\n#endif\n',
                     '    if (x) CHECK(a == 1);\n', '    do { f("//"); } while (0);\n    CHECK(a == 1);\n', '    f("/*"); CHECK(a /* c */ == 1);\n',
                     '    if (0) f();\n    CHECK(a == 1);\n', '    if (0) { f(); }\n    CHECK(a == 1);\n',
                     '#define M(c) do { f(c); } while (0)\n    { CHECK(a == 1); }\n', '#define M(c) do { \\\n f(c); \\\n } while (0)\n    { CHECK(a == 1); }\n'):
            with self.subTest(text):
                self.expect(against(text + '    CHECK(b == 2);\n'), 0, '0 missing')

    def test_inventory_files(self):
        new = self.write('new.c', 'static void t(void)\n{\n    CHECK(n);\n}\n')
        head = 'file\tline\tfunction\tcondition\n'

        def against(text, *more):
            return self.run_tool('kwcheck.py', 'inventory', '--baseline', self.write('base.tsv', text), *more, new)

        self.expect(against('# a comment\n' + head + '# another\n\na.c\t1\tt\tn\n'), 0, '1 baseline checks, 1 now, 0 missing')
        self.expect(against(head + 'a.c\t1\tn\n'), 2, 'base.tsv:2: expected 4 columns')
        for text in ('', 'a.c\t1\tt\tn\n'):                          # without the header line the first check would be lost
            # 헤더 줄이 없으면 첫 검사가 빠진다.
            self.expect(against(text), 2, 'base.tsv:1: no header line')
        self.expect(self.run_tool('kwcheck.py', 'inventory', new), 2, 'needs either --list or --baseline')
        self.expect(against(head, '--list'), 2, 'needs either --list or --baseline')

    def test_sources(self):
        cases = {'kernel/a.c': ('x = __atomic_load_n(&a, 0);', 'atomic-builtin'), 'samples/m.c': ('#ifdef KW_MODULE', 'module-flag'),
                 'subsys/s.c': ('#ifdef KW_CFG_TICKLESS', 'option-form'), 'include/kw/kw_shell.h': ('#define KW_CFG_SHELL_LINE 80', 'option-place'),
                 'drivers/dma/d.c': ('#ifdef KW_SOC_KWREF_ARM_R1', 'chip-name'), 'subsys/b.c': ('if (!strcmp(name, "ref-x"))', None),
                 'lib/l.c': ('#if defined(BOARD_REF_M3)', 'chip-name'), 'kernel/CMakeLists.txt': ('if(KW_ARCH STREQUAL "ref_m3")', 'chip-name'),
                 'subsys/x/x.cmake': ('if(KW_SOC MATCHES "x")', 'chip-name'), 'samples/a/a.c': ('#include <stdio.h>', 'native-first'), 'soc/kwref_arm/soc.c': ('#include "kw_soc.h"', 'soc-include')}
        clean = {'arch/arm/a.c': '__atomic_load_n', 'include/kw/kw_atomic.h': '__atomic_load_n(a, 0) kw_atomic_t', 'include/kw/kw_config.h': '#ifndef KW_CFG_A\n#define KW_CFG_A 1\n', 'kernel/b.c': '#if KW_CFG_TICKLESS',
                 'drivers/dma/e.c': '#if KW_SOC_HAS_GLOBAL_MONITOR', 'subsys/sim.c': 'kw_sim_boot(1); pref_m30 = 1;', 'soc/kwref_arm/soc.c': '#include <kw_soc.h>',
                 'boards/ref_m3/board.cmake': '# ref_m3', 'soc/ref_m3/x': '', 'samples/a/b.c': '#include <string.h>\n#include <kw/app.h>',
                 'tests/t.c': '#include <stdio.h>'}
        cases['boards/ref_m3/board.cmake'] = ('#', None)
        cases['kernel/c.h'] = ('_Atomic uint32_t a;', 'atomic-builtin')
        cases['subsys/x/d.c'] = ('#include <stdatomic.h>', 'atomic-builtin')
        for name, text in clean.items():
            self.write('t/' + name, text + '\n')
        self.expect(self.run_tool('kwcheck.py', 'sources', self.path('t')), 0)
        for name, (text, rule) in cases.items():
            self.write('u/' + name, '\n' + text + '\n')
        r = self.run_tool('kwcheck.py', 'sources', self.path('u'))
        self.expect(r, 1)
        for name, (_, rule) in cases.items():
            if rule:
                self.assertIn(f'{name}:2: {rule}:', r.stderr)
        self.assertEqual(len(r.stderr.strip().split('\n')), 12)
        for rule in {rule for _, rule in cases.values() if rule}:       # a rule alone finds its own cases only
            # 규칙 하나만 실행하면 해당 사례만 찾는다.
            r = self.run_tool('kwcheck.py', 'sources', self.path('u'), '--rule', rule)
            self.expect(r, 1)
            self.assertEqual({line.split(': ')[3] for line in r.stderr.strip().split('\n')}, {rule})
        self.expect(self.run_tool('kwcheck.py', 'sources', self.path('nowhere')), 2, 'nowhere: none of the directories')

    def test_native_first(self):
        """No header of a system that kw-rtos is not, in any form of the line."""
        headers = ('stdio.h', 'unistd.h', 'pthread.h', 'errno.h', 'fcntl.h', 'semaphore.h', 'time.h', 'sys/stat.h', 'sys/types.h')
        for i, header in enumerate(headers):
            self.write(f'n/samples/s{i}/a.c', f'# include "{header}"\n#include <{header}>\n')
        r = self.run_tool('kwcheck.py', 'sources', self.path('n'), '--rule', 'native-first')
        self.expect(r, 1)
        self.assertEqual(r.stderr.count('native-first:'), 2 * len(headers))

    def removed(self, *args):
        return self.run_tool('kwcheck.py', 'sources', self.path('r'), *args)

    def test_removed_names(self):
        """A name of the list is found as a whole word in every kind of file, and in no file that has to name it."""
        only = ('--rule', 'removed-names')
        self.write('r/kernel/a.c', 'int old_name;\n')
        self.expect(self.removed(), 0)                                  # a tree without the list
            # 목록이 없는 트리
        self.expect(self.removed(*only), 2, 'removed-names.txt')
        self.write('r/tests/removed-names.txt', '# comment\nold_name|OLD_\\w+\ta new one\nfile:*.old\tlines\n')
        self.write('r/tests/check-inventory.removed', 'old_name\tgone\n')
        self.write('r/tests/check-inventory.tsv', 'a.c\t1\tf\told_name\n')
        self.write('r/kernel/a.c', 'int my_old_name, old_names, OLD;\n')
        self.expect(self.removed(), 0)
        places = ('kernel/b.c', 'include/kw/b.h', 'scripts/b.py', 'doc/b.md', 'tests/tools/b.txt', 'dts/b.json', 'cmake/b.cmake', 'README.md')
        for place in places:
            self.write('r/' + place, 'x\n(old_name)\n')
        self.write('r/drivers/c.old', 'OLD_THING OLD_OTHER\n')
        for args in ((), only):
            r = self.removed(*args)
            self.expect(r, 1)
            found = r.stderr.strip().split('\n')
            for place in places:
                self.assertIn(f'kwcheck: error: {place}:2: removed-names: old_name is gone; instead: a new one', found)
            self.assertIn('kwcheck: error: drivers/c.old: removed-names: there is no file *.old any more; instead: lines', found)
            self.assertEqual(len(found), len(places) + 3)
        self.write('r/tests/removed-names.txt', 'old_(name\ta new one\n')
        self.expect(self.removed(*only), 2, 'removed-names.txt:1: "old_\\(name" is no regular expression')
        self.write('r/tests/removed-names.txt', '# nothing\n')
        self.expect(self.removed(*only), 2, 'no name in it')

    def test_the_removed_names_of_the_tree(self):
        """The list knows the names that the driver core lost; in two parts here, so that this file does not contain them."""
        with open(os.path.join(ROOT, 'tests', 'removed-names.txt'), encoding='utf-8') as f:
            self.write('r/tests/removed-names.txt', f.read())
        gone = ['kw_' + n for n in ('ofile', 'dev_open', 'dev_close', 'dev_read', 'dev_write', 'dev_ioctl', 'drv_init_ok', 'drv_open_ok', 'drv_read_nosup',
                                    'ioc_geometry', 'dev_class_ops', 'serial_fopen', 'mmc_fioctl', 'irq_dev', 'digest_ioc_x', 'watchdog_abi',
                                    'storage_ops', 'flash_storage_ops', 'px_get', 'dev_abi', 'serial_start', 'serial_stop')]
        gone += ['KW_' + n for n in ('IOC', 'IOC_READ', 'IOC_GEOMETRY', 'IO', 'IOR', 'IOW', 'IOWR', 'UART_IOC_FLUSH', 'CLASS_OPS', 'CFG_SERIAL_FILE',
                                     'IRQ_NO_DEVICE', 'O_NONBLOCK', 'MODULE_NEEDS')] + ['class' + '_ops', 'tx' + '_hold', 'EXPORTS' + '_IF']
        kept = ['kw_dev_get', 'kw_dev_put', 'kw_irq_devs', 'kw_serial_port_stop', 'kw_fs_open', 'KW_EIO', 'KW_API', 'kw_dev_class', 'kw_storage_class', 'kw_dev_error']
        self.write('r/kernel/a.c', '\n'.join(gone + kept) + '\n')
        r = self.removed('--rule', 'removed-names')
        self.expect(r, 1)
        self.assertEqual([line.split(': ')[4].split(' ')[0] for line in r.stderr.strip().split('\n')], gone)

    def test_storage_guards(self):
        """Range checks by hand, an address that goes past the last check, and who opens a closed area (kw/guard.h)."""
        disk = ('static int ramdev_issue(uint32_t b)\n{\n    return b;\n}\n\nstatic int ramdev_read(int b)\n{\n    if (b) {\n        b++;\n    }\n\n'
                '    return ramdev_issue(b);\n}\nstatic int ramdev_write(int b) { return ramdev_issue(b) + kw_guard_write(b); }\n')
        nor = ('static int nor_judge(int a) { return a; }\nstatic int nor_issue(int a) { return nor_judge(a); }\n'
               'static int nor_raw(int a) { return kw_spi_mem_owner(a); }\nstatic int nor_io(int a) { return nor_raw(a); }\n'
               'static int nor_addr_io(int a)\n{\n    return nor_issue(a) ? 1 : nor_raw(a);\n}\nstatic int nor_begin(int a) { return nor_issue(a) ? 1 : nor_raw(a); }\n'
               'static int nor_ask(int a) { return a; }\nstatic int nor_breathe(int a) { return nor_ask(a); }\n')
        by_hand, sums = 'compared with a size by hand', 'a sum that is compared can wrap'
        for i, (path, text, want) in enumerate((
                ('drivers/block/ramdev.c', disk, None), ('drivers/flash/spi_nor.c', nor, None),
                ('drivers/block/ramdev.c', disk.replace('return ramdev_issue(b);', 'return 0;'), r'ramdev_read\(\) has to call ramdev_issue'),
                ('drivers/block/ramdev.c', disk.replace(' + kw_guard_write(b)', ''), r'ramdev_write\(\) has to call kw_guard_write'),
                ('drivers/block/ramdev.c', disk.replace('ramdev_read', 'ramdev_get'), r':1: .*ramdev_read\(\) has to call'),
                ('drivers/flash/spi_nor.c', nor.replace('{ return nor_ask(a); }', '{ return a; }'), r'nor_breathe\(\) has to call nor_ask'),
                ('drivers/flash/spi_nor.c', nor + 'int nor_new(int a) { return nor_raw(a); }\n', r'nor_new\(\) calls nor_raw\(\) past the check'),
                ('drivers/flash/spi_nor.c', nor + 'int nor_new(int a)\n{\n    return kw_spi_mem_owner(a);\n}\n', r'nor_new\(\) calls kw_spi_mem_owner'),
                ('drivers/flash/spi_nor.c', nor.replace('kw_spi_mem_owner', 'kw_spi_mem_held'), r'nor_raw\(\) has to call kw_spi_mem_owner'),
                ('drivers/flash/x.c', 'if (block + count > limit)\n', sums), ('subsys/storage/x.c', 'if (off + len <= limit)\n', sums),
                ('subsys/emmc/x.c', 'if (count <= c->sec_count - block)\n', by_hand), ('drivers/mmc/x.c', 'x = n > (d->size - 1);\n', by_hand),
                ('drivers/flash/x.c', '/* block + count > size */ p->size; if (block < d->block_count && a->b + 1 > 2)\n', None),
                ('drivers/dma/x.c', 'if (block + count > d->size)\n', None),
                ('samples/a/a.c', 'int f(void) { return kw_guard_open(1, 2); }\n', 'opened by the updater'),
                ('subsys/boot/kw_boot.c', 'int f(void) { return kw_guard_open(1, 2); }\n', 'opened by the updater'),
                ('subsys/boot/x.c', '/* kw_guard_open(1, 2) */\n', None), ('tests/a.c', 'x = kw_guard_open(1, 2) + KW_GUARD_MUT;\n', None),
                ('soc/a/a.cmake', 'x', None), ('subsys/x.c', '#define KW_GUARD_MUT 1\n', 'tests only'))):
            with self.subTest(path=path, text=text):
                self.write(f'{i}/{path}', text)
                r = self.run_tool('kwcheck.py', 'sources', self.path(str(i)), '--rule', 'storage-guard')
                if want is None:
                    self.expect(r, 0)
                else:
                    self.expect(r, 1)
                    self.assertRegex(r.stderr, want)
                    self.assertEqual(r.stderr.count('storage-guard'), 1)
        # every function that the rule names is there: a new name in a driver needs its line in the rule
        # 규칙에 적힌 함수가 모두 존재한다. 드라이버에 이름을 추가하면 규칙에도 해당 줄을 추가해야 한다.
        self.expect(self.run_tool('kwcheck.py', 'sources', ROOT, '--rule', 'storage-guard'), 0)

    def test_chip_select_of_a_flash(self):
        """Who comes through the door of the flash drivers, and the last check in every controller driver (spi/spi_owner.h)."""
        table = '\nconst struct kw_spi_ops x_api = { .transfer = x_transfer, .mem = x_mem };\n'
        issue = '    if (KW_SPI_ISSUE(X_ANY_FLASH_CS, dev, x->flash_cs, 0u) != KW_OK)\n        return KW_EGUARD;\n'
        put = 'static void x_put(int v)\n{\n    kw_reg_write32(1, v);\n}\n'
        setup = 'static int x_setup(void)\n{\n    x();\n' + issue + '    kw_reg_write32(0, 1);\n    return 0;\n}\n'
        held = '    if (KW_SPI_HELD(X_ANY_FLASH_CS, dev, x->flash_cs, 0u) != KW_OK)\n        return KW_EPERM;\n'
        transfer = 'static int x_transfer(int n)\n{\n' + held + '    x_setup();\n' + issue + '    x_put(n);\n    return 0;\n}\n'
        memory = 'static int x_mem(int n)\n{\n    if (n)\n        return 1;\n' + held + '    x_setup();\n' + issue + '    kw_reg_write32(4, n);\n    return 0;\n}\n'
        asks = '    if (KW_SPI_LIFE(X_ANY_FLASH_CS, dev, x->flash_cs, %s) != KW_OK)\n        return KW_EGUARD;\n'
        life = ''.join('static int x_%s(int n)\n{\n%s    %s;\n    return n;\n}\n' % (name, asks % what, work) for name, what, work in (
            ('resume', 'KW_SPI_LIFE_START', 'kw_clk_enable(&c)'), ('probe', 'KW_SPI_LIFE_START', 'kw_spi_bus_init(dev);\n    x_resume(n)'),
            ('suspend', 'KW_SPI_LIFE_STOP', 'kw_spi_bus_lock(dev)'))) + 'static const struct kw_driver x_drv = { .probe = x_probe, .resume = x_resume, .suspend = x_suspend, .api = &x_api };\n'
        early = r'x_%s\(\) has to ask KW_SPI_LIFE\(\) before anything else'
        good = put + setup + transfer + memory + table + life
        first = r'x_%s\(\) has to ask KW_SPI_HELD\(\) before the set-up'
        last = r'x_%s\(\) has to ask KW_SPI_ISSUE\(\) before its first register write'
        door, api = 'is the door of the drivers of flash chips', 'only the class core calls the operations'
        call = 'int f(void)\n{\n    return %s;\n}\n'
        start, stop = '    int r = kw_spi_flash_life(dev, 0x102u);\n', '    int r = kw_spi_flash_life(dev, 0x103u);\n'
        chip = ('static int f_start(int dev)\n{\n' + start + '\n    return r ? r : kw_spi_lock(bus);\n}\nstatic int f_suspend(int dev)\n{\n' + stop +
                '\n    return r ? r : kw_spi_bus_lock(bus);\n}\nstatic void f_remove(int dev) { (void)f_suspend(dev); }\n'
                'const struct kw_driver kw_drv_f = { .probe = f_start, .remove = f_remove, .suspend = f_suspend, .resume = f_start, .api = &f_api };\n')
        woken = r'f_%s\(\) has to ask kw_spi_flash_life\(\) before anything else'
        for i, (path, text, want) in enumerate((
                ('drivers/spi/x.c', good, None), ('drivers/spi/x.c', put + setup + memory + 'static int x_transfer(int n)\n{\n    return -15;\n}\n' + table, None),
                ('drivers/spi/x.c', put + setup + transfer.replace(issue, '') + memory + table, last % 'transfer'),
                ('drivers/spi/x.c', put + setup + transfer + memory.replace(issue, '') + table, last % 'mem'),
                ('drivers/spi/x.c', put + setup.replace(issue, '') + transfer + memory + table, last % 'setup'),
                ('drivers/spi/x.c', good.replace(issue + '    x_put(n);\n', '    x_put(n);\n' + issue), last % 'transfer'),
                ('drivers/spi/x.c', good.replace('    x_put(n);', '    /* ' + 'KW_SPI_ISSUE( */ x_put(n);').replace(issue + '    /*', '    /*'), last % 'transfer'),
                ('drivers/spi/x.c', good.replace('x_put(n)', 'x_put(kw_spi_pass(dev, 0))'), r'kw_spi_pass\(\) is a part of KW_SPI_ISSUE'),
                ('drivers/spi/x.c', put + setup + transfer.replace(held, '') + memory + table, first % 'transfer'),
                ('drivers/spi/x.c', put + setup + transfer + memory.replace(held, '') + table, first % 'mem'),
                ('drivers/spi/x.c', good.replace(held + '    x_setup();\n' + issue + '    x_put', '    x_setup();\n' + held + issue + '    x_put'), first % 'transfer'),
                *(('drivers/spi/x.c', good.replace(f'static int x_{name}(int n)\n{{\n{asks % what}', f'static int x_{name}(int n)\n{{\n'), early % name)
                  for name, what in (('probe', 'KW_SPI_LIFE_START'), ('resume', 'KW_SPI_LIFE_START'), ('suspend', 'KW_SPI_LIFE_STOP'))),
                ('drivers/spi/x.c', good.replace(asks % 'KW_SPI_LIFE_START' + '    kw_clk_enable(&c);\n', '    kw_clk_enable(&c);\n' + asks % 'KW_SPI_LIFE_START'), early % 'resume'),
                ('drivers/spi/x.c', good.replace('x_put(n)', 'x_put(kw_spi_life(dev, 0))'), r'kw_spi_life\(\) is a part of KW_SPI_LIFE'),
                ('drivers/spi/x.c', good.replace('x_put(n)', 'x_put(kw_spi_held(dev, 0, 0))'), r'kw_spi_held\(\) is a part of KW_SPI_HELD'),
                ('drivers/spi/x.c', good.replace('.transfer = x_transfer, .mem = x_mem', 'x_transfer, x_mem'), 'name the operations in the table'),
                ('drivers/spi/x.c', put + setup + transfer + memory.replace(issue, '') + table.replace('x_api =', 'x_api[1] =').replace('{ .', '{ { .').replace(' };', ' } };'), last % 'mem'),
                ('subsys/a/a.c', 'extern const struct kw_spi_ops x_api;\n', api), ('samples/a/main.c', '    const struct kw_spi_ops *ops = dev->api;\n', api),
                ('drivers/none/a.c', '    const struct kw_spi_ops *ops = dev->api;\n', api),
                ('samples/a/main.c', call % 'kw_spi_mem_owner(dev, &cfg, &op)', door), ('subsys/a/a.c', '#include "spi/spi_owner.h"\n', door),
                ('drivers/spi/x.h', 'int kw_spi_mem_owner(int a);\n', door), ('drivers/flash/other.c', call % 'kw_spi_mem_owner(dev, &cfg, &op)', door),
                ('samples/a/main.c', '/* not kw_spi_mem_owner() */\n' + call % 'kw_spi_mem(dev, &cfg, &op)', None),
                ('subsys/a/a.c', call % 'KW_API(dev, struct kw_spi_ops)->mem(dev, &cfg, &op)', api),
                ('drivers/spi/spi_core.c', call % 'KW_API(dev, struct kw_spi_ops)->mem(dev, &cfg, &op) + kw_spi_mem_owner() + kw_spi_pass()', None),
                ('drivers/flash/f.c', '#include "spi/spi_owner.h"\n' + call % 'kw_spi_mem_owner(dev, &cfg, &op) + kw_spi_lock(bus)', None),
                ('drivers/flash/f.c', call % 'kw_spi_mem_held(bus, &cfg, &op)', r'kw_spi_mem_held\(\) refuses the chip select'),
                ('drivers/flash/f.c', call % 'kw_spi_transfer(bus, &cfg, b, 1)', r'kw_spi_transfer\(\) refuses the chip select'),
                ('drivers/flash/cb.c', call % 'kw_spi_transfer(bus, &cfg, b, 1)', None),
                *(('drivers/flash/f.c', chip.replace(was, new), want) for was, new, want in (
                    ('', '', None), (start, '    int r = 0;\n', woken % 'start'), (start, '    int r = kw_spi_lock(bus);\n\n' + start, woken % 'start'),
                    (stop, '    int r = 0;\n', woken % 'suspend'), ('(void)f_suspend(dev);', 'kw_spi_unlock(bus);', woken % 'remove'),
                    (start, '    dev->data->size = 0u;\n' + start, woken % 'start'), ('kw_spi_flash_life(dev, 0x103u)', '1 /* kw_spi_flash_life( */', woken % 'suspend'))),
                ('samples/a/main.c', call % 'kw_spi_flash_life(dev, 0x102u)', door), ('subsys/a/a.c', call % 'kw_spi_is_mine(bus)', door),
                ('drivers/dma/dma_owner.h', '#include "spi/spi_owner.h"\n', None), ('drivers/dma/dma_core.c', call % 'kw_spi_mem_owner(dev, &cfg, &op)', door),
                ('tests/a.c', call % 'kw_spi_mem_owner() + kw_spi_pass() + KW_API(dev, struct kw_spi_ops)->mem()', None))):
            with self.subTest(path=path, text=text):
                self.write(f'{i}/dts/bindings/flash/f.json', '{"driver": "f", "on-bus": "spi", "sources": ["flash/f.c"]}')
                self.write(f'{i}/dts/bindings/flash/cb.json', '{"driver": "cb", "sources": ["flash/cb.c"]}')
                self.write(f'{i}/{path}', text)
                r = self.run_tool('kwcheck.py', 'sources', self.path(str(i)), '--rule', 'spi-flash-cs')
                if want is None:
                    self.expect(r, 0)
                else:
                    self.expect(r, 1, want)
                    self.assertEqual(r.stderr.count('spi-flash-cs'), 1)
        self.write('b/drivers/x.c', '')
        self.write('b/dts/bindings/flash/f.json', '{')
        self.expect(self.run_tool('kwcheck.py', 'sources', self.path('b'), '--rule', 'spi-flash-cs'), 2, 'f.json: not valid JSON')
        self.expect(self.run_tool('kwcheck.py', 'sources', ROOT, '--rule', 'spi-flash-cs'), 0)
        # both drivers of the tree are seen: without their checks the rule speaks
        # 트리의 두 드라이버 모두 검사 대상이다. 검사를 빼면 규칙이 문제를 보고한다.
        for name, check, count in ('xspi', 'ISSUE', 3), ('xqspi', 'ISSUE', 2), ('xspi', 'HELD', 2), ('xqspi', 'HELD', 1), ('xspi', 'LIFE', 3), ('xqspi', 'LIFE', 3):
            with open(os.path.join(ROOT, 'drivers', 'spi', name + '.c'), encoding='utf-8') as f:
                text = f.read()
            self.write(f't/drivers/spi/{name}.c', text.replace(f'KW_SPI_{check}(', 'KW_SPI_OTHER('))
            r = self.run_tool('kwcheck.py', 'sources', self.path('t'), '--rule', 'spi-flash-cs')
            self.assertEqual(r.stderr.count(f'{name}.c:'), count, r.stderr)

    def test_transfers_past_the_class(self):
        """Who may start a DMA transfer, and the first question of every driver of a DMA controller (kw/drivers/dma.h)."""
        ask = '    const int issue = KW_DMA_ISSUE(X_ANY_CLOSED, dev, chan, x, wl, X_CLOSED_LO, X_CLOSED_HI);\n'
        start = 'static int x_start(int n)\n{\n' + ask + '    int m = n;\n\n    if (issue != KW_OK)\n        return issue;\n    kw_reg_write32(0, m);\n    return 0;\n}\n'
        on, off = ('    int r = KW_DMA_LIFE(X_ANY_CLOSED, dev, KW_DMA_LIFE_%s);\n' % w for w in ('START', 'STOP'))
        life = ('int x_hw_init(int n)\n{\n    const int *c = dev->cfg;\n' + on + '\n    return r ? r : kw_clk_enable(c);\n}\n'
                'static int x_suspend(int n)\n{\n' + off + '\n    return r ? r : kw_dma_busy(n);\n}\nstatic void x_remove(int n) { (void)x_suspend(n); }\n')
        table = ('const struct kw_dma_ops x_api = { .start = x_start, .stop = x_stop, .left = x_left };\nconst struct kw_driver kw_drv_x = {\n'
                 '    .probe = x_hw_init, .remove = x_remove, .suspend = x_suspend, .resume = x_hw_init, .api = &x_api,\n};\n')
        slot = '    if (KW_DMA_SLOT(X_ANY_CLOSED, dev, chan, 8u) != KW_OK)\n        return 1;\n'
        ends = ''.join(f'static int x_{f}(int n)\n{{\n{slot}    kw_reg_write32(0, n);\n    return 0;\n}}\n' for f in ('stop', 'left'))
        good, call = start + ends + life + table, 'int f(void)\n{\n    return %s;\n}\n'
        first, early = r'x_start\(\) has to ask KW_DMA_ISSUE\(\) in its first statement', r'%s\(\) has to ask KW_DMA_LIFE\(\) before anything else'
        there = r'x_%s\(\) has to ask KW_DMA_SLOT\(\) in its first statement'
        door, api, own, core = 'is the door of the SPI controllers', 'only the class core calls the operations', r'belongs to KW_DMA_ISSUE\(\)', 'only the driver core calls'
        for i, (path, text, want) in enumerate((
                ('drivers/dma/x.c', good, None), ('drivers/dma/x.c', good.replace(ask, ''), first),
                ('drivers/dma/x.c', good.replace(ask, '    int k = n;\n' + ask), first), ('drivers/dma/x.c', good.replace(ask, '    d->len = n;\n' + ask), first),
                ('drivers/dma/x.c', good.replace('.start = x_start, .stop', 'x_start, .stop'), 'name the operations in the table'),
                ('drivers/dma/x.c', good.replace(slot, '', 1), there % 'stop'), ('drivers/dma/x.c', (slot + '    kw_reg').join(good.rsplit('    kw_reg', 1)).replace(slot * 2, ''), there % 'left'),
                ('drivers/dma/x.c', good.replace(slot, '    n = kw_reg_read32(4);\n' + slot, 1), there % 'stop'),
                ('drivers/dma/x.c', good + call % 'kw_dma_no_slot(dev, 9)', own),
                ('drivers/dma/x.c', good.replace(on, '    int r = 0;\n'), early % 'x_hw_init'), ('drivers/dma/x.c', good.replace(off, '    int r = 0;\n'), early % 'x_suspend'),
                ('drivers/dma/x.c', good.replace('(void)x_suspend(n);', 'kw_dma_busy(n);'), early % 'x_remove'),
                ('drivers/dma/x.c', good.replace(on, '    d->on = 1u;\n' + on), early % 'x_hw_init'),
                ('drivers/dma/x.c', good.replace('kw_clk_enable(c)', 'kw_dma_pass_open(x, 1)'), own), ('drivers/dma/x.c', good + 'int a = KW_DMA_F_OWNER;\n', own),
                ('drivers/dma/x.c', good + call % 'kw_dma_issue_cold(dev, 1, x, 0)', own), ('subsys/a/a.c', call % 'kw_dma_life(dev, 1)', own),
                ('samples/a/main.c', call % 'KW_API(dev, struct kw_dma_ops)->start(dev, 1, &x, 0)', api), ('subsys/a/a.c', 'const struct kw_dma_ops *o = dev->api;\n', api),
                ('drivers/spi/a.c', call % 'KW_API(dev, struct kw_dma_ops)->start(dev, 1, &x, 0)', api), ('drivers/spi/a.c', 'const struct kw_dma_ops *o;\n', api),
                ('drivers/dma/dma_core.c', call % 'KW_API(dev, struct kw_dma_ops)->start(dev, 1, &x, 0) + kw_dma_start_owner() + kw_dma_issue_cold()', None),
                ('drivers/spi/spi_dma.c', '#include "dma/dma_owner.h"\n' + call % 'kw_dma_start_owner(dma, 1, &x)', None),
                ('drivers/spi/xspi.c', call % 'kw_dma_start_owner(dma, 1, &x)', door), ('drivers/dma/pl080.c', '#include "dma_owner.h"\n', door),
                ('samples/a/main.c', call % 'kw_dma_start_owner(dma, 1, &x)', door), ('samples/a/main.c', call % 'kw_dma_start(dma, 1, &x)', None),
                ('samples/a/main.c', call % 'dev->drv->probe(dev)', core), ('subsys/a/a.c', call % 'kw_devices[1]->drv->suspend(dev)', core),
                ('drivers/i2c/a.c', call % 'x.drv->resume(dev)', core), ('lib/a.c', call % 'kw_drv_xspi.remove(dev)', core),
                ('drivers/core/kw_device.c', call % 'dev->drv->probe(dev)', None), ('drivers/a/a.c', call % 'dev->drv->isr(dev)', None),
                ('tests/a.c', call % 'dev->drv->probe(dev) + KW_API(dev, struct kw_dma_ops)->start(dev) + kw_dma_start_owner()', None))):
            with self.subTest(path=path, text=text):
                self.write(f'{i}/{path}', text)
                r = self.run_tool('kwcheck.py', 'sources', self.path(str(i)), '--rule', 'dma-direct')
                if want is None:
                    self.expect(r, 0)
                else:
                    self.expect(r, 1, want)
                    self.assertEqual(r.stderr.count('dma-direct'), 1, r.stderr)
        self.expect(self.run_tool('kwcheck.py', 'sources', ROOT, '--rule', 'dma-direct'), 0)
        # every driver of the tree is seen: without its questions the rule speaks
        # 트리의 모든 드라이버가 검사 대상이다. 확인 절차를 빼면 규칙이 문제를 보고한다.
        for name in 'pl080', 'pl330', 'dma250':
            with open(os.path.join(ROOT, 'drivers', 'dma', name + '.c'), encoding='utf-8') as f:
                text = f.read()
            for macro, count in ('ISSUE', 1), ('SLOT', 2), ('LIFE', 3):
                self.write(f't/drivers/dma/{name}.c', text.replace(f'KW_DMA_{macro}(', 'KW_DMA_OTHER('))
                r = self.run_tool('kwcheck.py', 'sources', self.path('t'), '--rule', 'dma-direct')
                self.assertEqual(r.stderr.count(f'{name}.c:'), count, r.stderr)

    def test_commands_of_an_emmc(self):
        """Who may name the door of the eMMC subsystem, and the last check in every host driver (mmc/mmc_owner.h)."""
        table = '\nconst struct kw_mmc_ops x_api = { .request = x_request, .set_ios = x_ios, .card_busy = x_busy, .hw_reset = x_reset };\n'
        ask = '    if (kw_mmc_pass(dev, 0u) != KW_OK)\n        return KW_EGUARD;\n'
        put = 'static void x_put(int v)\n{\n    kw_reg_write32(1, v);\n}\n'
        request = 'static int x_request(int n)\n{\n    if (n)\n        return 1;\n' + ask + '    x_put(n);\n    return 0;\n}\n'
        ios = 'static int x_ios(int n)\n{\n' + ask + '    return kw_reg_read32(4);\n}\n'
        reset = 'static int x_reset(int n)\n{\n' + ask + '    kw_reg_set32(8, n);\n    return 0;\n}\n'
        busy = 'static int x_busy(int n)\n{\n    return kw_reg_read32(4);\n}\n'
        probe = 'static int x_probe(int n)\n{\n    if (kw_mmc_life(dev, 0x102u) != KW_OK)\n        return KW_EGUARD;\n    kw_mmc_host_init(dev);\n    return x_on(n);\n}\n'
        resume = 'static int x_resume(int n)\n{\n    int r = kw_mmc_life(dev, 0x102u);\n\n    return r == KW_OK ? x_on(n) : r;\n}\n'
        table += 'const struct kw_driver kw_drv_x = { .probe = x_probe, .resume = x_resume, .api = &x_api };\n'
        on = 'static int x_on(int n)\n{\n    x_put(n);\n    return kw_emmc_attach(dev);\n}\n'
        good = put + request + ios + reset + busy + on + probe + resume + table
        start = r'x_%s\(\) has to ask kw_mmc_life\(\) before anything else'
        last = r'x_%s\(\) has to ask kw_mmc_pass\(\) before it touches a register'
        door, api = 'belongs to the eMMC subsystem and its host drivers', 'only the door in drivers/mmc/mmc_core.c'
        call = 'int f(void)\n{\n    return %s;\n}\n'
        for i, (path, text, want) in enumerate((
                ('drivers/mmc/x.c', good, None), ('drivers/emmc/y.c', good, None),              # by the binding, wherever it stands
                    # 위치와 관계없이 바인딩을 기준으로 한다.
                ('drivers/mmc/x.c', good.replace(request, request.replace(ask, '')), last % 'request'),
                ('drivers/mmc/x.c', good.replace(ios, ios.replace(ask, '')), last % 'ios'),
                ('drivers/mmc/x.c', good.replace(reset, reset.replace(ask, '')), last % 'reset'),
                ('drivers/mmc/x.c', good.replace(ask + '    x_put(n);\n', '    x_put(n);\n' + ask), last % 'request'),
                ('drivers/mmc/x.c', good.replace(ask + '    x_put(n);\n', '    /* kw_mmc_pass(dev, 0u) */\n    x_put(n);\n'), last % 'request'),
                ('drivers/mmc/x.c', good.replace(request, 'static int x_request(int n)\n{\n    return -15;\n}\n'), last % 'request'),
                ('drivers/mmc/x.c', good.replace('kw_mmc_life(dev, 0x102u) != KW_OK', '0'), start % 'probe'),
                ('drivers/mmc/x.c', good.replace('int r = kw_mmc_life(dev, 0x102u)', 'int r = KW_OK'), start % 'resume'),
                ('drivers/mmc/x.c', good.replace('int r = kw_mmc_life(dev, 0x102u)', 'int r = x_on(n) + kw_mmc_life(dev, 0x102u)'), start % 'resume'),
                ('drivers/mmc/x.c', good.replace('    if (kw_mmc_life', '    kw_mmc_host_init(dev);\n    if (kw_mmc_life'), start % 'probe'),
                ('drivers/mmc/x.c', good.replace('    if (kw_mmc_life', '    (void)kw_clk_enable(&c);\n    if (kw_mmc_life'), start % 'probe'),
                *((f'{where}/a.c', call % f'{name}(dev)', f'{name} {door}') for where in ('samples/a', 'subsys/shell', 'drivers/spi') for name in
                  ('kw_mmc_owner_request', 'kw_mmc_owner_set_ios', 'kw_mmc_owner_hw_reset', 'kw_mmc_pass', 'kw_mmc_life', 'kw_mmc_host_lock', 'kw_mmc_host_unlock',
                   'kw_mmc_host_init', 'kw_mmc_host_stuck', 'kw_emmc_attach', 'kw_emmc_detach')),
                ('samples/a/main.c', '#include "mmc/mmc_owner.h"\n', door), ('samples/a/main.c', '#include "kw_emmc_priv.h"\n', door),
                ('include/kw/a.h', 'int kw_mmc_host_lock(int a);\n', door),
                ('samples/a/main.c', '/* not kw_mmc_owner_request() */\n' + call % 'kw_emmc_read(dev, 0, 0, b, 1)', None),
                ('samples/a/main.c', call % '((struct kw_mmc_host *)dev->data)->caps', None),
                ('subsys/a/a.c', call % 'KW_API(dev, struct kw_mmc_ops)->request(dev, &r)', api),
                ('subsys/emmc/kw_emmc.c', call % 'KW_API(dev, struct kw_mmc_ops)->request(dev, &r)', api),
                ('subsys/emmc/kw_emmc.c', call % 'kw_mmc_owner_request(dev, &r) + kw_mmc_host_lock(dev)', None),
                ('drivers/mmc/mmc_core.c', call % 'KW_API(dev, struct kw_mmc_ops)->request(dev, &r)', None),
                ('tests/a.c', call % 'kw_mmc_owner_request() + kw_mmc_pass() + KW_API(dev, struct kw_mmc_ops)->request()', None))):
            with self.subTest(path=path, text=text):
                self.write(f'{i}/dts/bindings/mmc/y.json', '{"driver": "y", "sources": ["emmc/y.c"]}')
                self.write(f'{i}/{path}', text)
                r = self.run_tool('kwcheck.py', 'sources', self.path(str(i)), '--rule', 'emmc-commands')
                if want is None:
                    self.expect(r, 0)
                else:
                    self.expect(r, 1, want)
                    self.assertEqual(r.stderr.count('emmc-commands'), 1)
        self.expect(self.run_tool('kwcheck.py', 'sources', ROOT, '--rule', 'emmc-commands'), 0)
        # Every operation of both drivers of the tree is seen, and the calls of the subsystem and of the door that storage-guard names.
        # 트리의 두 드라이버가 제공하는 모든 연산과 storage-guard가 지정한 하위 시스템 및 진입점의 호출을 검사한다.
        for name in 'dw_mshc', 'dwcmshc':
            with open(os.path.join(ROOT, 'drivers', 'mmc', name + '.c'), encoding='utf-8') as f:
                text = f.read()
            self.write(f't/drivers/mmc/{name}.c', text.replace('kw_mmc_pass(', 'kw_mmc_other('))
            r = self.run_tool('kwcheck.py', 'sources', self.path('t'), '--rule', 'emmc-commands')
            self.assertEqual(r.stderr.count(f'{name}.c:'), 3, r.stderr)
            self.write(f't/drivers/mmc/{name}.c', text.replace('kw_mmc_life(', 'kw_mmc_other('))
            r = self.run_tool('kwcheck.py', 'sources', self.path('t'), '--rule', 'emmc-commands')
            self.assertEqual(r.stderr.count('has to ask kw_mmc_life()'), 2, r.stderr)
            os.remove(self.path(f't/drivers/mmc/{name}.c'))
        for file, old, new, said in (
                ('subsys/emmc/kw_emmc.c', 'static inline int emmc_status(', 'int around(void) { return kw_mmc_owner_request(0, 0); }\nstatic inline int emmc_status(',
                 r'around\(\) calls kw_mmc_owner_request\(\) past the check'),
                ('drivers/mmc/mmc_core.c', 'kw_guard_write(host, d->area, block, n)', 'KW_OK', r'mmc_judge\(\) has to call kw_guard_write'),
                ('drivers/mmc/mmc_core.c', 'r = mmc_judge(host, d, req, rule);', 'r = KW_OK;', r'kw_mmc_owner_request\(\) has to call mmc_judge'),
                ('drivers/mmc/mmc_core.c', '    mmc_close(d);\n', '', r'has to call mmc_close')):
            with open(os.path.join(ROOT, file), encoding='utf-8') as f:
                text = f.read()
            self.assertIn(old, text)
            self.write('u/' + file, text.replace(old, new))
            self.expect(self.run_tool('kwcheck.py', 'sources', self.path('u'), '--rule', 'storage-guard'), 1, said)
            os.remove(self.path('u/' + file))

    def test_places_of_export_lines(self):
        f, g = 'int f(int a)\n{\n    return a;\n}\n', '__attribute__((noinline)) static int g(void) { return 1; }\n'
        line = 'KW_EXPORT(kernel, f);\n'
        inside = f'the export line of f stands neither directly behind f nor in the block at the end of the file'
        same = 'f is compiled only with "if A", its export line without'
        halves = 'int f(int a)\n{\n#if A\n    if (a) {\n#else\n    {\n#endif\n    }\n    return 0;\n}\n'      # more { than }
            # 여는 중괄호가 닫는 중괄호보다 많다.
        for text, want in (
                (f + line + g, None), (f + '\n/* c */\n' + line + 'KW_EXPORT_AS(ipc, h, f);\n' + g, None),
                (f + g + line, None), (f + g + '#include "x.h"\n' + line + '/* end { */\n', None),       # the block at the end
                    # 끝에 있는 블록
                (f + g + line + 'int v;\n', inside), (line + f, inside), ('int f(int a);\n' + line + f, inside),
                (f + g + 'KW_EXPORT_HEADER(kernel, "f.h");\nKW_EXPORT_RULE(kernel, "const f");\n' + g, None),
                (f'#if A\n{f}{line}#endif\n{g}', None), (f'#if A\n{f}#endif\n#if A\n{line}#endif\n', None),
                (f'#if A\n{f}#endif\n{line}', same), (f'#if A\n{f}#endif\n#if B\n{line}#endif\n', same),
                (f'#if A\n{f}#else\n{f}#endif\n{line}', None), (f'#if A\nint x;\n#else\n{f}#endif\n{line}', 'only with "else "'),
                ('const uint8_t v[] = { 1, 2 };\nKW_EXPORT_ATTR(app, v, v, "data");\n' + g, None),
                (f'#if A\n{f}{line}#else\nKW_EXPORT_THIN(kernel, f);\n#endif\n', None),
                ('KW_EXPORT_THIN(kernel, h);\n', None), ('KW_EXPORT_THIN(kernel, h);\n' + g, 'line of h stands neither'),
                ('int f(int a)\n{\n    ' + line + '    return a;\n}\n', 'an export line inside a function'),
                (halves + line + g, None), (halves + g + line + g, inside),
                ('/* ' + line.strip() + ' */\n#define X KW_EXPORT(kernel, f);\nconst char *s = "KW_EXPORT(kernel, f);";\n' + f, None)):
            self.write('t/kernel/a.c', text)
            r = self.run_tool('kwcheck.py', 'sources', self.path('t'), '--rule', 'export-place')
            with self.subTest(text):
                self.expect(r, 1 if want else 0, want or '')
                if want:
                    self.assertRegex(r.stderr, r'kernel/a\.c:\d+: export-place: ')
                    at = next(n for n, x in enumerate(text.split('\n'), 1) if re.match(r'\s*KW_EXPORT(_THIN)?\(', x))
                    self.assertIn(f'a.c:{at}:', r.stderr)
        self.write('t/kernel/a.c', f + line)
        self.write('t/include/kw/kw_export.h', '#define KW_EXPORT(a, b) x\nKW_EXPORT(kernel, f);\n')
        for name in ('drivers/x/x.h', 'arch/arm/a.S'):
            self.write('t/' + name, '\n' + line)
        r = self.run_tool('kwcheck.py', 'sources', self.path('t'))
        self.expect(r, 1, r'arch/arm/a\.S:2: export-place: .*drivers/x/x\.h:2: export-place: an export line stands in a C source')
        self.assertEqual(r.stderr.count('export-place'), 2)

    def chain(self, files, soc=('d', 'b'), board=('e',)):
        """The tool on a chain of chips and of boards, derivative first."""
        base = {'soc/b/soc.cmake': '', 'soc/d/soc.cmake': 'set(KW_SOC_BASE b)\n', 'boards/e/board.cmake': '# set(KW_X 1)\nset(KW_SOC d)\nset(mine 1)\n',
                'soc/b/kw_soc.h': '#define KW_SOC_A 1\n#define KW_SOC_ERRATUM_X 0\n'}
        shutil.rmtree(self.path('t'), True)
        for name, text in {**base, **files}.items():
            self.write('t/' + name, text)
        args = [x for kind, folder, names in (('soc', 'soc', soc), ('board', 'boards', board)) for n in names for x in (f'--{kind}', self.path(f't/{folder}/{n}'))]
        return self.run_tool('kwcheck.py', 'chain', self.path('t'), '--soc-variables', 'KW_SOC_BASE,KW_SOC_CONFIG',
                             '--board-variables', 'KW_BOARD_BASE,KW_SOC,KW_BOARD_MEMORY', *args)

    def test_chain_uses(self):
        r = self.chain({'soc/d/kw_soc.h': '#include <b/kw_soc.h>\n', 'soc/b/clk/clk.h': '', 'soc/b/clk/pll.h': '', 'soc/d/clk/pll.h': '', 'soc/b/odd.def': '',
                        'boards/e/board.dts': '', 'boards/e/pins.h': '', 'soc/b/soc.c': '', 'soc/b/.DS_Store': b'\xff', 'soc/b/._kw_soc.h': b'\xff', 'soc/d/clk/x.h~': '',
                        'soc/d/README.md': '', 'boards/e/budgets.conf': ''})
        self.expect(r, 0)
        self.assertEqual(sorted(r.stdout.split()), ['board.dts=boards/e/board.dts', 'clk/clk.h=soc/b/clk/clk.h', 'clk/pll.h=soc/d/clk/pll.h',
                                                    'kw_soc.h=soc/d/kw_soc.h', 'odd.def=soc/b/odd.def', 'pins.h=boards/e/pins.h'])

    def test_chain_mistakes(self):
        for files, text in (
                ({'boards/e/board.cmake': '\n  SET (  KW_BOARD_MEMROY 1)\n'}, r'boards/e/board\.cmake:2: board\.cmake sets no variable KW_BOARD_MEMROY \(did you mean KW_BOARD_MEMORY'),
                ({'boards/e/board.cmake': 'set(KW_SOC_CONFIG 1)\n'}, 'board.cmake sets no variable KW_SOC_CONFIG'),
                ({'soc/b/soc.cmake': 'set(\n KW_BOARD_BASE x)\n'}, r'soc/b/soc\.cmake:2: soc\.cmake sets no variable KW_BOARD_BASE'),
                ({'soc/b/soc.c': '/* x */\n# include "kw_soc.h"\n'}, r'soc/b/soc\.c:2: write #include <kw_soc\.h>'),
                ({'soc/b/soc.c': '#include "timing.h"\n', 'soc/b/timing.h': ''}, r'write #include <timing\.h>'),
                ({'soc/b/clk/clk.c': '#include "clk.h"\n', 'soc/b/clk/clk.h': ''}, r'write #include <clk/clk\.h>'),
                ({'soc/b/a.h': '#include "clk/clk.h"\n', 'soc/b/clk/clk.h': ''}, r'soc/b/a\.h:1: write #include <clk/clk\.h>'),
                ({'soc/b/start.S': '#include "regs.inc"\n', 'soc/b/regs.inc': ''}, r'write #include <regs\.inc>'),
                ({'boards/e/board.c': '#include "pins.h"\n', 'boards/e/pins.h': ''}, r'boards/e/board\.c:1: write #include <pins\.h>'),
                ({'soc/b/soc.dtsi': '/* "clk.h" */\n#include "clk.h"\n', 'soc/b/clk.h': ''}, r'soc/b/soc\.dtsi:2: write #include <clk\.h>'),
                ({'soc/b/soc.dtsi': '#include "dt/pins.dtsi"\n', 'soc/b/dt/pins.dtsi': ''}, r'soc/b/soc\.dtsi:1: write #include <dt/pins\.dtsi>'),
                ({'boards/e/board.dts': '/include/ "parts.dtsi"\n', 'boards/e/parts.dtsi': ''}, r'boards/e/board\.dts:1: write #include <parts\.dtsi>'),
                ({'boards/e/kw_soc.h': ''}, r'boards/e/kw_soc\.h: soc/b/kw_soc\.h has the same name'),
                ({'soc/d/kw_soc.h': '#undef KW_SOC_ERRATUM_Y\n#define KW_SOC_ERRATUM_Y 1\n'}, r'soc/d/kw_soc\.h:1: the oldest chip, soc/b, does not define KW_SOC_ERRATUM_Y \(did you mean KW_SOC_ERRATUM_X'),
                ({'soc/d/kw_soc.h': '#undef KW_SOC_B\n#define KW_SOC_B 1\n'}, r'soc/d/kw_soc\.h:1: no base defines KW_SOC_B')):
            with self.subTest(text):
                r = self.chain(files)
                self.expect(r, 1, text)
                self.assertEqual(len(r.stderr.strip().split('\n')), 1, r.stderr)
                self.assertEqual(r.stdout, '')
        # an erratum that only the middle of the chain defines
        # 파생 체인의 중간에서만 정의한 칩 결함
        self.expect(self.chain({'soc/m/soc.cmake': '', 'soc/m/kw_soc.h': '#define KW_SOC_ERRATUM_Z 0\n', 'soc/d/kw_soc.h': '#undef KW_SOC_ERRATUM_Z\n'},
                               soc=('d', 'm', 'b')), 1, r'soc/d/kw_soc\.h:1: the oldest chip.*soc/m/kw_soc\.h:1: the oldest chip')

    def test_chain_accepted(self):
        self.expect(self.chain({'soc/d/kw_soc.h': '#include <b/kw_soc.h>\n#undef KW_SOC_A\n#define KW_SOC_A 2\n#undef KW_SOC_ERRATUM_X\n#define KW_SOC_ERRATUM_X 1\n'
                                                  '#define KW_SOC_NEW 1\n#undef KW_SOC_NEW\n/* KW_SOC_ERRATUM_Q "kw_soc.h" */\n',
                                'soc/b/soc.c': '#include <kw/kw.h>\n#include "kw_board.h"\n#include <kw_soc.h>\n// #include "kw_soc.h"\n',
                                'boards/e/board.dts': '#include "soc.dtsi"\n', 'soc/b/soc.dtsi': '#include "armv7-m.dtsi"\n#include <clk.h>\n', 'soc/b/clk.h': ''}), 0)


if __name__ == '__main__':
    unittest.main()
