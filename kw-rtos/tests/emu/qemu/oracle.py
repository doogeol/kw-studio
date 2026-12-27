#!/usr/bin/env python3
"""The instruction and exception cases of tests/emu/v7m, whose expected values come from the ARMv7-M manual, on QEMU instead
of on scripts/kwemu: a second, independent opinion on every case.

  oracle.py [--full] [--out DIR] [-k MODULE] [--known FILE] [--seed N]

The modules of tests/emu/v7m see an object with the interface of kwemu.Machine, as far as they use it. Behind it is one
QEMU (machine mps2-an511, Cortex-M3), driven through its debugger port: registers and memory are written, an instruction is
stepped or the program runs until it writes to the port of the case. What a debugger port cannot do is not asked: cycle
counts, schedules, events at a step.

Every case that ends differently is printed, unless the file oracle.known beside this one has a pattern for it: there stands,
for each kind of difference, who is right by the manual. One defect of QEMU is not asked at all, because it makes every
random script that meets it useless: MSR FAULTMASK in the handler of NMI or HardFault, which the manual ignores there
(B5.2.3), and which QEMU 11.2 carries out.

Exit status: 0 good, 1 there is a new difference, 77 no qemu-system-arm or no arm-none-eabi-gcc."""
import argparse
import importlib
import os
import re
import resource
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

# Not the machine of the board qemu_m3 (mps2-an385): this one has the same CPU, but 64 interrupt lines instead of 32, and its
# RAM at 0x20000000 has the 128 KB of the cases, with nothing behind it. So the cases at the end of the RAM can be asked, too.
# qemu_m3 보드의 머신(mps2-an385)과 CPU는 같지만 인터럽트 라인이 32개 대신 64개다. 0x20000000의 RAM도 사례에 필요한 128 KB이고 그
# 뒤에 아무것도 없어 RAM 끝의 사례까지 시험할 수 있다.
QEMU, MACHINE = 'qemu-system-arm', 'mps2-an511'
MODULES = ('test_cases', 'test_encodings', 'test_faults', 'test_returns', 'test_priority', 'test_mpu')
NAMES = [f'r{i}' for i in range(13)] + ['sp', 'lr', 'pc', 'xpsr']
SYSTEM = {'msp': 26, 'psp': 27, 'primask': 28, 'control': 29, 'basepri': 30, 'faultmask': 31}
# Sets the registers that a debugger cannot write: in RAM that no case knows, for the MPU cases at the end of their code region.
# 디버거가 쓸 수 없는 레지스터를 설정한다. 어떤 사례도 쓰지 않는 RAM을 쓰며 MPU 사례에서는 코드 영역 끝에 둔다.
STUBS = {False: 0x0043F000, True: 0x0001FF00}
STUB_CODE = bytes.fromhex(                      # msr msp, r0; msr psp, r1; msr primask, r3; msr control, r2; isb; b .
                                                # 명령 순서는 msr msp, r0 다음 msr psp, r1, msr primask, r3, msr control, r2, isb,
                                                # b .이다.
    '80f30888' '81f30988' '83f31088' '82f31488' 'bff36f8f' 'fee7')
RAISE = 0x20                                    # behind it: svc #0; b .; and its handler: movs r0, #0; msr control, r0; isb; bx lr
                                                # 그 뒤에는 svc #0과 b .이 온다. 핸들러는 movs r0, #0 다음 msr control, r0, isb,
                                                # bx lr 순이다.
RAISE_CODE = bytes.fromhex('00df' 'fee7' '0020' '80f31488' 'bff36f8f' '7047')
RUN_LIMIT = 1.0                                 # seconds of CPU that QEMU may take for a case; the longest needs milliseconds
                                                # QEMU가 사례 하나에 쓸 수 있는 CPU 시간(초)이다. 가장 긴 것도 밀리초 단위다.
STOPS = 5000                                    # reports of one case to its device
                                                # 한 사례가 장치에 보내는 보고 수
WALL = 900.0                                    # seconds that a process may be paused from outside
                                                # 외부에서 프로세스를 일시 정지할 수 있는 시간(초)


class Lost(Exception):
    """QEMU does not answer."""


class Port:
    """The debugger protocol of QEMU over a socket."""

    def __init__(self, folder, bits=3):
        self.folder, self.bits, path = folder, bits, os.path.join(folder, 'gdb')
        if os.path.exists(path):
            os.unlink(path)

        def limits():
            resource.setrlimit(resource.RLIMIT_CPU, (600, 601))
        self.process = subprocess.Popen(
            [QEMU, '-M', MACHINE, '-display', 'none', '-monitor', 'none', '-serial', 'null', '-parallel', 'none', '-nic', 'none',
             '-global', f'armv7m.num-prio-bits={bits}', '-S', '-gdb', f'unix:path={path},server=on,wait=off'],
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True, preexec_fn=limits)
        for _ in range(400):
            try:
                self.socket = socket.socket(socket.AF_UNIX)
                self.socket.connect(path)
                break
            except OSError:
                self.socket.close()
                time.sleep(0.05)
        else:
            self.close()
            raise Lost('no debugger port')
        self.data = b''
        self.ask('qSupported:xmlRegisters=arm')
        self.ask('qXfer:features:read:target.xml:0,ffb')    # from here on QEMU knows the registers of an M-profile CPU
                                                            # 여기부터 QEMU가 M 프로파일 CPU의 레지스터를 인식한다.

    def close(self):
        try:
            os.killpg(self.process.pid, signal.SIGKILL)
        except (ProcessLookupError, PermissionError):
            pass
        self.process.wait()

    def send(self, text):
        data = text.encode()
        self.socket.sendall(b'$%s#%02x' % (data, sum(data) & 0xFF))

    def cpu(self):
        """Seconds of CPU that QEMU has taken."""
        text = subprocess.run(['ps', '-o', 'time=', '-p', str(self.process.pid)], capture_output=True, text=True, timeout=60).stdout
        return sum(float(x) * 60 ** i for i, x in enumerate(reversed(text.strip().replace('-', ':').split(':')))) if text.strip() else 0.0

    def answer(self, limit=None):
        """The next packet, or None when QEMU has worked for `limit` seconds without one. A process that is paused does not
        work, so the clock on the wall says nothing."""
        begin, patience, before = time.monotonic(), min(limit or 0.5, 0.5), None
        while True:
            start = self.data.find(b'$')
            stop = self.data.find(b'#', start)
            if start >= 0 and 0 <= stop <= len(self.data) - 3:
                text, self.data = self.data[start + 1:stop], self.data[stop + 3:]
                self.socket.sendall(b'+')
                return text.decode('latin-1')
            self.socket.settimeout(patience)
            try:
                more = self.socket.recv(65536)
            except (TimeoutError, socket.timeout):
                now = self.cpu()
                before = now if before is None else before
                if time.monotonic() - begin > WALL or limit is not None and now - before > limit:
                    return None
                continue
            if not more:
                raise Lost('QEMU has ended')
            self.data += more

    def ask(self, text):
        self.send(text)
        reply = self.answer()
        if reply is None:
            raise Lost(f'no answer to {text[:40]}')
        return reply

    def stop(self):
        """Interrupts a program that runs."""
        self.socket.sendall(b'\x03')
        if self.answer() is None:
            raise Lost('the program cannot be stopped')


class Registers(list):
    """regs[0..15] of a Core; an assignment marks them as changed."""

    def __init__(self, core, values):
        super().__init__(values)
        self.core = core

    def __setitem__(self, index, value):
        super().__setitem__(index, value)
        self.core.changed = True


class Core:
    """What the modules use of kwemu.Cpu."""

    def __init__(self, machine):
        self.machine, self.port = machine, machine.port
        self.index, self.steps, self.cycles = 0, 0, 0
        self.forget()

    def forget(self):
        self.values, self.flags, self.system, self.changed, self.wanted = None, None, {}, False, {}

    def load(self):
        if self.values is None:
            words = struct.unpack('<17I', bytes.fromhex(self.port.ask('g')[:136]))
            self.values, self.flags, self.changed = Registers(self, words[:16]), words[16], False

    def flush(self):
        """Everything that was assigned goes to QEMU; the system registers first, by a few instructions in the stub."""
        if self.wanted:
            self.regain_privilege()
            now = {name: self.wanted.get(name, self.get(name)) for name in ('msp', 'psp', 'control', 'primask')}
            self.load()
            values, flags = list(self.values), self.flags
            self.port.ask('G' + struct.pack('<17I', now['msp'], now['psp'], now['control'], now['primask'], *([0] * 9), now['msp'] or 4,
                                            0, self.machine.stub, 0x01000000).hex())
            self.port.ask(f'Z0,{self.machine.stub + 20:x},2')
            self.port.send('c')
            if self.port.answer() is None:
                raise Lost('the stub does not end')
            self.port.ask(f'z0,{self.machine.stub + 20:x},2')
            if 'sp' not in self.assigned:
                values[13] = now['psp'] if now['control'] & 2 else now['msp']
            self.system, self.wanted, self.values, self.flags, self.changed = {}, {}, Registers(self, values), flags, True
        if self.changed:
            self.port.ask('G' + struct.pack('<17I', *self.values, self.flags).hex())
            self.changed = False
        self.assigned = set()

    assigned = set()

    def regain_privilege(self):
        """Unprivileged code cannot write CONTROL, not in the stub either: the handler of an SVC does it. The vector table is
        at address 0 in every case that comes here, and a debugger reaches the system registers no more than the CPU does."""
        if 'control' not in self.wanted or self.wanted['control'] & 1:
            return
        words = struct.unpack('<17I', bytes.fromhex(self.port.ask('g')[:136]))
        control = struct.unpack('<I', bytes.fromhex(self.port.ask(f'p{SYSTEM["control"]:x}')[:8]))[0]
        if not control & 1 or words[16] & 0x1FF:
            return
        call, vector = self.machine.stub + RAISE, 4 * 11
        before = self.machine.read32(vector)
        self.machine.write32(vector, call + 4 | 1)
        self.port.ask('G' + struct.pack('<17I', *words[:13], 0x20003F00, 0, call, 0x01000000).hex())
        self.port.ask(f'Z0,{call + 2:x},2')
        self.port.send('c')
        if self.port.answer() is None:
            raise Lost('the SVC does not return')
        self.port.ask(f'z0,{call + 2:x},2')
        self.machine.write32(vector, before)
        self.port.ask('G' + struct.pack('<17I', *words).hex())
        self.system = {}

    def get(self, name):
        if name in self.wanted:
            return self.wanted[name]
        if name not in self.system:
            self.system[name] = struct.unpack('<I', bytes.fromhex(self.port.ask(f'p{SYSTEM[name]:x}')[:8]))[0]
        return self.system[name]

    def want(self, name, value):
        self.load()
        self.wanted[name] = value & 0xFFFFFFFF
        if name == 'control' or name in ('msp', 'psp'):
            self.assigned = self.assigned - {'sp'}

    @property
    def regs(self):
        self.load()
        return self.values

    @regs.setter
    def regs(self, values):
        self.load()
        self.values, self.changed = Registers(self, [v & 0xFFFFFFFF for v in list(values)[:16]]), True
        self.values += [0] * (16 - len(self.values))
        self.put_sp(self.values[13])

    pc = property(lambda self: self.regs[15], lambda self, value: self.regs.__setitem__(15, value & ~1))
    lr = property(lambda self: self.regs[14], lambda self, value: self.regs.__setitem__(14, value))
    sp = property(lambda self: self.regs[13], lambda self, value: self.put_sp(value))
    msp = property(lambda self: self.get('msp'), lambda self, value: self.want('msp', value))
    psp = property(lambda self: self.get('psp'), lambda self, value: self.want('psp', value))
    control = property(lambda self: self.get('control'), lambda self, value: self.want('control', value))
    primask = property(lambda self: self.get('primask'), lambda self, value: self.want('primask', value))

    def put_sp(self, value):
        """regs[13] is the stack pointer that is selected."""
        self.regs[13] = value
        self.wanted['psp' if self.get('control') & 2 else 'msp'] = value
        self.assigned = self.assigned | {'sp'}

    @property
    def xpsr(self):
        self.load()
        return self.flags

    @xpsr.setter
    def xpsr(self, value):
        self.load()
        self.flags, self.changed = value, True

    def reset(self, vector_table=0):
        self.machine.reset()

    def set_pending(self, irq):
        self.flush()                            # now: once an interrupt is pending the stub would run into it
                                                # 지금 처리한다. 인터럽트가 대기 상태가 되면 스텁이 그 인터럽트로 진입하기
                                                # 때문이다.
        self.machine.write32(0xE000E200 + 4 * (irq // 32), 1 << irq % 32)

    def call(self, address, *args, sp=None):
        """Runs a function up to its return and gives r0."""
        self.load()
        saved, flags = list(self.values), self.flags
        values = list(saved)
        values[:len(args)] = [a & 0xFFFFFFFF for a in args]
        values[13], values[14], values[15] = sp or saved[13], self.machine.stub + 20 | 1, address & ~1
        self.values, self.changed, self.flags = Registers(self, values), True, 0x01000000
        self.flush()
        self.port.ask(f'Z0,{self.machine.stub + 20:x},2')
        self.port.send('c')
        if self.port.answer(RUN_LIMIT) is None:
            self.port.stop()
        self.port.ask(f'z0,{self.machine.stub + 20:x},2')
        self.values = None
        result = self.regs[0]
        self.values, self.changed, self.flags = Registers(self, saved), True, flags
        self.system = {}
        return result


class QemuMachine:
    """What the modules use of kwemu.Machine. One QEMU serves all of them, one after the other."""
    port = None
    watched = []                                # (base, size) of the watchpoints that QEMU has
                                                # QEMU에 설정된 감시점의 (시작 주소, 크기)

    def __init__(self, ncores=1, **options):
        from v7m.world import EmuError
        self.error = EmuError
        if ncores != 1 or options.get('schedule', 'lockstep') != 'lockstep':
            raise unsupported('several cores, or another schedule')
        if options.get('prio_bits', 3) != QemuMachine.port.bits:
            QemuMachine.port.close()
            QemuMachine.port, QemuMachine.watched = Port(QemuMachine.port.folder, options.get('prio_bits', 3)), []
        self.port, self.stub = QemuMachine.port, STUBS[bool(options.get('mpu'))]
        self.devices, self.reason, self.written, self.rom = [], None, [], None
        while QemuMachine.watched:              # those of the machine before
                                                # 이전 머신의 값
            self.port.ask('z2,{:x},{:x}'.format(*QemuMachine.watched.pop()))
        self.cores = [Core(self)]
        self.reset()
        self.write_bytes(0, bytes(0x4000))
        self.write_bytes(self.stub, STUB_CODE + bytes(RAISE - len(STUB_CODE)) + RAISE_CODE)

    # ---- memory
    # ---- 메모리
    def map_rom(self, base, size, fill=0):
        """The machine has RAM there. While a single instruction is stepped a watchpoint keeps its stores away from the
        program; not while a program runs, because QEMU is slow when it takes code from a watched page."""
        self.rom = base, size

    def watch(self, base, size):
        if self.port.ask(f'Z2,{base:x},{size:x}') != 'OK':
            raise Lost('no watchpoint')
        QemuMachine.watched.append((base, size))

    def map_ram(self, base, size, fill=0):
        self.write_bytes(base, bytes([fill]) * size)

    def map_mmio(self, base, size, read=None, write=None):
        self.devices.append((base, size, write))
        self.watch(base, size)

    def load_elf(self, path):
        from kwemu import Elf
        elf = Elf(path)
        for address, data in elf.loadable():
            self.write_bytes(address, data)
            self.written.append((address, bytes(data)))
        return elf

    def read_bytes(self, address, size):
        out = bytearray()
        while len(out) < size:
            n = min(4096, size - len(out))
            reply = self.port.ask(f'm{address + len(out):x},{n:x}')
            if reply.startswith('E'):
                raise self.error(f'no memory at {address + len(out):#x}')
            out += bytes.fromhex(reply)
        return bytes(out)

    def write_bytes(self, address, data):
        if len(data) > 256:                     # programs without an ELF file and fresh memory: what another QEMU would need
                                                # ELF 파일 없이 실행하는 프로그램과 새 메모리다. 다른 QEMU에 필요한 항목이다.
            self.written.append((address, bytes(data)))
        for i in range(0, len(data), 4096):
            part = bytes(data[i:i + 4096])
            if self.port.ask(f'M{address + i:x},{len(part):x}:{part.hex()}') != 'OK':
                raise self.error(f'no memory at {address + i:#x}')

    def read32(self, address):
        return struct.unpack('<I', self.read_bytes(address, 4))[0]

    def write32(self, address, value):
        self.write_bytes(address, struct.pack('<I', value & 0xFFFFFFFF))

    # ---- control
    # ---- 제어
    @property
    def steps(self):
        return self.cores[0].steps

    def at(self, step, action):
        raise unsupported('an event at a step')

    def set_schedule(self, *_):
        raise unsupported('another schedule')

    def reset(self, vector_table=0):
        core = self.cores[0]
        self.port.ask('qRcmd,' + b'system_reset'.hex())
        core.forget()
        for _ in range(200):                    # the reset is done by the main loop of QEMU, a moment later
                                                # 잠시 뒤 QEMU의 메인 루프가 리셋을 처리한다.
            if self.port.ask('g')[60 * 2 - 8:60 * 2] is not None and core.get('msp') == self.read32(0) & ~3 and core.pc == self.read32(4) & ~1:
                break
            core.forget()
            time.sleep(0.002)
        core.forget()

    def stop(self, reason):
        self.reason = reason

    def again(self):
        """QEMU ends when its CPU locks up. A new one, with the same memory and watchpoints."""
        QemuMachine.port.close()
        QemuMachine.port = self.port = self.cores[0].port = Port(self.port.folder, self.port.bits)
        self.cores[0].forget()
        for base, size in QemuMachine.watched:
            self.port.ask(f'Z2,{base:x},{size:x}')
        for address, data in list(self.written):
            for i in range(0, len(data), 4096):
                self.port.ask(f'M{address + i:x},{len(data[i:i + 4096]):x}:{data[i:i + 4096].hex()}')
        self.write_bytes(self.stub, STUB_CODE + bytes(RAISE - len(STUB_CODE)) + RAISE_CODE)
        self.reset()

    def step(self):
        core = self.cores[0]
        core.flush()
        if self.rom:
            self.port.ask('Z2,{:x},{:x}'.format(*self.rom))
        self.port.send('s')
        try:
            reply = self.port.answer(RUN_LIMIT)
            if reply is None:
                raise Lost('a step does not end')
        except Lost:
            self.again()
            raise self.error('lockup') from None
        if self.rom:
            self.port.ask('z2,{:x},{:x}'.format(*self.rom))
        core.steps += 1
        core.forget()
        if 'watch:' in reply:
            if self.rom and int(reply.split('watch:')[1].split(';')[0], 16) == self.rom[0]:
                raise self.error('store into the ROM, which is no more than device memory here')
            self.store()

    def store(self):
        """QEMU stops in front of a store that is watched, and names the watchpoint, not the address. Decodes the store,
        gives its value to the device and lets it happen."""
        core = self.cores[0]
        first, second = struct.unpack('<2H', self.read_bytes(core.pc, 4))
        if first & 0xFFF0 == 0xF8C0:                                            # STR.W Rt, [Rn, #imm12]
            # STR.W Rt, [Rn, #imm12] 명령
            value, address = core.regs[second >> 12], core.regs[first & 15] + (second & 0xFFF)
        elif first & 0xFFF0 == 0xF840 and not second & 0x0FC0:                  # STR.W Rt, [Rn, Rm, LSL #n]
            # STR.W Rt, [Rn, Rm, LSL #n] 명령
            value, address = core.regs[second >> 12], core.regs[first & 15] + (core.regs[second & 15] << (second >> 4 & 3))
        elif first & 0xF800 == 0x6000:                                          # STR Rt, [Rn, #imm5]
            # STR Rt, [Rn, #imm5] 명령
            value, address = core.regs[first & 7], core.regs[first >> 3 & 7] + 4 * (first >> 6 & 31)
        elif first & 0xFE00 == 0x5000:                                          # STR Rt, [Rn, Rm]
            # STR Rt, [Rn, Rm] 명령
            value, address = core.regs[first & 7], core.regs[first >> 3 & 7] + core.regs[first >> 6 & 7]
        else:
            raise self.error(f'store at {core.pc:#x} not understood: {first:#06x} {second:#06x}')
        for base, size, write in self.devices:
            if base <= address < base + size and write:
                write(address, 4, value, 0)
            self.port.ask(f'z2,{base:x},{size:x}')
        self.port.send('s')
        if self.port.answer() is None:
            raise Lost('a step does not end')
        core.forget()
        for base, size, _ in self.devices:
            self.port.ask(f'Z2,{base:x},{size:x}')

    def run(self, steps=0, until=None):
        core = self.cores[0]
        limit = RUN_LIMIT if steps > 1000 else RUN_LIMIT / 50   # a case that counts steps wants to see where it is then
                                                                # 단계 수를 세는 사례에서는 그때 위치를 확인해야 한다.
        self.reason, stops = None, 0
        if until is not None:
            core.flush()
            self.port.ask(f'Z0,{until & ~1:x},2')
        while self.reason is None:
            core.flush()
            self.port.send('c')
            try:
                reply = self.port.answer(limit)
            except Lost:
                self.again()
                raise self.error('lockup') from None
            if reply is None:
                self.port.stop()
            if until is not None and (reply is None or 'watch:' not in reply):
                self.port.ask(f'z0,{until & ~1:x},2')
            core.forget()
            if reply is None:
                return 'max_steps'
            if until is not None and 'watch:' not in reply:
                return 'until'
            stops += 1
            if 'watch:' not in reply or stops > STOPS:
                raise self.error(f'stop {stops} at {core.pc:#x}: {reply[:60]}')
            self.store()
        core.steps += 1
        return self.reason


NOT_ASKED = 'not asked of QEMU: '


def unsupported(what):
    """For a case that needs something that only the simulator of this tree has."""
    from v7m.world import EmuError
    return EmuError(NOT_ASKED + what)


def attempt(group, what, action):
    """As in v7m/rig.py; a record that is not there may end a case in any way."""
    try:
        action()
    except Lost:
        raise
    except Exception as error:                                                  # noqa: BLE001
        group.check(False, f"{what}: {type(error).__name__}: {getattr(error, 'reason', error)}")


def no_faultmask_in_hardfault(module):
    """The defect of QEMU that the text at the top names: out of the scripts of the priority cases."""
    make = module.random_scripts

    def scripts(*args, **more):
        made = make(*args, **more)
        for number in module.NMI, module.HARD:
            made[number] = [action for action in made[number] if action != ('faultmask', 1)]
        return made
    module.random_scripts = scripts


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--full', action='store_true', help='every case; default: the quick selection')
    p.add_argument('--out', help='directory for what is assembled; default: a temporary one')
    p.add_argument('-k', dest='only', default='', help='only modules whose name contains this')
    p.add_argument('--seed', type=int, default=1)
    p.add_argument('--known', default=os.path.join(HERE, 'oracle.known'), help='file with the known differences')
    p.add_argument('--show', type=int, default=20, help='messages printed for each group')
    a = p.parse_args()
    for tool in (QEMU, 'arm-none-eabi-gcc'):
        if not shutil.which(tool):
            print(f'no {tool}')
            return 77
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))       # so that QEMU ends, too
                                                                # QEMU도 종료되게 한다.
    from v7m import world
    rig = importlib.import_module('v7m.rig')
    rig.attempt = attempt                                       # before a module takes the other one
                                                                # 한 모듈이 다른 모듈을 가져가기 전
    world.machine = lambda ncores=1, **options: QemuMachine(ncores, **{world.OPTIONS.get(n, n): v for n, v in options.items()})
    with open(a.known, encoding='utf-8') as f:
        known = [re.compile(line.rstrip('\n')) for line in f if line.strip() and not line.startswith('#')]
    checks = new = skipped = 0
    with tempfile.TemporaryDirectory(prefix='kworacle-') as folder:
        QemuMachine.port = Port(folder)
        try:
            for name in (m for m in MODULES if a.only in m):
                module = importlib.import_module(f'v7m.{name}')
                if name == 'test_priority':
                    no_faultmask_in_hardfault(module)
                for group in module.run(os.path.join(a.out or folder, name), not a.full, a.seed):
                    failed = [t for t in group.failed() if NOT_ASKED not in t]
                    skipped += len(group.failed()) - len(failed)
                    strange = [t for t in failed if not any(k.search(t) for k in known)]
                    for text in strange[:a.show]:
                        print(f'  {text[:420]}')
                    print(f'{group.name}: {group.checks} checks, {len(failed)} differ, {len(strange)} of them not known', flush=True)
                    checks, new = checks + group.checks, new + len(strange)
        finally:
            QemuMachine.port.close()
    print(f'{checks} checks on QEMU, {new} new differences, {skipped} cases not asked')
    return 1 if new or not checks else 0


if __name__ == '__main__':
    sys.exit(main())
