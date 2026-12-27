#!/usr/bin/env python3
"""kw-rom: a derived chip or a silicon revision against the chip it is derived from: both ROMs, on the same board, get the
same images (machine code on the simulator), and their code is compared.

usage: test_derivative.py rom.elf numbers.txt image.bin rom_base.elf numbers_base.txt objdump

A revision has the chip id of its base: the same images run on both, and only its ROM version and its errata differ. A
derived chip has an id of its own."""
import re
import struct
import subprocess

from bench import HOW_CONFIRMED, Bench, NotHere, arrived, expect, main
from devices import Numbers


def base_of(b):
    return Bench(b.base_rom, Numbers(b.base_numbers), b.make.code)


def start(bench, *images):
    """Installs the images as firmware slots 3 and 4 and returns the board at the jump."""
    rig = bench.rig()
    for slot, image in enumerate(images, 3):
        rig.install(bench.medium, slot, image)
    rig.boot()
    return rig


def revision(b):
    """REV: a silicon revision differs from its base in the ROM version and in its errata, and nowhere else."""
    base = base_of(b)
    new, old = vars(b.chip), vars(base.chip)
    if new['KW_DT_CHIP_ID'] != old['KW_DT_CHIP_ID']:
        raise NotHere('this chip has another id than its base: a derived chip')
    changed = sorted(n for n in new if n[0] != '_' and new[n] != old[n])
    errata = [n for n in changed if '_ERRATUM_' in n]
    expect('numbers that differ from the base', changed, errata + ['KW_DT_ROM_VERSION'])

    both, only_new = b.make.firmware(1, confirmed=True), b.make.firmware(2, confirmed=True, min_rom=new['KW_DT_ROM_VERSION'])
    for bench, image, reject in ((base, both, 0x19), (b, only_new, 1)):
        rig = start(bench, both, only_new)
        arrived(rig, image, medium=b.medium, fw_slot=3 + (image is only_new), fw_how=HOW_CONFIRMED)
        expect('reject code of slot 4', rig.shared.reject[3], reject)

    size = new['KW_DT_ROM_SIZE']
    for bench, numbers in ((b, new), (base, old)):
        record = struct.unpack('<3I', bench.rig().m.read_bytes(size - 16, 12))
        expect('end record', record, (0x4D4F524B, numbers['KW_DT_CHIP_ID'] << 16 | numbers['KW_DT_ROM_VERSION'], size))
    a, z = functions(b, b.rom), functions(b, b.base_rom)
    expect('names of the functions', sorted(a), sorted(z))
    differ = sorted(f for f in a if a[f] != z[f])
    allowed = {'rom_main', 'rom_boot_pair'}                         # they contain the ROM version
        # ROM 버전을 담고 있다
    if errata:
        if not set(differ) - allowed:
            raise AssertionError('no code differs although %s is set' % ', '.join(errata))
        twice = [re.fullmatch(r'KW_DT_(\w+)_ERRATUM_RESET_TWICE', n) for n in errata]
        allowed |= {m[1].lower() + '_init' for m in twice if m}     # the function init of the driver that has it
            # 해당 드라이버의 init 함수
    if set(differ) - allowed:
        raise AssertionError('code of %s differs' % ', '.join(set(differ) - allowed))
    return 'ROM version %d, base %d; errata: %s; code that differs: %s' % (
        new['KW_DT_ROM_VERSION'], old['KW_DT_ROM_VERSION'], ', '.join(errata) or 'none', ', '.join(differ))


def functions(b, elf):
    """Name -> instructions and data without addresses, so that code which only moved compares as equal."""
    listing = subprocess.run([b.objdump, '-d', '-j', '.text', elf], capture_output=True, text=True,
                             check=True, timeout=600).stdout
    result, name = {}, None
    for line in listing.splitlines():
        head = re.match(r'[0-9a-f]+ <(.+)>:', line)
        if head:
            name = head[1]
            result[name] = []
            continue
        row = re.match(r'\s*[0-9a-f]+:\t([0-9a-f ]+?)\s*\t(.*)', line)
        if row and name:
            text = re.sub(r'\b[0-9a-f]+ (<[\w.]+(\+0x[0-9a-f]+)?>)', r'\1', row[2])
            result[name].append(re.sub(r'@ \(.*', '', text))
    return {name: [re.sub(r'\.word\s+0x0000[0-9a-f]{4}$', '.word <ROM>', t) for t in body]
            for name, body in result.items()}                       # literals that point into the ROM
                # ROM 안을 가리키는 리터럴


def derived(b):
    """DER: a derived chip takes images made for it, refuses those for its base alone, and uses its own memory."""
    base = base_of(b)
    new, old = b.chip, base.chip
    if new.KW_DT_CHIP_ID == old.KW_DT_CHIP_ID:
        raise NotHere('this chip has the id of its base: a silicon revision')
    ids = ((old.KW_DT_CHIP_ID, 0), (new.KW_DT_CHIP_ID, 0))
    both, for_base = b.make.firmware(1, confirmed=True, ids=ids), base.make.firmware(2, confirmed=True)
    for bench, image, reject in ((base, for_base, 1), (b, both, 0x17)):
        rig = start(bench, both, for_base)
        arrived(rig, image, medium=b.medium, fw_slot=3 + (image is for_base), fw_how=HOW_CONFIRMED)
        expect('reject code of slot 4', rig.shared.reject[3], reject)
    if new.KW_DT_CODE_RAM_SIZE >= old.KW_DT_CODE_RAM_SIZE:
        return 'identity'
    high = base.make.bl1(5, confirmed=True, ids=ids)                # loads behind the end of the smaller code RAM
        # 더 작은 코드 RAM의 끝을 지나 로드한다
    for bench, reject in ((base, 1), (b, 0x18)):
        rig = bench.rig()
        rig.install(b.medium, 1, high)
        rig.install(b.medium, 3, both)
        rig.boot()
        expect('reject code of slot 1', rig.shared.reject[0], reject)
    return 'one image with both ids starts on both; image for 0x%04X: reject 0x17; image outside its RAM: 0x18' % (
        old.KW_DT_CHIP_ID)


if __name__ == '__main__':
    main(__doc__, revision, derived, more=('base_rom', 'base_numbers', 'objdump'))
