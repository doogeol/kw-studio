import os
import re
import shutil
import unittest

from tooltest import ROOT, ToolTest

HEADER = os.path.join(ROOT, 'include', 'kw', 'kw_config.h')
SOC = 'soc x:KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK'


class Conf(ToolTest):
    def resolve(self, *layers, header=HEADER, facts='', cpu='cortex-m3', more=(), macros=()):
        self.write('flags.txt', '\n'.join(('-std=c11', '-Wundef', '-Werror', f'-I{self.path("")}', f'-I{os.path.join(ROOT, "include")}', *macros, '')))
        self.write('devicetree_facts.h', facts)
        args = [x for layer in layers for x in ('--layer', layer)]
        return self.run_tool('kwconf.py', 'resolve', '--header', header, '--set', 'app', '--cpu-kind', cpu,
                             '--facts', self.path('devicetree_facts.h'), *args, '-o', self.path('kw_autoconf.h'),
                             '--cmake', self.path('a.cmake'), '--cc', shutil.which('cc'), '--cflags-file', self.path('flags.txt'), *more)

    def test_one_spelling_of_integers(self):
        """The linker script and the assembler read the header: no suffix but for an option that is unsigned in C."""
        for given, written in (('KW_CFG_HANDLER_STACK_SIZE=1024u', 'KW_CFG_HANDLER_STACK_SIZE 1024'),
                               ('KW_CFG_IDLE_STACK_SIZE=0x200', 'KW_CFG_IDLE_STACK_SIZE 512'),
                               ('KW_CFG_IDLE_STACK_SIZE=0X200U', 'KW_CFG_IDLE_STACK_SIZE 512'),
                               ('KW_CFG_CPU_HZ=48000000', 'KW_CFG_CPU_HZ 48000000u'),
                               ('KW_CFG_CPU_HZ=0x2DC6C00u', 'KW_CFG_CPU_HZ 48000000u')):
            self.expect(self.resolve(SOC, 'board b:' + given), 0)
            self.assertIn(f'#define {written} /* board b */', self.text('kw_autoconf.h'))

    def test_uses(self):
        """The files that a set takes from a chain are part of the text: another choice compiles the set again."""
        uses = ('--uses', 'kw_soc.h=soc/x/kw_soc.h', '--uses', 'board.dts=boards/b/board.dts')
        self.expect(self.resolve(SOC, more=uses), 0)
        self.assertRegex(self.text('kw_autoconf.h'), r'^/\* Generated .*\n/\* uses kw_soc.h: soc/x/kw_soc.h \*/\n'
                                                     r'/\* uses board.dts: boards/b/board.dts \*/\n#ifndef KW_AUTOCONF_H\n')
        self.expect(self.resolve(SOC, more=('--uses', 'kw_soc.h')), 1, 'expected NAME=FILE')

    def test_identity(self):
        chip, board = ('--boot-id', 'soc x in soc/x/soc.cmake:chip=0x4B70'), ('--boot-id', 'board b in b.cmake:board=0x0012')
        lines = ['#define KW_BOOT_CHIP_ID 19312 /* soc x in soc/x/soc.cmake */', '#define KW_BOOT_BOARD_ID 18 /* board b in b.cmake */']
        for more, last in (((), '8 /* the kind of the build */'),
                           (('--cpu-accept', 'soc x in s:cortex-m0,cortex-m3,cortex-m3'), '10 /* soc x in s */')):
            self.expect(self.resolve(SOC, more=(*chip, *board, *more)), 0)
            text = self.text('kw_autoconf.h').splitlines()
            at = text.index('#define KW_CPU_KIND 0x03u /* cortex-m3 */')
            self.assertEqual(text[at + 1:at + 4], [*lines, '#define KW_BOOT_CPU_ACCEPT ' + last])
        for more in ((), chip, board, ('--cpu-accept', 'soc x:cortex-m3')):
            self.expect(self.resolve(SOC, more=more), 0)
            self.assertNotIn('KW_BOOT_', self.text('kw_autoconf.h'))
        for more, text in ((('--boot-id', 'soc x:chip=0'), r'soc x: a chip id is 1\.\.0xFFFE, not 0'),
                           (('--boot-id', 'soc x:chip=0xFFFF'), r'a chip id is 1\.\.0xFFFE, not 0xFFFF'),
                           (('--boot-id', 'board b:board=me'), r'board b: a board id is 0\.\.0xFFFF, not me'),
                           (('--boot-id', 'chip=1'), 'expected ORIGIN:chip=N'), (('--boot-id', 'b:revision=1'), 'expected ORIGIN:chip=N'),
                           (('--cpu-accept', 'soc x:cortex-m3,cortex-m9'), r'soc x: KW_BOARD_BOOT_CPU_ACCEPT: no CPU kind cortex-m9 \(did you mean cortex-m'),
                           (('--cpu-accept', 'soc x:cortex-m4'), 'does not name cortex-m3, the kind of this build')):
            with self.subTest(more):
                self.expect(self.resolve(SOC, more=more), 1, text)

    def text(self, name):
        with open(self.path(name)) as f:
            return f.read()

    def test_layers_and_origin(self):
        order = [SOC, 'board b:KW_CFG_NUM_CORES=2', 'image app:KW_CFG_NUM_CORES=3', 'cache:KW_CFG_NUM_CORES=4',
                 'image-cache:KW_CFG_NUM_CORES=5']
        for n in range(2, 6):
            self.expect(self.resolve(*order[:n]), 0)
            self.assertIn(f'#define KW_CFG_NUM_CORES {n} /* {order[n - 1].split(":")[0]} */', self.text('kw_autoconf.h'))
            self.assertIn(f'set(CFG_NUM_CORES "{n}")', self.text('a.cmake'))

    def test_pins(self):
        pin = 'pin app:KW_CFG_NUM_CORES=1,KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP'
        self.expect(self.resolve(SOC, 'cache:KW_CFG_NUM_CORES=2', pin), 0,
                    'app: KW_CFG_NUM_CORES pinned to 1, command line value 2 not applied')
        self.expect(self.resolve(SOC, 'image-cache:KW_CFG_NUM_CORES=2', pin), 1, 'pinned to 1 in app, but set on the command line to 2')
        self.expect(self.resolve(SOC, 'image app:KW_CFG_NUM_CORES=2', pin), 1, 'set by CONFIG to 2')
        self.expect(self.resolve(SOC, pin, 'pin app:KW_CFG_NUM_CORES=2'), 1, 'but pinned to 1')

    def test_values(self):
        for value, text in (('KW_CFG_NUM_CORES=64', 'must be 1..32'), ('KW_CFG_NUM_CORES=0', 'must be 1..32'),
                            ('KW_CFG_NUM_CORES=two', 'must be'), ('KW_CFG_TICKLESS=2', 'must be 0 or 1'),
                            ('KW_CFG_ATOMIC_BACKEND=FAST', 'must be KW_ATOMIC_NATIVE'), ('KW_CFG_NUM_CORE=2', 'did you mean KW_CFG_NUM_CORES'),
                            ('KW_CFG_NUM_CORES', 'not NAME=VALUE')):
            self.expect(self.resolve(SOC, 'board b:' + value), 1, text)
            self.assertFalse(os.path.exists(self.path('kw_autoconf.h')))

    def test_dependent_default_and_rules(self):
        self.expect(self.resolve('board b:KW_CFG_NUM_CORES=1'), 0)
        self.assertIn('set(CFG_ATOMIC_BACKEND "KW_ATOMIC_UP")', self.text('a.cmake'))
        self.expect(self.resolve('board b:KW_CFG_NUM_CORES=2'), 1, 'KW_CFG_ATOMIC_BACKEND: choose')
        self.expect(self.resolve(SOC, 'board b:KW_CFG_NUM_CORES=3', facts='#define KW_DT_NUM_CPUS 2\n'), 1, 'number of cpu nodes')
        self.expect(self.resolve(SOC, 'board b:KW_CFG_IDLE_STACK_SIZE=128,KW_CFG_MPU_STACK_GUARD=1'), 1, 'KW_CFG_IDLE_STACK_SIZE >= 192')

    def test_rules_of_the_architecture(self):
        m7 = ('-D__arm__=1', '-D__ARM_ARCH_7EM__=1', '-U__ARM_FP')      # a host compiler for Arm defines it, too
            # Arm용 호스트 컴파일러도 정의한다.
        m4f = (*m7, '-D__ARM_FP=4')
        one = 'KW_CFG_NUM_CORES=1,KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP'
        ipi = '#define KW_DT_IRQ_PRIO_BITS 3\n#define KW_DT_IRQ_PRIO_MIN 7\n#define KW_DT_IPI_IRQ_PRIO %d\n'
        for given, text, macros, facts in (
                ('KW_CFG_NUM_CORES=1', 'one core needs no lock between cores', (), ''),
                ('KW_CFG_NUM_CORES=5,KW_CFG_SWLOCK_WORD_FLAGS=0', 'packs the flags of at most 4 cores', (), ''),
                ('KW_CFG_SWLOCK_VARIANT=KW_SWLOCK_LITERAL', 'KW_SWLOCK_LITERAL needs KW_CFG_SWLOCK_WORD_FLAGS=0', (), ''),
                ('KW_CFG_NUM_CORES=2,KW_CFG_IRQ_CORE=2', 'KW_CFG_IRQ_CORE must be a core of this image', (), ''),
                ('KW_CFG_NUM_CORES=2,KW_CFG_KERNEL_IRQ_PRIO=0x40', 'the IPI line is more urgent', (), ipi % 1),
                ('KW_CFG_ARM_CACHE=1', 'KW_CFG_ARM_CACHE is for Cortex-M7', (), ''),
                ('KW_CFG_ARM_ICACHE=1', 'need KW_CFG_ARM_CACHE=1', m7, ''), ('KW_CFG_ARM_DCACHE=1', 'need KW_CFG_ARM_CACHE=1', m7, ''),
                ('KW_CFG_NUM_CORES=2,KW_CFG_ARM_CACHE=1,KW_CFG_ARM_DCACHE=1', 'no hardware keeps their data caches coherent', m7, ''),
                ('KW_CFG_FPU=1', 'needs a CPU kind with an FPU', m7, ''),
                ('KW_CFG_IDLE_STACK_SIZE=248', 'KW_CFG_FPU=1 needs KW_CFG_IDLE_STACK_SIZE of at least 256', m4f, ''),
                ('KW_CFG_TICK_HZ=60', 'KW_CFG_TICK_HZ must divide 1000000', (), ''), ('KW_CFG_CPU_HZ=999999', 'below 1 MHz', (), ''),
                ('KW_CFG_HANDLER_STACK_SIZE=1032', 'must be multiples of 16', ('-D__riscv=1',), '')):
            with self.subTest(given):
                self.expect(self.resolve(SOC, 'board b:' + given, macros=macros, facts=facts), 1, text)
        for given, macros, facts, defaults in (
                (one, (), '', {'KLOCK_FAIR': '0', 'ATOMIC_SELFTEST': '0', 'FPU': '0', 'ARM_DCACHE': '0', 'DMA_CACHE_LINE': '4',
                               'VECTOR_MODE': 'KW_VECTOR_VTOR'}),
                ('KW_CFG_NUM_CORES=2', (), '', {'KLOCK_FAIR': '1', 'ATOMIC_SELFTEST': '0'}),
                ('KW_CFG_NUM_CORES=2,KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE', (), '', {'KLOCK_FAIR': '1', 'ATOMIC_SELFTEST': '1'}),
                (one + ',KW_CFG_ARM_CACHE=1', m7, '', {'ARM_ICACHE': '1', 'ARM_DCACHE': '1', 'DMA_CACHE_LINE': '32'}),
                ('KW_CFG_NUM_CORES=2,KW_CFG_ARM_CACHE=1', m7, '', {'ARM_ICACHE': '1', 'ARM_DCACHE': '0', 'DMA_CACHE_LINE': '4'}),
                (one + ',KW_CFG_IDLE_STACK_SIZE=256', m4f, '', {'FPU': '1'}),
                (one, ('-D__arm__=1', '-D__ARM_ARCH_6M__=1'), '', {'VECTOR_MODE': 'KW_VECTOR_RELAY'}),
                ('KW_CFG_NUM_CORES=2,KW_CFG_KERNEL_IRQ_PRIO=0x40', (), ipi % 2, {'IRQ_CORE': '0'})):
            with self.subTest(given, macros=macros):
                self.expect(self.resolve(SOC, 'board b:' + given, macros=macros, facts=facts), 0)
                for name, value in defaults.items():
                    self.assertIn(f'set(CFG_{name} "{value}")', self.text('a.cmake'))

    def test_rules_of_the_drivers(self):
        for given, text in (
                ('KW_CFG_DRIVER_MODEL=0,KW_CFG_DRIVER_MODULES=1', 'loadable drivers need the driver model'),
                ('KW_CFG_DMA_CACHE_LINE=24', 'must be a power of two, at least 4'),
                ('KW_CFG_DMA_CACHE_LINE=32', 'every core has its own data cache'),
                ('KW_CFG_DMA_CACHE_LINE=32,KW_CFG_SIM_BUS=1', '')):
            with self.subTest(given):
                self.expect(self.resolve(SOC, 'board b:KW_CFG_NUM_CORES=2,' + given), 1 if text else 0, text)

    def test_additional_features_are_off(self):
        """An image that wants one of them says so."""
        names = ('FW', 'SHELL', 'FS', 'MODULES', 'DRIVER_MODULES',
                 'IMAGE_INFO', 'LOG_LEVEL', 'LOG_KEEP', 'LOG_SYNC', 'COUNTERS', 'MEM_STATS', 'CRASH_RECORD', 'CRASH_SAVE', 'SUPERVISE', 'RECOVERY',
                 'DIAG_SHELL', 'XFER')
        self.expect(self.resolve(SOC, 'board b:KW_CFG_NUM_CORES=2'), 0)
        for name in names:
            self.assertIn(f'set(CFG_{name} "0")', self.text('a.cmake'))
        self.expect(self.resolve(SOC, 'board b:KW_CFG_NUM_CORES=2,KW_CFG_MODULES=1'), 0)
        self.assertIn('set(CFG_DRIVER_MODULES "0")', self.text('a.cmake'))      # programs alone need no loadable drivers
            # 프로그램만 쓸 때는 로드 가능한 드라이버가 필요 없다.

    def test_rules_of_the_buses(self):
        one = 'KW_CFG_NUM_CORES=1,KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP,'
        rings, tick = 'must be 0 or a power of two', 'the tick comes from a device'
        for given, text in (
                ('KW_CFG_SERIAL_RX_RING=48', rings), ('KW_CFG_SERIAL_TX_RING=100', rings), ('KW_CFG_SERIAL_RX_RING=8192', 'must be 0..4096'),
                ('KW_CFG_RAMDISK_BYTES=8000', 'must be a multiple of 512'),
                ('KW_CFG_TICK_FROM_SYSTIMER=1,KW_CFG_DRIVER_MODEL=0', tick), ('KW_CFG_TICK_FROM_SYSTIMER=1,KW_CFG_TICKLESS=1', tick),
                *((name + '=1', 'need KW_CFG_EMMC=1') for name in ('KW_CFG_MMC_DMA', 'KW_CFG_EMMC_CACHE', 'KW_CFG_EMMC_ERASE', 'KW_CFG_EMMC_RELIABLE',
                                                                   'KW_CFG_EMMC_SLEEP', 'KW_CFG_EMMC_POWER_OFF_NOTIFY')),
                *(('KW_CFG_EMMC=1,%s=1' % name, 'need KW_CFG_STORAGE=1') for name in ('KW_CFG_EMMC_CACHE', 'KW_CFG_EMMC_POWER_OFF_NOTIFY')),
                ('KW_CFG_DMA_CHANNELS=33', 'must be 1..32'), ('KW_CFG_DMA_TIMEOUT_US=79', 'must be 80..100000'),
                ('KW_CFG_SERIAL_RX_RING=1,KW_CFG_SERIAL_TX_RING=4096,KW_CFG_TICK_FROM_SYSTIMER=1', ''),
                ('KW_CFG_EMMC=1,KW_CFG_MMC_DMA=1,KW_CFG_EMMC_CACHE=1,KW_CFG_EMMC_POWER_OFF_NOTIFY=1,KW_CFG_STORAGE=1', ''),
                # the options of a board reach its firmware without devices, too
                # 장치 없는 펌웨어에도 보드 옵션이 전달된다.
                ('KW_CFG_DRIVER_MODEL=0,KW_CFG_SERIAL_RX_RING=64,KW_CFG_I2C_TARGET=1,KW_CFG_WDT_SERVICE=1,KW_CFG_STORAGE=1,KW_CFG_EMMC=1', '')):
            with self.subTest(given):
                self.expect(self.resolve(SOC, 'board b:' + one + given), 1 if text else 0, text)
        self.expect(self.resolve(SOC, 'board b:KW_CFG_NUM_CORES=2,KW_CFG_TICK_FROM_SYSTIMER=1'), 1, tick)

    def test_rules_of_the_systems(self):
        """Every option alone, with exactly what the rules demand for it, and what is missing without that."""
        info, record = 'KW_CFG_IMAGE_INFO=1', 'KW_CFG_IMAGE_INFO=1,KW_CFG_CRASH_RECORD=1'
        shell, modules = 'KW_CFG_SHELL=1,KW_CFG_MODULES=1', 'KW_CFG_MODULES=1,KW_CFG_WORKQ=1'
        recovery = record + ',KW_CFG_RECOVERY=1'
        files = ',KW_CFG_FS=1,KW_CFG_SYS_WORKQ_STACK_SIZE='
        for given, text in (
                (info, ''), ('KW_CFG_COUNTERS=1', ''), ('KW_CFG_MEM_STATS=1', ''), ('KW_CFG_SUPERVISE=1', ''),
                ('KW_CFG_LOG_RING=384', 'KW_CFG_LOG_RING must be a power of two'), ('KW_CFG_LOG_RING=64', r'must be 128\.\.4096'),
                ('KW_CFG_LOG_LEVEL=2', 'the texts are found by the build id'), ('KW_CFG_LOG_LEVEL=2,KW_CFG_LOG_TEXT=1', ''),
                ('KW_CFG_LOG_LEVEL=5', r'must be 0\.\.4'), (info + ',KW_CFG_LOG_LEVEL=4', ''),
                ('KW_CFG_LOG_KEEP=1', 'a kept log belongs to one image'), (info + ',KW_CFG_LOG_KEEP=1', ''),
                ('KW_CFG_LOG_DICT_BASE=0xFFE80000', 'must be a multiple of 1 MiB'), ('KW_CFG_LOG_DICT_BASE=0', r'must be 0x100000\.\.0xfff00000'),
                ('KW_CFG_CRASH_RECORD=1', 'names its image by the build id'), (record, ''), ('KW_CFG_CRASH_SIZE=254', 'must be a multiple of 4'),
                (record + ',KW_CFG_CRASH_SAVE=1', 'KW_CFG_STORAGE=1'), ('KW_CFG_CRASH_SAVE=1,KW_CFG_STORAGE=1', 'KW_CFG_CRASH_RECORD=1'),
                (record + ',KW_CFG_CRASH_SAVE=1,KW_CFG_STORAGE=1', ''),
                (info + ',KW_CFG_RECOVERY=1', 'counts the abnormal starts'), (recovery, ''),
                ('KW_CFG_RECOVERY_HALT_AFTER=3', 'must be larger than KW_CFG_RECOVERY_SAFE_AFTER'),
                (recovery + ',KW_CFG_MODULES=1,KW_CFG_WORKQ=0', 'the system work queue unloads a module'),
                (recovery + ',' + modules + ',KW_CFG_SYS_WORKQ_STACK_SIZE=512', 'of at least 1024'),
                (recovery + ',' + modules + ',KW_CFG_SYS_WORKQ_STACK_SIZE=1024', ''),
                (recovery + ',' + modules + files + '2296', 'of at least 2304'), (recovery + ',' + modules + files + '2304', ''),
                (recovery + files + '512', ''),                              # without modules nothing is unloaded there
                    # 모듈이 없으면 그곳에서 언로드되는 것도 없다.
                ('KW_CFG_SUPERVISE=1,KW_CFG_WDT_SERVICE=1', 'would both feed the watchdog'),
                ('KW_CFG_TRIG=1,KW_CFG_TRIG_STATS=1,KW_CFG_TRIG_HORIZON=65535', ''), ('KW_CFG_TRIG_HORIZON=0', r'must be 1\.\.65535'),
                ('KW_CFG_TRIG=1,KW_CFG_TRIG_SOFT=1', 'needs a spare interrupt line'), ('KW_CFG_TRIG_SOFT=2', r'must be 0\.\.1'),
                ('KW_CFG_XFER=1', 'they need KW_CFG_SHELL=1'), (info + ',KW_CFG_DIAG_SHELL=1', 'they need KW_CFG_SHELL=1'),
                (shell + ',KW_CFG_XFER=1', ''), (shell + ',KW_CFG_DIAG_SHELL=1', 'the command version prints it'),
                (shell + ',KW_CFG_DIAG_SHELL=1,' + info, '')):
            with self.subTest(given):
                self.expect(self.resolve(SOC, 'board b:KW_CFG_NUM_CORES=2,' + given), 1 if text else 0, text)

    def test_address(self):
        """An option whose range is written in hex: the linker script reads it, and it does not fit into a signed number."""
        self.expect(self.resolve(SOC, 'board b:KW_CFG_LOG_DICT_BASE=2146435072u'), 0)
        self.assertIn('#define KW_CFG_LOG_DICT_BASE 0x7ff00000 /* board b */', self.text('kw_autoconf.h'))
        self.expect(self.resolve(SOC), 0)
        self.assertIn(f'set(CFG_LOG_DICT_BASE "{0xFFF00000}")', self.text('a.cmake'))
        for default, text in (('0x80000000', ''), ('0x80000000u', 'write an address in hex, without a suffix'), ('4096', 'write an address in hex')):
            header = self.table('/* @kwopt KW_CFG_A int 0x1000..0xFFFFF000\n * Help. */\n#ifndef KW_CFG_A\n#define KW_CFG_A ' + default + '\n#endif')
            self.expect(self.run_tool('kwconf.py', 'vars', '--header', header, '-o', self.path('o')), 1 if text else 0, text)

    def test_cpu_kind(self):
        """The number of the row of cpu_kind.h, not of any other row."""
        with open(os.path.join(ROOT, 'include', 'kw', 'cpu_kind.h')) as f:
            rows = re.findall(r'^#define KW_CPU_KIND_\w+\s+(\S+)\s+/\* (\S+) ', f.read(), re.M)
        self.assertGreater(len(rows), 5)
        self.assertEqual(len({number for number, _ in rows}), len(rows))
        for number, kind in rows:
            self.expect(self.resolve(SOC, cpu=kind), 0)
            self.assertIn(f'#define KW_CPU_KIND {number} /* {kind} */', self.text('kw_autoconf.h'))
        self.expect(self.resolve(SOC, cpu='cortex-m33'), 1, 'cortex-m33: not in kw/cpu_kind.h')

    def test_default_outside_its_range(self):
        """A default is an expression of the compiler: what it comes to is checked like a given value."""
        block = '/* @kwopt %s\n * Help. */\n#ifndef KW_CFG_A\n%s\n#endif\n'
        for kind, default, value in (('KW_CFG_A int 0..9', '#define KW_CFG_A 12', '12'), ('KW_CFG_A bool', '#define KW_CFG_A 2', '2'),
                                     ('KW_CFG_A enum FAST,SMALL', '#define KW_CFG_A OTHER', 'OTHER')):
            with self.subTest(kind):
                self.expect(self.resolve(header=self.table(block % (kind, default))), 1, f'KW_CFG_A={value} \\(default\\): must be')
                self.assertFalse(os.path.exists(self.path('kw_autoconf.h')))

    def test_generated_document_is_current(self):
        self.expect(self.run_tool('kwconf.py', 'doc', '--header', HEADER, '-o', self.path('o.md')), 0)
        with open(os.path.join(ROOT, 'doc', 'OPTIONS.md'), encoding='utf-8') as f:
            self.assertEqual(f.read(), self.text('o.md'), 'doc/OPTIONS.md is out of date: build the target doc-options')

    def test_option_without_code_says_so(self):
        """An option that no source looks at is accepted and changes nothing: its help must say NO EFFECT YET, and stop saying
        it when the code is there. The linker script and the profiles only prepare for an option. The options of the image
        header are read by name in cmake/kw_image.cmake. A macro that kw_config.h makes of an option stands for it."""
        used, words, tops = set(), set(), ('arch', 'cmake', 'drivers', 'include', 'kernel', 'lib', 'soc', 'subsys')
        for folder, _, names in (step for top in tops for step in os.walk(os.path.join(ROOT, top))):
            for name in names:
                if name not in ('kw_config.h', 'image.ld.in', 'linker.h') and os.path.basename(folder) != 'profile':
                    with open(os.path.join(folder, name), encoding='utf-8', errors='replace') as f:
                        text = f.read()
                    used.update(re.findall(r'KW_CFG_\w+', text))
                    words.update(re.findall(r'\bKW_\w+', text))
                    if name == 'kw_image.cmake':
                        used.update('KW_CFG_BOOT_' + n for n in re.search(r'foreach\(name (VERSION [A-Z0-9_ ]*)\)', text).group(1).split())
        with open(HEADER, encoding='utf-8') as f:
            header = f.read()
        for name, value in re.findall(r'(?m)^#define (KW_(?!CFG_)\w+)[ \t]+(.*KW_CFG_.*)$', header):
            if name in words:
                used.update(re.findall(r'KW_CFG_\w+', value))
        table = re.findall(r'(?s)/\* @kwopt (KW_CFG_\w+) (.*?)\*/', header)
        self.assertGreater(len(table), 100)
        # Sources may be stand-ins, and then the help says it: those of component diag, and those of the triggers.
        # diag 구성 요소와 트리거의 소스는 대역일 수 있다. 이 경우 도움말에 표시한다.
        def stand_ins(folder, start=''):
            return [n for n in os.listdir(os.path.join(ROOT, folder)) if n.startswith(start) and n.endswith(('.c', '.h')) and
                    'STAND-IN' in open(os.path.join(ROOT, folder, n), encoding='utf-8').read()]
        for sources, trig in (stand_ins('subsys/diag'), False), (stand_ins('include/kw', 'kw_trig'), True):
            said = [option for option, text in table if 'STAND-IN' in text and option.startswith('KW_CFG_TRIG_') == trig]
            self.assertEqual(bool(sources), bool(said), (sources, said))
        for option, text in table:
            waits = 'NO EFFECT YET' in text
            self.assertEqual(waits, option not in used, f'{option}: "NO EFFECT YET" in its help, and used by a source')
            for header in re.findall(r'\(kw/[\w/]+[.]h\)', text):
                self.assertTrue(waits or os.path.exists(os.path.join(ROOT, 'include', header[1:-1])), f'{option}: {header}')

    def test_not_rewritten(self):
        self.expect(self.resolve(SOC), 0)
        before = os.stat(self.path('kw_autoconf.h')).st_mtime_ns
        self.expect(self.resolve(SOC), 0)
        self.assertEqual(before, os.stat(self.path('kw_autoconf.h')).st_mtime_ns)

    def table(self, block):
        os.makedirs(self.path('kw'), exist_ok=True)
        shutil.copy(os.path.join(ROOT, 'include', 'kw', 'cpu_kind.h'), self.path('kw/cpu_kind.h'))
        return self.write('kw/kw_config.h', '#ifndef H\n#define H\n' + block + '\n#endif\n')

    def test_malformed_table(self):
        good = '/* @kwopt KW_CFG_A int 0..9\n * Help. */\n#ifndef KW_CFG_A\n#define KW_CFG_A 1\n#endif'
        for block, text in ((good.replace('int 0..9', 'str'), ':3: malformed option'), (good.replace('0..9', '9..0'), 'bad range'),
                            (good + '\n' + good, 'declared twice'), (good.replace('#ifndef KW_CFG_A', '#if 1'), 'must follow the comment'),
                            (good.replace('#define KW_CFG_A 1', '#define KW_CFG_B 1'), 'default block holds'),
                            (good.replace('#define KW_CFG_A 1\n', ''), 'defines nothing'),
                            (good.replace('KW_CFG_A 1', 'KW_CFG_A 1u'), ':3: KW_CFG_A: default 1u'),
                            (good.replace('0..9', '0..4000000000'), ':3: KW_CFG_A: default 1:')):
            self.expect(self.run_tool('kwconf.py', 'vars', '--header', self.table(block), '-o', self.path('o')), 1, text)

    def test_vars_doc_check(self):
        self.expect(self.run_tool('kwconf.py', 'vars', '--header', HEADER, '-o', self.path('o.cmake')), 0)
        self.expect(self.run_tool('kwconf.py', 'doc', '--header', HEADER, '-o', self.path('o.md')), 0)
        n = self.text('o.cmake').count(' CACHE STRING ')
        self.assertEqual(n, self.text('o.md').count('| `KW_CFG_'))
        self.assertGreater(n, 30)
        self.expect(self.run_tool('kwconf.py', 'check', '--header', HEADER, 'KW_CFG_NUM_CORES'), 0)
        self.expect(self.run_tool('kwconf.py', 'check', '--header', HEADER, 'KW_CFG_TICKLES'), 1, 'did you mean KW_CFG_TICKLESS')


if __name__ == '__main__':
    unittest.main()
