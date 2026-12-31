"""Build real BL1 images with board entry points and run them from the ROM handoff in the Arm simulator."""

import shutil
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tests' / 'emu'), str(ROOT / 'boards' / 'custom_m0')]
import command
import stub
from pack import pack

# A board can stop before any I/O, try UART ahead of valid storage or, without a UART, go straight to NOR.
ENTRY = """#include <kw/bl1_main.h>
#include <kw/boot_share.h>
#include <kw/reg.h>

void bl1_main(uint32_t share, uint32_t magic)
{
    bl1_boot_attach(share, magic);
    if (rd32(0x40070000u) & 1u)
        bl1_fault();
    bl1_start_clock();
    (void)bl1_try_recovery();
    bl1_scan_medium(KW_MEDIUM_NOR);
    bl1_request_rom_recovery();
}
"""

BARE = """#include <kw/bl1_main.h>

void bl1_main(uint32_t share, uint32_t magic)
{
    (void)share;
    (void)magic;
    bl1_fault();
}
"""

# A second port independent of the sample format: a 17-byte record straddles blocks 0 and 1.
RECORD_H = """#ifndef KW_BOARD_ENTRY_BYTES_H
#define KW_BOARD_ENTRY_BYTES_H
#include <ref_m0/kw_board.h>
#include <stdint.h>
void record_boot(uint32_t medium);
#define board_boot_policy(medium) record_boot(medium)
#endif
"""

RECORD_C = """#include <kw/boot_policy.h>

static uint32_t decode(uint32_t slot, const uint8_t first[512], struct kw_boot_image *out)
{
    uint8_t record[17];
    if (first[0] != 0x71u)
        return KW_RJ_MAGIC;
    if (!bl1_read_bytes(1, 0, record, 1) ||
        !bl1_read_bytes(slot, KW_SLOT_FW - 16u, record, 17) ||
        !bl1_read_bytes(slot, 0xfffffff8u, record, 17))
        bl1_fault();
    if (bl1_read_bytes(slot, 509, record, sizeof(record)))
        return KW_RJ_READ_HDR;
    if (record[0] != 0x56)
        return KW_RJ_FLAGS;
    memcpy(&out->payload_offset, record + 1, 4);
    memcpy(&out->payload_size, record + 5, 4);
    memcpy(&out->payload_crc, record + 9, 4);
    memcpy(&out->version, record + 13, 4);
    out->load_addr = KW_DT_CODE_RAM_BASE;
    out->entry = out->load_addr;
    out->chip = 0x4b01;
    out->cpu = 1;
    out->confirmed = 1;
    return 0;
}

void record_boot(uint32_t medium)
{
    if (medium == KW_MEDIUM_NOR)
        (void)bl1_try_custom(4, decode);
    (void)bl1_try_slot(3);
}
"""

# A policy-only port keeps the standard entry and requires both existing checks.
LIMITS_H = """#ifndef KW_BOARD_ENTRY_LIMITS_H
#define KW_BOARD_ENTRY_LIMITS_H
#include <ref_m0/kw_board.h>
#include <stdint.h>
struct kw_img_hdr;
int check_marker(const struct kw_img_hdr *, const uint8_t *, const uint8_t *);
void limits_boot(uint32_t medium);
#define board_boot_policy(medium) limits_boot(medium)
#define bl1_floor() 7u
#define bl1_sig_check(h, p, sig) check_marker(h, p, sig)
#endif
"""

LIMITS_C = """#include <kw/boot_policy.h>

/* Test stub only. Verify the pointer and both ends of the block supplied to the hook. */
int check_marker(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig)
{
    uint32_t skip = h->magic == KW_IMG_MAGIC ? ((h->payload_size + 511u) & ~511u) : h->payload_size;
    if (!h->sig_size)
        bl1_fault();  /* The required-block check must reject this before invoking the hook. */
    return sig != payload + skip || h->sig_size < 4 || sig[0] != 'A' || sig[h->sig_size - 1] != 'Z';
}

static uint32_t decode(uint32_t slot, const uint8_t first[512], struct kw_boot_image *out)
{
    struct {
        uint32_t offset, size, load, checksum, level, min_bl1;
        uint16_t min_rom, sig_size, board;
        uint8_t cpu;
    } record;
    (void)slot;
    memcpy(&record, first, sizeof(record));
    out->payload_offset = record.offset;
    out->payload_size = record.size;
    out->load_addr = out->entry = record.load;
    out->payload_crc = record.checksum;
    out->rollback = record.level;
    out->min_bl1 = record.min_bl1;
    out->min_rom = record.min_rom;
    out->sig_size = record.sig_size;
    out->board = record.board;
    out->cpu = record.cpu;
    out->chip = 0x4b01;
    out->confirmed = 1;
    return 0;
}

void limits_boot(uint32_t medium)
{
    if (medium == KW_MEDIUM_NOR)
        (void)bl1_try_custom(4, decode);
    (void)bl1_try_slot(3);
}
"""

REQUEST = (stub.REQ_MAGIC, 0xABCD0700, 0x5432F8FF)
CONSUMED = (stub.REQ_MAGIC, 0xABCD0000, 0x5432FFFF)


def product_payload(build):
    # The same test program as the KIMG fixture, with its vector table starting at byte zero.
    payload = bytearray(stub.firmware(build, 7, size=800)[4096:4096 + 800])
    payload[:8] = payload[64:72]
    return bytes(payload)


@unittest.skipUnless(shutil.which('arm-none-eabi-gcc'), 'no arm-none-eabi-gcc on this machine')
class BoardMain(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory(prefix='bl1-entry-')
        cls.addClassCleanup(temp.cleanup)
        cls.root = Path(temp.name).resolve() / 'src'
        cls.builds = {}
        shutil.copytree(ROOT, cls.root, ignore=shutil.ignore_patterns('build', '.git', '__pycache__'))
        boards = cls.root / 'boards'
        for name, base, main in [('entry_base', 'ref_m0', 'main.c'), ('entry_leaf', 'entry_base', ''),
                                 ('entry_override', 'entry_base', 'product.c'), ('entry_missing', 'entry_base', 'missing.c')]:
            path = boards / name
            path.mkdir()
            entry = f'set(KW_BOARD_MAIN {main})\n' if main else ''
            (path / 'board.cmake').write_text(f'set(KW_BOARD_BASE {base})\n' + entry)
        (boards / 'entry_base' / 'main.c').write_text(ENTRY)
        for board in ('entry_leaf', 'entry_override'):
            shutil.copyfile(boards / 'ref_m0_rec' / 'board.dts', boards / board / 'board.dts')
        (boards / 'entry_override' / 'product.c').write_text(BARE)
        port = boards / 'entry_bytes'
        port.mkdir()
        (port / 'board.cmake').write_text('set(KW_BOARD_BASE entry_base)\nset(KW_BOARD_SOURCES record.c)\n')
        (port / 'kw_board.h').write_text(RECORD_H)
        (port / 'record.c').write_text(RECORD_C)
        limits = boards / 'entry_limits'
        limits.mkdir()
        (limits / 'board.cmake').write_text('set(KW_BOARD_BASE ref_m0_n)\nset(KW_BOARD_SOURCES limits.c)\n'
                                            'set(KW_BOARD_CONFIG KW_CFG_BL1_SIG_REQUIRED=1)\n')
        (limits / 'kw_board.h').write_text(LIMITS_H)
        (limits / 'limits.c').write_text(LIMITS_C)

    def configure(self, board):
        generator = 'Ninja' if shutil.which('ninja') else 'Unix Makefiles'
        return command.run(['cmake', '-S', '.', '-B', '../' + board, '-G', generator, '-DKW_BOARD=' + board,
                            '-DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake'], cwd=self.root)

    def build(self, board):
        if board not in self.builds:
            code, output = self.configure(board)
            self.assertEqual(code, 0, output)
            target = self.root.parent / board
            code, output = command.run(['cmake', '--build', str(target), '-j', '1', '--target', 'image', 'emu_config'])
            self.assertEqual(code, 0, output)
            self.builds[board] = stub.Build(target, target / 'tests' / 'emu' / 'config.txt')
        return self.builds[board]

    def test_missing_main(self):
        code, output = self.configure('entry_missing')
        self.assertNotEqual(code, 0)
        self.assertIn('KW_BOARD_MAIN', output)
        self.assertIn('missing.c', output)

    def entry(self, board, locked=False):
        build = self.build(board)
        storage = stub.Storage(stub.NOR)
        storage.put(3, stub.firmware(build, 3, 'confirmed', size=800))
        uart = stub.firmware(build, 9, size=600)
        start = stub.Start(build, storage, request=REQUEST, files=(uart,))
        start.m.map_mmio(0x40070000, 4, lambda addr, size: int(locked), lambda *args: self.fail('strap write'))
        return start

    def stopped(self, start, request):
        self.assertEqual(start.run(), 'reset')
        self.assertEqual(start.m.faults, [])
        self.assertEqual(start.request(), request)
        self.assertEqual(start.storage.flash.log, [])
        self.assertEqual(start.storage.card.log, [])
        self.assertFalse(start.uart.sent)
        self.assertFalse(start.uart.set_up)

    def booted(self, start, slot, how=1):
        b = start.build
        self.assertEqual(start.run(), 'until')
        self.assertEqual(start.m.faults, [])
        info = start.after()
        self.assertTrue(info['crc_ok'])
        self.assertEqual((info['medium'], info['fw_slot'], info['fw_how']), (stub.NOR, slot, how))
        if slot:
            self.assertEqual(info[f'reject{slot}'], 1)
        self.assertEqual((start.m.primask, start.m.control, start.m.ipsr), (1, 0, 0))
        self.assertEqual(start.m.vtor, start.rom_vtor)
        self.assertEqual(start.m.word(b.data_base), 0)
        self.assertEqual(tuple(start.m.regs[:2]), (b.data_base, stub.JUMP_MAGIC))
        self.assertEqual(start.m.regs[13], b.data_base + 0x4000)
        self.assertEqual(start.m.peek(b.bl1_base, len(b.bin)), b.bin)
        start.m.run(4)
        self.assertEqual(start.m.regs[2], 0x5A)
        return info

    def test_inherited_lock(self):
        self.stopped(self.entry('entry_leaf', locked=True), CONSUMED)

    def test_override_without_boot_services(self):
        # Even a valid command and a valid image must remain untouched until the board asks for boot services.
        self.stopped(self.entry('entry_override'), REQUEST)

    def test_recovery_first(self):
        start = self.entry('entry_leaf')
        self.booted(start, 0, 4)
        self.assertEqual(bytes(start.uart.sent), b'?' * (len(start.files[0]) // 512) + b'K')
        self.assertEqual(start.storage.flash.log, [])
        self.assertEqual(start.storage.card.log, [])

    def test_no_uart(self):
        start = self.entry('entry_base')
        self.assertIsNone(start.uart)
        self.booted(start, 3)
        empty = self.entry('entry_base')
        empty.storage.put(3, bytes([255]) * 512)
        self.assertEqual(empty.run(), 'reset')
        self.assertEqual(empty.m.faults, [])
        self.assertEqual(empty.request(), (stub.REQ_MAGIC, 0xABCD0010, 0x5432FFEF))

    def read_only(self, storage, before):
        self.assertTrue(before == storage.flash.mem, 'changed application-owned storage')
        self.assertFalse([op for op in storage.flash.log if op[0] not in ('read', 'reset')])

    def product_boot(self, image, fallback, slot, mirrored=False):
        b = self.build('custom_m0')
        storage = stub.Storage(stub.NOR)
        storage.put(3, fallback)
        storage.put(4, image)
        if mirrored:
            storage.put(2, image[:512])
        before = bytes(storage.flash.mem)
        start = stub.Start(b, storage)
        info = self.booted(start, slot)
        self.read_only(storage, before)
        self.assertFalse(start.uart.sent)
        return start, info

    def test_unaligned_record(self):
        b = self.build('entry_bytes')
        payload = product_payload(b)[:-1]  # Last byte of the payload is not word aligned either.
        fallback = stub.firmware(b, 50, 'confirmed', size=800)
        for offset in (526, 1023, 0x70000 - len(payload), 0x70001 - len(payload), 0xFFFFFFF0):
            with self.subTest(offset=offset):
                valid = offset + len(payload) <= 0x70000
                image = bytearray([0x71]) * (offset if valid else 526)
                struct.pack_into('<B4I', image, 509, 0x56, offset, len(payload), zlib.crc32(payload), 5)
                if valid:
                    image.extend(payload)
                start = self.entry('entry_bytes')
                start.storage.put(3, fallback)
                start.storage.put(4, image)
                before = bytes(start.storage.flash.mem)
                info = self.booted(start, 4 if valid else 3)
                self.read_only(start.storage, before)
                if valid:
                    self.assertEqual(start.m.peek(b.code_base, len(payload)), payload)
                    self.assertEqual(start.m.peek(b.code_base + len(payload), 1), bytes([stub.FILL]))
                else:
                    self.assertEqual(info['reject4'], 0x18)
                # Slot 2 is read by the NOR alias probe. A request for slot 1 must never reach the driver.
                self.assertNotIn(('read', start.storage.place(1, 0)), start.storage.flash.log)

    def test_pack(self):
        # Independent PRD1 wire values, including the unpadded CRC and the opaque region at block one.
        payload = bytes(range(251)) * 3
        image = pack(payload, version=0x12345678, product=0xA1B2)
        self.assertEqual(struct.unpack_from('<4sHH8I', image),
                         (b'PRD1', 0xA1B2, 0x4B01, 0x12345678, 2, len(payload), 0x10000000, 0x10000000,
                          zlib.crc32(payload), 1, zlib.crc32(image[:36])))
        self.assertEqual(image[40:1024], bytes([255]) * (1024 - 40))
        self.assertEqual(image[1024:], payload.ljust(1024, bytes(1)))
        self.assertEqual(len(pack(bytes(0x1C000), block=672)), 0x70000)
        for size, options in [(7, {}), (0x1C001, {}), (8, {'product': 65536}), (8, {'version': -1}),
                              (8, {'block': 0}), (513, {'block': 895})]:
            with self.subTest(size=size, options=options), self.assertRaises(ValueError):
                pack(bytes(size), **options)

    def test_product(self):
        b = self.build('custom_m0')
        payload = product_payload(b)
        trial = stub.firmware(b, 50, 'trial', size=800)
        for block in (1, 2, 894):  # First possible block, conventional offset and exact end of the slot.
            with self.subTest(block=block):
                image = bytearray(pack(payload, version=7, block=block))
                if block > 1:
                    # A product field coinciding with a KIMG trial record must never cause a write.
                    crc, = struct.unpack_from('<I', image, 124)
                    struct.pack_into('<I', image, 512 + 16, crc ^ stub.K_TRIAL)
                start, _ = self.product_boot(image, trial, 4)
                self.assertEqual(start.m.peek(b.code_base, len(payload)), payload)

    def test_product_rejections(self):
        b = self.build('custom_m0')
        payload = product_payload(b)
        fallback = stub.firmware(b, 50, 'confirmed', size=800)
        _, info = self.product_boot(pack(payload), fallback, 3, mirrored=True)
        self.assertEqual(info['reject4'], 0x10)
        for name, fields, error in [
                ('product', {4: 0x4B010043}, 0x17), ('chip', {4: 0x4B020042}, 0x17), ('flags', {32: 0}, 0x15),
                ('header block', {12: 0}, 0x18), ('past slot', {12: 895}, 0x18), ('wrapped block', {12: 0xFFFFFFFF}, 0x18),
                ('wrapped size', {16: 0xFFFFFFFF}, 0x18), ('zero size', {16: 0}, 0x18),
                ('overlap running BL1', {20: b.bl1_base - 512, 24: b.bl1_base - 512}, 0x18),
                ('vectors past payload', {24: b.code_base + 1024}, 0x18),
                ('header CRC', {}, 0x13), ('payload CRC', {}, 0x21)]:
            with self.subTest(case=name):
                image = bytearray(pack(payload))
                for offset, value in fields.items():
                    struct.pack_into('<I', image, offset, value)
                struct.pack_into('<I', image, 36, zlib.crc32(image[:36]))
                if name == 'header CRC':
                    image[36] ^= 1
                if name == 'payload CRC':
                    image[1024] ^= 1
                start, info = self.product_boot(image, fallback, 3)
                self.assertEqual(info['reject4'], error)
                self.assertEqual(start.m.peek(b.code_base, 800), fallback[4096:4096 + 800])

    def test_product_limits(self):
        b = self.build('entry_limits')
        payload = product_payload(b)[:-1]
        # The KIMG fallback must pass the same hooks. Its marker follows the padded payload.
        fallback = bytearray(stub.firmware(b, 50, 'confirmed', size=len(payload)))
        struct.pack_into('<I', fallback, 28, 7)
        struct.pack_into('<H', fallback, 38, 4)
        crc = zlib.crc32(fallback[:124])
        struct.pack_into('<I', fallback, 124, crc)
        struct.pack_into('<I', fallback, 512, crc ^ stub.K_CONFIRM)
        fallback.extend(b'A..Z'.ljust(512, bytes(1)))

        def check(name, reason=1, *, level=7, sig=4, marker=b'A', offset=1024, load=b.code_base,
                  rom=0, bl1=0, cpu=1, board=b.board):
            with self.subTest(case=name):
                image = bytearray(offset)
                struct.pack_into('<6I3HB', image, 0, offset, len(payload), load, zlib.crc32(payload), level, bl1,
                                 rom, sig, board, cpu)
                image.extend(payload)
                if sig:
                    image.extend(marker + bytes(sig - 2) + b'Z')
                storage = stub.Storage(stub.NOR)
                storage.put(3, fallback)
                storage.put(4, image[:0x70000])
                before = bytes(storage.flash.mem)
                start = stub.Start(b, storage)
                info = self.booted(start, 4 if reason == 1 else 3)
                self.assertEqual(info['reject4'], reason)
                self.assertTrue(info['flags'] & 0x10)  # KW_INFO_F_FW_SIG
                self.read_only(storage, before)
                if reason == 1:
                    self.assertEqual(start.m.peek(load + len(payload) + sig, 1), bytes([stub.FILL]))

        check('at floor')
        check('above floor', level=8)
        check('below floor', 0x1B, level=6)
        check('hook refusal', 0x22, marker=b'X')
        check('required block absent', 0x22, sig=0)
        check('largest permitted block', sig=4096)
        check('block too large', 0x18, sig=4097)
        check('block into running BL1', 0x18, load=b.bl1_base - 800)
        check('block ends at slot boundary', sig=225, offset=0x70000 - 1024)
        check('block past slot', 0x18, sig=226, offset=0x70000 - 1024)
        check('newer ROM required', 0x19, rom=2)
        check('newer BL1 required', 0x1A, bl1=b.version + 1)
        check('unsupported CPU', 0x16, cpu=32)
        check('wrong board', 0x17, board=b.board + 1)

    def test_kimg_pair(self):
        b = self.build('custom_m0')
        for slot in (3, 4):
            with self.subTest(slot=slot):
                images = [stub.firmware(b, 10 if n == slot else 1, 'confirmed', size=800) for n in (3, 4)]
                self.product_boot(images[1], images[0], slot)

        # Only an actual KIMG trial consumes its attempt counter, then the factory image takes over again.
        storage = stub.Storage(stub.NOR)
        trial = stub.firmware(b, 12, 'trial', size=800)
        storage.put(3, stub.firmware(b, 8, 'confirmed', size=800))
        storage.put(4, trial)
        tried = struct.unpack_from('<I', trial, 124)[0] ^ stub.K_TRIED
        expected = bytearray(storage.flash.mem)
        for attempt in range(b.trials):
            self.booted(stub.Start(b, storage), 4, 2)
            struct.pack_into('<I', expected, storage.place(4, 1) + 32 + attempt * 16, tried)
            self.assertTrue(storage.flash.mem == expected)
        self.booted(stub.Start(b, storage), 3)
        self.assertTrue(storage.flash.mem == expected)


if __name__ == '__main__':
    if not shutil.which('arm-none-eabi-gcc'):
        sys.exit(77)
    unittest.main()
