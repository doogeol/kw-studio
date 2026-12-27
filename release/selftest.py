#!/usr/bin/env python3
"""Tests of the release tool. Python standard library only; nothing outside of this folder is needed.

  selftest.py                                       every test with small made-up images
  selftest.py --rom FILE|DIR --bl1 FILE|DIR ...     the same, then the real files of two projects with a stand-in for the firmware
  selftest.py planted                               plants one mistake after the other in a copy of the tool: each must be found

The firmware here is a STAND-IN: a header, a vector table and filler bytes. A pass says nothing about a real firmware.
"""
import argparse
import ast
import contextlib
import hashlib
import io
import json
import os
import re
import resource
import shlex
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True
sys.path.insert(0, HERE)
import contract as c                                                            # noqa: E402
import kwrelease as tool                                                        # noqa: E402

KWC1, KWC1S = (os.path.join(HERE, "chips", name + ".json") for name in ("kwc1", "kwc1s"))
CODE, LOADER, DATA_TOP = 0x10000000, 0x1001C000, 0x20010000                     # placeholder chip kwc1 [9.3]
    # 임시 칩 kwc1 [9.3]
LOADER_S, DATA_TOP_S = 0x10014000, 0x2000C000                                   # kwc1s: less of both RAMs
    # kwc1s는 두 RAM 모두 더 작다.
REAL = argparse.Namespace(rom=None, bl1=[])


# ---- images ----------------------------------------------------------------------------------------------------------
# ---- 이미지

def pack(kind=c.FIRMWARE, version=1, ids=((0x4B01, 1),), size=700, load=None, *, stack=DATA_TOP, state=b"", signature=b"",
         payload=None, **fields):
    """An image file written from the tables of [2.1] and [2.2], not with the code under test."""
    load = load if load is not None else LOADER if kind == c.BL1 else CODE
    if payload is None:
        payload = struct.pack("<2I", stack, load + 9) + bytes(n * 7 & 0xFF for n in range(size - 8))
    f = {"magic": 0x474D494B, "hdr_version": 1, "type": kind, "cpu": 1, "n_ids": len(ids), "flags_opt": 0, "flags_req": 0,
         "payload_size": len(payload), "load_addr": load, "entry": load, "version": version, "rollback": 0, "min_bl1": 0,
         "min_rom": 0, "sig_size": len(signature), "stamp": 0, "payload_crc": c.crc32(payload), "reserved": b""}
    f.update(fields)
    head = struct.pack("<IBBBBHH", *(f[n] for n in ("magic", "hdr_version", "type", "cpu", "n_ids", "flags_opt", "flags_req")))
    head += struct.pack("<IIIIII", *(f[n] for n in ("payload_size", "load_addr", "entry", "version", "rollback", "min_bl1")))
    head += struct.pack("<HHII", *(f[n] for n in ("min_rom", "sig_size", "stamp", "payload_crc")))
    head += b"".join(struct.pack("<HH", *pair) for pair in ids)
    head = head.ljust(80, b"\0") + f["reserved"].ljust(44, b"\0")
    head += struct.pack("<I", f.get("hdr_crc", c.crc32(head)))
    return (head.ljust(512, b"\xFF") + state.ljust(512, b"\xFF")).ljust(4096, b"\xFF") + blocks(payload) + blocks(signature)


def blocks(data):
    return data + bytes(-len(data) % 512)


def example(text, state="", payload="00 00 01 20 09 00 00 10" + " FE E7" * 4):
    """An image of [10]: the printed lines "offset: bytes"; bytes that are not printed are 0."""
    head = bytearray(128)
    for part in re.split(r"[\n|]", text):
        if part.strip():
            place, data = part.split(":")
            data = bytes.fromhex(data)
            head[int(place, 16):int(place, 16) + len(data)] = data
    return ((bytes(head).ljust(512, b"\xFF") + bytes.fromhex(state).ljust(512, b"\xFF")).ljust(4096, b"\xFF")
            + blocks(bytes.fromhex(payload)))


E1_HEAD = """00: 4B 49 4D 47 01 02 01 01 00 00 00 00 10 00 00 00
10: 00 00 00 10 00 00 00 10 02 00 01 00 00 00 00 00
20: 00 00 00 00 00 00 00 00 24 12 26 20 28 78 6C 14
30: 01 4B 01 00 | 7C: 22 DC 78 BE"""
E1 = example(E1_HEAD, "6D 97 37 F5")
E2 = example("""00: 4B 49 4D 47 01 01 01 01 00 00 00 00 10 00 00 00
10: 00 C0 01 10 00 C0 01 10 03 00 00 00 00 00 00 00
20: 00 00 00 00 00 00 00 00 07 00 00 00 66 3F 07 5A
30: 01 4B 00 00 | 7C: 46 92 0D 0D""", payload="00 00 01 20 09 C0 01 10" + " FE E7" * 4)
E3 = E1[:0x18] + b"\x03" + E1[0x19:]
E4 = E1[:0x100F] + b"\x67" + E1[0x1010:]
E5 = example(E1_HEAD, "09 D9 42 46")
E6 = example("""00: 4B 49 4D 47 01 02 01 01 00 00 00 00 10 00 00 00
10: 00 00 00 10 00 00 00 10 03 00 01 00 00 00 00 00
20: 00 00 00 00 00 00 00 00 00 00 00 00 28 78 6C 14
30: 7F 4B 00 00 | 7C: 9A 67 2F 13""")
E7 = example("""00: 4B 49 4D 47 01 02 01 01 00 00 00 00 00 20 00 00
10: 00 F0 01 10 00 F0 01 10 03 00 01 00 00 00 00 00
20: 00 00 00 00 00 00 00 00 00 00 00 00 78 56 34 12
30: 01 4B 00 00 | 7C: E8 71 B3 42""")
E8 = example("""00: 4B 49 4D 47 01 02 01 02 00 00 00 00 10 00 00 00
10: 00 00 00 10 00 00 00 10 00 00 02 00 00 00 00 00
20: 02 00 00 00 01 00 00 00 00 00 00 00 28 78 6C 14
30: 7F 4B 00 00 01 4B 02 00 | 7C: 1E 6F 8A 2E""")
E9 = example(E1_HEAD, "FF" * 16 + "76 8E 31 F2" + "FF" * 12 + "76 8E 31 FA")
KWC1_RAM = (CODE, CODE + 0x20000)


class Contract(unittest.TestCase):
    """contract.py against the printed bytes and verdicts of the boot contract."""

    def rom(self, data, kind=c.FIRMWARE, **more):
        return c.check(c.Image(data), kind, 1, **{"chip": 0x4B01, "accept": [1], "window": KWC1_RAM, **more})[0]

    def bl1(self, data, version=1, **more):
        return self.rom(data, bl1=version, **{"window": (CODE, LOADER), **more})

    def test_crc(self):
        for data, crc in ((b"123456789", 0xCBF43926), (b"KIMG", 0xBF755314), (bytes(124), 0x15D70E0C)):
            self.assertEqual(c.crc32(data), crc)

    def test_e1_to_e5(self):
        self.assertEqual((self.rom(E1), self.bl1(E1, board=1)), (0, 0))
        self.assertEqual(c.Image(E1).state(), (True, False, 0))
        self.assertEqual((self.rom(E2, c.BL1), c.Image(E2).state()), (0, (False, False, 0)))
        self.assertEqual(c.Image(E2).confirmed().data[0x200:0x204], bytes.fromhex("09 D9 42 46"))
        code, text = c.check(c.Image(E3), c.FIRMWARE, 1)
        self.assertEqual((code, "CBE71ABF" in text, "BE78DC22" in text), (0x13, True, True))
        code, text = c.check(c.Image(E4), c.FIRMWARE, 1)
        self.assertEqual((code, "F9D4FB08" in text, "146C7828" in text), (0x21, True, True))
        self.assertEqual((self.rom(E5), c.Image(E5).state()), (0, (False, False, 0)))

    def test_e6_to_e9(self):
        self.assertEqual(self.rom(E6), 0x17)
        self.assertEqual(self.rom(E7), 0x18)
        self.assertEqual(self.rom(E8), 0x1A)
        for board in (0, 2):
            self.assertEqual((self.bl1(E8, 1, board=board), self.bl1(E8, 2, board=board)), (0x1A, 0))
        self.assertEqual(self.bl1(E8, 2, board=1), 0x17)
        self.assertEqual((self.rom(E9), c.Image(E9).state()), (0, (False, True, 1)))

    def test_packer_of_this_test(self):
        payload = E1[0x1000:0x1010]
        self.assertEqual(pack(version=0x10002, payload=payload, stamp=0x20261224, state=bytes.fromhex("6D9737F5")), E1)

    def test_every_code(self):
        limit = 0x70000 - 0x1000
        roomy = {"window": (0, 1 << 32)}
        for code, data, more in (
                (0x10, E1[:0xFFF], {}), (0x11, pack(magic=0x474D494C), {}), (0x12, pack(hdr_version=2), {}),
                (0x13, pack(hdr_crc=1), {}), (0x14, pack(c.BL1), {}), (0x15, pack(flags_req=0x8000), {}), (0, pack(flags_opt=1), {}),
                (0x16, pack(cpu=3), {}), (0, pack(cpu=3), {"accept": None}), (0x17, pack(ids=((0x4B02, 0),)), {}),
                (0, pack(ids=((0x4B02, 0), (0x4B01, 9))), {}), (0x17, pack(ids=((0x4B01, 9),)), {"board": 1}),
                (0x17, pack(ids=((0x4B02, 0), (0x4B01, 0)), n_ids=1), {}), (0, pack(ids=((0x4B01, 0),), n_ids=200), {}),
                (0x18, pack(size=8, payload_size=7), {}), (0, pack(size=8, cpu=16), {"accept": None}),
                (0, pack(size=limit), roomy), (0x18, pack(size=limit + 1), roomy),
                (0x18, pack(size=limit, signature=b"\x01\x80\0\0"), roomy), (0x18, pack(sig_size=4097), {}),
                (0, pack(size=0x1FE01), {}), (0x18, pack(size=0x1FE01, signature=b"\x01\x80\0\0"), {}),
                (0x18, pack(size=0x20001), {}), (0x18, pack(size=0x1FE01, load=CODE + 4), {}), (0x18, pack(load=CODE + 2), {}), (0x18, pack(load=CODE - 4), {}),
                (0x18, pack(entry=CODE + 2), {}), (0x18, pack(entry=CODE - 4), {}), (0, pack(entry=CODE + 692), {}),
                (0x18, pack(entry=CODE + 696), {}), (0, pack(min_rom=1), {}), (0x19, pack(min_rom=2), {}),
                (0x1A, pack(min_bl1=1), {}), (0, pack(min_bl1=5), {"bl1": 5}), (0x1A, pack(min_bl1=6), {"bl1": 5}),
                (0x20, pack()[:-1], {}), (0x21, pack(payload_crc=1), {})):
            with self.subTest(code=hex(code), more=more, header=data[:44].hex()):
                self.assertEqual(self.rom(data, **more), code)
        self.assertEqual(c.check(c.Image(pack(min_rom=1)), c.FIRMWARE, None)[0], 0x19)
        self.assertEqual(self.rom(pack(c.BL1, size=0xF000), c.BL1, window=(0, 1 << 32)), 0)
        self.assertEqual(self.rom(pack(c.BL1, size=0xF001), c.BL1, window=(0, 1 << 32)), 0x18)

    def test_first_failure_counts(self):
        broken = {"magic": 0, "hdr_version": 2, "hdr_crc": 1, "type": 1, "flags_req": 1, "cpu": 3, "ids": ((0x4B7F, 0),), "entry": 1,
                  "min_rom": 9, "min_bl1": 9, "payload_crc": 1}
        codes = []
        for name in list(broken):
            codes.append(self.rom(pack(**broken)))
            del broken[name]
        self.assertEqual(codes, [0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x21])

    def test_file_faults(self):
        good = pack(signature=b"\x01\x80\x04\0abcd")
        self.assertEqual(c.file_faults(c.Image(good)), [])
        for data, words in (
                (good + b"\0", "content ends"), (good[:200] + b"\0" + good[201:], "unused bytes"),
                (good[:0x5000 - 0x4000 - 1] + b"\0" + good[0x1000:], "unused bytes"),
                (good[:0x1000 + 700] + b"\x01" + good[0x1000 + 701:], "fill up"), (pack(reserved=b"\x01"), "reserves"),
                (pack(flags_opt=1), "reserves"), (pack(ids=((0x4B01, 0), (0x4B01, 1)), n_ids=1), "reserves"),
                (pack(n_ids=0), "0 identities"), (pack(ids=((0xFFFF, 0),)), "0xFFFF"), (pack(cpu=9), "CPU kind"),
                (pack(c.BL1, min_bl1=1), "min_bl1"), (pack(payload=struct.pack("<2I", DATA_TOP, CODE + 8)), "Thumb"),
                (pack(payload=struct.pack("<2I", DATA_TOP, CODE + 4097)), "Thumb"), (pack(signature=bytes(8)), "scheme 0"),
                (pack(signature=b"\x01\x80\x05\0abcd"), "5 bytes of data in 8")):
            with self.subTest(words=words):
                self.assertIn(words, "; ".join(c.file_faults(c.Image(data))))
        self.assertEqual(c.file_faults(c.Image(pack(cpu=0x10, payload=bytes(8)))), [])       # RISC-V: no vector table
            # RISC-V에는 벡터 테이블이 없다.

    def test_state_word_like_erased_storage(self):
        image = c.Image(pack())
        for word in (0x4B4F4B4F, 0x4C495254, 0x44495254):
            for erased in (0, 0xFFFFFFFF):
                image.hdr_crc = word ^ erased
                self.assertIn("erased", "; ".join(c.file_faults(image)))

    def test_common_ids(self):
        a, b, every = (0x4B01, 1), (0x4B01, 2), (0x4B01, 0)
        for one, two, both in (([a], [a], [a]), ([a], [b], []), ([every], [b], [b]), ([a], [every], [a]), ([every], [every], [every]),
                               ([a, b], [every], [a, b]), ([a], [(0x4B02, 1)], []), ([every, a], [a], [a])):
            self.assertEqual(c.common_ids(one, two), both)

    def test_places(self):
        """The table of [3], as numbers written down once more."""
        first = {1: [(".boot1", 0), (".boot2", 0), (".boot1", 0x10000), (".boot2", 0x10000)],
                 2: [("", 0x100000), ("", 0x110000), ("", 0x120000), ("", 0x190000)],
                 3: [("", 0), ("", 0x10000), ("", 0x20000), ("", 0x90000)]}
        for layout, (_, parts, places) in c.MEDIA.items():
            found = [(parts[places[slot][0]][0], parts[places[slot][0]][1] + places[slot][1]) for slot in (1, 2, 3, 4)]
            self.assertEqual(found, first[layout])
            for slot, (part, offset) in places.items():
                self.assertLessEqual(offset + (0x10000 if slot < 3 else 0x70000), parts[part][2])


# ---- the tool --------------------------------------------------------------------------------------------------------
# ---- 도구

class Command(unittest.TestCase):
    """Runs the tool in a directory of its own."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="kw-release-")
        self.addCleanup(folder.cleanup)
        self.dir = os.path.realpath(folder.name)
        self.addCleanup(os.chdir, os.getcwd())
        os.chdir(self.dir)

    def put(self, name, data):
        path = os.path.join(self.dir, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as file:
            file.write(data if isinstance(data, bytes) else data.encode())
        return path

    def get(self, name):
        with open(os.path.join(self.dir, name), "rb") as file:
            return file.read()

    def run_tool(self, *words):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            try:
                status = tool.main([str(word) for word in words])
            except SystemExit as end:                   # argparse
                                                        # argparse 인수 처리
                status = end.code
        self.out, self.err = out.getvalue(), err.getvalue()
        return status

    def good(self, *words):
        self.assertEqual(self.run_tool(*words), 0, self.err)
        self.assertEqual(self.err, "")

    def refused(self, reason, *words, status=1):
        before = sorted(os.listdir(self.dir))
        self.assertEqual(self.run_tool(*words), status, self.out + self.err)
        self.assertIn(reason, self.err)
        self.assertEqual(sorted(os.listdir(self.dir)), before, "something was left behind")

    def images(self):
        """Files that fit together on chip kwc1, board 1."""
        self.put("bl1.img", pack(c.BL1, 3))
        self.put("fw.img", pack(version=7, min_bl1=2, min_rom=1))
        self.put("rom.bin", bytes(0x4000))
        return ["--fw", "fw.img", "--bl1", "bl1.img", "--rom", "rom.bin", "--rom-version", 1, "--chip", KWC1]

    def firmware_release(self, name="ref-v7-kw0.1.0", changes=None, **board):
        """A release directory as `kw release` of the firmware project writes it."""
        image = pack(version=7, min_bl1=2, ids=((0x4B01, 1), (0x4B01, 2)))
        files = {"ref/firmware.img": image, "ref/firmware.elf": b"\x7FELF", "ref/modules/m.kwm": b"KWM", "SIZES.md": b"sizes\n",
                 "ref/firmware-sdk.tar.gz": b"sdk"}
        listed = {"name": "firmware", "version": 7, "build_id": "0" * 40, "cpu_kind": 1, "min_bl1": 2, "min_rom": 0,
                  "runs_on": [{"chip": "0x4b01", "board": "0x0001"}, {"chip": "0x4b01", "board": "0x0002"}],
                  "load": {"addr": "0x10000000", "bytes": 700},
                  "files": {"img": "ref/firmware.img", "elf": "ref/firmware.elf", "sdk": "ref/firmware-sdk.tar.gz"}}
        listed.update(changes or {})
        manifest = {"format": 1, "project": "kw-rtos", "source": {"dirty": False}, "boards": [
            {"board": "ref", "placeholder": False, "images": [listed], "modules": [{"name": "m", "file": "ref/modules/m.kwm"}], **board}],
            "files": {path: {"sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data)} for path, data in files.items()}}
        files["manifest.json"] = json.dumps(manifest).encode()
        files["SHA256SUMS"] = "".join(f"{hashlib.sha256(files[p]).hexdigest()}  {p}\n" for p in sorted(files)).encode()
        for path, data in files.items():
            self.put(f"{name}/{path}", data)
        return name

    def frozen_rom(self, version=1, chip="0x4B01", commit="0123abcd", more=""):
        self.put("rom-dir/rom.bin", bytes(0x4000))
        self.put("rom-dir/rom.elf", b"\x7FELF")
        self.put("rom-dir/MANIFEST.txt", f"kw-rom release manifest, format 1\n\nchip       kwc1\nchip-id    {chip}\n"
                 f"version    {version}\ncommit     {commit}\nrom.bin    {hashlib.sha256(bytes(0x4000)).hexdigest()}\n{more}")
        return "rom-dir"


class Assemble(Command):
    def test_files_and_manifest(self):
        self.good("assemble", "-o", "out", *self.images())
        self.assertEqual(sorted(tool.read_tree("out")), ["SHA256SUMS", "bl1/4B01-0001-v3/bl1.img", "firmware/4B01-0001-v7/firmware.img",
                                                         "manifest.json", "rom/rom.bin"])
        self.assertEqual(self.get("out/bl1/4B01-0001-v3/bl1.img"), self.get("bl1.img"))
        self.assertEqual(self.get("out/firmware/4B01-0001-v7/firmware.img"), self.get("fw.img"))
        m = json.loads(self.get("out/manifest.json"))
        self.assertEqual((m["format"], m["project"], m["name"], m["gates"], m["rom_version"]), (1, "product", "out", [], 1))
        self.assertEqual(m["matrix"], [{"firmware": "firmware/4B01-0001-v7/firmware.img", "bl1": "bl1/4B01-0001-v3/bl1.img",
                                        "chip": "0x4b01", "board": "0x0001", "verdict": "fits"}])
        self.assertEqual(m["not_checked"], [])
        self.assertEqual({part: len(entries) for part, entries in m["components"].items()}, {"rom": 1, "bl1": 1, "firmware": 1})
        self.assertEqual(m["components"]["firmware"][0]["header"]["min_bl1"], 2)
        self.assertNotIn(self.dir, self.get("out/manifest.json").decode())
        self.good("verify", "out")
        self.good("info", "out")
        self.assertIn("fits", self.out)

    def test_same_input_same_bytes(self):
        words = self.images()
        self.good("assemble", "-o", "a/out", *words)
        self.good("assemble", "-o", "somewhere/else/out", *words)
        self.assertEqual(tool.read_tree("a/out"), tool.read_tree("somewhere/else/out"))

    def test_sums_file_is_for_shasum(self):
        self.good("assemble", "-o", "out", *self.images())
        for line in self.get("out/SHA256SUMS").decode().splitlines():
            digest, path = line.split("  ")
            self.assertEqual(hashlib.sha256(self.get("out/" + path)).hexdigest(), digest)

    def test_refused(self):
        words = self.images()
        other = {"needs-bl1": pack(min_bl1=4), "needs-rom": pack(min_rom=2), "foreign": pack(ids=((0x4B02, 0),)),
                 "board2": pack(ids=((0x4B01, 2),)), "board2-bl1": pack(ids=((0x4B01, 2),), min_bl1=1), "m3": pack(cpu=3),
                 "into-loader": pack(size=0x1C001), "torn": pack()[:-512], "stack": pack(stack=DATA_TOP + 8), "type": pack(c.BL1)}
        for name, data in other.items():
            self.put(name + ".img", data)
        for name, reason in (("needs-bl1", "0x1A: it needs BL1 version 4 or later, this BL1 has version 3"),
                             ("needs-rom", "0x19: it needs ROM version 2"), ("foreign", "0x17: built for chip 0x4B02"),
                             ("board2", "no firmware of this release runs there"),
                             ("board2-bl1", "without a BL1 on chip 0x4B01 board 0x0002: 0x1A"), ("m3", "0x16"), ("into-loader", "0x18"),
                             ("torn", "0x20"), ("stack", "stack pointer"), ("type", "0x14")):
            with self.subTest(name):
                self.refused(reason, "assemble", "-o", "out", "--fw", name + ".img", *words[2:])

    def test_bl1_refused_by_the_rom(self):
        words = self.images()
        for name, data, reason in (("rom", pack(c.BL1, 3, min_rom=2), "the BL1 does not start: 0x19"),
                                   ("low", pack(c.BL1, 3, load=CODE + 0x1BFFC), "below the loader area"),
                                   ("long", pack(c.BL1, 3, size=0x4001), "0x18"),
                                   ("stack", pack(c.BL1, 3, stack=0x20000000), "stack pointer"),
                                   ("crc", pack(c.BL1, 3, payload_crc=0), "0x21")):
            with self.subTest(name):
                self.put("bl1.img", data)
                self.refused(reason, "assemble", "-o", "out", *words)

    def test_every_bl1_starts_every_firmware(self):
        words = self.images()
        self.put("old.img", pack(c.BL1, 1))
        self.refused("bl1/4B01-0001-v1/bl1.img on chip 0x4B01 board 0x0001: 0x1A", "assemble", "-o", "out", *words, "--bl1", "old.img")
        self.put("fw.img", pack())                      # a firmware that needs none runs with both, and without
                                                        # 어느 쪽도 필요 없는 펌웨어는 둘 다 있어도 없어도 실행된다.
        self.good("assemble", "-o", "out", *words, "--bl1", "old.img")
        self.assertEqual(self.out.count(" fits"), 2)
        self.good("assemble", "-o", "direct", "--fw", "fw.img", "--chip", KWC1)
        self.assertIsNone(json.loads(self.get("direct/manifest.json"))["matrix"][0]["bl1"])

    def test_direct_firmware_may_fill_code_ram(self):
        self.put("big.img", pack(size=0x20000))
        self.good("assemble", "-o", "out", "--fw", "big.img", "--chip", KWC1)

    def test_same_identity_twice(self):
        words = self.images()
        self.put("recovery.img", pack(c.BL1, 3, size=900))
        self.good("assemble", "-o", "out", *words, "--bl1", "recovery.img")
        self.assertIn("bl1/4B01-0001-v3-2/bl1.img", tool.read_tree("out"))
        self.good("verify", "out")

    def test_without_chip_and_rom(self):
        self.put("fw.img", pack(min_rom=1))
        self.refused("the version of the ROM was not given", "assemble", "-o", "out", "--fw", "fw.img")
        self.put("fw.img", pack(size=0x1C001))
        self.put("bl1.img", pack(c.BL1))
        self.refused("0x18", "assemble", "-o", "out", "--fw", "fw.img", "--bl1", "bl1.img")     # it would overwrite the BL1
            # BL1을 덮어쓰게 된다.
        self.put("fw.img", pack())
        self.good("assemble", "-o", "out", "--fw", "fw.img", "--bl1", "bl1.img")
        self.assertEqual(self.out.count("not checked:"), 3)
        self.good("verify", "out")

    def test_derived_chip(self):
        self.put("bl1.img", pack(c.BL1, 1, ((0x4B02, 1),), load=LOADER_S, stack=DATA_TOP_S))
        self.put("fw.img", pack(ids=((0x4B02, 0),), stack=DATA_TOP_S))
        self.good("assemble", "-o", "out", "--fw", "fw.img", "--bl1", "bl1.img", "--chip", KWC1S)
        self.put("fw.img", pack(ids=((0x4B02, 0),)))    # built with the RAM of the reference chip
                                                        # 참조 칩의 RAM을 기준으로 빌드했다.
        self.refused("stack pointer", "assemble", "-o", "out2", "--fw", "fw.img", "--bl1", "bl1.img", "--chip", KWC1S)
        self.put("bl1.img", pack(c.BL1, 1, ((0x4B02, 1),), stack=DATA_TOP_S))
        self.refused("0x18", "assemble", "-o", "out2", "--fw", "fw.img", "--bl1", "bl1.img", "--chip", KWC1S)

    def test_family_without_chip(self):
        self.put("both.img", pack(ids=((0x4B01, 0), (0x4B02, 0)), min_bl1=1, stack=DATA_TOP_S))
        self.put("one.img", pack(c.BL1))
        self.put("two.img", pack(c.BL1, 1, ((0x4B02, 1),), load=LOADER_S, stack=DATA_TOP_S))
        self.refused("without a BL1 on chip 0x4B02 any board", "assemble", "-o", "out", "--fw", "both.img", "--bl1", "one.img")
        self.good("assemble", "-o", "out", "--fw", "both.img", "--bl1", "one.img", "two.img")
        self.good("assemble", "-o", "out1", "--fw", "both.img", "--bl1", "one.img", "--chip", KWC1)

    def test_firmware_release_directory(self):
        self.images()
        self.put("bl1.img", pack(c.BL1, 3, ((0x4B01, 0),)))
        name = self.firmware_release()
        self.good("assemble", "-o", "out", "--fw", name, "--bl1", "bl1.img", "--chip", KWC1)
        for path, data in tool.read_tree(name).items():
            self.assertEqual(self.get(f"out/firmware/{name}/{path}"), data)
        roles = {e["path"].split("/", 2)[2]: e["role"] for e in json.loads(self.get("out/manifest.json"))["components"]["firmware"]}
        self.assertEqual(roles, {"ref/firmware.img": "image", "ref/firmware.elf": "elf", "ref/modules/m.kwm": "module",
                                 "SIZES.md": "file", "ref/firmware-sdk.tar.gz": "sdk", "manifest.json": "manifest", "SHA256SUMS": "sums"})
        self.assertNotIn("WARNING", self.out)
        self.good("verify", "out")
        self.good("assemble", "-o", "out2", "--fw", self.firmware_release("p", placeholder=True), "--bl1", "bl1.img")
        self.assertIn("WARNING: firmware/p: board ref is placeholder hardware", self.out)

    def test_firmware_release_directory_refused(self):
        def case(reason, changes=None):
            self.refused(reason, "assemble", "-o", "out", "--fw", "rel", "--chip", KWC1)
            shutil.rmtree("rel")
            self.firmware_release("rel", changes)
        self.firmware_release("rel", {"version": 8})
        case("its header says version = 7, its manifest 8", {"min_bl1": 0})
        case("min_bl1", {"runs_on": [{"chip": "0x4b01", "board": "0x0001"}]})
        case("ids", {"load": {"addr": "0x10000004", "bytes": 700}})
        case("load_addr", {"files": {"img": "ref/other.img"}})
        case("the image of board ref is missing", {"files": {}})
        case("wrong form")
        self.put("rel/ref/firmware.elf", b"changed")
        case("ref/firmware.elf: changed")
        self.put("rel/extra", b"")
        case("extra: not listed")
        os.remove("rel/SIZES.md")
        case("SIZES.md: listed and missing")
        self.put("rel/SHA256SUMS", b"")
        case("SHA256SUMS")
        self.put("rel/manifest.json", b"[]")
        case("no JSON object")
        os.symlink("/etc/hosts", "rel/link")
        case("symbolic link")
        os.remove("rel/manifest.json")
        case("manifest.json is missing")

    def test_rom_directory(self):
        words = self.images()[:4]
        self.good("assemble", "-o", "out", *words, "--rom", self.frozen_rom(), "--chip", KWC1)
        self.assertEqual(json.loads(self.get("out/manifest.json"))["rom_version"], 1)
        self.assertNotIn("WARNING", self.out)
        self.good("verify", "out")
        self.refused("--rom-version says 2", "assemble", "-o", "x", *words, "--rom", "rom-dir", "--rom-version", 2)
        self.refused("this ROM is for chip 0x4B01", "assemble", "-o", "x", *words, "--rom", "rom-dir", "--chip", KWC1S)
        self.put("rom-dir/rom.bin", bytes(0x3FFF) + b"\x01")
        self.refused("is not the ROM of its MANIFEST.txt", "assemble", "-o", "x", *words, "--rom", "rom-dir")
        self.frozen_rom(commit="none: a trial, not a release", more="placeholder chips/kwc1/chip.h\n")
        self.good("assemble", "-o", "out2", *words, "--rom", "rom-dir")
        self.assertEqual(self.out.count("WARNING: rom:"), 2)
        self.put("fw.img", pack(min_rom=2))
        self.refused("the ROM has version 1", "assemble", "-o", "x", *words, "--rom", "rom-dir")

    def test_rom_file(self):
        words = self.images()
        self.put("rom.bin", bytes(0x3000))
        self.refused("the ROM of the chip has 16384", "assemble", "-o", "x", *words)
        self.put("rom.bin", self.get("bl1.img"))
        self.refused("not a ROM", "assemble", "-o", "x", *words)

    def test_bl1_directory(self):
        words = self.images()
        self.put("build/bl1.img", self.get("bl1.img"))
        self.put("build/bl1.elf", b"\x7FELF")
        self.put("build/Makefile", b"no part of a release")
        self.good("assemble", "-o", "out", *words[:2], "--bl1", "build", "--rom-version", 1)
        self.assertEqual(sorted(p for p in tool.read_tree("out") if p.startswith("bl1/")),
                         ["bl1/4B01-0001-v3/bl1.elf", "bl1/4B01-0001-v3/bl1.img"])
        self.assertNotIn("Makefile", self.get("out/SHA256SUMS").decode())

    def test_no_release_is_replaced(self):
        words = self.images()
        self.put("out/keep", b"mine")
        self.refused("exists already", "assemble", "-o", "out", *words)
        self.assertEqual(self.get("out/keep"), b"mine")

    def test_chip_file(self):
        words = self.images()[:-1]
        good = json.loads(tool.read_file(KWC1))
        for change, reason in (({"id": 0}, "not possible"), ({"code_ram": [0]}, "wrong form"), ({"cpu_kinds": ["x"]}, "wrong form"),
                               ({"loader_area": 0x20000}, "not possible"), ({"rom": None}, "wrong form")):
            self.put("chip.json", json.dumps({**good, **change}))
            self.refused(reason, "assemble", "-o", "out", *words, "chip.json")
        del good["data_ram"]
        self.put("chip.json", json.dumps(good))
        self.refused("'data_ram' is missing", "assemble", "-o", "out", *words, "chip.json")
        self.refused("No such file", "assemble", "-o", "out", *words, "none.json")

    def test_test_chip_is_named(self):
        self.put("fw.img", pack(ids=((0x4B7F, 0),)))
        self.good("assemble", "-o", "out", "--fw", "fw.img")
        self.assertIn("never a real part", self.out)

    def test_command_line(self):
        self.images()
        for words in (["assemble", "-o", "out"], ["assemble", "--fw", "fw.img"], ["assemble", "-o", "out", "--fw", "fw.img",
                      "--rom-version", "65536"], [], ["pack"], ["medium", "--layout", "4", "-o", "x", "--slot", "3=fw.img"]):
            self.refused("usage", *words, status=2)


class Gates(Command):
    def gate(self, code):
        return shlex.join([sys.executable, "-c", code])

    def test_passed(self):
        words = self.images()
        code = "import sys; print([open(p, 'rb').read(4) for p in sys.argv[1:]])"
        self.good("assemble", "-o", "out", *words, "--gate", self.gate(code) + " {rom} {bl1} {fw}", "--gate", self.gate("print(1)"))
        gates = json.loads(self.get("out/manifest.json"))["gates"]
        self.assertEqual([gate["status"] for gate in gates], [0, 0])
        self.assertTrue(gates[0]["command"].endswith("rom/rom.bin bl1/4B01-0001-v3/bl1.img firmware/4B01-0001-v7/firmware.img"))
        output = b"[b'\\x00\\x00\\x00\\x00', b'KIMG', b'KIMG']\n"
        self.assertEqual(gates[0]["output_sha256"], hashlib.sha256(output).hexdigest())
        self.assertIn(output.decode(), self.out)
        self.assertNotIn(self.dir, self.get("out/manifest.json").decode())

    def test_failed(self):
        words = self.images()
        self.refused("status 3", "assemble", "-o", "out", *words, "--gate", self.gate("raise SystemExit(3)"))
        self.refused("status 127", "assemble", "-o", "out", *words, "--gate", "/no/such/program")
        self.refused("status 3", "assemble", "-o", "out", *words, "--gate", self.gate("raise SystemExit(3)"), "--gate", self.gate(""))

    def test_one_run_for_every_pair(self):
        words = self.images()
        self.put("bl1b.img", pack(c.BL1, 4))
        self.put("fw2.img", pack(version=8))
        words += ["--bl1", "bl1b.img", "--fw", "fw2.img"]
        self.good("assemble", "-o", "out", *words, "--gate", self.gate("") + " {bl1} {fw}", "--gate", self.gate("") + " {fw}",
                  "--gate", self.gate("print()"))
        self.assertEqual(len(json.loads(self.get("out/manifest.json"))["gates"]), 4 + 2 + 1)

    def test_no_shell(self):
        self.good("assemble", "-o", "out", *self.images(), "--gate", self.gate("import sys; print(sys.argv[1:])") + " '; touch bad' '*'")
        self.assertIn("['; touch bad', '*']", self.out)
        self.assertFalse(os.path.exists("bad"))

    def test_gate_changes_a_file(self):
        code = "import sys; open(sys.argv[1], 'ab').write(b'x')"
        self.refused("a gate changed the files", "assemble", "-o", "out", *self.images(), "--gate", self.gate(code) + " {fw}")

    def test_time_limit_ends_the_whole_group(self):
        child = "import subprocess, sys, time; p = subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(100)']);" \
                "import os; open('pid', 'w').write(f'{p.pid} {os.getpid() == os.getsid(0)}'); time.sleep(40)"
        self.assertEqual(self.run_tool("assemble", "-o", "out", *self.images(), "--gate", self.gate(child), "--gate-seconds", 3), 1)
        self.assertIn("not finished after 3 s", self.err)
        self.assertFalse(os.path.exists("out"))
        pid, leader = self.get("pid").split()
        self.assertEqual(leader, b"True", "the gate has no session of its own, so nothing can end it as a whole")
        pid = int(pid)                                  # no clock is looked at: this test may be paused while the gate runs on
                                                        # 시간을 확인하지 않는다. 검사가 진행되는 동안 이 테스트가 일시 정지될 수
                                                        # 있다.
        for _ in range(100):                            # the system needs a moment to take the dead process away
                                                        # 시스템이 종료된 프로세스를 정리하려면 잠시 시간이 필요하다.
            try:
                os.kill(pid, 0)
            except ProcessLookupError:
                return
            time.sleep(0.1)
        os.kill(pid, signal.SIGKILL)
        self.fail("the child of the gate is still running")

    def test_gate_that_cannot_run(self):
        words = self.images()
        self.refused("no --rom", "assemble", "-o", "out", *words[:4], "--chip", KWC1, "--rom-version", 1, "--gate", "x {rom}", status=2)
        self.refused("empty", "assemble", "-o", "out", *words, "--gate", "", status=2)
        self.refused("quotation", "assemble", "-o", "out", *words, "--gate", "x '", status=2)
        self.refused("above 0", "assemble", "-o", "out", *words, "--gate-seconds", 0, status=2)
        self.put("fw.img", pack())
        self.refused("without one", "assemble", "-o", "out", "--fw", "fw.img", "--gate", "x {bl1}", status=2)


class Verify(Command):
    def setUp(self):
        super().setUp()
        self.images()
        self.put("bl1.img", pack(c.BL1, 3, ((0x4B01, 0),)))
        self.good("assemble", "-o", "out", "--fw", self.firmware_release("rel"), "--bl1", "bl1.img", "--rom", "rom.bin", "--chip", KWC1,
                  "--rom-version", 1)

    def rewrite(self, change):
        """Changes files and then makes manifest and sums agree with them, as somebody would who wants to hide the change."""
        files = tool.read_tree("out")
        manifest = json.loads(files.pop("manifest.json"))
        del files["SHA256SUMS"]
        change(files, manifest)
        manifest["files"] = tool.listing(files)
        for entries in manifest["components"].values():
            for entry in entries:
                if entry["path"] in files:
                    entry.update(manifest["files"][entry["path"]])
        files["manifest.json"] = tool.json_bytes(manifest)
        files["SHA256SUMS"] = tool.sums_text(files)
        shutil.rmtree("out")
        for path, data in files.items():
            self.put("out/" + path, data)

    def test_damage(self):
        for path, change, reason in (("rom/rom.bin", lambda d: d + b"\0", "rom/rom.bin: changed"),
                                     ("rom/rom.bin", None, "rom/rom.bin: listed and missing"),
                                     ("firmware/rel/ref/firmware.img", lambda d: d[:-1] + b"\x01", "changed"),
                                     ("SHA256SUMS", lambda d: d[1:], "SHA256SUMS"), ("SHA256SUMS", None, "SHA256SUMS"),
                                     ("manifest.json", lambda d: d + b" ", "SHA256SUMS"), ("manifest.json", lambda d: d[1:], "no JSON"),
                                     ("manifest.json", lambda d: b"{}", "not format 1"), ("manifest.json", None, "missing")):
            data = self.get("out/" + path)
            os.remove("out/" + path)
            if change:
                self.put("out/" + path, change(data))
            self.refused(reason, "verify", "out")
            self.put("out/" + path, data)
        self.put("out/more", b"")
        self.refused("more: not listed", "verify", "out")
        os.remove("out/more")
        self.good("verify", "out")

    def test_hidden_change(self):
        image, bl1 = "firmware/rel/ref/firmware.img", "bl1/4B01-0000-v3/bl1.img"
        self.rewrite(lambda files, m: None)
        self.good("verify", "out")
        for change, reason in (
                (lambda f, m: f.update({bl1: pack(c.BL1, 1, ((0x4B01, 0),))}), "0x1A"),
                (lambda f, m: f.update({bl1: pack(c.BL1, 4, ((0x4B01, 0),))}), "describes it differently"),
                (lambda f, m: m["matrix"][0].update(verdict="0x1A"), "matrix"), (lambda f, m: m["matrix"].clear(), "matrix"),
                (lambda f, m: m["gates"].append({"command": "x", "status": 1, "output_sha256": ""}), "status 1"),
                (lambda f, m: f.update({"note": b""}), "belongs to no component"),
                (lambda f, m: f.update({"firmware/rel/SIZES.md": b"smaller"}), "firmware/rel/SIZES.md: changed"),
                (lambda f, m: m["chip"].update(id=0x4B02), "0x17"), (lambda f, m: m.pop("chip"), "wrong form"),
                (lambda f, m: m["components"].pop("rom"), "wrong form"), (lambda f, m: f.update({image: pack()[:-1]}), "0x20")):
            before = tool.read_tree("out")
            self.rewrite(change)
            self.refused(reason, "verify", "out")
            shutil.rmtree("out")
            for path, data in before.items():
                self.put("out/" + path, data)

    def test_other_directories(self):
        self.refused("not format 1", "verify", "rel")
        self.refused("missing", "verify", ".")


class Info(Command):
    def test_image(self):
        self.put("e1.img", E1)
        self.good("info", "e1.img")
        for text in ("firmware", "Cortex-M0", "chip 0x4B01 board 0x0001", " confirmed", "0x10002", "both CRCs are right"):
            self.assertIn(text, self.out)
        self.put("e4.img", E4)
        self.refused("0x21", "info", "e4.img")
        self.put("text", b"nothing")
        self.refused("0x11", "info", "text")
        self.refused("No such file", "info", "none")
        self.put("dir/manifest.json", b'{"project": "kw-rtos"}')
        self.refused("no product release", "info", "dir")
        self.put("dir/manifest.json", b'{"project": "product"}')
        self.refused("wrong form", "info", "dir")


class Medium(Command):
    def setUp(self):
        super().setUp()
        self.bl1, self.fw = pack(c.BL1, 3), pack(version=7, min_bl1=2)
        self.put("bl1.img", self.bl1)
        self.put("fw.img", self.fw)

    def test_places_and_erased_rest(self):
        fw4 = pack(version=8, size=5000)
        self.put("fw4.img", fw4)
        for layout, names, places in ((1, ["m.boot1", "m.boot2"], [(0, 0), (1, 0), (0, 0x10000), (1, 0x10000)]),
                                      (2, ["m"], [(0, 0), (0, 0x10000), (0, 0x20000), (0, 0x90000)]),
                                      (3, ["m"], [(0, 0), (0, 0x10000), (0, 0x20000), (0, 0x90000)])):
            with self.subTest(layout=layout):
                self.good("medium", "--layout", layout, "-o", "m", "--slot", "1=bl1.img", "2=bl1.img", "--slot", "3=fw.img", "4=fw4.img",
                          "--chip", KWC1)
                expected = [bytearray(b"\xFF" * (0x100000 // len(names))) for _ in names]
                for (part, offset), data in zip(places, (self.bl1, self.bl1, self.fw, fw4)):
                    expected[part][offset:offset + len(data)] = data
                for name, data in zip(names, expected):
                    self.assertTrue(self.get(name) == data, name)
                    self.assertIn(hashlib.sha256(data).hexdigest(), self.out)
                    os.remove(name)
                self.assertEqual("byte 0x100000 of the user area" in self.out, layout == 2)

    def test_largest_images(self):
        self.put("bl1.img", pack(c.BL1, size=0xF000, load=0, stack=8))
        self.put("fw.img", pack(size=0x6F000, load=0x10000))
        self.good("medium", "--layout", 1, "-o", "m", "--slot", "1=bl1.img", "2=bl1.img")
        self.assertEqual(self.get("m.boot2")[:0x10000], self.get("bl1.img"))
        self.good("medium", "--layout", 3, "-o", "n", "--slot", "3=fw.img", "4=fw.img")
        self.assertEqual(self.get("n")[0x20000:], self.get("fw.img") * 2)

    def test_confirm(self):
        self.good("medium", "--layout", 3, "-o", "m", "--slot", "1=bl1.img", "3=fw.img", "--confirm", 3)
        data = self.get("m")
        self.assertEqual((c.Image(data).state(), c.Image(data[0x20000:]).state()), ((False, False, 0), (True, False, 0)))
        self.assertEqual(data[0x20204:0x20000 + len(self.fw)], self.fw[0x204:])
        self.refused("slot 4 is empty", "medium", "--layout", 3, "-o", "n", "--slot", "3=fw.img", "--confirm", 4, status=2)

    def test_refused(self):
        for name, data in (("old", pack(c.BL1, 1)), ("board2", pack(ids=((0x4B01, 2),))), ("broken", pack()[:-1]),
                           ("rom2", pack(c.BL1, 3, min_rom=2)), ("derived", pack(c.BL1, 3, ((0x4B02, 0),)))):
            self.put(name + ".img", data)
        for reason, slots in (("0x14", ["1=fw.img"]), ("0x14", ["3=bl1.img"]), ("slot 3 without a BL1", ["3=fw.img"]),
                              ("slot 3 started by slot 2", ["1=bl1.img", "2=old.img", "3=fw.img"]),
                              ("no board of the chip runs all", ["1=bl1.img", "3=board2.img"]), ("0x20", ["3=broken.img"]),
                              ("0x19", ["1=rom2.img"]), ("no board of the chip", ["1=derived.img"]), ("No such file", ["3=none"])):
            with self.subTest(slots=slots):
                self.refused(reason, "medium", "--layout", 1, "-o", "m", "--slot", *slots, "--chip", KWC1, "--rom-version", 1)
        for slots in (["5=fw.img"], ["fw.img"], ["3="], ["3=fw.img", "3=fw.img"]):
            self.refused("--slot", "medium", "--layout", 1, "-o", "m", "--slot", *slots, status=2)
        self.put("m.boot2", b"mine")
        self.refused("exists already", "medium", "--layout", 1, "-o", "m", "--slot", "1=bl1.img", "3=fw.img")

    def test_only_the_common_board_counts(self):
        self.put("two.img", pack(ids=((0x4B01, 1), (0x4B02, 0)), min_bl1=1))
        self.good("medium", "--layout", 3, "-o", "m", "--slot", "1=bl1.img", "3=two.img")
        self.assertIn("for chip 0x4B01 board 0x0001\n", self.out)


# ---- the folder ------------------------------------------------------------------------------------------------------
# ---- 폴더

def documented_commands():
    """Command lines of this tool in README.md and in the CI file, as lists of words."""
    found = []
    for name in ("README.md", os.path.join("ci", "product.yml")):
        with open(os.path.join(HERE, name), encoding="utf-8") as file:
            text = re.sub(r"\s*\\\n\s*", " ", file.read())
        for line in re.findall(r"^ *(?:- run: |run: )?(python3 \S*kwrelease\.py .*)$", text, flags=re.M):
            found.append((name, shlex.split(line, comments=True)[2:]))
    return found


class Folder(unittest.TestCase):
    def test_nothing_from_outside(self):
        """The programs import the standard library and each other, and name no folder of another project."""
        for name in ("kwrelease.py", "contract.py", "selftest.py"):
            with open(os.path.join(HERE, name), encoding="utf-8") as file:
                tree = ast.parse(file.read())
            for node in ast.walk(tree):
                modules = ([one.name for one in node.names] if isinstance(node, ast.Import) else
                           [node.module] if isinstance(node, ast.ImportFrom) else [])
                for module in modules:
                    self.assertIn(module.split(".")[0], sys.stdlib_module_names | {"contract", "kwrelease"})
                if name != "selftest.py" and isinstance(node, ast.Constant) and isinstance(node.value, str):
                    self.assertIsNone(re.search(r"(kw-rom|kw-bl1|kw-rtos|chain-test)/|\.\./", node.value), node.value)
        for place, folders, names in os.walk(HERE):
            self.assertFalse([n for n in folders + names if os.path.islink(os.path.join(place, n))])

    def test_documented_commands_are_accepted(self):
        commands = documented_commands()
        self.assertEqual({"assemble", "verify", "info", "medium"} - {words[0] for _, words in commands}, set())
        self.assertIn("ci/product.yml", {name.replace(os.sep, "/") for name, _ in commands})
        for name, words in commands:
            with self.subTest(name=name, words=words), contextlib.redirect_stderr(io.StringIO()) as err:
                try:
                    tool.build_parser().parse_args(words)
                except SystemExit:
                    self.fail(err.getvalue())

    def test_ci_file(self):
        with open(os.path.join(HERE, "ci", "product.yml"), encoding="utf-8") as file:
            text = file.read()
        self.assertTrue(text.startswith("# NOT ACTIVE"))
        self.assertNotIn("\t", text)
        uses = re.findall(r"uses: (\S+)", text)
        self.assertTrue(uses and all(re.search(r"@(PIN-ME-40-hex-commit-id|[0-9a-f]{40})$", one) for one in uses), uses)
        jobs = "\n".join(line for line in text.splitlines() if not line.lstrip().startswith("#"))
        self.assertNotRegex(jobs, r"\b(cmake|ctest|make|kwbuild|kw build|gcc)\b")        # it joins, it builds nothing
            # 파일을 합치기만 하며 빌드는 하지 않는다.

    def test_as_a_program(self):
        done = subprocess.run([sys.executable, os.path.join(HERE, "kwrelease.py"), "info", KWC1], capture_output=True, timeout=60)
        self.assertEqual((done.returncode, done.stdout, b"0x11" in done.stderr), (1, b"", True))
        self.assertFalse(os.path.exists(os.path.join(HERE, "__pycache__")))


class RealFiles(Command):
    """The files that the ROM and BL1 projects really built, with a stand-in for the firmware."""

    def setUp(self):
        if not REAL.rom or not REAL.bl1:
            self.skipTest("no --rom and --bl1 given")
        super().setUp()
        folder = REAL.bl1[0]
        self.first = c.Image(tool.read_file(os.path.join(folder, "bl1.img") if os.path.isdir(folder) else folder))
        self.id = self.first.ids[0]
        chips = {tool.load_chip(path)["id"]: path for path in (KWC1, KWC1S)}
        self.chip = chips[self.id[0]]
        facts = tool.load_chip(self.chip)
        self.put("fw.img", pack(version=7, min_bl1=1, ids=((self.id[0], 0),), stack=sum(facts["data_ram"])))
        self.words = ["--fw", "fw.img", "--bl1", *REAL.bl1, "--rom", REAL.rom, "--chip", self.chip]
        if not os.path.isdir(REAL.rom):
            self.words += ["--rom-version", 1]

    def test_release(self):
        self.good("assemble", "-o", "out", *self.words)
        self.good("verify", "out")
        for part, given, name in [("rom", REAL.rom, "rom.bin")] + [("bl1", path, "bl1.img") for path in REAL.bl1]:
            data = tool.read_file(os.path.join(given, name) if os.path.isdir(given) else given)
            self.assertIn(data, [d for p, d in tool.read_tree("out").items() if p.startswith(part + "/")])

    def test_refused(self):
        self.put("fw.img", pack(min_bl1=self.first.version + 1, ids=((self.id[0], 0),), stack=0x20008000))
        self.refused("0x1A", "assemble", "-o", "out", *self.words)
        self.put("fw.img", pack(ids=((0x4B7E, 0),)))
        self.refused("0x17", "assemble", "-o", "out", *self.words)

    def test_medium(self):
        self.put("bl1.img", self.first.data)
        for layout in c.MEDIA:
            self.good("medium", "--layout", layout, "-o", f"m{layout}", "--slot", "1=bl1.img", "3=fw.img", "--chip", self.chip)
            self.assertEqual(self.get("m1.boot1" if layout == 1 else f"m{layout}")[:len(self.first.data)], self.first.data)


# ---- planted mistakes ------------------------------------------------------------------------------------------------
# ---- 일부러 넣은 오류

PLANTED = (                                             # file, right, wrong
                                                        # 파일, 올바른 값, 잘못된 값
    ("contract.py", "i.min_bl1 > (bl1 or 0)", "i.min_bl1 > (bl1 or 0) + 1"),
    ("contract.py", "if i.min_rom > (loader_version or 0):", "if loader_version and i.min_rom > loader_version:"),
    ("contract.py", "(b == 0 or board == 0 or b == board)", "(b == 0 or b == board)"),
    ("contract.py", "values[17:33:2], values[18:33:2]", "values[18:33:2], values[17:33:2]"),
    ("contract.py", "rnd(self.payload_size) + rnd(self.sig_size)", "self.payload_size + self.sig_size"),
    ("contract.py", "i.load_addr + i.loaded > window[1]", "i.load_addr + i.loaded > window[1] + 4"),
    ("contract.py", "i.load_addr + i.payload_size - 8", "i.load_addr + i.payload_size - 4"),
    ("contract.py", "if len(i.data) < PAYLOAD_AT + i.loaded:", "if len(i.data) < PAYLOAD_AT:"),
    ("contract.py", "words[4] == self.hdr_crc ^ TRIAL", "words[1] == self.hdr_crc ^ TRIAL"),
    ("contract.py", "4: (0, 0x90000)}),\n    3:", "4: (0, 0x80000)}),\n    3:"),
    ("contract.py", "pair = chip, board or other", "pair = chip, board"),
    ("kwrelease.py", "high = bl1.load_addr ", "high = high "),
    ("kwrelease.py", "        if bl1.load_addr < first:", "        if bl1.load_addr < 0:"),
    ("kwrelease.py", "base < top <= base + size", "base <= top <= base + size + 8"),
    ("kwrelease.py", "        if path not in used:", "        if False:"),
    ("kwrelease.py", "if chip is None or pair[0] == chip[\"id\"]]", "if True]"),
    ("kwrelease.py", "        if status:\n", "        if status < 0:\n"),
    ("kwrelease.py", "if read_tree(staging) != product.files:", "if False:"),
    ("kwrelease.py", "stderr=subprocess.STDOUT,\n                                   start_new_session=True", "stderr=subprocess.STDOUT"),
    ("kwrelease.py", "for path in sorted(set(files) - set(listed))]", "for path in ()]"),
    ("kwrelease.py", "    if facts[\"rom.bin\"] != sha256(files[\"rom.bin\"]):", "    if False:"),
    ("kwrelease.py", "for key, value in stated.items() if header[key] != value]", "for key, value in ()]"),
    ("kwrelease.py", "        if product.judge() != manifest[\"matrix\"]:", "        if False:"),
    ("kwrelease.py", "bytearray(b\"\\xFF\" * size)", "bytearray(size)"),
    ("kwrelease.py", "image.confirmed() if slot in args.confirm else image", "image.confirmed()"),
    ("kwrelease.py", "for two in firmware for one in bl1 or [None]]", "for two in firmware for one in list(bl1)[:1] or [None]]"),
    ("kwrelease.py", "        shutil.rmtree(staging, ignore_errors=True)", "        pass"),
)


def limits():
    """No planted mistake may take the computer with it."""
    resource.setrlimit(resource.RLIMIT_CPU, (60, 60))
    with contextlib.suppress(ValueError, OSError):      # macOS does not take this one
                                                        # macOS에서는 이 값을 받지 않는다.
        resource.setrlimit(resource.RLIMIT_AS, (2 << 30, 2 << 30))


def planted():
    """Every mistake in a fresh copy of the folder; its tests must fail, and the tests of an unchanged copy must pass."""
    missed = []
    for number, (name, right, wrong) in enumerate((("contract.py", "", ""),) + PLANTED):
        with tempfile.TemporaryDirectory(prefix="kw-release-") as folder:
            copy = os.path.join(folder, "release")
            shutil.copytree(HERE, copy, ignore=shutil.ignore_patterns("__pycache__"))
            path = os.path.join(copy, name)
            with open(path, encoding="utf-8") as file:
                text = file.read()
            if number and text.count(right) != 1:
                sys.exit(f"planted mistake {number}: {right!r} is {text.count(right)} times in {name}")
            with open(path, "w", encoding="utf-8") as file:
                file.write(text.replace(right, wrong) if number else text)
            process = subprocess.Popen([sys.executable, os.path.join(copy, "selftest.py")], stdout=subprocess.DEVNULL,
                                       stderr=subprocess.PIPE, start_new_session=True, preexec_fn=limits)
            try:
                errors = process.communicate(timeout=300)[1].decode("utf-8", "replace")
                status = process.returncode
            except subprocess.TimeoutExpired:
                status, errors = 124, ""
            finally:
                with contextlib.suppress(ProcessLookupError, PermissionError):
                    os.killpg(process.pid, signal.SIGKILL)
                process.wait()
        found = sorted(set(re.findall(r"^(?:FAIL|ERROR): (\w+)", errors, flags=re.M)))
        right_result = status == 0 if number == 0 else status == 1 and bool(found)
        if not right_result:
            missed.append(number)
        text = " ".join(f"{number:2} {name}: {right}  ->  {wrong}  [{', '.join(found[:3])}]".split())
        print(f"{'ok' if right_result else 'WRONG':6}" + (text if number else "the unchanged copy"), flush=True)
    print(f"{len(PLANTED)} mistakes planted, {len([n for n in missed if n])} missed")
    return 1 if missed else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("what", nargs="?", choices=("planted",))
    parser.add_argument("--rom", metavar="FILE|DIR")
    parser.add_argument("--bl1", nargs="+", default=[], metavar="FILE|DIR", help="all of one chip")
    args = parser.parse_args()
    if args.what:
        return planted()
    if bool(args.rom) != bool(args.bl1):
        parser.error("--rom and --bl1 belong together")
    REAL.rom, REAL.bl1 = args.rom and os.path.abspath(args.rom), [os.path.abspath(path) for path in args.bl1]
    result = unittest.main(argv=[sys.argv[0]], exit=False).result
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    sys.exit(main())
