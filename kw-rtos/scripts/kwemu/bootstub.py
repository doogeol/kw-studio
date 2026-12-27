"""The start of a firmware without a ROM program: what the boot contract says a firmware finds in the shared block and in the
registers of core 0 (include/kw/boot_share.h has the numbers).

For everything that puts an image into code RAM and starts it there. Without a block the firmware runs on one core and says
nothing about it. It loads nothing and is no loader. The tests in tests/emu/kernel/ run behind a real program at address 0
instead (tests/target/kernel/stub.S), which has a relay for exceptions and gates for the other cores.

    elf = m.load_elf(image)
    m.reset(vector_table=elf.symbol('kw_vectors'))      # every core starts in the image and parks itself
    bootstub.prepare(m, cores=len(m.cores), reason=bootstub.POWER_ON)
"""
import zlib

POWER_ON, WATCHDOG, SOFTWARE = 1, 3, 4                          # KW_BOOT_RESET_*
                                                                # KW_BOOT_RESET_* 값
INFO, INFO_SIZE, REQUEST = 4, 32, 36                            # offsets in the block
                                                                # 블록 안의 오프셋
# name: (offset in the information block, size)
FIELDS = {'version': (0, 4), 'rom': (4, 4), 'medium': (8, 1), 'reset': (9, 1), 'cores': (10, 1), 'flags': (11, 1),
          'bl1_slot': (12, 1), 'bl1_how': (13, 1), 'fw_slot': (14, 1), 'fw_how': (15, 1), 'reject': (16, 4),
          'bl1_version': (20, 4), 'clk_hz': (24, 4), 'crc': (28, 4)}
REQUEST_MAGIC, JUMP_MAGIC = 0x3151524B, 0x4342574B
F_REQ, MEDIUM_STREAM, HOW_STREAM = 1, 4, 4


def share_of(machine):
    """Address of the shared block: that of the firmware, the last ELF file loaded that has one."""
    for elf in reversed(machine.elfs):
        at = elf.symbol('__kw_boot_share')
        if at is not None:
            return at
    raise ValueError('no ELF file with the symbol __kw_boot_share is loaded')


def write_info(machine, share, base=bytes(INFO_SIZE), **fields):
    """Writes the information block: `base`, 32 bytes, with other values in the fields. The CRC fits unless `crc` is given."""
    block = bytearray(base)
    for name, value in fields.items():
        at, size = FIELDS[name]
        block[at:at + size] = value.to_bytes(size, 'little')
    if 'crc' not in fields:
        at = FIELDS['crc'][0]
        block[at:] = zlib.crc32(block[:at]).to_bytes(4, 'little')
    machine.write_bytes(share + INFO, block)


def take_request(machine, share, power_on):
    """The request as the ROM leaves it. True if it had bits for the ROM."""
    magic, cmd, check = (machine.read32(share + REQUEST + i) for i in (0, 4, 8))
    if power_on:                                                # RAM has lost it; what is there is not a request
                                                                # RAM에서 사라졌다. 지금 든 값은 요청이 아니다.
        machine.write_bytes(share + REQUEST, bytes(12))
    elif magic != REQUEST_MAGIC or check != cmd ^ 0xFFFFFFFF:
        machine.write32(share + REQUEST, 0)
    else:
        machine.write32(share + REQUEST + 4, cmd & ~0xFF)       # these bits act in one start; the seconds stay for a loader
                                                                # 이 비트는 한 번 기동할 때만 적용한다. 초 단위 값은 로더에 남겨
                                                                # 둔다.
        machine.write32(share + REQUEST + 8, ~(cmd & ~0xFF))
        return cmd & 0xFF != 0
    return False


def prepare(machine, cores, reason, chip_id=0x4B7F, rom_version=1):
    """Call it before every start, after machine.reset(). cores: those of the chip that is emulated. reason: POWER_ON for the
    first start, SOFTWARE after a reset that the firmware has asked for, WATCHDOG after one by an emulated watchdog; RAM is
    as the run before has left it."""
    share = share_of(machine)
    machine.write32(share, 0)                                   # relay word: no table yet
                                                                # 중계 워드에 아직 테이블이 없다.
    asked = take_request(machine, share, reason == POWER_ON)
    write_info(machine, share, version=1, rom=chip_id << 16 | rom_version, medium=MEDIUM_STREAM, reset=reason, cores=cores,
               flags=F_REQ if asked else 0, fw_how=HOW_STREAM)
    core = machine.cores[0]
    core.regs[0], core.regs[1] = share, JUMP_MAGIC
