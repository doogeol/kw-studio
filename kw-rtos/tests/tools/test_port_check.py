#!/usr/bin/env python3
"""The porting contract: scripts/kwport.py, kwcheck.py port and port-probe, and kw port report and doc.

The port that the rules look at is synthetic: a base board and a derivative with a chip each, and the files that a build of
the derivative leaves. Every case breaks one thing in it. test_port_boards.py runs the check on the boards of the tree."""
import glob
import json
import os
import re
import shutil
import unittest

from elfbuild import build
from tooltest import ROOT, SCRIPTS, ToolTest

import kwcheck
import kwport
from kwcli import mline, port, run
from kwcli.mline import Text
from kwtree import kw

CODE, DATA = 0x10000000, 0x20000000
FACTS = {'ROM_BASE': 0, 'ROM_SIZE': 0x4000, 'CODE_RAM_BASE': CODE, 'CODE_RAM_SIZE': 0x20000, 'DATA_RAM_BASE': DATA,
         'DATA_RAM_SIZE': 0x8000, 'LOADER_RAM_SIZE': 0x4000, 'NUM_CPUS': 2, 'IRQ_LINES': 32, 'NUM_IRQS': 4, 'NUM_HW_IRQS': 0,
         'IRQ_PRIO_LEVELS': 8, 'IPI_REG_BASE': 0x4000b000, 'IPI_REG_SIZE': 0x1000, 'IPI_IRQ': 31, 'IPI_IRQ_PRIO': 3}
OPTIONS = {'NUM_CORES': 2, 'BOOT': 1, 'DRIVER_MODEL': 1, 'HANDLER_STACK_SIZE': 512, 'IDLE_STACK_SIZE': 128, 'CRASH_RECORD': 1,
           'CRASH_SIZE': 256, 'LOG_KEEP': 0, 'VECTOR_MODE': 'KW_VECTOR_VTOR', 'ATOMIC_BACKEND': 'KW_ATOMIC_SWLOCK'}
TOP = DATA + 0x8000 - 4096
ERRATUM = '#define KW_SOC_ERRATUM_X 0 /* revisions: r1 */\n'
UART = {'name': 'uart0', 'irqs': [[3, 2]], 'needs': ['clkc'], 'reg': [[0x40001000, 0x1000]]}
CLOCK = {'name': 'clkc', 'irqs': [], 'needs': [], 'reg': [[0x40000000, 0x100]]}


class Port(ToolTest):
    """boards base (chip old) and mine (derived from base, chip new, derived from old)."""

    def setUp(self):
        super().setUp()
        self.files = {
            'boards/base/board.cmake': 'set(KW_SOC old)\nset(KW_CPU_DEFAULT cortex-m3)\nset(KW_BOARD_CONFIG KW_CFG_NUM_CORES=2)\n'
                                       'set(KW_BOARD_BOOT_BOARD_ID 0x11)\n',
            'boards/base/board.dts': '#include "soc.dtsi"\n',
            'boards/base/budgets.conf': 'image:* load=100000 ram=60000\nold_image ram=20000\n',
            'boards/mine/board.cmake': 'set(KW_BOARD_BASE base)\nset(KW_SOC new)\nset(KW_BOARD_BOOT_BOARD_ID 0x12)\n',
            'boards/mine/budgets.conf': 'image:* ram=30000\n',
            'soc/old/soc.cmake': 'set(KW_BOARD_BOOT_CHIP_ID 0x4B70)\n', 'soc/old/kw_soc.h': ERRATUM,
            'soc/old/soc.dtsi': '/ { };\n',
            'soc/new/soc.cmake': 'set(KW_SOC_BASE old)\n',
            'soc/new/kw_soc.h': '#include <old/kw_soc.h>\n#undef KW_SOC_ERRATUM_X\n' + ERRATUM.replace(' 0 ', ' 1 '),
            'soc/new/soc.dtsi': '#include <old/soc.dtsi>\n&uart0 { kw,erratum-slow; }; /* kw,erratum-in-a-comment */\n',
            'dts/bindings/uart.json': '{"properties": {"kw,erratum-slow": {}}}'}
        self.facts, self.options = dict(FACTS), dict(OPTIONS)
        self.dt = {'placeholder': False, 'memory': {'rom': [0, 0x4000], 'code_ram': [CODE, 0x20000], 'data_ram': [DATA, 0x8000]},
                   'devices': [json.loads(json.dumps(d)) for d in (CLOCK, UART)], 'hardware': [{'name': 'ipi', 'irqs': [[31, 3]]}],
                   'origin': {'/cpus': {}, '/chosen': dict.fromkeys(('kw,rom', 'kw,code-ram', 'kw,data-ram', 'kw,irq-lines',
                                                                    'kw,loader-ram-size', 'stdout-path'), 'x:1')}}
        self.autoconf = {'KW_CPU_KIND': '0x03u', 'KW_BOOT_CHIP_ID': '19312', 'KW_BOOT_BOARD_ID': '18', 'KW_BOOT_CPU_ACCEPT': '8'}
        self.size = {'sizes': {'load': 9000, 'ram': 3000}, 'room': {'load': 0x1c000, 'ram': 0x7fc0}}
        self.vectors = [DATA + 0x400, CODE + 0x101]
        self.code, self.load = CODE, 0x400
        self.sections = {'.kw_boot_share': (DATA, 64), '.kw_hstack': (DATA + 64, 1024), '.bss': (DATA + 0x440, 0x100),
                         '.kw_noinit': (DATA + 0x540, 8), '.kw_crash': (TOP - 256, 256)}
        self.symbols = {'__kw_data_free_end': TOP - 256, kwport.VALUE + 'stack_align': 8, kwport.HAS + 'soc.core_id_from_msp': 1}
        self.todo, self.names, self.leave_out, self.log = [], ['port_conf'], set(), ''
        items, _ = kwport.load_contract()
        self.functions = {i['name'] for i in items.values() if i.get('kind') == 'function'}

    def tree(self):
        for name in ('include/kw/kw_config.h', 'cmake/kw_cpu.cmake'):
            os.makedirs(os.path.dirname(self.path(name)), exist_ok=True)
            shutil.copy(os.path.join(ROOT, name), self.path(name))
        for name, text in self.files.items():
            self.write(name, text)
        text = b''.join(v.to_bytes(4, 'little') for v in self.vectors).ljust(self.load, b'\0')
        sections = [('.text', 1, 6, self.code, self.code, text)]
        sections += [(n, 8, 3, at, at, size) for n, (at, size) in self.sections.items() if size]
        if self.todo:
            sections.append(('.kw_todo', 1, 0, 0, 0, b''.join(t.encode() + b'\0' for t in self.todo)))
        symbols = [('__kw_image_start', self.code, 0, 0x10, '.text')]
        symbols += [(n, v, 0, 0x10, '.text') for n, v in self.symbols.items()]
        symbols += [(n, self.code + 0x100, 4, 0x12, '.text') for n in sorted(self.functions)]
        out = {'kw_autoconf.cmake': ''.join(f'set(CFG_{n} "{v}")\n' for n, v in self.options.items()),
               'kw_autoconf.h': ''.join(f'#define {n} {v} /* x */\n' for n, v in self.autoconf.items()),
               'gen/devicetree_facts.h': ''.join(f'#define KW_DT_{n} {v}\n' for n, v in self.facts.items()),
               'gen/devicetree_generated.h': '', 'gen/devicetree_generated.json': json.dumps(self.dt),
               'size.json': json.dumps(self.size), 'lint.txt': '', 'port_conf.elf': build(sections, symbols)}
        for name, text in out.items():
            if name not in self.leave_out:
                self.write('build/mine/images/port_conf/' + name, text)
        for name in self.names:
            self.write(f'build/mine/images/{name}/objects.txt', '')

    def check(self, *args, board='mine'):
        """({id: status}, {id: detail}) of kwcheck.py port, and its exit status in self.status."""
        self.tree()
        self.write('log', self.log)
        out = self.path('port-check.json')
        self.status = self.run_in_process(kwcheck, 'port', self.dir.name, '--board', board, '--tree', self.path('build/mine'),
                                          '--log', self.path('log'), '-o', out, *args)
        with open(out, encoding='utf-8') as f:
            self.result = json.load(f)
        return ({r['id']: r['status'] for r in self.result['results']}, {r['id']: r['detail'] for r in self.result['results']})


# rule: what breaks it. Every other rule gives the same result as for the port that is not broken.
# 각 규칙을 깨뜨리는 조건이다. 다른 모든 규칙은 정상 포트와 같은 결과를 낸다.
def _device(p, **more):
    p.dt['devices'][1].update(more)


CASES = {
    'files.alone': lambda p: p.files.update({'soc/new/soc.dtsi': '#include <old/soc.dtsi>\n#include "../../../secret/pins.dtsi"\n'}),
    'dt.placeholder': lambda p: p.dt.update(placeholder=True),
    'mem.overlap': lambda p: _device(p, reg=[[0x400000f0, 0x1000]]),
    'mem.loader': lambda p: setattr(p, 'load', 0x1c004),
    'mem.share': lambda p: p.sections.update({'.kw_boot_share': (DATA, 56), '.kw_hstack': (DATA + 56, 1032)}),
    'mem.retain': lambda p: p.sections.update({'.kw_crash': (TOP - 248, 256)}),
    'irq.range': lambda p: _device(p, irqs=[[32, 2]]),
    'stack.size': lambda p: p.options.update(IDLE_STACK_SIZE=132),
    'vector.entry': lambda p: setattr(p, 'vectors', [DATA + 0x400, CODE + 0x100]),
    'budget.lines': lambda p: p.leave_out.add('size.json'),
    'budget.ram': lambda p: p.size['sizes'].update(ram=0x7fc1),
    'isa.lint': lambda p: p.leave_out.add('lint.txt'),
    'identity.set': lambda p: p.autoconf.update(KW_BOOT_CPU_ACCEPT='4'),
    'identity.unique': lambda p: p.files.update({'boards/foreign/board.cmake': 'set(KW_SOC old)\nset(KW_CPU_DEFAULT cortex-m3)\n'
                                                                              'set(KW_BOARD_BOOT_BOARD_ID 0x12)\n'}),
    'options.known': lambda p: p.files.update({'soc/new/soc.cmake': 'set(KW_SOC_BASE old)\nset(KW_SOC_CONFIG KW_CFG_NUM_CORE=1)\n'}),
    'derive.dangling': lambda p: _device(p, needs=['clkc', 'dma0']),
    'derive.budget': lambda p: p.files.pop('boards/mine/budgets.conf'),
    'derive.erratum': lambda p: p.files.update({'soc/old/kw_soc.h': ''}),
    'derive.identity': lambda p: p.files.update({'boards/mine/board.cmake': 'set(KW_BOARD_BASE base)\nset(KW_SOC new)\n'}),
    'todo.list': lambda p: p.todo.append('write the clock hook'),
}
ALSO = {'derive.identity': {'identity.unique'}, 'budget.lines': {'budget.ram'}}     # both rules look at the same thing
    # 두 규칙이 같은 대상을 본다.


class Rules(Port):
    def test_good_port(self):
        status, detail = self.check()
        self.assertEqual({i for i, s in status.items() if s in (kwport.MISSING, kwport.PLACEHOLDER)}, set(), detail)
        self.assertEqual(self.status, 0)
        for name in CASES:
            self.assertEqual(status['rule.' + name], kwport.DONE, detail['rule.' + name])
        self.assertEqual((self.result['chain'], self.result['soc_chain'], self.result['identity']), (['base', 'mine'], ['old', 'new'], [0x4B70, 0x12]))
        self.assertIn('smp.run', self.result['tests'])
        # Without port_fixture.dtsi and port_fixture.h: what the board lacks for an item is no reason why it would not apply.
        # port_fixture.dtsi와 port_fixture.h가 없는 경우다. 보드에 항목 실행에 필요한 것이 빠졌다고 해서 적용 대상에서 제외되지는
        # 않는다.
        self.assertLessEqual({'irq.mask', 'irq.nest', 'irq.enable'}, set(self.result['tests']))
        self.assertNotIn('serial.loopback', self.result['tests'])
        self.facts['CLASS_SERIAL'] = 1
        self.check()
        self.assertIn('serial.loopback', self.result['tests'])

    def test_every_rule_has_a_case_and_a_function(self):
        items, _ = kwport.load_contract()
        rules = {i['name'] for i in items.values() if i.get('kind') == 'rule'}
        self.assertEqual(rules, set(CASES))
        self.assertEqual({r.replace('.', '_') for r in rules}, set(kwport.RULES))

    def test_only_the_broken_rule(self):
        good, _ = self.check()
        for name, spoil in CASES.items():
            with self.subTest(name):
                self.dir.cleanup()
                self.setUp()
                spoil(self)
                status, detail = self.check()
                id = 'rule.' + name
                self.assertEqual(status[id], kwport.PLACEHOLDER if name in ('dt.placeholder', 'todo.list') else kwport.MISSING, detail[id])
                self.assertTrue(detail[id])
                self.assertEqual(self.status, 0 if status[id] == kwport.PLACEHOLDER else 1)
                for other in CASES:
                    if other != name and other not in ALSO.get(name, ()):
                        self.assertEqual(status['rule.' + other], good['rule.' + other], f'{other}: {detail["rule." + other]}')

    def test_strict(self):
        CASES['dt.placeholder'](self)
        self.check('--strict')
        self.assertEqual(self.status, 1)

    def broken(self, id, text, **more):
        status, detail = self.check(**more)
        self.assertEqual(status[id], kwport.MISSING, detail[id])
        self.assertRegex(detail[id], text)

    def test_more_ways_to_break_a_rule(self):
        for id, text, spoil in (
                ('rule.irq.range', 'belongs to clkc and to uart0', lambda: self.dt['devices'][0].update(irqs=[[3, 1]])),
                ('rule.irq.range', 'priority 8: the chip has 32 lines and 8 priorities', lambda: _device(self, irqs=[[3, 8]])),
                ('rule.irq.range', 'less urgent', lambda: _device(self, irqs=[[3, 4]])),
                ('rule.vector.entry', 'no stack', lambda: setattr(self, 'vectors', [DATA + 0x404, CODE + 0x101])),
                ('rule.vector.entry', 'no multiple of 256', lambda: setattr(self, 'code', CODE + 128)),
                ('rule.mem.retain', 'overlaps', lambda: self.sections.update({'.bss': (TOP - 300, 100)})),
                ('rule.mem.retain', 'free_end', lambda: self.symbols.update(__kw_data_free_end=TOP)),
                ('rule.mem.retain', r'\.kw_noinit ends at', lambda: [
                    self.options.update(CRASH_RECORD=0, LOG_KEEP=1), self.sections.pop('.kw_crash'), self.sections.update({'.kw_noinit': (TOP - 4, 8)})]),
                ('rule.options.known', r'base.board\.cmake: no option KW_CFG_NUM_CORE\b', lambda: self.files.update(
                    {'boards/base/board.cmake': self.files['boards/base/board.cmake'].replace('KW_CFG_NUM_CORES', 'KW_CFG_NUM_CORE')})),
                ('rule.options.known', r'old.soc\.cmake: no option KW_CFG_NUM_CORE\b', lambda: self.files.update(
                    {'soc/old/soc.cmake': self.files['soc/old/soc.cmake'] + 'set(KW_SOC_CONFIG KW_CFG_NUM_CORE=2)\n'})),
                ('rule.derive.erratum', 'no base defines KW_SOC_ERRATUM_Y', lambda: self.files.update(
                    {'soc/new/kw_soc.h': self.files['soc/new/kw_soc.h'] + ERRATUM.replace('_X', '_Y')})),
                ('rule.derive.erratum', 'does not say', lambda: self.files.update({'soc/old/kw_soc.h': '#define KW_SOC_ERRATUM_X 0\n'})),
                ('rule.derive.erratum', 'no binding knows kw,erratum-slow', lambda: self.files.update({'dts/bindings/uart.json': '{}'})),
                ('rule.derive.budget', 'old_image ram=40000', lambda: self.files.update(
                    {'boards/base/budgets.conf': 'image:* load=100000 ram=30000\nold_image ram=40000\n'})),
                ('rule.mem.overlap', 'ipi', lambda: _device(self, reg=[[0x4000b800, 0x100]])),
                ('arch.idle', 'does not define', lambda: self.functions.discard('kw_arch_idle')),
                ('soc.core_number', 'one of', lambda: self.symbols.pop(kwport.HAS + 'soc.core_id_from_msp')),
                ('board.console', 'stdout-path', lambda: self.dt['origin']['/chosen'].pop('stdout-path')),
                ('soc.file.soc_dtsi', 'no soc.dtsi', lambda: [self.files.pop(f'soc/{s}/soc.dtsi') for s in ('old', 'new')])):
            with self.subTest(f'{id} {text}'):
                self.dir.cleanup()
                self.setUp()
                spoil()
                self.broken(id, text)

    def test_identity(self):
        """Board id 0 alone passes; beside a second board of the chip, or in the base of a derivative, it does not."""
        def ids(mine, base='0x11'):
            self.dir.cleanup()
            self.setUp()
            self.files['boards/mine/board.cmake'] = re.sub('0x12', mine, self.files['boards/mine/board.cmake'])
            self.files['boards/base/board.cmake'] = re.sub('0x11', base, self.files['boards/base/board.cmake'])
        ids('0', '0x11')
        self.files['soc/new/soc.cmake'] += 'set(KW_BOARD_BOOT_CHIP_ID 0x4B71)\n'
        status, detail = self.check()
        self.assertEqual((status['rule.identity.unique'], status['rule.derive.identity']), (kwport.DONE,) * 2, detail)
        for mine, base in (('0', '0x11'), ('0x12', '0')):
            ids(mine, base)
            status, detail = self.check()
            self.assertEqual((status['rule.identity.unique'], status['rule.derive.identity']), (kwport.MISSING,) * 2, detail)

    def test_same_identity(self):
        """A new silicon revision on an unchanged board; the declaration needs one chain of boards and one of chips."""
        self.files['boards/mine/board.cmake'] = 'set(KW_BOARD_BASE base)\nset(KW_SOC new)\nset(KW_BOARD_SAME_IDENTITY base)\n'
        status, detail = self.check()
        self.assertEqual((status['rule.identity.unique'], status['rule.derive.identity']), (kwport.DONE,) * 2, detail)
        self.assertEqual(detail['rule.derive.identity'], 'identity shared with base')
        self.files['soc/other/soc.cmake'] = 'set(KW_BOARD_BOOT_CHIP_ID 0x4B70)\n'
        self.files['boards/mine/board.cmake'] = self.files['boards/mine/board.cmake'].replace('KW_SOC new', 'KW_SOC other')
        self.broken('rule.derive.identity', 'the numbers of base')

    def test_stub_is_a_placeholder(self):
        self.todo += ['soc.early_init', 'soc.ipi_send', 'soc.no_such_item']  # a function, a macro that is called, nothing
            # 함수, 호출하는 매크로, 아무것도 없는 경우
        status, detail = self.check()
        self.assertEqual([status[i] for i in ('soc.early_init', 'soc.ipi_send', 'rule.todo.list')], [kwport.PLACEHOLDER] * 3)
        self.assertEqual(detail['rule.todo.list'], 'soc.no_such_item')

    def test_console_of_the_images_only(self):
        """The overlay that tests/port adds is no console of the board."""
        self.dt['origin']['/chosen']['stdout-path'] = 'soc/old/console.overlay.dts:9'
        status, detail = self.check()
        self.assertEqual(status['board.console'], kwport.SKIP)
        self.assertRegex(detail['board.console'], 'only in the conformance images, .*console.overlay.dts:9')


class FailedBuild(Port):
    """What the output of the compiler says about a port that lacks something."""

    def failed(self, log, *configured):
        self.dir.cleanup()
        self.setUp()
        self.log = log
        self.leave_out |= {'size.json', 'port_conf.elf', *configured}
        self.write('build/mine/images/port_conf/probe.map', 'probe.c:7 arch.irq_save\nprobe.c:8 arch.idle\nprobe.c:12 soc.ipi_ack\nprobe_asm.S:3 soc.core_id_asm\n')
        status, detail = self.check()
        self.assertEqual(self.status, 1)
        return {i: detail[i] for i, s in status.items() if s == kwport.MISSING}, status

    def test_lines_and_names(self):
        found, status = self.failed(
            '/x/images/port_conf/probe.c:9:5: error: implicit declaration of function\n'
            '/x/images/port_conf/probe.c:12:5: error: something\n/x/probe.c:7:1: note: here\n'
            '/x/images/port_conf/probe_asm.S:3: Error: attempt to purge non-existing macro `kw_soc_core_id_asm\'\n'
            'ld: kw_kernel.c:9: undefined reference to `kw_arch_time_us\'\nld: x.c:9: undefined reference to `memcpy\'\n')
        self.assertEqual(set(found), {'arch.idle', 'soc.ipi_ack', 'soc.core_id_asm', 'arch.time_us'}, found)
        self.assertEqual(status['arch.irq_save'], kwport.SKIP)              # not judged
            # 판정하지 않는다.

    def test_a_gate_refused_the_image(self):
        """The image of an earlier build is not judged, one that a gate refuses is."""
        for log, want in (('kwsize: error: budget\n', kwport.DONE), ('x.c:9: error: expected expression\n', kwport.SKIP)):
            self.dir.cleanup()
            self.setUp()
            self.log = log
            self.leave_out = {'size.json'}
            status, _ = self.check()
            self.assertEqual((status['arch.idle'], self.status), (want, 1))

    def test_nothing_known(self):
        found, _ = self.failed('x.c:9: error: expected expression\n')
        self.assertEqual(found, {'build': 'x.c:9: error: expected expression'})

    def test_configure_failed(self):
        found, status = self.failed("CMake Error at cmake/kw_dts.cmake:9 (message):\n  board.dts:4: '/x' refers to '/y', "
                                    'which has status = "disabled"\n\n', 'kw_autoconf.cmake')
        self.assertEqual(set(found), {'rule.derive.dangling'})
        self.assertEqual(status['rule.mem.overlap'], kwport.SKIP)


class Contract(ToolTest):
    def setUp(self):
        super().setUp()
        self.items, self.tests = kwport.load_contract()

    def test_every_name_of_the_headers(self):
        """The kernel, the chips and the start code ask a port for nothing that the table does not name."""
        no_item = {'kw_arch_cpu', 'KW_ARCH_H', 'KW_ARCH_CPU_H', 'KW_ARCH_ARM_SYSREG_H', 'KW_ARCH_RISCV_CSR_H',      # files
            # 파일 목록
                   'KW_ARCH_NUM_IRQS', 'KW_ARCH_SHARED_DATA',               # made by kw/kw_arch.h and kw/linker.h
                       # kw/kw_arch.h와 kw/linker.h에서 만든다.
                   'kw_arch_park', 'kw_arch_hstack',                        # between the files of one architecture
                       # 같은 아키텍처의 파일 사이
                   'KW_SOC_HAS_', 'kw_soc_asm', 'kw_soc'}
        names = {i.get('name') for i in self.items.values()}
        paths = glob.glob(os.path.join(ROOT, 'include', 'kw', '**', '*.h'), recursive=True) + \
            glob.glob(os.path.join(ROOT, 'arch', 'common', '*.[ch]'))
        found = {}
        for path in paths:
            with open(path, encoding='utf-8') as f:
                for name in re.findall(r'\b(?:kw_(?:arch|soc|board)_\w+|KW_ARCH_\w+|KW_SOC_(?:HAS|CORE_ID)_\w+)', f.read()):
                    found.setdefault(name, path)
        self.assertGreater(len(found), 60)
        self.assertEqual({n: p for n, p in found.items() if n not in names | no_item}, {})
        # and the hooks that one architecture alone describes
        # 한 아키텍처에서만 설명하는 훅도 포함한다.
        for arch in ('arm', 'riscv'):
            with open(os.path.join(ROOT, 'arch', arch, 'include', 'kw_arch_cpu.h'), encoding='utf-8') as f:
                hooks = re.findall(r'^ \*   (K?k?[Ww]_(?:soc|SOC)_\w+)', f.read(), re.M)
            self.assertTrue(hooks)
            self.assertEqual({h for h in hooks if h not in names and not h.startswith('KW_SOC_ERRATUM')}, set())

    def test_continuous_cycle_counter(self):
        """Only periodic Arm SysTick images may opt into the sleep-safe cycle count."""
        item = self.items['soc.continuous_cyccnt']
        self.assertIn(item['id'], kwport.may_be_absent(self.items))
        self.assertEqual(item['name'], 'KW_SOC_CONTINUOUS_CYCCNT')
        facts = {'arch': 'arm', 'KW_CFG_ARM_SYSTICK': '1', 'KW_CFG_TICK_FROM_SYSTIMER': '0', 'KW_CFG_TICKLESS': '0'}
        self.assertTrue(kwport.holds(item['when'], facts))
        for key, value in [('arch', 'riscv'), ('KW_CFG_ARM_SYSTICK', '0'), ('KW_CFG_TICK_FROM_SYSTIMER', '1'), ('KW_CFG_TICKLESS', '1')]:
            self.assertFalse(kwport.holds(item['when'], {**facts, key: value}), key)

    def test_names_exist(self):
        """And the table names nothing that no header knows, no option and no devicetree name that there is not."""
        text = ''
        for top in ('include', 'arch', 'soc'):
            for path in glob.glob(os.path.join(ROOT, top, '**', '*'), recursive=True):
                if path.endswith(('.h', '.inc')):
                    with open(path, encoding='utf-8') as f:
                        text += f.read()
        options = set(re.findall(r'@kwopt (KW_CFG_\w+)', text))
        generator = ''
        for path in glob.glob(os.path.join(SCRIPTS, 'kwdt', '*.py')):
            with open(path, encoding='utf-8') as f:
                generator += f.read()
        with open(os.path.join(ROOT, 'cmake', 'kw_chain.cmake'), encoding='utf-8') as f:
            variables = f.read()
        for i in self.items.values():
            if i.get('kind') in kwport.COMPILED:
                self.assertRegex(text, rf'\b{i["name"]}\b')
                path = i['header']
                self.assertTrue(path.startswith('kw_soc') or os.path.exists(os.path.join(ROOT, 'include', path)), path)
            if i.get('kind') == 'set':
                self.assertIn(i['name'], variables)
            if i.get('kind') == 'dt':
                last = i['name'].rsplit('/', 1)[-1]
                self.assertIn(re.sub(r'KW_DT_(SLOT)\d_START|KW_DT_IPI_IRQ', lambda m: 'KW_DT_SLOT' if m[1] else "'ipi'", last), generator)
        for row in (*self.items.values(), *self.tests.values()):
            for term in row['when']:
                name = kwport.TERM.match(term).group(2)
                if name.startswith('KW_DT_'):
                    self.assertIn('KW_DT_CLASS_' if name.startswith('KW_DT_CLASS_') else name, generator)
                elif '.' in name:
                    self.assertIn(name, {i.get('name') for i in self.items.values() if i.get('kind') == 'file'})
                elif name != 'arch':
                    self.assertIn(name, options)

    def test_conformance_items(self):
        """The rows of tests/port and the second list of the table are the same, with the same levels. Before there are
        rows, only the image is there."""
        rows = {}
        for path in glob.glob(os.path.join(ROOT, 'tests', 'port', '**', '*.c'), recursive=True):
            with open(path, encoding='utf-8') as f:
                rows.update((name, int(level)) for level, name in re.findall(r'\bPORT_TEST\(\s*(\d)\s*,\s*"([^"]+)"', f.read()))
        if rows:
            have = {i for i in self.tests if self.tests[i]['level'] < 4 or any(self.tests[r]['level'] == 4 for r in rows if r in self.tests)}
            self.assertEqual(rows, {n: self.tests[n]['level'] for n in have})

    def test_mistakes_in_the_table(self):
        with open(kwport.CONTRACT, encoding='utf-8') as f:
            table = json.load(f)
        for spoil, text in ((lambda t: t['items'][0].update(colour='red'), 'unknown keys'), (lambda t: t['items'][0].pop('doc'), 'missing keys'),
                            (lambda t: t['items'].append(t['items'][0]), 'exists twice'), (lambda t: t['items'][0].update(level=5), 'level'),
                            (lambda t: t['items'][0].update(tests=['x.y']), 'no test x.y'), (lambda t: t['items'][0].update(when=['A<3']), 'no condition'),
                            (lambda t: t['items'][0].pop('decl'), 'needs decl'), (lambda t: t.update(format=2), 'format 1')):
            copy = json.loads(json.dumps(table))
            spoil(copy)
            with self.assertRaisesRegex(kwport.PortError, text):
                kwport.load_contract(self.write('c.json', json.dumps(copy)))

    def test_conditions(self):
        facts = {'A': '1', 'B': '0', 'N': '4', 'E': 'KW_X', 'H': '0x4u', 'arch': 'arm', 'a.dtsi': '1'}
        for terms, want in (('A', 1), ('!A', 0), ('B', 0), ('!B', 1), ('C', 0), ('!C', 1), ('N>3', 1), ('N>4', 0), ('E=KW_X', 1), ('E=KW_Y', 0),
                            ('N=4', 1), ('H=4', 1), ('arch=arm A', 1), ('arch=arm B', 0), ('a.dtsi', 1), ('b.dtsi', 0), ('', 1)):
            self.assertEqual(kwport.holds(terms.split(), facts), bool(want), terms)

    def test_document(self):
        """doc/porting/CONTRACT.md is the table of today and names every item."""
        with open(os.path.join(ROOT, 'doc', 'porting', 'CONTRACT.md'), encoding='utf-8') as f:
            text = f.read()
        self.assertEqual(text, port.contract_md(), 'write it anew: kw port doc')
        for i in (*self.items, *self.tests):
            self.assertIn(f'| `{i}` |', text)


class Report(ToolTest):
    """kw port report: a tree of evidence for boards of this tree."""

    def setUp(self):
        super().setUp()
        self.items, self.tests = kwport.load_contract()
        self.ctx = run.Context(ROOT)
        self.boards = kwport.ports(self.ctx)

    def log(self, board, *, rows=None, end=True, spoil=None, name=None, identity=None, skip=(), before=(), known=True):
        """A console log. rows: {item: (result, code)} in place of a pass of every item of the levels 1 to 3. before:
        lines (item, result, code) of an earlier start. known: with the line that names the image."""
        rows = rows or {n: ('pass', 0) for n, t in self.tests.items() if t['level'] < 4}
        rows.update(skip)
        chip, number = identity or self.boards[board].identity()
        data = mline.build('V', 0x100, 1, 0x1234, 0x5678, 0, 2, chip << 16 | number, 3, 1000) if known else b''
        data += b'hello\n'
        data += mline.build('T', 'board', 2, Text(name or board))
        for item, result, code in before:
            data += mline.build('T', self.tests[item]['level'], result, code, Text(item))
        for item, (result, code) in rows.items():
            line = mline.build('T', self.tests.get(item, {'level': 1})['level'], result, code, Text(item))
            data += line.replace(b'pass', b'fail', 1) if item == spoil else line
        return data + (mline.build('T', 'end', 3, len(rows), 0, 0) if end else b'')

    def level(self, board, data, check=None):
        path = self.write('port_conf.log', data)
        parsed = port.Run(path)
        check = check or {'counts': {'MISSING': 0}, 'results': [], 'tests': [n for n in self.tests if n not in ('ctx.fpu', 'tick.tickless')]}
        return parsed, port.level_of(check, [] if parsed.problem else [parsed], (self.items, self.tests))

    def test_levels(self):
        _, (level, failed, skipped, why) = self.level('ref_m3', self.log('ref_m3'))
        self.assertEqual((level, failed, skipped), (3, [], []))
        self.assertIn('did not run', why)
        _, (level, failed, *_) = self.level('ref_m3', self.log('ref_m3', skip={'smp.ipi': ('fail', 0x4d)}))
        self.assertEqual((level, failed), (2, ['smp.ipi']))
        # hardware that is absent, an operator that is needed, an option that is off and that the board does not need
        # 없는 하드웨어, 작업자가 필요한 경우, 꺼져 있고 보드에도 필요 없는 옵션
        for item, code, want in (('boot.info', 2, 3), ('console.out', 3, 3), ('ctx.fpu', 1, 3), ('irq.mask', 4, 1), ('tick.rate', 1, 1), ('tick.rate', 9, 1)):
            _, (level, _, skipped, _) = self.level('ref_m3', self.log('ref_m3', skip={item: ('skip', code)}))
            self.assertEqual((level, skipped), (want, [item]), item)

    def test_a_missing_fixture_stops_the_level(self):
        """A board with a device of every class says nothing of what the items may use: skip code 4."""
        facts = {'KW_CFG_DRIVER_MODEL': '1', 'KW_CFG_NUM_CORES': '2', 'KW_CFG_BOOT': '1', 'arch': 'arm'}
        facts.update((term.split('>')[0], '1') for t in self.tests.values() for term in t['when'] if term.startswith('KW_DT_CLASS_'))
        check = {'counts': {'MISSING': 0}, 'results': [], 'tests': [n for n, t in self.tests.items() if kwport.holds(t['when'], facts)]}
        items = ['irq.mask', 'irq.nest', 'irq.enable', 'serial.loopback', 'i2c.probe', 'i2c.read', 'spi.nor_id', 'flash.rw', 'block.rw', 'mmc.cid',
                 'mmc.rw', 'spmi.read', 'wdt.reset']
        good = {n: ('pass', 0) for n in self.tests}
        self.assertEqual(self.level('ref_m3', self.log('ref_m3', rows=dict(good)), check)[1][0], 4)
        for item in items:
            level, *_, why = self.level('ref_m3', self.log('ref_m3', rows={**good, item: ('skip', 4)}), check)[1]
            self.assertEqual((level, why), (self.tests[item]['level'] - 1, f'{item} skipped: no fixture, but it applies'))
            self.assertEqual(self.level('ref_m3', self.log('ref_m3', rows={**good, item: ('skip', 2)}), check)[1][0], 4)

    def test_the_worst_result_counts(self):
        """Lines of an earlier start in the same log, better or worse than the last ones."""
        for first, last, want in ((('fail', 9), ('pass', 0), ('fail', 9)), (('pass', 0), ('fail', 9), ('fail', 9)), (('skip', 4), ('pass', 0), ('skip', 4)),
                                  (('skip', 4), ('skip', 2), ('skip', 4)), (('skip', 1), ('fail', 9), ('fail', 9)), (('pass', 0), ('pass', 0), ('pass', 0))):
            parsed, (level, failed, *_) = self.level('ref_m3', self.log('ref_m3', before=[('tick.rate', *first)], skip={'tick.rate': last}))
            self.assertEqual(parsed.rows['tick.rate'], want)
            self.assertEqual((level, failed), (3 if want[0] == 'pass' else 1, ['tick.rate'] if want[0] == 'fail' else []))

    def test_unknown_items_stop_the_level(self):
        """Also one that has passed. Its line says the level; test_command sees one of level 1."""
        self.tests['smp.fly'] = {'level': 3}                                # for log()
            # log()에 사용한다.
        data = self.log('ref_m3', skip={'smp.fly': ('pass', 0)})
        del self.tests['smp.fly']
        level, *_, why = self.level('ref_m3', data)[1]
        self.assertEqual((level, why), (2, 'the contract does not know smp.fly'))

    def test_by_hand(self):
        """What somebody has to measure stands in a column of its own."""
        _, rows = self.report(self.log('ref_m3', skip={'time.clock': ('skip', 3), 'boot.info': ('skip', 2)}))
        cells = [c.strip() for c in rows['ref_m3'].split('|')]
        heads = [c.strip() for c in rows['Board'].split('|')]
        self.assertEqual((cells[heads.index('By hand')], cells[heads.index('Skipped')]), ('time.clock', 'boot.info'))

    def test_logs_that_do_not_count(self):
        one, two = self.log('ref_m3', known=False), self.log('ref_m3')
        self.assertIn('nothing says which image', port.Run(self.write('a.log', one)).problem)
        self.assertEqual(port.Run(self.write('a.log', two + two)).problem, '')
        other = two.replace(two.split(b'\n')[0] + b'\n', mline.build('V', 0x100, 1, 0x9999, 0x5678, 0, 2, 0x4B700001, 3, 1000))
        self.assertIn('several images', port.Run(self.write('a.log', two + other)).problem)
        r, rows = self.report(one)
        self.assertEqual(r.returncode, 1)
        self.assertIn('nothing says which image', r.stderr)

    def test_log_in_the_folder_of_another_board(self):
        root = self.path('root')
        for board in ('ref_m0', 'ref_m3'):
            self.write(f'root/doc/porting/evidence/{board}/port_conf.log', self.log('ref_m3', skip={'smp.tick': ('fail', 3)}))
        r = kw('--root', root, 'port', 'report', '-o', self.path('STATUS.md'))
        self.assertEqual(r.returncode, 1)
        self.assertIn('it is a log of ref_m3, not of ref_m0', r.stderr)
        self.assertEqual(r.stderr.count('it is a log of'), 1)

    def test_nothing_without_the_static_check(self):
        check = {'counts': {'MISSING': 1}, 'results': [{'id': 'arch.idle', 'status': 'MISSING'}], 'tests': []}
        self.assertEqual(self.level('ref_m3', self.log('ref_m3'), check)[1][0], None)

    def test_damaged_and_cut(self):
        parsed, (level, *_, why) = self.level('ref_m3', self.log('ref_m3', spoil='boot.data'))
        self.assertEqual((parsed.damaged, level), (1, 0))
        self.assertIn('boot.data did not run', why)
        self.assertIn('did not come to its end', self.level('ref_m3', self.log('ref_m3', end=False))[0].problem)

    def report(self, *logs):
        paths = [self.write(f'log{i}', data) for i, data in enumerate(logs)]
        r = kw('port', 'report', *paths, '-o', self.path('STATUS.md'))
        self.assertNotIn('Traceback', r.stderr)
        with open(self.path('STATUS.md'), encoding='utf-8') as f:
            return r, {line.split('|')[1].strip(): line for line in f if line.startswith('| ')}

    def test_command(self):
        r, rows = self.report(self.log('ref_m3', skip={'smp.tick': ('fail', 3)}))
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn('smp.tick', rows['ref_m3'])
        self.assertIn('0000123400005678', rows['ref_m3'])
        self.assertNotIn('smp.tick', rows['ref_m3_s'])
        self.assertNotIn('sim', rows)
        self.assertIn(' ref_m3 | kwref_arm_s <- kwref_arm | cortex-m3 ', rows['ref_m3_s'])
        # the log of the base is none of the derivative, whatever it says
        # 기반 보드의 로그는 어떤 내용이든 파생 보드의 로그로 쓸 수 없다.
        r, rows = self.report(self.log('ref_m3', name='ref_m3_s', skip={'smp.tick': ('fail', 3)}))
        self.assertEqual(r.returncode, 1)
        self.assertIn('its image is for chip', r.stderr)
        self.assertNotIn('smp.tick', rows['ref_m3_s'])
        r, _ = self.report(self.log('ref_m3', skip={'smp.fly': ('pass', 0)}), self.log('ref_m3', spoil='boot.bss'), b'nothing\n')
        self.assertEqual(r.returncode, 1)
        for text in ('does not know smp.fly', '1 damaged lines', r'no line $KT,board'):
            self.assertIn(text, r.stderr)

    def test_document(self):
        with open(os.path.join(ROOT, 'doc', 'porting', 'STATUS.md'), encoding='utf-8') as f:
            self.assertEqual(f.read(), port.status_md(self.ctx)[0], 'write it anew: kw port report')


if __name__ == '__main__':
    unittest.main()
