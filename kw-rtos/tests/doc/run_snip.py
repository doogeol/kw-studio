#!/usr/bin/env python3
"""Runs an example program of the documentation and compares what it prints with the file that the page shows.

  run_snip.py EXPECTED PROGRAM                       a program of this computer
  run_snip.py EXPECTED --emu STUB FIRMWARE.elf       a firmware on scripts/kwemu, started by the stub of tests/target/kernel
  run_snip.py EXPECTED --qemu-smp STUB FIRMWARE.elf   a kw-emu-m3 firmware on QEMU with its packet mailbox
  run_snip.py EXPECTED --qemu MACHINE FIRMWARE.elf   a firmware on QEMU; its time is counted in instructions
  run_snip.py EXPECTED --console MACHINE FIRMWARE.elf    the same for a firmware that speaks through the first UART and does not
                                                     end: over when it has printed as many lines as EXPECTED has
  run_snip.py EXPECTED ... --write                   writes EXPECTED instead (not with --console)

Exit status 0 iff the program ended by itself with status 0, or with --console did not end, and printed exactly that text."""
import itertools
import os
import resource
import signal
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SECONDS, STEPS = 60, 40_000_000


def on_host(*command):
    p = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)
    try:
        out, _ = p.communicate(timeout=SECONDS)
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        out, _ = p.communicate()
        return out.decode(errors='replace') + f'\n[no end after {SECONDS} s]\n', 124
    return out.decode(errors='replace'), p.returncode


def on_emu(stub, firmware):
    sys.path.insert(0, os.path.join(HERE, '..', 'emu', 'kernel'))
    from kwrun import Board, EmuError, Image
    m = Board(stub, Image(firmware))
    try:
        why = m.run(STEPS)
    except EmuError as e:
        return m.console.text + f'\n[{e}]\n', 1
    return m.console.text + ('' if why == 'exit' else f'\n[{why}]\n'), m.exit_code if why == 'exit' else 1


def on_qemu_smp(stub, firmware):
    sys.path.insert(0, os.path.join(HERE, '..', 'emu', 'qemu'))
    import run_qemu_smp as smp
    image = smp.Image(firmware)
    try:
        qemu = smp.qemu_for(image)
    except ValueError as error:
        return str(error) + '\n', 1
    options = {'mode': 'icount', 'limit': str(SECONDS)}
    command = smp.command(qemu, image, stub, options, 3)
    with tempfile.TemporaryDirectory(prefix='kwdoc-') as folder:
        why, text, _ = smp.machine_run(command, folder, image.facts['KW_DT_DATA_RAM_BASE'],
                                       image.facts['KW_DT_DATA_RAM_SIZE'], options)
    if isinstance(why, int):
        return text, why
    return text + f'\n[{why}]\n', 1


def qemu(machine, firmware, serial):
    return ('qemu-system-arm', '-M', machine, '-display', 'none', '-monitor', 'none', '-serial', serial, '-nic', 'none',
            '-icount', 'shift=5,sleep=off', '-semihosting-config', 'enable=on,target=native', '-kernel', firmware)


def on_qemu(machine, firmware):
    text, status = on_host(*qemu(machine, firmware, 'none'))
    lines = text.splitlines(keepends=True)              # QEMU speaks first: a warning about the network chip without a net
                                                        # QEMU가 먼저 네트워크에 연결되지 않은 네트워크 칩에 관한 경고를 출력한다.
    return ''.join(line for line in lines if not line.startswith('qemu-system-arm: warning:')), status


def limits():
    """In the child: a firmware that never prints its last line uses up its CPU time, however long the computer pauses it."""
    resource.setrlimit(resource.RLIMIT_CPU, (SECONDS, SECONDS))


def on_console(machine, firmware, lines):
    p = subprocess.Popen(qemu(machine, firmware, 'stdio'), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL, start_new_session=True, preexec_fn=limits)
    try:
        out = list(itertools.islice(p.stdout, lines))
        status = p.poll()
    finally:
        try:
            os.killpg(p.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        p.wait()
        p.stdout.close()
    text = b''.join(out).decode(errors='replace').replace('\r\n', '\n')
    return text, 0 if status is None and len(out) == lines else 1


def main(args):
    write = '--write' in args
    args = [a for a in args if a != '--write']
    where = {'--emu': on_emu, '--qemu': on_qemu, '--qemu-smp': on_qemu_smp}.get(args[1])
    if args[1] == '--console':
        with open(args[0], encoding='utf-8') as f:
            text, status = on_console(args[2], args[3], len(f.readlines()))
        write = False
    else:
        text, status = where(args[2], args[3]) if where else on_host(args[1])
    if write and status == 0:
        with open(args[0], 'w', encoding='utf-8') as f:
            f.write(text)
    with open(args[0], encoding='utf-8') as f:
        want = f.read()
    if status == 0 and text == want:
        print('ok', os.path.basename(args[-1]))
        return 0
    print(f'exit status {status}\n--- printed\n{text}--- expected\n{want}')
    return 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
