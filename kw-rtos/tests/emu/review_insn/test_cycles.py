"""Cycle counts of all encodings in the 'cycles' schedule, against table 3-1 of the Technical Reference Manuals of the
Cortex-M0 (DDI 0432C) and the Cortex-M0+ (DDI 0484C): zero wait states, single-cycle multiplier.

An instruction is timed from outside: the number of machine steps until the core starts the next one.
"""
import struct

from . import refmodel
from .world import RAM, Machine, Report

ENTRY, SLOT, SIZE = 0x200, 8, 0x1000
UNSPECIFIED = ('SVC', 'BKPT', 'UDF_T1', 'UDF_T2')  # "depends on core and debug configuration", or no instruction
                                                   # "코어 및 디버그 설정에 따라 다름"이거나 명령이 없다.
WIDE = [(0xF000, 0xF800), (0xF3BF, 0x8F4F), (0xF3BF, 0x8F5F), (0xF3BF, 0x8F6F),
        *((0xF3EF, 0x8000 | sysm) for sysm in (0, 5, 8, 9, 16, 20)), *((0xF380, 0x8800 | sysm) for sysm in (0, 5, 8, 9, 16))]


def manual(name, fields, taken, m0plus):
    """Cycles according to table 3-1."""
    listed = fields.get('register_list', 0).bit_count() + fields.get('M', 0) + fields.get('P', 0)
    if name == 'POP' and fields['P']:
        return listed + (3 if m0plus else 4)
    if name in ('LDM', 'STM', 'PUSH', 'POP'):
        return listed + 1
    if name in ('BL', 'MRS', 'MSR', 'DSB', 'DMB', 'ISB'):
        return 3 if m0plus else 4
    if taken:
        return 2 if m0plus else 3
    return 2 if name.startswith(('LDR', 'STR')) or name == 'hint' and fields['opA'] in (2, 3) else 1


def goes_elsewhere(name, fields, nzcv):
    """Whether the instruction writes the PC."""
    if name == 'B_T1':
        core = refmodel.Core(None)
        core.N, core.Z, core.C, core.V, core.next = nzcv >> 3, nzcv >> 2 & 1, nzcv >> 1 & 1, nzcv & 1, None
        refmodel.B_T1(core, **fields)
        return core.next is not None
    high_bit, low_bits = (next((fields[f] for f in names if f in fields), 0) for names in (('D', 'DN', 'DM'), ('Rd', 'Rdn', 'Rdm')))
    return name in ('B_T2', 'BX', 'BLX') or name in ('MOV_reg_T1', 'ADD_reg_T2', 'ADD_SP_reg_T1') and (high_bit, low_bits) == (1, 7)


def run(out, quick, seed=1):
    report = Report("cycle counts of all encodings, M0 and M0+")
    codes = [(hw,) for hw in range(0xE800)] + WIDE
    image = b''.join(struct.pack(f'<{len(code)}H', *code).ljust(SLOT, b'\0') for code in codes)
    data = struct.pack('<I', ENTRY | 1) * (SIZE // 4)                     # what POP finds: a good return address
        # POP이 읽을 올바른 반환 주소
    for m0plus in (False, True):
        machine = Machine(1, vtor=m0plus, schedule='cycles')
        machine.map_rom(0, struct.pack('<4I', RAM, 0x101, 0x101, 0x101).ljust(ENTRY, b'\0') + image)
        machine.map_ram(RAM, SIZE)
        cpu = machine.cores[0]
        for i, code in enumerate(codes):
            try:
                name, _, fields = refmodel.decode(int.from_bytes(struct.pack(f'>{len(code)}H', *code)), 16 * len(code))
            except (refmodel.Undefined, refmodel.Unpredictable):
                continue
            if name in UNSPECIFIED or name in ('BX', 'BLX') and fields['Rm'] == 13:
                continue
            for nzcv in (0b0000, 0b0100, 0b1010, 0b0001) if name == 'B_T1' else (0,):
                machine.reset()
                if i % 64 == 0:
                    machine.write_bytes(RAM, data)
                cpu.regs[:13] = [ENTRY | 1 if name in ('BX', 'BLX') else RAM + 0x400] * 13
                if name.startswith(('LDR', 'STR')) and 'Rm' in fields:     # the sum of two registers is the address
                    # 두 레지스터 값의 합이 주소다.
                    cpu.regs[fields['Rm']] = 0 if fields['Rm'] != fields['Rn'] else RAM + 0x400 >> 1
                cpu.sp, cpu.lr, cpu.pc, cpu.xpsr = RAM + 0x800, ENTRY | 1, ENTRY + SLOT * i, nzcv << 28 | 1 << 24
                if name == 'hint':                                        # WFI and WFE must not wait: a masked interrupt
                    # 마스킹된 인터럽트가 있어 WFI와 WFE가 기다리면 안 된다.
                    cpu.primask, cpu.event = 1, True                      # is pending, and the event register is set
                        # 인터럽트가 대기 상태이고 이벤트 레지스터도 설정돼 있다.
                    cpu.set_pending(-2)
                before, cycles = cpu.steps, 0
                while cpu.steps < before + 2:
                    machine.step()
                    cycles += 1
                    assert cpu.steps > before + 1 or not cpu.fault_reason, cpu.report("unexpected fault")
                report.checks += 1
                want = manual(name, fields, goes_elsewhere(name, fields, nzcv), m0plus)
                if cycles - 1 != want:
                    report.mismatch(f"{name} on the {'M0+' if m0plus else 'M0'}",
                                    f"{' '.join(f'{hw:04x}' for hw in code)}, NZCV {nzcv:04b}: {cycles - 1} cycles, manual {want}")
    return [report]
