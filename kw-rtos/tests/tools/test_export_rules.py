#!/usr/bin/env python3
"""What modules compile in from the public headers is in the keys: each constant of the header of a group stands in a const
line of a group with that header, or below with the reason why no module needs it; a group with a time in ticks names the
rate of the tick. Then the compiler: a renumbered flag of each class, a renumbered error code and another tick rate change
the keys that they have to change, and no note of the export step is left without an answer. The second part needs
arm-none-eabi-gcc and is skipped without it."""
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

from tooltest import ROOT, SCRIPTS

sys.path.insert(0, os.path.join(ROOT, 'tests', 'devicetree'))
import dt_run                                                                                           # noqa: E402

CC = 'arm-none-eabi-gcc'
# Constants of these headers that stand in no const line, and why.
# 이 헤더의 상수 중 const 행에 없는 항목과 그 이유다.
SEEN = 'a type or a size that the declarations show'
LOADER = 'for the packer and the loader: the format number of the file covers it'
NOT_NAMED = {
    'kw/kw.h': {'KW_PRIO_HIGHEST': 'always 0', 'KW_PRIO_LOWEST': 'made from KW_CFG_PRIO_LEVELS', 'KW_THREAD_NAME_LEN': SEEN,
                'KW_LOCKS_IN_PLACE': 'chooses inline functions that modules do not get', 'KW_THIN_UP': 'as KW_LOCKS_IN_PLACE',
                'KW_HEAP_REGION_MIN': 'a check of kw_heap_init(), which answers', 'KW_HEAP_REGION_OVERHEAD': 'kw_heap_overhead()',
                'KW_HEAP_OVERHEAD': 'kw_heap_overhead()',
                **{f'KW_HEAP_PIECE_{n}': 'firmware only' for n in ('OFF', 'NO_DMA', 'ONE_CORE', 'SLEEP')}},
    'kw/kw_atomic.h': {'KW_ATOMIC_FN': 'how a function is declared'},
    'kw/device.h': {'KW_DEV_F_IRQ': 'driver core only', 'KW_API_NONE_OPS': 'class cores only', 'KW_DEV_CF_ALWAYS_ON': 'driver core only',
                    'KW_DEV_DATA_ALIGN': 'driver core only', 'KW_IRQ_IDLE_LIMIT': 'driver core only'},
    'kw/dma_map.h': {'KW_DMA_ALIGN': 'made from KW_CFG_DMA_CACHE_LINE'},
    'kw/kw_module.h': {**{f'KW_MOD_{n}': LOADER for n in ('ABI', 'NAME_LEN', 'HDR_SIZE', 'MAX_WORDS', 'NO_EXIT', 'PRIO_DEFAULT', 'MIN_STACK',
                                                          'CRC_GOOD', 'DRIVER', 'APP')},
                       'KW_MOD_COMMIT': 'no module calls the loader', 'KW_MOD_DETACH': 'no module calls the loader'},
    'kw/log.h': {'KW_LOG_LEVEL': 'the module sets it', 'KW_LOG_LIMIT': 'made from KW_LOG_LEVEL',
                 **{f'KW_LOG_{n}': 'no module stores or reads a number for a text' for n in ('DICT_BASE', 'FMT_GONE', 'FMT_BOOT')}},
    'kw/drivers/spi.h': {f'KW_SPI_LIFE_{n}': 'a loadable controller driver has no check: KW_SPI_LIFE() drops it' for n in ('START', 'STOP')},
    'kw/drivers/dma.h': {**{f'KW_DMA_LIFE_{n}': 'a loadable controller driver has no check: KW_DMA_LIFE() drops it' for n in ('START', 'STOP')},
                         **{f'KW_DMA_{n}': 'firmware only' for n in ('AGAIN', 'F_OWNER', 'PASS_OWNER')}},
    'kw/kw_shell.h': {'KW_SHELL_WRITE': SEEN},          # whether kw_shell_io_t has the member write
                                                        # kw_shell_io_t에 write 멤버가 있는지 확인한다.
}
TICKS = re.compile(r'\buint32_t (?:timeout|ticks|delay)\b')
# Header, the constant that is given another value, exports whose key must change, one of another class whose key must stay.
# 헤더, 값을 바꿀 상수, 키가 바뀌어야 하는 내보내기 항목들, 키가 유지돼야 하는 다른 클래스의 항목 하나 순이다.
RENUMBERED = (
    ('drivers/spi.h', 'KW_SPI_MEM_OUT', '0x40u', ('kw_spi_mem', 'kw_spi_driver_register'), 'kw_dma_start'),
    ('drivers/dma.h', 'KW_DMA_F_CYCLIC', '0x10u', ('kw_dma_start', 'kw_dma_driver_register'), 'kw_spi_mem'),
    ('drivers/i2c.h', 'KW_I2C_M_READ', '0x04u', ('kw_i2c_transfer', 'kw_i2c_driver_register'), 'kw_spi_mem'),
    ('drivers/i2c_map.h', 'KW_I2C_C_PEC', '0x800u', ('kw_i2c_port_attach',), 'kw_i2c_transfer'),
    ('drivers/serial.h', 'KW_UART_RX_BREAK', '0x10u', ('kw_serial_get_stats', 'kw_serial_driver_register'), 'kw_spi_mem'),
    ('drivers/spmi.h', 'KW_SPMI_CMD_WAKEUP', '0x14u', ('kw_spmi_command', 'kw_spmi_driver_register'), 'kw_spi_mem'),
    ('drivers/watchdog.h', 'KW_WDT_ST_RUNNING', '0x04u', ('kw_wdt_status', 'kw_watchdog_driver_register'), 'kw_spi_mem'),
    ('drivers/flash.h', 'KW_FLASH_PROT_ADD', '0x40u', ('kw_flash_protect', 'kw_flash_driver_register'), 'kw_flash_read'),
    ('emmc.h', 'KW_EMMC_AREA_BOOT2', '3u', ('kw_emmc_read',), 'kw_spi_mem'),
    ('kw_err.h', 'KW_EIO', '(-40)', ('kw_spi_mem', 'kw_clkdev_get_rate', 'kw_hwtimer_read', 'kw_block_read', 'kw_part_read', 'kw_fs_read',
                                    'kw_dev_get_from', 'kw_reg_poll32', 'kw_err_text', 'kw_shell_register'), 'kw_mutex_lock'),
    ('kw_err.h', 'KW_ENODEV', '(-41)', ('kw_dma_start', 'kw_serial_read', 'kw_dev_find_class', 'kw_driver_register'), 'kw_mutex_lock'),
    ('kw_err.h', 'KW_ELATE', '(-42)', ('kw_trig_destroy', 'kw_trig_set_swap', 'kw_trig_post', 'kw_err_text'), 'kw_dma_start'),
)


def read(path):
    with open(path, encoding='utf-8') as f:
        return f.read()


def plain(text):
    return re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)


def constants(header):
    """Names of the macros with an integer value and of the enumerators."""
    text = plain(read(os.path.join(ROOT, 'include', header)))
    names = re.findall(r'(?m)^[ \t]*#[ \t]*define[ \t]+(KW_\w+)[ \t]+(?=[-(\d]|KW_\w+[ \t]*$)', text)
    for body in re.findall(r'\benum\s*\w*\s*\{(.*?)\}', text, re.S):
        names += re.findall(r'(?:^|,)\s*(KW_\w+)', body)
    return names


# The numbers of the sites stay, because records of older images are read; the layers exist in host tests only.
# 이전 이미지의 기록도 읽어야 하므로 위치 번호는 유지한다. 계층은 호스트 테스트에만 있다.
NOT_NAMED['kw/guard.h'] = dict.fromkeys(constants('kw/guard.h'), 'KW_GUARD_SITE_*: never renumbered; the rest: host only')


class Sources:
    """The export lines of the sources of the tree."""
    def __init__(self):
        self.consts, self.headers, self.exports, self.files = {}, {}, {}, []
        codes = re.search(r'#define KW_EXPORT_CODES((?: *\\\n *"[^"]*")+)', read(os.path.join(ROOT, 'include/kw/kw_export.h')))[1]
        self.codes = re.findall(r'KW_\w+', codes)
        for folder in ('drivers', 'subsys', 'kernel', 'lib'):
            for path in sorted(glob.glob(os.path.join(ROOT, folder, '**', '*.c'), recursive=True)):
                text = plain(read(path))
                if 'KW_EXPORT' in text:
                    self.files.append(path)
                for group, rule in re.findall(r'(?m)^KW_EXPORT_RULE\((\w+), ((?:"[^"]*"|KW_EXPORT_CODES|\s)+)\);', text):
                    words = rule.replace('"', ' ').replace('KW_EXPORT_CODES', ' '.join(self.codes)).split()
                    if words[0] == 'const':
                        self.consts.setdefault(group, set()).update(words[1:])
                for group, header in re.findall(r'(?m)^KW_EXPORT_HEADER\((\w+), "([^"]+)"\);', text):
                    self.headers.setdefault(group, set()).add(header)
                for group, args in re.findall(r'(?m)^KW_EXPORT(?:_AS|_ATTR|_THIN)?\((\w+), ([^)]*)\);', text):
                    self.exports.setdefault(group, []).append(args.split(',')[0].strip())


class Rules(unittest.TestCase):
    tree = Sources()

    def test_constants_are_named(self):
        """Every constant of a header of a group is named, or listed above; nothing is listed that is gone or named."""
        headers = {h for hs in self.tree.headers.values() for h in hs if h.startswith('kw/')}
        self.assertLess({'kw/drivers/spi.h', 'kw/drivers/i2c_map.h', 'kw/kw.h', 'kw/kw_fs.h', 'kw/emmc.h'}, headers)
        for header in sorted(headers):
            groups = [g for g, hs in self.tree.headers.items() if header in hs]
            named = set().union(*(self.tree.consts.get(g, set()) for g in groups))
            with self.subTest(header):
                self.assertEqual(sorted(set(constants(header)) - named), sorted(NOT_NAMED.get(header, ())))

    def test_every_group_names_the_codes(self):
        """A group whose functions return error codes: all but those that hold no code or nothing of ours."""
        self.assertIn('KW_EIO', self.tree.codes)
        for group in set(self.tree.exports) - {'kernel', 'ipc', 'libc', 'libgcc', 'libgcc64', 'libgcc64s', 'app'}:
            with self.subTest(group):
                self.assertLessEqual(set(self.tree.codes), self.tree.consts.get(group, set()))

    def test_times_in_ticks(self):
        """A function that takes a number of ticks has the length of a tick in its key, and the two special values."""
        prototypes = {}
        for path in glob.glob(os.path.join(ROOT, 'include/kw/**/*.h'), recursive=True):
            prototypes.update(re.findall(r'\b(kw_\w+)\(([^(){};]*)\)[^;{}]*[;{]', plain(read(path))))
        found = {n for names in self.tree.exports.values() for n in names if TICKS.search(prototypes.get(n, ''))}
        self.assertLess({'kw_serial_read', 'kw_mutex_lock', 'kw_msgq_recv', 'kw_thread_sleep'}, found)
        for group, names in self.tree.exports.items():
            with self.subTest(group):
                self.assertTrue(not found & set(names) or
                                {'KW_CFG_TICK_HZ', 'KW_NO_WAIT', 'KW_FOREVER'} <= self.tree.consts.get(group, set()),
                                f'{sorted(found & set(names))}: const KW_CFG_TICK_HZ KW_NO_WAIT KW_FOREVER')


@unittest.skipUnless(shutil.which(CC), f'needs {CC}')
class Keys(unittest.TestCase):
    """The export step over every source with export lines, for a chip with a device of each class."""
    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix='kwrules')
        self.addCleanup(shutil.rmtree, self.dir)
        gen, include = os.path.join(self.dir, 'gen'), os.path.join(self.dir, 'include')
        dt_run.headers(include)
        dt_run.generate(gen, [os.path.join(ROOT, 'boards/ref_m3/board.dts')], dt_run.search_path(['kwref_arm'], ['ref_m3']), '--image', 'x')
        options = ('MODULES', 'DRIVER_MODULES', 'SHELL', 'FS', 'FW', 'WORKQ', 'BOOT', 'STORAGE', 'EMMC', 'UPDATE', 'I2C_TARGET', 'I2C_MAP', 'SYS_HEAP', 'TRIG', 'SUPERVISE')
        self.flags = ['-mcpu=cortex-m3', '-mthumb', '-Os', '-ffreestanding', '-std=c11', '-include', 'kw/kw_config.h',
                      '-DKW_CPU_KIND=KW_CPU_KIND_CM3', '-DKW_CFG_NUM_CORES=1', '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP', '-DKW_BOOT_CHIP_ID=1', '-DKW_BOOT_BOARD_ID=1',
                      *(f'-DKW_CFG_{n}=1' for n in options), f'-I{gen}', f'-I{include}',
                      *(f'-I{ROOT}/{d}' for d in ('include', 'arch/arm/include', 'soc/kwref_arm', 'boards/ref_m3', 'soc', 'boards', 'drivers',
                                                  'kernel', 'subsys/emmc', 'third_party/littlefs', 'lib/libc/include'))]

    def write(self, name, text):
        path = os.path.join(self.dir, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)
        return path

    def keys(self, *before, without=()):
        """before: compiler arguments in front of the others; without: options that are 0 -> ({name: key}, what the tool says)"""
        flags = [re.sub(r'^-DKW_CFG_(\w+)=1$', lambda m: m[0][:-1] + '0' if m[1] in without else m[0], x) for x in self.flags]
        r = subprocess.run([sys.executable, '-B', os.path.join(SCRIPTS, 'kwmod.py'), 'exports', '--cpu', 'cortex-m3',
                            '--json', os.path.join(self.dir, 'e.json'), '--keys', os.path.join(self.dir, 'e.keys'), '--cc', CC,
                            '--cflags-file', self.write('flags', '\n'.join([*before, *flags]) + '\n'),
                            '--sources', self.write('list', '\n'.join(Rules.tree.files) + '\n')],
                           capture_output=True, encoding='utf-8', timeout=300)
        self.assertEqual(r.returncode, 0, r.stderr[-3000:])
        with open(os.path.join(self.dir, 'e.json'), encoding='utf-8') as f:
            return {e['name']: e['key'] for e in json.load(f)['exports']}, r.stdout

    def test_renumbered(self):
        have, said = self.keys()
        self.assertNotIn('abi-', said)                              # every note has its answer in a line
            # 모든 알림에 대응하는 행이 있다.
        for header, name, value, change, stay in RENUMBERED:
            with self.subTest(name):
                text = read(os.path.join(ROOT, 'include/kw', header))
                new, n = re.subn(rf'(?m)^(#define {name}[ \t]+)\S+', lambda m: m[1] + value, text)
                self.assertEqual(n, 1)
                root = os.path.join(self.dir, name)
                self.write(f'{name}/kw/{header}', new)
                now = self.keys('-I' + root)[0]
                self.assertEqual([x for x in change if now[x] == have[x]], [])
                self.assertEqual(now[stay], have[stay])
        slow = self.keys('-DKW_CFG_TICK_HZ=100')[0]
        self.assertNotEqual(slow['kw_serial_read'], have['kw_serial_read'])
        self.assertEqual(slow['kw_spi_mem'], have['kw_spi_mem'])
        master = self.keys(without=('I2C_TARGET', 'I2C_MAP'))[0]    # an option takes functions away and changes no other one
            # 어떤 옵션이 함수를 없애도 다른 함수는 바뀌지 않는다.
        self.assertNotIn('kw_i2c_target_register', master)
        self.assertEqual(master['kw_i2c_transfer'], have['kw_i2c_transfer'])

    def test_layouts_of_the_triggers(self):
        """A module that finds a trigger and posts to it sees nothing of kw_trig_t; one that sets up its own has memory for it. The
        layouts of a job, of an entry and of what a function is told are in the key of each function that is given one."""
        have = self.keys()[0]
        text = read(os.path.join(ROOT, 'include/kw/kw_trig.h'))
        jobs = {'kw_trig_job_init', 'kw_trig_post', 'kw_trig_post_in', 'kw_trig_cancel', 'kw_trig_job_wait'}
        cases = (('uint32_t next_from;', 'uint16_t next_from;', {'kw_trig_init'}),
                 ('uint32_t isr_max; ', 'uint16_t isr_max; ', {'kw_trig_init'}),            # inside of kw_trig_t
                     # kw_trig_t 내부
                 ('uint32_t soft_deadline; ', 'uint16_t soft_deadline; ', {'kw_trig_init'}),
                 ('uint8_t state, rsv;', 'uint16_t state; uint8_t rsv;', jobs),
                 ('uint8_t mode, flags; ', 'uint16_t mode, flags; ', jobs | {'kw_trig_set_swap'}),
                 ('uint16_t groups; ', 'uint32_t groups; ', {'kw_trig_set_swap'}),
                 ('uint32_t t0;                /*', 'uint16_t t0;                /*', jobs | {'kw_trig_init', 'kw_trig_set_swap'}))
        for i, (old, new, want) in enumerate(cases):
            with self.subTest(new):
                self.assertEqual(text.count(old), 1)
                root = os.path.join(self.dir, f'layout{i}')
                self.write(f'layout{i}/kw/kw_trig.h', text.replace(old, new))
                now = self.keys('-I' + root)[0]
                changed = {n for n in have if now[n] != have[n] and not n.startswith('kw_trig_txn_')}
                self.assertEqual(changed, want)



if __name__ == '__main__':
    unittest.main()
