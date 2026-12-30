"""Compile checks of the headers for drivers, of drivers/core/kw_drv_wait.c and kw_dma_map.c, and of the worked example of
doc/drivers.md: for every CPU kind of cmake/kw_cpu.cmake and for the host. What must not compile is tried, too.

RISC-V: only the front end of a clang looks at the code; without one these cases are skipped."""
import json
import os
import re
import shutil
import subprocess
import sys
import unittest

from tooltest import ROOT, SCRIPTS, ToolTest

sys.path.insert(0, os.path.join(ROOT, 'tests', 'drivers'))
import docblocks                                                                                        # noqa: E402

GCC = shutil.which('arm-none-eabi-gcc')
CLANG = shutil.which('clang')
STUB = os.path.join(ROOT, 'tests', 'drivers', 'example', 'stub')
WARN = '-std=c11 -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wundef'.split()
HEADERS = ('kw/device.h', 'kw/partition.h', 'kw/drv_arch.h', 'kw/reg.h', 'kw/drv_os.h', 'kw/dma_map.h', 'kw/spinor.h',
           'kw/dt-bindings/spi_nor.h', 'kw/storage.h')


def read(*path):
    with open(os.path.join(ROOT, *path), encoding='utf-8') as f:
        return f.read()


def cpu_kinds():
    """{kind: (arch, flags, KW_CPU_KIND_*)} from the only table of CPU flags."""
    numbers = {kind: name for name, kind in
               re.findall(r'^#define (KW_CPU_KIND_\w+)\s+0x\w+\s+/\* (\S+) ', read('include/kw/cpu_kind.h'), re.M)}
    rows = re.findall(r'^  kw_cpu_row\((\S+)\s+ARCH (\S+)[^)]*?\bFLAGS ([^)]*?)(?:\s+ATTRS|\s+MACROS|\))',
                      re.sub('#.*', '', read('cmake/kw_cpu.cmake')), re.M)
    return {kind: (arch, flags.split(), numbers[kind]) for kind, arch, flags in rows}


KINDS = cpu_kinds()
ARM = [kind for kind, row in KINDS.items() if row[0] == 'arm']
DCACHE = ['-DKW_CFG_ARM_CACHE=1', '-DKW_CFG_ARM_DCACHE=1']


def cores(n):
    return [f'-DKW_CFG_NUM_CORES={n}', *(['-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK'] if n > 1 else [])]


class Compile(ToolTest):
    def compile(self, kind, source, *flags):
        """Compiles a file (a path) or a text for a CPU kind."""
        arch, cpu, number = KINDS[kind]
        if os.path.isabs(source) or '\n' not in source:
            path = os.path.join(ROOT, source)
        else:
            path = self.write('t.c', source)
        output = [] if arch == 'riscv' else ['-c', '-o', self.path('t.o')]
        include = [os.path.join(ROOT, 'include'), os.path.join(ROOT, 'arch', arch, 'include')]
        if kind != 'host':
            include.append(os.path.join(ROOT, 'lib', 'libc', 'include'))
        if arch == 'arm':
            self.need(GCC, 'arm-none-eabi-gcc')
            cc = [GCC, '-Os', '-ffreestanding', '-ffunction-sections']
            include += [os.path.join(ROOT, d) for d in ('soc/kwref_arm', 'boards/ref_m3')]     # until the port is split
                # 포트를 분리할 때까지
        elif arch == 'riscv':
            self.need(CLANG, 'clang')
            cc = [CLANG, '--target=riscv32-unknown-elf', '-ffreestanding', '-fsyntax-only']
            include.append(os.path.join(ROOT, 'soc', 'kwref_rv32'))
        else:
            cc = [os.environ.get('CC', 'cc'), '-O1', '-DKW_CFG_SIM_BUS=1']
            include.append(os.path.join(ROOT, 'soc', 'sim'))
        if not any(f.startswith('-DKW_CFG_NUM_CORES') for f in flags):
            flags = (*cores(1), *flags)
        return subprocess.run([*cc, *cpu, *WARN, f'-DKW_CPU_KIND={number}', '-include', 'kw/kw_config.h', *flags,
                               *(f'-I{d}' for d in include), f'-I{STUB}', path, *output],
                              capture_output=True, text=True, timeout=60)

    def need(self, tool, name):
        if not tool:
            self.skipTest(f'no {name}')

    def accepted(self, kind, source, *flags):
        """Returns the object, which the next call overwrites."""
        r = self.compile(kind, source, *flags)
        if KINDS[kind][0] == 'riscv' and 'unknown target triple' in r.stderr:
            self.skipTest('this clang knows no RISC-V')
        self.assertEqual(r.returncode, 0, f'{kind} {flags}\n{r.stderr[:2000]}')
        return self.path('t.o')

    def rejected(self, kind, source, why, *flags):
        r = self.compile(kind, source, *flags)
        self.assertNotEqual(r.returncode, 0, f'{kind} {flags}: compiles')
        self.assertRegex(r.stderr, why)

    def functions(self, obj):
        """{function: [instruction...]} of an object."""
        text = subprocess.run(['arm-none-eabi-objdump', '-d', '--no-show-raw-insn', obj], capture_output=True, text=True,
                              check=True).stdout
        found = {}
        for block in re.split(r'\n\n', text):
            m = re.match(r'\w+ <(\w+)>:\n(.*)', block, re.S)
            if m:
                found[m[1]] = [' '.join(line.split('\t')[1:]).split(';')[0].strip() for line in m[2].splitlines()]
        return found

    def sizes(self, obj):
        # Keep compiler-generated variants such as ref_change.constprop.0 in the byte count.
        # ref_change.constprop.0처럼 컴파일러가 만든 함수도 크기에 포함한다.
        text = subprocess.run(['arm-none-eabi-nm', '-S', obj], capture_output=True, text=True, check=True).stdout
        return {m[1]: int(m[0], 16) for m in re.findall(r'^\w+ (\w+) [tT] (\S+)$', text, re.M)}


class Headers(Compile):
    def test_alone_and_together(self):
        """Every header compiles alone and in front of and behind the headers of kernel and port."""
        after = ''.join(f'#include "{h}"\n' for h in (*HEADERS, 'kw/kw.h', 'kw/kw_arch.h', 'kw/kw_atomic.h'))
        before = ''.join(f'#include "{h}"\n' for h in ('kw/kw_arch.h', 'kw/kw_atomic.h', 'kw/kw.h', *reversed(HEADERS)))
        for kind in KINDS:
            with self.subTest(kind=kind):
                for model in (1, 0):
                    for text in (after, before):
                        self.accepted(kind, text, f'-DKW_CFG_DRIVER_MODEL={model}')
                self.accepted(kind, after, *cores(4), '-DKW_CFG_DRIVER_DEBUG=1')
                self.accepted(kind, after, '-DKW_MODULE_BUILD')
        for header in HEADERS:
            self.accepted('host', f'#include "{header}"\n')
            self.accepted('cortex-m0', f'#include "{header}"\n')

    def test_class_headers(self):
        """Every header of include/kw/drivers/, alone and all together, as a driver, a consumer and a module read it."""
        names = [f'kw/drivers/{f}' for f in sorted(os.listdir(os.path.join(ROOT, 'include', 'kw', 'drivers'))) if f.endswith('.h')]
        self.expect(self.run_tool('kwdtgen.py', 'bindings', '-b', os.path.join(ROOT, 'dts', 'bindings'), '-o', self.path('gen')), 0)
        generated = f'-I{self.path("gen")}'                         # kw/class.h
            # kw/class.h 헤더
        together = ''.join(f'#include "{h}"\n' for h in (*names, 'kw/kw.h'))
        backwards = ''.join(f'#include "{h}"\n' for h in ('kw/kw.h', *reversed(names)))
        for kind in KINDS:
            with self.subTest(kind=kind):
                for text in (together, backwards):
                    self.accepted(kind, text, generated)
                self.accepted(kind, together, generated, *cores(4), '-DKW_CFG_DRIVER_DEBUG=1')
                self.accepted(kind, together, generated, '-DKW_MODULE_BUILD')
        for name in names:
            for kind in ('host', 'cortex-m0'):
                with self.subTest(header=name, kind=kind):
                    self.accepted(kind, f'#include "{name}"\n', generated)

    def test_emmc(self):
        """kw/emmc.h with the class header of the hosts: alone, with every option, as a module reads it; the sizes that both state."""
        self.expect(self.run_tool('kwdtgen.py', 'bindings', '-b', os.path.join(ROOT, 'dts', 'bindings'), '-o', self.path('gen')), 0)
        generated = f'-I{self.path("gen")}'
        on = ('-DKW_CFG_EMMC=1', '-DKW_CFG_STORAGE=1')
        options = [f'-DKW_CFG_{name}=1' for name in ('MMC_DMA', 'EMMC_CACHE', 'EMMC_ERASE', 'EMMC_RELIABLE', 'EMMC_SLEEP',
                                                     'EMMC_POWER_OFF_NOTIFY')]
        same = ('#include <kw/emmc.h>\n_Static_assert(sizeof(struct kw_mmc_ios) == 8 && sizeof(struct kw_emmc_card) == 64, "size");\n'
                '_Static_assert(sizeof(struct kw_emmc_info) == 36, "size");\n')
        target = same + ('_Static_assert(sizeof(struct kw_mmc_req) == 32, "size");\n'
                         '_Static_assert(sizeof(struct kw_mmc_host) == 88 + sizeof(kw_mutex_t), "size");\n')
        for kind in KINDS:
            with self.subTest(kind=kind):
                text = same if kind == 'host' else target
                each = [(option,) for option in options] if kind in ('host', 'cortex-m0') else []      # no #if asks for the CPU
                    # CPU를 확인하는 #if가 없다.
                for flags in ((), options, *each):
                    self.accepted(kind, text, generated, *on, *flags)
                    self.accepted(kind, text, generated, *on, *flags, '-DKW_MODULE_BUILD')
                self.accepted(kind, text, generated, *on, *options, *cores(4), '-DKW_CFG_MODULES=1', '-DKW_CFG_DRIVER_MODULES=1')
        # Nobody but the subsystem sends a command: no public header has a function that does, for a module or for built-in code.
        # 하위 시스템만 명령을 보낸다. 모듈용이나 내장 코드용 공개 헤더 어디에도 명령을 보내는 함수가 없다.
        head = '#include <kw/emmc.h>\nint t(const struct kw_device *d);\nint t(const struct kw_device *d) '
        gone = [f'kw_mmc_{op}(d{more})' for op, more in (('request', ', 0'), ('set_ios', ', 0'), ('hw_reset', ''), ('card_busy', ''))]
        for call in (*gone, 'kw_mmc_owner_request(d, 0)', 'kw_mmc_owner_set_ios(d, 0)', 'kw_mmc_owner_hw_reset(d)', 'kw_mmc_pass(d, 0)',
                     'kw_mmc_host_lock(d)', 'kw_emmc_attach(d)', 'kw_emmc_detach(d, 0)', 'kw_emmc_cmd(d, 0, 0, 0, 0)'):
            for flags in ((), ('-DKW_MODULE_BUILD',)):
                with self.subTest(call=call, flags=flags):
                    self.rejected('cortex-m3', head + '{ return %s; }\n' % call, call.split('(')[0], generated, *on, *flags)
        door = '#include "mmc/mmc_owner.h"\n'
        drivers = f'-I{os.path.join(ROOT, "drivers")}'
        self.rejected('cortex-m3', door, 'mmc_owner.h', generated, *on)                                 # not in include/
            # include/ 안에 없다.
        self.rejected('cortex-m3', door, 'a loadable module has no way', generated, *on, drivers, '-DKW_MODULE_BUILD')
        self.accepted('cortex-m3', door, generated, *on, drivers)
        self.rejected('cortex-m3', door + 'int t(const struct kw_device *d);\nint t(const struct kw_device *d) { kw_mmc_host_lock(d); return 0; }\n',
                      'unused', generated, *on, drivers)                                                # the result of the lock must be used
                          # 잠금의 반환값을 반드시 사용해야 한다.
        for call in ('kw_emmc_read(d, 0, 0, b, 1)', 'kw_emmc_write(d, 0, 0, b, 1)', 'kw_emmc_write_reliable(d, 0, 0, b, 1)', 'kw_emmc_sync(d)',
                     'kw_emmc_erase(d, 0, 0, 1, KW_EMMC_ERASE_TRIM)', 'kw_emmc_get_info(d, &n)', 'kw_emmc_get_ext_csd(d, b)',
                     'kw_emmc_get_status(d, &st)', 'kw_emmc_quiesce(d)', 'kw_emmc_restart(d)'):
            for flags in ((), ('-DKW_MODULE_BUILD',)):
                self.accepted('cortex-m3', head + '{ static unsigned char b[512]; struct kw_emmc_info n; uint32_t st; '
                              '(void)b; (void)&n; (void)&st; return %s; }\n' % call, generated, *on, *options, *flags)

    def test_storage_geometry(self):
        for kind in KINDS:
            self.accepted(kind, '#include <kw/drivers/storage.h>\n_Static_assert(sizeof(struct kw_storage_geometry) == 16, "size");\n'
                                '_Static_assert((KW_STORAGE_F_READ_ONLY & KW_STORAGE_F_AND_WRITE) == 0, "flags");\n')

    def test_flash_interfaces(self):
        """Sizes that a program compiles in; and the flash behind callbacks, which a firmware without the driver model uses, too."""
        self.expect(self.run_tool('kwdtgen.py', 'bindings', '-b', os.path.join(ROOT, 'dts', 'bindings'), '-o', self.path('gen')), 0)
        for kind in KINDS:
            with self.subTest(kind=kind):
                if kind != 'host':
                    self.accepted(kind, '#include <kw/drivers/flash.h>\n_Static_assert(sizeof(struct kw_flash_info) == 24 && sizeof(struct kw_flash_prot) == 20 '
                                        '&& sizeof(struct kw_flash_cmd) == 16 && sizeof(struct kw_spi_mem_op) == 16 && sizeof(struct kw_spi_config) == 8 '
                                        '&& sizeof(struct kw_spi_buf) == 12, "size");\n', f'-I{self.path("gen")}')
                    self.accepted(kind, '#include <kw/spinor.h>\n_Static_assert(sizeof(kw_spinor_t) == 68, "size");\n', '-DKW_CFG_DRIVER_MODEL=0')
                for model in (1, 0):
                    self.accepted(kind, 'drivers/flash/spinor_cb.c', f'-DKW_CFG_DRIVER_MODEL={model}')

    def test_core_sources(self):
        for kind in KINDS:
            with self.subTest(kind=kind):
                for n in (1, 2, 4):
                    self.accepted(kind, 'drivers/core/kw_drv_wait.c', *cores(n))
                self.accepted(kind, 'drivers/core/kw_drv_wait.c', '-DKW_CFG_DRIVER_MODEL=0')
                self.accepted(kind, 'drivers/core/kw_dma_map.c')
        for kind in ARM:
            if kind.startswith('cortex-m7'):
                self.accepted(kind, 'drivers/core/kw_dma_map.c', *DCACHE)

    def test_layout(self):
        """The sizes that the documents promise for a 32-bit target."""
        text = ''.join(f'_Static_assert(sizeof({t}) == {n}, "{t}");\n' for t, n in (
            ('struct kw_clk_ref', 8), ('struct kw_res', 12), ('struct kw_driver', 24),
            ('struct kw_devstate', 4), ('struct kw_device', 20), ('struct kw_devname', 8), ('struct kw_unbound', 12),
            ('struct kw_partition', 12), ('struct kw_drv_wait', 8)))
        text = '#include <kw/drv_os.h>\n#include <kw/partition.h>\n' + text
        # the table and the handler are the first members: a class call and the dispatch load them without an offset
        # 테이블과 핸들러는 각각 첫 멤버다. 클래스 호출과 디스패치에서 오프셋 없이 읽는다.
        text += ('_Static_assert(offsetof(struct kw_device, api) == 0 && offsetof(struct kw_driver, isr) == 0, "first members");\n'
                 '_Static_assert(sizeof(kw_api_none) == 4 * KW_API_NONE_OPS, "");\n')
        for kind in KINDS:
            if kind != 'host':
                with self.subTest(kind=kind):
                    self.accepted(kind, text)

    # A class of two operations as kw/drivers/<class>.h writes it, and a user of it.
    # kw/drivers/<class>.h 형식으로 작성한 연산 두 개짜리 클래스와 그 사용자다.
    CLASS = '''#include <kw/device.h>
#include <kw/linker.h>
struct kw_x_ops {
    int (*first)(const struct kw_device *dev);
    int (*go)(const struct kw_device *dev, uint32_t n);
};
KW_THIN int kw_x_go(const struct kw_device *dev, uint32_t n);
#ifndef KW_MODULE_BUILD
KW_THIN int kw_x_go(const struct kw_device *dev, uint32_t n) { return KW_API(dev, struct kw_x_ops)->go(dev, n); }
#endif
int user(const struct kw_device *dev, uint32_t n);
int user(const struct kw_device *dev, uint32_t n) { return kw_x_go(dev, n) + 1; }
int user2(const struct kw_device *dev, uint32_t n);
int user2(const struct kw_device *dev, uint32_t n) { return kw_x_go(dev, n) + kw_x_go(dev, n + 1u); }
'''

    def undefined(self, obj):
        text = subprocess.run(['arm-none-eabi-nm', '-u', obj], capture_output=True, text=True, check=True).stdout
        return set(text.split()) - {'U'}

    def test_a_class_call_is_one_jump(self):
        """Two loads and a jump in the place of the call; nothing is called on the way, also at -Os with two users."""
        for kind in ARM:
            with self.subTest(kind=kind):
                obj = self.accepted(kind, self.CLASS)
                code = self.functions(obj)
                self.assertEqual(sorted(code), ['user', 'user2'])
                self.assertEqual(self.undefined(obj), set())
                loads = [i for i in code['user'] if re.match(r'ldr\S* r\d+, \[r\d', i)]
                self.assertEqual((len(loads), len([i for i in code['user'] if re.match('blx? ', i)])), (2, 1), code['user'])
                self.assertRegex(loads[0], r'\[r\d(, #0)?\]')             # dev->api
                    # dev->api 멤버
                self.assertRegex(loads[1], r'\[r\d, #4\]')                 # ->go
                    # ->go 멤버
        # the debug form counts first
        # 디버그 형식에서는 먼저 횟수를 센다.
        self.assertEqual(self.undefined(self.accepted('cortex-m0', self.CLASS, '-DKW_CFG_DRIVER_DEBUG=1')), {'kw_dev_api'})

    def test_a_module_calls_the_real_function(self):
        """The view of a module has the prototype only: it reads no table. One line makes the function in the firmware."""
        real = self.CLASS + 'extern inline __typeof__(kw_x_go) kw_x_go;\n'
        for kind in ('cortex-m0', 'cortex-m3'):
            for debug in ('0', '1'):
                obj = self.accepted(kind, self.CLASS, '-DKW_MODULE_BUILD', f'-DKW_CFG_DRIVER_DEBUG={debug}')
                self.assertEqual(self.undefined(obj), {'kw_x_go'})
                self.assertFalse([i for i in self.functions(obj)['user'] if re.match(r'ldr\S* r\d+, \[r[0-3]', i)])
            code = self.functions(self.accepted(kind, real))
            self.assertEqual(sorted(code), ['kw_x_go', 'user', 'user2'])
            self.assertIn('ldr', code['kw_x_go'][0] + code['kw_x_go'][1])
        self.accepted('host', real)
        self.accepted('rv32imc', real)

    def test_a_module_and_the_state_of_a_device(self):
        """In a module the state is asked for by real functions and a reference names the module: no layout is compiled in.
        Built-in code reads the state in place."""
        text = '''#include <kw/device.h>
int f(const struct kw_device *dev);
int f(const struct kw_device *dev) { return kw_dev_is_ready(dev) + (int)kw_dev_state(dev) + kw_dev_error(dev); }
int g(const struct kw_device *dev);
int g(const struct kw_device *dev) { return kw_dev_get(dev); }
void h(const struct kw_device *dev);
void h(const struct kw_device *dev) { kw_dev_put(dev); }
'''
        state = {'kw_dev_is_ready', 'kw_dev_state', 'kw_dev_error'}
        for kind in ARM:
            with self.subTest(kind=kind):
                obj = self.accepted(kind, text, '-DKW_MODULE_BUILD', '-DKW_CFG_MODULES=1')
                self.assertEqual(self.undefined(obj), {*state, 'kw_dev_get_from', 'kw_dev_put_from', '__kwm_self'})
                self.assertFalse([i for i in self.functions(obj)['f'] if re.match(r'ldr\S* r\d+, \[r[0-7]', i)])
                self.assertEqual(self.undefined(self.accepted(kind, text)), {'kw_dev_get', 'kw_dev_put'})
        self.accepted('host', text, '-DKW_MODULE_BUILD', '-DKW_CFG_MODULES=1')
        self.accepted('rv32imc', text, '-DKW_MODULE_BUILD', '-DKW_CFG_MODULES=1')

    def test_without_the_model(self):
        """Delays, sleeps, locks and registers are left; devices and waits are not."""
        no_model = '-DKW_CFG_DRIVER_MODEL=0'
        self.accepted('cortex-m3', '''#include <kw/drv_os.h>
int f(kw_drv_mutex_t *m);
int f(kw_drv_mutex_t *m) { kw_drv_sleep(10); return kw_drv_mutex_lock(m); }
''', no_model)
        self.rejected('cortex-m3', '#include <kw/drv_os.h>\nstruct kw_drv_wait w;\nint n = sizeof w;\n',
                      'incomplete type|storage size', no_model)
        self.rejected('cortex-m3', '#include <kw/device.h>\n\n', 'loadable drivers need the driver model', no_model,
                      '-DKW_CFG_DRIVER_MODULES=1')

    def test_lock_result_must_be_used(self):
        self.rejected('cortex-m3', '''#include <kw/drv_os.h>
void f(kw_drv_mutex_t *m);
void f(kw_drv_mutex_t *m) { kw_drv_mutex_lock(m); }
''', 'unused.result')

    def test_core_sizes(self):
        """The budget is what was measured, plus 5 %: the design for the first seven, this tree for the last three, which have
        the interrupt lock, the test for a handler and the running thread in place on one core."""
        self.need(GCC, 'arm-none-eabi-gcc')
        if not subprocess.run([GCC, '-dumpfullversion'], capture_output=True, text=True).stdout.startswith('13.3'):
            self.skipTest('the sizes are those of GCC 13.3')
        names = ('kw_reg_poll8', 'kw_reg_poll16', 'kw_reg_poll32', 'kw_reg_read_rep8', 'kw_reg_write_rep8',
                 'kw_reg_read_rep32', 'kw_reg_write_rep32', 'kw_drv_wait_prepare', 'kw_drv_wait', 'kw_drv_wake')
        for kind, design in (('cortex-m0', (40, 40, 40, 16, 16, 30, 36, 56, 164, 22)),
                             ('cortex-m3', (40, 48, 40, 16, 16, 36, 14, 64, 156, 18))):
            sizes = self.sizes(self.accepted(kind, 'drivers/core/kw_drv_wait.c'))
            for name, limit in zip(names, design):
                self.assertLessEqual(sizes[name], limit * 1.05, f'{kind} {name}')


class Registers(Compile):
    FIELD = '#include <kw/reg.h>\n#define F_DIV KW_MASK(15, 8)\n'

    def test_field_macros(self):
        good = self.FIELD + '''
extern const uint32_t table[2];
const uint32_t table[2] = { KW_FIELD_PREP(F_DIV, 3) | 1u, KW_FIELD_PREP(F_DIV, 7) };
_Static_assert(KW_FIELD_PREP(F_DIV, 3) == 0x300u && KW_FIELD_GET(F_DIV, 0x1234u) == 0x12u, "value");
_Static_assert(KW_FIELD_PREP(F_DIV, 0x1FF) == 0xFF00u, "bits that do not fit are cut");
_Static_assert(sizeof(KW_FIELD_PREP(F_DIV, 3)) == 4 && sizeof(KW_FIELD_GET(F_DIV, 0x1234u)) == 4, "32 bits everywhere");
_Static_assert(~KW_FIELD_PREP(F_DIV, 3) == 0xFFFFFCFFu, "the inverse stays 32 bits wide");
_Static_assert(KW_FIELD_MAX(F_DIV) == 255u && KW_FIELD_FIT(F_DIV, 255) && !KW_FIELD_FIT(F_DIV, 256), "range");
_Static_assert(KW_MASK(31, 0) == 0xFFFFFFFFu && KW_MASK(31, 31) == KW_BIT(31) && KW_MASK(0, 0) == 1u, "ends");
int f(uint32_t v);
int f(uint32_t v) { switch (v) { case KW_FIELD_PREP(F_DIV, 3): return 1; default: return 0; } }
'''
        for kind in KINDS:
            with self.subTest(kind=kind):
                self.accepted(kind, good)

    def test_field_macros_refuse(self):
        for kind in ('cortex-m0', 'cortex-m3', 'host'):
            with self.subTest(kind=kind):
                self.rejected(kind, self.FIELD + '''
uint32_t f(uint32_t m, uint32_t v);
uint32_t f(uint32_t m, uint32_t v) { return KW_FIELD_GET(m, v); }
''', 'mask_must_be_a_constant|constant')
                self.rejected(kind, self.FIELD + '''
uint32_t f(uint32_t v);
uint32_t f(uint32_t v) { return KW_FIELD_GET(0u, v); }
''', 'zero')

    def test_field_macros_are_shifts(self):
        for kind in ARM:
            code = self.functions(self.accepted(kind, self.FIELD + '''
uint32_t get(uint32_t v), prep(uint32_t v);
uint32_t get(uint32_t v) { return KW_FIELD_GET(F_DIV, v); }
uint32_t prep(uint32_t v) { return KW_FIELD_PREP(F_DIV, v); }
'''))
            for name in ('get', 'prep'):
                self.assertFalse([i for i in code[name] if re.match('bl |mul|udiv', i)], f'{kind} {name}: {code[name]}')
                self.assertLessEqual(len(code[name]), 5, f'{kind} {name}: {code[name]}')

    def test_one_access_of_the_named_width(self):
        """The target form of every access is one load or store that the compiler does not drop or widen."""
        text = '#include <kw/reg.h>\n'
        for bits in (8, 16, 32):
            text += f'void r{bits}(uintptr_t a);\nvoid r{bits}(uintptr_t a) {{ (void)kw_reg_read{bits}(a); }}\n'
            text += f'void w{bits}(uintptr_t a);\nvoid w{bits}(uintptr_t a) {{ kw_reg_write{bits}(a, 1u); kw_reg_write{bits}(a, 1u); }}\n'
        text += 'void u32(uintptr_t a);\nvoid u32(uintptr_t a) { kw_reg_update32(a, 0xF0u, 0x50u); }\n'
        for kind in ARM:
            code = self.functions(self.accepted(kind, text))
            for bits, load, store in ((8, 'ldrb', 'strb'), (16, 'ldrh', 'strh'), (32, 'ldr', 'str')):
                self.assertEqual([re.split(r'[. ]', i)[0] for i in code[f'r{bits}'] if re.match('ldr|str', i)], [load])
                self.assertEqual([re.split(r'[. ]', i)[0] for i in code[f'w{bits}'] if re.match('ldr|str', i)], [store] * 2)
            self.assertEqual([re.split(r'[. ]', i)[0] for i in code['u32'] if re.match('ldr|str', i)], ['ldr', 'str'])


class DmaMap(Compile):
    PATTERNS = '''#include <kw/dma_map.h>
#include <kw/reg.h>
struct hdr { uint16_t len; uint16_t type; };
static KW_DMA_BUF(buf, 64);
int rx(uintptr_t base), tx(uintptr_t base);
int rx(uintptr_t base)
{
    struct hdr *h = (struct hdr *)(void *)buf;
    uint32_t bus;

    h->len = 0;
    if (kw_dma_map(buf, 64, KW_DMA_FROM_DEVICE, &bus) < 0)
        return -1;
    kw_reg_write32(base + 0, bus);
    kw_reg_write32(base + 4, 1);
    while ((kw_reg_read32(base + 8) & 1u) == 0) { }
    kw_dma_unmap(buf, 64, KW_DMA_FROM_DEVICE, bus);
    return h->len;
}
int tx(uintptr_t base)
{
    struct hdr *h = (struct hdr *)(void *)buf;
    uint32_t bus;
    int i;

    for (i = 1; i <= 2; i++) {
        h->type = (uint16_t)(0x100 + i);
        if (kw_dma_map(buf, 64, KW_DMA_TO_DEVICE, &bus) < 0)
            return -1;
        kw_reg_write32(base + 0, bus);
        while ((kw_reg_read32(base + 8) & 1u) == 0) { }
        kw_dma_unmap(buf, 64, KW_DMA_TO_DEVICE, bus);
    }
    return 0;
}
'''

    def test_compiler_sees_the_device(self):
        """What the device has written is loaded again, and both headers that it reads are stored."""
        for kind in ARM:
            for opt in ('-Os', '-O2', '-O3'):
                with self.subTest(kind=kind, opt=opt):
                    code = self.functions(self.accepted(kind, self.PATTERNS, opt))
                    rx, tx = code['rx'], code['tx']
                    wait = max(i for i, op in enumerate(rx) if re.match(r'b(eq|pl|ne|mi|cc)', op))
                    self.assertTrue([op for op in rx[wait:] if op.startswith('ldrh')], rx)
                    self.assertTrue([op for op in rx[wait:] if op.startswith('dmb')], rx)
                    # two stores, or one in the loop of the two transfers, each with a barrier behind it: that of kw_dma_map()
                    # 저장 두 번 또는 두 전송을 처리하는 루프 안의 저장 한 번이다. 저장 뒤에는 각각 kw_dma_map()의 배리어가 온다.
                    stores = [i for i, op in enumerate(tx) if op.startswith('strh')]
                    starts = [i for i, op in enumerate(tx) if re.match(r'str(\.w)? ', op)]
                    self.assertTrue(stores and len(stores) in (1, 2), tx)
                    self.assertEqual(len(stores), len(starts), tx)
                    for a, b in zip(stores, starts):
                        self.assertTrue([op for op in tx[a:b] if re.match(r'dmb|bl .*<kw_dma_map>', op)], tx)
                    ok = self.functions(self.accepted(kind, 'drivers/core/kw_dma_map.c', opt))['kw_dma_map']
                    self.assertTrue([op for op in ok if op.startswith('dmb')], ok)

    def test_cache(self):
        cached = self.accepted('cortex-m7', 'drivers/core/kw_dma_map.c', *DCACHE)
        self.assertLessEqual(sum(self.sizes(cached).values()), 190 * 1.05)
        self.assertEqual(sorted(self.sizes(self.accepted('cortex-m7', 'drivers/core/kw_dma_map.c'))), ['kw_dma_map', 'kw_dma_ram_ok'])
        self.rejected('cortex-m7', 'drivers/core/kw_dma_map.c', 'data caches? coherent|keeps them coherent', *DCACHE, *cores(2))
        self.accepted('cortex-m7', '#include <kw/dma_map.h>\n'
                      'static KW_DMA_BUF(b, 33);\n_Static_assert(sizeof b == 64 && _Alignof(b) == 32, "");\n'
                      'void *p(void);\nvoid *p(void) { return b; }\n', *DCACHE)

    def test_cache_order(self):
        """Which lines are cleaned and invalidated, and on which side of the barrier: kw_dma_map.c runs on the host."""
        program = '''#include <stdio.h>
#include <kw/kw_arch.h>
static void t_clean(const void *a, uint32_t n) { printf("clean %x+%u ", (unsigned)(uintptr_t)a, (unsigned)n); }
static void t_inval(void *a, uint32_t n) { printf("inval %x+%u ", (unsigned)(uintptr_t)a, (unsigned)n); }
static void t_mb(void) { printf("mb "); }
#define kw_arch_dcache_clean t_clean
#define kw_arch_dcache_invalidate t_inval
#undef kw_arch_mb
#define kw_arch_mb t_mb
#include "drivers/core/kw_dma_map.c"
const struct kw_dma_ram kw_dt_ram[] = { { 0x1000u, 0x1000u }, { 0u, 0u } };
const uint8_t __kw_image_start[1], __kw_image_end[1];           /* somewhere above 4 GiB, or the checks of kw_dma_map() see it */
int main(void)
{
    uint32_t bus = 0, bad = 7, dir;

    for (dir = 1; dir <= 3; dir++) {
        printf("%u: ", (unsigned)dir);
        if (kw_dma_map((void *)0x1000, 64, (enum kw_dma_dir)dir, &bus) != KW_OK || bus != 0x1000u)
            return 1;
        printf("- ");
        kw_dma_unmap((void *)0x1000, 64, (enum kw_dma_dir)dir, bus);
        printf("\\n");
    }
    return kw_dma_map((void *)0x1010, 64, KW_DMA_TO_DEVICE, &bad) != KW_EINVAL ||
           kw_dma_map((void *)0x1000, 40, KW_DMA_TO_DEVICE, &bad) != KW_EINVAL ||
           kw_dma_map((void *)0x1000, 0, KW_DMA_TO_DEVICE, &bad) != KW_EINVAL || bad != 7u;
}
'''
        r = self.on_host(program, '-DKW_CFG_DMA_CACHE_LINE=32', '-DKW_CFG_STORAGE_GUARD_BUF=0')
        self.assertEqual((r.returncode, r.stdout.splitlines()), (0, [
            '1: clean 1000+64 mb - mb ',
            '2: inval 1000+64 mb - mb inval 1000+64 ',
            '3: clean 1000+64 inval 1000+64 mb - mb inval 1000+64 ']))

    def on_host(self, program, *options):
        _, cpu, number = KINDS['host']
        subprocess.run([os.environ.get('CC', 'cc'), *cpu, *WARN, f'-DKW_CPU_KIND={number}', *cores(1), '-DKW_CFG_SIM_BUS=0', *options,
                        f'-I{self.path("")}', f'-I{ROOT}', f'-I{ROOT}/include', f'-I{ROOT}/arch/sim/include', f'-I{ROOT}/soc/sim',
                        self.write('program.c', program), '-o', self.path('program')], check=True, timeout=60)
        return subprocess.run([self.path('program')], capture_output=True, text=True, timeout=60)

    # Every address and length at which a check breaks, against a reference with 64-bit numbers. The last RAM ends the address space.
    # 검사가 깨지는 모든 주소와 길이를 64비트 수를 쓰는 참조 구현과 대조한다. 마지막 RAM이 주소 공간 끝까지 차지한다.
    RULE = '''#include <stdio.h>
#include <kw/linker.h>
#define __kw_image_start ((const uint8_t *)0x10001000u)
#define __kw_image_end   ((const uint8_t *)0x10003000u)
#include "rule.c"
#include "tests/harness/kw_sweep.h"
const struct kw_dma_ram kw_dt_ram[] = {
    { 0x10000000u, 0x20000u }, { 0x20000000u, 0x8000u }, { 0x20008000u, 0x8000u }, { 0xFFFFF000u, 0x1000u }, { 0u, 0u } };
int main(void)
{
    static const uint32_t near[] = { 0u, 0x0FFFF000u, 0x10000000u, 0x10001000u, 0x10003000u, 0x10020000u,
                                     0x20000000u, 0x20008000u, 0x20010000u, 0xFFFFF000u };
    static struct kw_sweep_set at, len;
    uint32_t i, j, k, dir, yes = 0, bad = 0, bus;

    at.n = 0;
    for (i = 0; i < sizeof near / sizeof near[0]; i++)
        for (j = 0; j < 5u; j++)
            kw_sweep_add(&at, near[i] + 4u * j - 8u);
    kw_sweep_edges(&len, 0x8000u, 4u);
    kw_sweep_add(&len, 0x20000u);
    kw_sweep_add(&len, 8u);
    for (i = 0; i < at.n && len.n < KW_SWEEP_MAX; i++)
        kw_sweep_add(&len, 0u - at.v[i]);                   /* the sum is 2^32 */
    for (i = 0; i < at.n; i++)
        for (j = 0; j < len.n; j++)
            for (dir = 1; dir <= 3u; dir++) {
                const uint64_t a = at.v[i], n = len.v[j], e = a + n;
                int want = 0;

                for (k = 0; k < 4u; k++)
                    want |= a >= kw_dt_ram[k].base && e <= (uint64_t)kw_dt_ram[k].base + kw_dt_ram[k].size;
                if (n == 0u || (KW_CFG_STORAGE_GUARD_BUF && (dir & 2u) != 0u && a < 0x10003000u && e > 0x10001000u))
                    want = 0;
                yes += (uint32_t)want;
                bad += kw_dma_ram_ok(at.v[i], len.v[j], (enum kw_dma_dir)dir) != want;
                bus = 7u;
                want = want && (a | n) % KW_DMA_ALIGN == 0u && a != 0u;
                k = kw_dma_map((void *)(uintptr_t)at.v[i], len.v[j], (enum kw_dma_dir)dir, &bus) == KW_OK;
                bad += k != (uint32_t)want || bus != (want ? at.v[i] : 7u);
            }
    printf("%u wrong\\n", (unsigned)bad);
    return bad != 0u || yes < 100u;
}
'''

    def test_ram_rule(self):
        """What drivers/core/kw_dma_map.c says about an address; and each part of its rule is missed when it is gone."""
        with open(os.path.join(ROOT, 'drivers/core/kw_dma_map.c'), encoding='utf-8') as f:
            good = f.read()
        for on in (1, 0):
            self.write('rule.c', good)
            r = self.on_host(self.RULE, f'-DKW_CFG_STORAGE_GUARD_BUF={on}')
            self.assertEqual((r.returncode, r.stdout), (0, '0 wrong\n'))
        for text, defect in (('kw_span_ok(bus - m->base, len, m->size)', '(bus - m->base < m->size)'),
                             ('kw_span_ok(bus - m->base, len, m->size)', '(bus - m->base + len <= m->size)'),
                             ('m->size == 0u || len == 0u', 'm->size == 0u'), ('m->size == 0u || len == 0u', 'len == 0u'),
                             ('(dir & KW_DMA_FROM_DEVICE) != 0', 'dir == KW_DMA_FROM_DEVICE'), ('(dir & KW_DMA_FROM_DEVICE) != 0', '(dir & KW_DMA_BIDIRECTIONAL) != 0'),
                             ('bus < (uint32_t)', 'bus <= (uint32_t)'), ('bus + (len - 1u) >=', 'bus + len >='), ('bus + (len - 1u) >=', 'bus >='),
                             (' || !kw_dma_ram_ok((uint32_t)(uintptr_t)buf, len, dir)', '')):
            with self.subTest(gone=text, instead=defect):
                self.assertEqual(good.count(text), 1)
                self.write('rule.c', good.replace(text, defect))
                self.assertEqual(self.on_host(self.RULE).returncode, 1)


class SpecialRegisters(Compile):
    def test_arm(self):
        text = '''#include <kw/arch/arm/sysreg.h>
uint32_t save(void), ipsr(void);
void restore(uint32_t k), control(uint32_t v), stacks(void), barriers(void);
uint32_t save(void) { return kw_arm_primask_save(); }
void restore(uint32_t k) { kw_arm_primask_set(k); }
uint32_t ipsr(void) { return kw_arm_ipsr_get() | kw_arm_primask_get() | kw_arm_control_get(); }
void control(uint32_t v) { kw_arm_control_set(v & ~KW_ARM_CONTROL_NPRIV); }
void stacks(void) { kw_arm_psp_set(kw_arm_msp_get()); kw_arm_msp_set(kw_arm_psp_get()); }
void barriers(void) { kw_arm_irq_disable(); kw_arm_dsb(); kw_arm_wfi(); kw_arm_dmb(); kw_arm_irq_enable(); kw_arm_isb(); }
#if KW_ARM_HAS_BASEPRI || defined(USE_BASEPRI)
void raise_mask(uint32_t v);
void raise_mask(uint32_t v) { kw_arm_basepri_raise(v); }
uint32_t masks(void);
uint32_t masks(void) { kw_arm_basepri_set(0); kw_arm_faultmask_set(0); return kw_arm_basepri_get() | kw_arm_faultmask_get(); }
#endif
'''
        for kind in ARM:
            with self.subTest(kind=kind):
                code = self.functions(self.accepted(kind, text))
                self.assertRegex(' | '.join(code['save']), r'(?i)^mrs r0, primask \| cpsid i \| bx lr')
                self.assertRegex(' | '.join(code['restore']), r'(?i)^msr primask, r0 \| bx lr')
                self.assertRegex(' | '.join(code['control']), r'(?i)msr control, r0 \| isb')
                self.assertEqual([i.split()[0] for i in code['barriers']][:6], ['cpsid', 'dsb', 'wfi', 'dmb', 'cpsie', 'isb'])
                if kind.startswith('cortex-m0'):
                    self.assertNotIn('raise_mask', code)
                    self.rejected(kind, text, 'kw_arm_basepri_raise', '-DUSE_BASEPRI')
                else:
                    self.assertRegex(' | '.join(code['raise_mask']), r'(?i)^msr basepri_max, r0')

    def test_riscv(self):
        self.accepted('rv32imc', '''#include <kw/arch/riscv/csr.h>
uint32_t f(uint32_t v);
uint32_t f(uint32_t v)
{
    uint32_t old = kw_riscv_csr_read_clear(mstatus, KW_RISCV_MSTATUS_MIE);

    kw_riscv_csr_write(mtvec, v);
    kw_riscv_csr_set(mie, KW_RISCV_MIE_MTIE);
    kw_riscv_csr_clear(mie, KW_RISCV_MIE_MSIE);
    (void)kw_riscv_csr_swap(mscratch, v);
    (void)kw_riscv_csr_read_set(mstatus, old);
    return kw_riscv_csr_read(mcause);
}
''')


class Example(Compile):
    """The files that doc/drivers.md prints. tests/drivers/example runs them on the host."""

    def setUp(self):
        super().setUp()
        self.files = docblocks.blocks(read('doc', 'drivers.md'))
        docblocks.write(self.files, self.path('doc'))
        self.flags = [f'-I{self.path(d)}' for d in ('doc', 'doc/include', 'doc/drivers')]
        self.flags += ['-DKW_XG_digest=1', '-DKW_XG_digest_drv=1']      # the document tells to add them to kw/kw_export.h
            # 문서는 kw/kw_export.h에 추가하라고 안내한다.

    def test_compiles(self):
        sources = [name for name in self.files if name.endswith('.c')]
        self.assertEqual(len(sources), 4)
        for kind in KINDS:
            with self.subTest(kind=kind):
                for source in sources:
                    for flags in (cores(1), cores(4), ['-DKW_CFG_DRIVER_DEBUG=1']):
                        self.accepted(kind, self.path(f'doc/{source}'), *self.flags, *flags)
        driver = self.path('doc/drivers/digest/xdigest.c')
        self.accepted('cortex-m7', driver, *self.flags, *DCACHE)

    def test_data_words(self):
        """The check that the driver makes in a module build."""
        driver = self.path('doc/drivers/digest/xdigest.c')
        self.accepted('cortex-m0', driver, *self.flags, '-DKW_MODULE_BUILD')
        self.accepted('cortex-m7', driver, *self.flags, *DCACHE, '-DKW_MODULE_BUILD')
        with open(self.path('doc/kw/dtcfg/xdigest.h'), 'w') as f:
            f.write(self.files['kw/dtcfg/xdigest.h'].replace('XDIGEST 48u', 'XDIGEST 20u'))
        self.rejected('cortex-m0', driver, 'data-words', *self.flags, '-DKW_MODULE_BUILD')

    def test_generated_header(self):
        """The document prints what the generator makes of the binding that it prints."""
        binding = json.loads(self.files['dts/bindings/digest/xdigest.json'])
        self.assertEqual(binding['driver'], 'xdigest')
        if not os.path.exists(os.path.join(SCRIPTS, 'kwdtgen.py')):
            self.skipTest('no scripts/kwdtgen.py yet')
        self.write('doc/dts/bindings/classes.json', json.dumps({
            'none': {'id': 0}, 'digest': {'id': 40, 'mandatory-ops': 1, 'sources': ['digest/digest_core.c']}}))
        self.expect(self.run_tool('kwdtgen.py', 'bindings', '-b', self.path('doc/dts/bindings'), '-o', self.path('gen')), 0)
        with open(self.path('gen/kw/dtcfg/xdigest.h')) as f:
            self.assertEqual(f.read(), self.files['kw/dtcfg/xdigest.h'])


if __name__ == '__main__':
    unittest.main()
