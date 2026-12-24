#!/usr/bin/env python3
"""Run the modhost firmware in a Cortex-M3 CPU emulator (Unicorn) and load
real .kwm modules into it at several different addresses.

What this proves: the ARM machine code of the loader, the firmware and the
modules executes correctly: relocation at variable addresses, calls from a
module into the kernel and back, insmod / rmmod / lsmod, and rejection of
bad images.
What it does not prove: anything involving interrupts or context switches
(the emulator has no NVIC). An app's thread is created by the firmware and
then stepped by this script instead of by the scheduler.

usage: emu_modules.py MODHOST.elf MODULE_DIR
"""
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "scripts"))
import kwmod_v1 as kwmod  # noqa: E402

try:
    from unicorn import Uc, UcError, UC_ARCH_ARM, UC_MODE_THUMB, UC_MODE_MCLASS
    from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                                   UC_ARM_REG_R3, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC,
                                   UC_CPU_ARM_CORTEX_M3)
except ImportError:
    sys.exit("this test needs the 'unicorn' package: pip install unicorn")

FLASH, FLASH_SIZE = 0x00000000, 0x40000
RAM, RAM_SIZE = 0x20000000, 0x80000
STACK_TOP = 0x20020000          # firmware RAM ends here
SCRATCH = 0x20040000            # where "received" module files are placed
STRINGS = 0x20060000
RETURN = 0x30000000             # calls return here; execution stops
SCS = 0xE000E000                # system control space (SysTick, SCB)

KW_OK, KW_EINVAL, KW_EBUSY, KW_EEXIST, KW_ENOEXEC, KW_EVERSION = 0, -3, -7, -8, -9, -10

checks = failures = 0


def check(cond, what):
    global checks, failures
    checks += 1
    if not cond:
        failures += 1
        print(f"  FAIL: {what}")


class Firmware:
    def __init__(self, elf_path):
        self.elf = kwmod.Elf(elf_path)
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        self.uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)
        for base, size in ((FLASH, FLASH_SIZE), (RAM, RAM_SIZE),
                           (RETURN, 0x1000), (SCS, 0x1000)):
            self.uc.mem_map(base, size)
        for s in self.elf.sections:
            if s["flags"] & kwmod.SHF_ALLOC and s["type"] != kwmod.SHT_NOBITS and s["size"]:
                self.uc.mem_write(s["addr"], self.elf.data[s["offset"]:s["offset"] + s["size"]])
        self.uc.mem_write(RETURN, b"\xfe\xe7")      # b .

    def addr(self, name):
        sym = self.elf.symbol(name)
        if not sym:
            sys.exit(f"firmware has no symbol {name}")
        return sym["value"]

    def run(self, pc, until, limit=400_000_000):
        try:
            self.uc.emu_start(pc | 1, until, count=limit)
        except UcError as e:
            sys.exit(f"CPU fault while running firmware code: {e}")
        if self.uc.reg_read(UC_ARM_REG_PC) & ~1 != until & ~1:
            sys.exit("firmware code did not finish within the instruction limit")

    def call(self, name, *args):
        for reg, val in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), args):
            self.uc.reg_write(reg, val & 0xFFFFFFFF)
        self.uc.reg_write(UC_ARM_REG_SP, STACK_TOP)
        self.uc.reg_write(UC_ARM_REG_LR, RETURN | 1)
        self.run(self.addr(name), RETURN)
        r = self.uc.reg_read(UC_ARM_REG_R0)
        return r - (1 << 32) if r & 0x80000000 else r

    def string(self, text):
        self.uc.mem_write(STRINGS, text.encode() + b"\0")
        return STRINGS

    def put_file(self, data):
        self.uc.mem_write(SCRATCH, bytes(data))
        return SCRATCH

    def insmod(self, data, arg=0):
        return self.call("emu_insmod", self.put_file(data), len(data), arg)

    def lsmod(self):
        buf = STRINGS + 0x1000
        n = self.call("emu_lsmod", buf, 8)
        out = []
        for i in range(n):
            raw = bytes(self.uc.mem_read(buf + i * 40, 40))
            name = raw[:16].split(b"\0")[0].decode()
            version, mtype, state, refs, base, size, code = struct.unpack_from("<IBBxxIIIi", raw, 16)
            out.append(dict(name=name, version=version, type=mtype, state=state,
                            refs=refs, base=base, size=size, exit_code=code))
        return out

    def run_thread(self, name):
        """Start a freshly created thread the way the first context switch
        would: restore its initial frame and run until it exits."""
        sp = self.call("emu_thread_sp", self.string(name)) & 0xFFFFFFFF
        if not sp:
            return False
        frame = struct.unpack("<16I", bytes(self.uc.mem_read(sp, 64)))
        self.uc.reg_write(UC_ARM_REG_R0, frame[8])
        self.uc.reg_write(UC_ARM_REG_SP, sp + 64)
        self.uc.reg_write(UC_ARM_REG_LR, frame[13])
        self.run(frame[14], self.addr("kw_thread_exit") & ~1)
        return True


def shell_tests(fw, mod_dir, hello):
    """Drive the firmware's shell the way a serial terminal would."""
    def typed(data):
        if isinstance(data, str):
            data = data.encode()
        fw.call("emu_shell_feed", fw.put_file(data), len(data))
        n = struct.unpack("<I", bytes(fw.uc.mem_read(fw.addr("shell_out_len"), 4)))[0]
        return bytes(fw.uc.mem_read(fw.addr("shell_out"), n)).decode(errors="replace")

    shellcmd = open(os.path.join(mod_dir, "shellcmd_drv.kwm"), "rb").read()
    fw.call("emu_boot", 16)
    fw.call("emu_shell_init")
    o = typed("help\r")
    check("insmod" in o and "lsmod" in o and o.endswith("kw> "), "shell: help")
    check("ID " in typed("ps\r") and "offline" in typed("cores\r"),
          "shell: ps and cores (scheduler is not started in the emulator)")
    check("command not found" in typed("greet\r"), "shell: unknown command")

    # insmod over the same byte stream: command line, then the raw image.
    o = typed(f"insmod {len(hello)}\r")
    check(f"send {len(hello)} bytes" in o and "kw> " not in o, "shell: insmod waits for the image")
    o = typed(hello)
    check("ok" in o and o.endswith("kw> "), "shell: image received and module started")
    check(fw.call("emu_dev_call", 0, 1) == 101, "shell: loaded driver works")
    o = typed("lsmod\r")
    check("hello" in o and "driver" in o and "live" in o, "shell: lsmod lists the driver")
    check("already exists" in typed(f"insmod {len(hello)}\r".encode() + hello), "shell: duplicate insmod")

    # A module that adds a shell command while it is loaded.
    o = typed(f"insmod {len(shellcmd)}\r".encode() + shellcmd)
    check("ok" in o, "shell: insmod shellcmd")
    check("greet" in typed("help\r"), "shell: module command listed in help")
    check("hello kw from a module (call 1)" in typed("greet kw\r"), "shell: module command runs")
    check("hello there from a module (call 2)" in typed("greet\r"), "shell: module state persists")
    o = typed("lsmod\r")
    check("shellcmd" in o and "hello" in o, "shell: lsmod lists both modules")
    check("ok" in typed("rmmod shellcmd\r"), "shell: rmmod shellcmd")
    check("command not found" in typed("greet\r"), "shell: module command gone after rmmod")
    check("ok" in typed("rmmod hello\r") and fw.call("emu_dev_present") == 0, "shell: rmmod hello")
    check("invalid argument" in typed("rmmod hello\r"), "shell: rmmod of unknown module")

    # ---- file system (littlefs on a RAM disk) ----
    check(fw.call("emu_fs_init", 1) == 0, "fs: blank disk formatted and mounted")
    check("ls" in typed("help\r") and "put" in typed("help\r"), "fs: commands added to the shell")
    o = typed("df\r")
    check("of 24576 bytes used" in o, "fs: df reports the disk size")
    check("ok" in typed("mkdir /mod\r"), "fs: mkdir")
    text = b"line one\nline two\n"
    o = typed(f"put /note.txt {len(text)}\r".encode() + text)
    check("ok" in o and o.endswith("kw> "), "fs: put a text file")
    check("line one\r\nline two" in typed("cat /note.txt\r"), "fs: cat")
    o = typed(f"put /mod/hello.kwm {len(hello)}\r".encode() + hello)
    check("ok" in o, "fs: put a module file")
    o = typed("ls /mod\r")
    check(f"{len(hello)} hello.kwm" in o, "fs: ls shows the module with its size")
    o = typed("ls\r")
    check("mod/" in o and "note.txt" in o, "fs: ls of the root")
    check("no such file" in typed("cat /nope\r"), "fs: cat of a missing file")
    check("no such file" in typed("load /mod/nope.kwm\r"), "fs: load of a missing file")
    check("not a valid module" in typed("load /note.txt\r"), "fs: load of a non-module file")
    check("ok" in typed("load /mod/hello.kwm\r"), "fs: insmod from a file")
    check(fw.call("emu_dev_call", 0, 1) == 101, "fs: module loaded from flash works")
    check("hello" in typed("lsmod\r"), "fs: lsmod after load")
    check("already exists" in typed("load /mod/hello.kwm\r"), "fs: second load refused")
    check("ok" in typed("mv /note.txt /n2.txt\r") and "line two" in typed("cat /n2.txt\r"), "fs: mv")
    check("ok" in typed("rm /n2.txt\r") and "no such file" in typed("cat /n2.txt\r"), "fs: rm")
    check("not empty" in typed("rm /mod\r"), "fs: rm of a non-empty directory refused")
    big = bytes((i * 13) & 0xFF for i in range(26000))    # more than the disk holds
    o = typed(f"put /big {len(big)}\r".encode() + big)
    check("no space left" in o and o.endswith("kw> "), "fs: disk full reported, shell recovers")
    typed("rm /big\r")
    check("\r\nfine\r\n" in typed("echo fine\r"), "fs: shell usable after disk full")

    # "Reboot": kernel and module state are reset, the disk content stays.
    fw.call("emu_boot", 16)
    fw.call("emu_shell_init")
    check(fw.call("emu_dev_present") == 0, "fs: nothing loaded right after reboot")
    check(fw.call("emu_fs_init", 0) == 0, "fs: existing disk mounted without formatting")
    check(fw.call("emu_fs_autoload") == 1, "fs: boot-time autoload of /mod/*.kwm")
    check(fw.call("emu_dev_call", 0, 2) == 102, "fs: autoloaded module works")
    o = typed("ls /mod\r")
    check("hello.kwm" in o, "fs: files survived the reboot")
    check("ok" in typed("rmmod hello\r"), "fs: rmmod of the autoloaded module")

    bad = bytearray(hello)
    bad[60] ^= 0x55
    o = typed(f"insmod {len(bad)}\r".encode() + bytes(bad))
    check("not a valid module" in o and o.endswith("kw> "), "shell: corrupt image refused")
    check("\r\nstill here\r\n" in typed("echo still here\r"), "shell: usable after a refused image")


def refit_crc(data):
    d = bytearray(data)
    d[28:32] = b"\0\0\0\0"
    d[28:32] = struct.pack("<I", zlib.crc32(bytes(d)) & 0xFFFFFFFF)
    return d


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    fw = Firmware(sys.argv[1])
    hello = open(os.path.join(sys.argv[2], "hello_drv.kwm"), "rb").read()
    counter = open(os.path.join(sys.argv[2], "counter_app.kwm"), "rb").read()
    arena = fw.addr("module_arena")
    bases = set()

    # The same module file, loaded at different addresses.
    for offset in (0, 8, 1000, 4096 + 16, 9000):
        free0 = fw.call("emu_boot", offset)
        check(fw.lsmod() == [], "lsmod is empty after boot")
        check(fw.insmod(hello) == KW_OK, f"insmod hello (arena +{offset})")
        mods = fw.lsmod()
        check(len(mods) == 1 and mods[0]["name"] == "hello" and mods[0]["version"] == 3
              and mods[0]["type"] == 1 and mods[0]["state"] == 1, "lsmod shows hello")
        base = mods[0]["base"] if mods else 0
        check(arena + offset <= base < arena + 24 * 1024, "loaded inside the module arena")
        bases.add(base)
        check(fw.call("emu_dev_present") == 1, "driver registered its device")
        check(fw.call("emu_dev_name_char", 0) == ord("h") and fw.call("emu_dev_name_char", 4) == ord("o"),
              "string constant reached through a relocated pointer")
        check(fw.call("emu_dev_call", 0, 5) == 105, ".data keeps its initial value")
        check(fw.call("emu_dev_call", 0, 2) == 107, ".data is writable")
        check(fw.call("emu_dev_call", 2, 105 & 7) == 1 and fw.call("emu_dev_call", 2, 107 & 7) == 1
              and fw.call("emu_dev_call", 2, 0) == 0, ".bss cleared and usable")
        check(fw.call("emu_dev_call", 1, 1) == ord("o") * 256 + ord("n")
              and fw.call("emu_dev_call", 1, 2) == ord("t") * 256 + ord("w"),
              "table of pointers in rodata")
        check(fw.call("emu_dev_call", 3, 40) == 40, "module calls the kernel (kw_tick_get)")
        check(fw.call("emu_dev_call", 4, 21) == 21 * 1000003 // 7, "64-bit division helper")
        check(fw.call("emu_dev_call", 9, 0) == -1, "function pointer table bounds")

        check(fw.insmod(hello) == KW_EEXIST, "second insmod of the same name is refused")
        check(fw.call("emu_get", fw.string("hello")) == KW_OK, "module pinned")
        check(fw.call("emu_rmmod", fw.string("hello")) == KW_EBUSY, "rmmod refused while in use")
        check(fw.call("emu_put", fw.string("hello")) == KW_OK, "module unpinned")

        # An application next to the resident driver.
        check(fw.insmod(counter, arg=4) == KW_OK, "load app")
        check(len(fw.lsmod()) == 2, "lsmod shows driver and app")
        check(fw.run_thread("counter"), "app thread was created")
        check(fw.call("emu_last_report") == 26 * 4, "app main ran with its argument")
        app = [m for m in fw.lsmod() if m["name"] == "counter"]
        check(len(app) == 1 and app[0]["state"] == 2 and app[0]["exit_code"] == 26 * 4 + 1
              and app[0]["type"] == 2, "app exit code recorded")
        check(app and app[0]["base"] != base, "app loaded at its own address")

        check(fw.call("emu_rmmod", fw.string("hello")) == KW_OK, "rmmod hello")
        check(fw.call("emu_dev_present") == 0, "exit() unregistered the device")
        check(fw.call("emu_rmmod", fw.string("hello")) == KW_EINVAL, "rmmod of an unknown module")
        check(fw.call("emu_dev_call", 0, 1) == -999, "device gone")

        # Unload gives all the memory back; reloading works.
        fw.call("emu_boot", offset)
        check(fw.insmod(hello) == KW_OK and fw.call("emu_rmmod", fw.string("hello")) == KW_OK
              and fw.call("emu_free_bytes") == free0, "memory fully returned after rmmod")
        for chunk in (1, 7, 64):
            r = fw.call("emu_insmod_chunked", fw.put_file(hello), len(hello), chunk)
            check(r == KW_OK and fw.call("emu_dev_call", 0, 1) == 101,
                  f"streamed load in {chunk}-byte pieces")
            fw.call("emu_rmmod", fw.string("hello"))
        check(fw.call("emu_free_bytes") == free0, "no leak after streamed loads")

    check(len(bases) == 5, "five different load addresses were exercised")

    # Images that must be refused, leaving nothing behind.
    free0 = fw.call("emu_boot", 0)
    other_kernel = bytearray(hello)
    other_kernel[4] ^= 0x01
    bad = {
        "built for another kernel image": (refit_crc(other_kernel), KW_EVERSION),
        "wrong magic": (refit_crc(b"XXXX" + hello[4:]), KW_ENOEXEC),
        "corrupted code byte": (hello[:100] + bytes([hello[100] ^ 0xFF]) + hello[101:], KW_ENOEXEC),
        "corrupted relocation": (hello[:-3] + bytes([hello[-3] ^ 0x10]) + hello[-2:], KW_ENOEXEC),
        "truncated": (hello[:-8], KW_ENOEXEC),
        "trailing garbage": (hello + b"\0\0\0\0", KW_ENOEXEC),
        "header only": (hello[:32], KW_ENOEXEC),
        "empty": (b"\0" * 4, KW_ENOEXEC),
    }
    huge = bytearray(hello)
    huge[12:16] = struct.pack("<I", 0x00F00000)         # bss larger than the arena
    bad["does not fit in memory"] = (refit_crc(huge), -6)
    for what, (data, expect) in bad.items():
        r = fw.insmod(data)
        check(r == expect, f"{what}: refused with {expect} (got {r})")
        check(fw.call("emu_dev_present") == 0 and fw.lsmod() == []
              and fw.call("emu_free_bytes") == free0, f"{what}: nothing left loaded")
    check(fw.insmod(hello) == KW_OK, "a good image still loads afterwards")

    shell_tests(fw, sys.argv[2], hello)

    print(f"{checks} checks, {failures} failures "
          f"(load addresses: {', '.join(hex(b) for b in sorted(bases))})")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
