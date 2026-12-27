#!/usr/bin/env python3
"""kw-rom: the ROM starts images from storage (machine code on the simulator).

usage: test_boot.py rom.elf numbers.txt image.bin

S1 cold start with every core of the chip; S4 warm resets with a request in RAM; S5 fall-backs; S7 depth of the
stack over all of these; S8 what loading a large image costs for each byte. Storage is the first medium of the board."""
from bench import FLAG_REQUEST, HOW_CONFIRMED, HOW_LAST_RESORT, HOW_TRIAL, arrived, expect, main
from devices import BOOT_AREAS, NOR, REQ_MAGIC
from mkimg import FIRMWARE, REQUEST, BL1, Image

STACK_LIMIT = 1024                      # the linker script guarantees at least this much
                                        # 링커 스크립트가 최소한 이만큼 보장한다
NOR_WORK, EMMC_WORK = 95, 38            # clocks for a byte beside its time on the line; NOR: SPI controller without a FIFO
                                        # 회선 전송 시간 외에 바이트당 드는 클럭 수다. NOR는 FIFO가 없는 SPI 컨트롤러를 쓴다.
SWITCH_MS = 30                          # a real eMMC takes that long to change the area: EXT_CSD[199]
                                        # 실제 eMMC가 영역을 바꾸는 데 이만큼 걸린다(EXT_CSD[199])


def contract_examples():
    """The image maker against the bytes that the contract prints as E1 and E2."""
    examples = {
        'E1': (FIRMWARE, 0x10000000, 0x00010002, 1, True, 0x20261224,
               '4B494D4701020101000000001000000000000010000000100200010000000000'
               '00000000000000002412262028786C14014B0100', '22DC78BE', '6D9737F5'),
        'E2': (BL1, 0x1001C000, 3, 0, False, 7,
               '4B494D4701010101000000001000000000C0011000C001100300000000000000'
               '000000000000000007000000663F075A014B0000', '46920D0D', 'FFFFFFFF')}
    for name, (type_, load, version, board, confirmed, stamp, head, crc, state) in examples.items():
        payload = (0x20010000).to_bytes(4, 'little') + (load + 9).to_bytes(4, 'little') + bytes.fromhex('FEE7') * 4
        file = Image(type_, payload, load, version, ids=((0x4B01, board),), confirmed=confirmed, stamp=stamp).file
        expect(name, file[:128].hex().upper(), (head + '00' * 72 + crc))
        expect('state record of ' + name, file[512:516].hex().upper(), state)


def cold_start(b):
    """S1: a confirmed BL1 in slot 1 and a confirmed firmware in slot 3, power on, all cores leave reset together."""
    contract_examples()
    c = b.chip
    rig = b.rig(ncores=c.KW_DT_NUM_CPUS)
    if rig.emmc:
        rig.emmc.switch_ms = SWITCH_MS
    bl1, firmware = b.make.bl1(3, size=5000, confirmed=True), b.make.firmware(9, confirmed=True)
    rig.install(b.medium, 1, bl1)
    rig.install(b.medium, 3, firmware)
    rig.boot()
    arrived(rig, bl1, medium=b.medium, bl1_slot=1, bl1_how=HOW_CONFIRMED, reject=(1, 0x11, 0, 0))
    expect('stray writes', rig.stray_writes(bl1), [])
    if rig.host and b.medium == BOOT_AREAS:
        expect('resets of the eMMC controller', rig.host.resets, 1 + c.reset_twice)
    for cpu in rig.m.cores[1:]:
        expect('place of core %d' % cpu.index, rig.m.symbolize(cpu.pc).split('+')[0], 'rom_park')
    return 'jump after %.1f ms, %d of %d cores parked' % (rig.m.steps * 1000 / c.KW_DT_RESET_HZ, len(rig.m.cores) - 1,
                                                         c.KW_DT_NUM_CPUS)


def warm_reset(b):
    """S4: the running firmware asks for one start of the other firmware; then a first BL1 on the direct path."""
    trial = 2 << 2 | 7 << 8 | 0xABCD << 16                  # firmware slot 4, 7 seconds, 16 bits of the firmware's own
                                                            # 펌웨어 slot 4, 7초, 펌웨어 전용 16비트
    kept = trial & ~0xFF
    rig = b.rig()
    old = b.make.firmware(9, confirmed=True, action=REQUEST, arg=trial)
    new = b.make.firmware(10, size=2000)
    rig.install(b.medium, 3, old)
    rig.install(b.medium, 4, new)
    where = {'medium': b.medium, 'reject': (0x11, 0x11, 1, 2)}
    tried = {**where, 'reject': (0x11, 0x11, 2, 1), 'fw_slot': 4, 'fw_how': HOW_TRIAL, 'flags': FLAG_REQUEST}
    rig.boot()
    arrived(rig, old, fw_slot=3, fw_how=HOW_CONFIRMED, req_magic=0, **where)
    expect('end of the run of the old firmware', rig.m.run(10000), 'sysresetreq')
    rig.reset()
    rig.boot()
    arrived(rig, new, req_valid=True, req_cmd=kept, **tried)
    if rig.wdt:
        expect('seconds the watchdog was started with', rig.wdt.armed, [7])
        expect('end of a hanging trial', rig.m.run(8 * b.chip.KW_DT_RESET_HZ), 'watchdog')
    rig.reset()                                             # whatever ended the trial
                                                            # 시험 부팅을 끝낸 원인과 무관하다
    rig.boot()
    arrived(rig, old, fw_slot=3, fw_how=HOW_CONFIRMED, req_valid=True, req_cmd=kept, **where)
    if rig.wdt:                                             # the seconds are still in RAM, but this is no trial
                                                            # 초 단위 시간은 RAM에 남아 있지만 이번에는 시험 부팅이 아니다
        expect('seconds the watchdog was started with in all', rig.wdt.armed, [7])

    rig = b.rig()                                           # a device that has no BL1 yet
                                                            # BL1이 아직 없는 장치
    first = b.make.bl1(1)
    rig.install(b.medium, 1, first)
    rig.install(b.medium, 3, old)
    rig.boot()
    arrived(rig, old, fw_slot=3, fw_how=HOW_CONFIRMED, medium=b.medium, reject=(2, 0x11, 1, 0x11))
    rig.request(1 | 1 << 8)
    rig.reset()
    rig.boot()
    arrived(rig, first, bl1_slot=1, bl1_how=HOW_TRIAL, flags=FLAG_REQUEST, medium=b.medium, reject=(1, 0x11, 0, 0),
            req_cmd=1 << 8)
    if rig.wdt:
        expect('seconds the watchdog was started with', rig.wdt.armed, [1])
        expect('end of a hanging BL1', rig.m.run(2 * b.chip.KW_DT_RESET_HZ), 'watchdog')
    for _ in range(2):
        rig.reset()
        rig.boot()
        arrived(rig, old, fw_slot=3, fw_how=HOW_CONFIRMED, medium=b.medium, reject=(2, 0x11, 1, 0x11))
    expect('magic of the request', rig.shared.req_magic, REQ_MAGIC)
    if rig.wdt:
        expect('seconds the watchdog was started with in all', rig.wdt.armed, [1])
    return 'requested slot once, confirmed slot after the next reset; firmware and first BL1'


def fall_back(b):
    """S5: a damaged newest copy, no usable BL1, one damaged answer of the eMMC, a dead first medium."""
    rig = b.rig()                                           # as example I3 of the contract
                                                            # 규약의 예 I3과 같다
    good, bad = b.make.bl1(3, confirmed=True), b.make.bl1(4, confirmed=True).damaged(4096 + 700)
    rig.install(b.medium, 1, good)
    rig.install(b.medium, 2, bad)
    rig.install(b.medium, 4, b.make.firmware(12).damaged(24))
    rig.boot()
    arrived(rig, good, medium=b.medium, bl1_slot=1, bl1_how=HOW_CONFIRMED, reject=(1, 0x21, 0, 0))

    rig = b.rig()
    firmware = b.make.firmware(5)
    rig.install(b.medium, 1, b.make.bl1(3).damaged(4096))
    rig.install(b.medium, 2, bad)
    rig.install(b.medium, 3, firmware)
    rig.install(b.medium, 4, b.make.firmware(12, min_bl1=1, confirmed=True))
    rig.boot()
    arrived(rig, firmware, medium=b.medium, fw_slot=3, fw_how=HOW_LAST_RESORT, reject=(0x21, 0x21, 1, 0x1A))
    if rig.emmc and b.medium == BOOT_AREAS:                 # one damaged answer, to the first read: the same image starts
                                                            # 첫 읽기의 응답 하나가 손상돼도 같은 이미지가 시작된다
        read = [index for index, _ in rig.emmc.log].index(17)
        rig = b.rig()
        rig.install(b.medium, 1, good)
        rig.install(b.medium, 3, firmware)
        rig.emmc.garble = {read}
        rig.boot()
        arrived(rig, good, medium=b.medium, bl1_slot=1, bl1_how=HOW_CONFIRMED, reject=(1, 0x11, 0, 0))
        expect('identifications', [index for index, _ in rig.emmc.log].count(2), 2)
    if len(b.chip.media) < 2:
        return 'other copy; firmware without BL1 (the board has one medium: no change of medium)'

    rig = b.rig()
    second = b.chip.media[1]
    expect('media of this test', {b.medium, second}, {BOOT_AREAS, NOR})
    if b.medium == NOR:
        rig.nor.absent = True
    else:
        rig.emmc.absent = True
    rig.install(second, 2, good)
    rig.boot()
    arrived(rig, good, medium=second, bl1_slot=2, bl1_how=HOW_CONFIRMED, reject=(0x11, 1, 0, 0))
    return 'other copy; firmware without BL1; second medium after %.0f ms' % (
        rig.m.steps * 1000 / b.chip.KW_DT_RESET_HZ)


def stack(b):
    """S7: the deepest stack of all runs before stays inside the loader data area, with room to spare."""
    depth = max(rig.depth for rig in RIGS)
    if not 0 < depth <= STACK_LIMIT:
        raise AssertionError('%d bytes of stack, %d allowed' % (depth, STACK_LIMIT))
    return '%d of %d bytes in %d runs' % (depth, STACK_LIMIT, len(RIGS))


def cost_of_a_byte(b):
    """S8: a firmware of 60,000 bytes on the direct path; the CRC alone may take 26 clocks per byte.

    The difference to a small firmware leaves out everything that happens once. Of its clocks those are taken off in which a
    byte was on the line of the medium: what stays is the work of the ROM, whatever the reset clock and the dividers are."""
    seen = []
    for size in (2048, 60000):
        rig = b.rig()
        firmware = b.make.firmware(1, size=size, confirmed=True)
        rig.install(b.medium, 3, firmware)
        rig.boot(4)
        arrived(rig, firmware, medium=b.medium, fw_slot=3, fw_how=HOW_CONFIRMED)
        seen.append((rig.m.steps, (rig.nor if b.medium == NOR else rig.host).line_clocks, len(firmware.file)))
    (steps, line, length), (more_steps, more_line, more_length) = seen
    cpu, clocks, bytes_ = rig.m.cores[0], more_steps - steps, more_length - length
    work = (clocks - (more_line - line)) / bytes_
    start = cpu.cycles
    cpu.call(rig.elf.symbol('kw_crc32'), firmware.load, 60000)
    crc = cpu.cycles - start
    if crc > (26 if rig.wdt is None else 33) * 60000:       # the call of a real hook costs the loop some registers
                                                            # 실제 훅을 호출하면 루프에서 레지스터 몇 개를 추가로 쓴다
        raise AssertionError('the CRC of 60000 bytes takes %d clocks' % crc)
    limit = NOR_WORK if b.medium == NOR else EMMC_WORK
    if work > limit:
        raise AssertionError('%.1f clocks of work for each byte, %d are allowed' % (work, limit))
    return '%.1f clocks of work per byte, %.1f of them for the CRC; 60,000 bytes in %.0f ms after the reset' % (
        work, crc / 60000, more_steps * 1000 / b.chip.KW_DT_RESET_HZ)


RIGS = []                               # every board of the cases above, for S7
                                        # S7에 쓸 위 사례의 모든 보드


def remember(case):
    def run(b):
        try:
            return case(b)
        finally:
            RIGS.extend(b.rigs)
    run.__doc__ = case.__doc__
    return run


if __name__ == '__main__':
    main(__doc__, remember(cold_start), remember(warm_reset), remember(fall_back), remember(cost_of_a_byte), stack)
