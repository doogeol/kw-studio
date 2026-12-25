#!/usr/bin/env python3
"""Runs an example program of the documentation and compares what it prints with the file that the page shows.

  run_snip.py EXPECTED PROGRAM                       a program of this computer
  run_snip.py EXPECTED --emu STUB FIRMWARE.elf       a firmware on scripts/kwemu, started by the stub of tests/target/kernel
  run_snip.py EXPECTED --qemu MACHINE FIRMWARE.elf   a firmware on QEMU; its time is counted in instructions
  run_snip.py EXPECTED ... --write                   writes EXPECTED instead

Exit status 0 iff the program ended by itself with status 0 and printed exactly that text."""
import os
import signal
import subprocess
import sys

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


def on_qemu(machine, firmware):
    text, status = on_host('qemu-system-arm', '-M', machine, '-display', 'none', '-monitor', 'none', '-serial', 'none',
                           '-nic', 'none', '-icount', 'shift=5,sleep=off', '-semihosting-config', 'enable=on,target=native',
                           '-kernel', firmware)
    lines = text.splitlines(keepends=True)              # QEMU speaks first: a warning about the network chip without a net
    return ''.join(line for line in lines if not line.startswith('qemu-system-arm: warning:')), status


def main(args):
    write = '--write' in args
    args = [a for a in args if a != '--write']
    where = {'--emu': on_emu, '--qemu': on_qemu}.get(args[1])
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
