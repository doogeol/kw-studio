#!/usr/bin/env python3
"""Puts the finished files of the ROM code, the BL1 and the firmware together: a product release, or the content of a boot medium.

  kwrelease.py assemble -o OUT --fw DIR... [--bl1 FILE|DIR]... [--rom FILE|DIR] [--rom-version N] [--chip FILE.json]
               [--gate 'COMMAND']... [--name NAME]
  kwrelease.py verify DIR                       hashes again, contract checks again
  kwrelease.py info FILE|DIR                    header fields of an image, or the manifest as a table
  kwrelease.py medium --layout 1|2|3 -o OUT --slot N=FILE... [--confirm N]... [--chip FILE.json] [--rom-version N]

It builds nothing and changes no image. It reads the files named on the command line and no path inside a project. README.md says
what is checked. Exit status: 0 done; 1 refused, the reasons are printed and nothing was written; 2 wrong command line.
"""
import argparse
import hashlib
import json
import os
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import threading

sys.dont_write_bytecode = True
import contract as c                                                            # noqa: E402  (no __pycache__ in this folder)

GATE_SECONDS = 1800
ROM_TITLE = "kw-rom release manifest, format 1"
OWN_FILES = ("manifest.json", "SHA256SUMS")


class Refused(Exception):
    """The release cannot be made. The arguments are the reasons, one per line of the report."""


class Usage(Exception):
    """The command line asks for something that makes no sense."""


# ---- files -----------------------------------------------------------------------------------------------------------
# ---- 파일

def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read_file(path):
    try:
        with open(path, "rb") as file:
            return file.read()
    except OSError as error:
        raise Refused(f"{path}: {error.strerror}") from None


def read_tree(directory):
    """{path with '/': content} of every file below `directory`. A link is refused: it may lead out of the directory."""
    def fail(error):
        raise Refused(f"{error.filename}: {error.strerror}")
    found = {}
    for place, folders, names in os.walk(directory, onerror=fail):
        for name in folders + names:
            full = os.path.join(place, name)
            if os.path.islink(full):
                raise Refused(f"{full}: a release holds no symbolic link")
            if name in names:
                found[os.path.relpath(full, directory).replace(os.sep, "/")] = read_file(full)
    return found


def read_json(data, what):
    try:
        value = json.loads(data)
    except ValueError as error:
        raise Refused(f"{what}: no JSON: {error}") from None
    if not isinstance(value, dict):
        raise Refused(f"{what}: no JSON object")
    return value


def json_bytes(value):
    return (json.dumps(value, ensure_ascii=False, indent=1, sort_keys=True) + "\n").encode()


def sums_text(files):
    return "".join(f"{sha256(data)}  {path}\n" for path, data in sorted(files.items())).encode()


def hash_faults(files, listed, what):
    """Compares {path: content} with the "files" of a manifest: {path: {"sha256": .., "bytes": ..}}."""
    faults = [f"{what}{path}: listed and missing" for path in sorted(set(listed) - set(files))]
    faults += [f"{what}{path}: not listed in the manifest" for path in sorted(set(files) - set(listed))]
    faults += [f"{what}{path}: changed, its SHA-256 or size is not the listed one" for path in sorted(set(files) & set(listed))
               if listed[path] != {"sha256": sha256(files[path]), "bytes": len(files[path])}]
    return faults


def listing(files):
    return {path: {"sha256": sha256(data), "bytes": len(data)} for path, data in files.items()}


# ---- facts of the chip -----------------------------------------------------------------------------------------------
# ---- 칩 정보

def number(value):
    if isinstance(value, bool) or not isinstance(value, (int, str)):
        raise ValueError
    return value if isinstance(value, int) else int(value, 0)


def chip_facts(value, what):
    """The numbers of a chip file that the checks need. Other keys are ignored."""
    try:
        chip = {"name": str(value["name"]), "id": number(value["id"]), "cpu_kinds": [number(n) for n in value["cpu_kinds"]],
                "loader_area": number(value["loader_area"])}
        for region in ("rom", "code_ram", "data_ram"):
            base, size = value[region]
            chip[region] = [number(base), number(size)]
    except KeyError as error:
        raise Refused(f"{what}: {error} is missing") from None
    except (TypeError, ValueError):
        raise Refused(f"{what}: a value has the wrong form; see chips/ for an example") from None
    if not 0 < chip["id"] < 0xFFFF or not 0 < chip["loader_area"] < chip["code_ram"][1]:
        raise Refused(f"{what}: chip id 0x{chip['id']:X} or loader area {chip['loader_area']} is not possible")
    return chip


def load_chip(path):
    return chip_facts(read_json(read_file(path), path), path) if path else None


# ---- do they fit together --------------------------------------------------------------------------------------------
# ---- 조합의 호환성 확인

def stack_fault(image, chip):
    top = c.stack_top(image)
    if chip is None or top is None:
        return ""
    base, size = chip["data_ram"]
    return "" if base < top <= base + size and top % 4 == 0 else f"its first stack pointer 0x{top:08X} is not in data RAM"


def code_window(chip):
    return (0, 1 << 32) if chip is None else (chip["code_ram"][0], sum(chip["code_ram"]))


def verdict_text(code, text):
    return f"0x{code:02X}: {text}" if code else "fits"


def bl1_verdict(bl1, chip_id, board, chip, rom_version):
    """What the ROM of this chip says to a BL1."""
    code, text = c.check(bl1, c.BL1, rom_version, chip=chip_id, board=board, accept=chip and chip["cpu_kinds"],
                         window=code_window(chip))
    if not code and chip:
        first = sum(chip["code_ram"]) - chip["loader_area"]
        if bl1.load_addr < first:                       # the ROM would take it; the memory map of the contract does not [6]
                                                        # ROM이 허용해도 규약의 메모리 맵이 허용하지 않는다 [6].
            return f"it is loaded to 0x{bl1.load_addr:08X}, below the loader area at 0x{first:08X}"
    return verdict_text(code, text) if code else stack_fault(bl1, chip) or "fits"


def firmware_verdict(firmware, bl1, chip_id, board, chip, rom_version):
    """What the loader in front of a firmware says to it: a BL1, or the ROM if `bl1` is None."""
    low, high = code_window(chip)
    if bl1:
        refused = bl1_verdict(bl1, chip_id, board, chip, rom_version)
        if refused != "fits":
            return "the BL1 does not start: " + refused
        high = bl1.load_addr                            # a BL1 loads below itself only [6]
                                                        # BL1은 자신보다 낮은 주소에만 로드한다 [6].
    code, text = c.check(firmware, c.FIRMWARE, rom_version, bl1=bl1.version if bl1 else None, chip=chip_id, board=board,
                         accept=chip and chip["cpu_kinds"], window=(low, high))
    return verdict_text(code, text) if code else stack_fault(firmware, chip) or "fits"


def build_matrix(firmware, bl1, chip, rom_version):
    """Every firmware with every BL1 of the same board. `firmware`, `bl1`: {path: Image}. Returns (rows, faults).

    All BL1 of a release that serve a board must start all firmware of that board: a device holds two copies of each, and any pair
    of them may meet [4.2]. A firmware identity without a BL1 has to start from the ROM directly.
    """
    rows, faults, used = [], [], set()

    def row(fw_path, bl1_path, chip_id, board):
        verdict = firmware_verdict(firmware[fw_path], bl1.get(bl1_path), chip_id, board, chip, rom_version)
        rows.append({"firmware": fw_path, "bl1": bl1_path, "chip": f"0x{chip_id:04x}", "board": f"0x{board:04x}",
                     "verdict": verdict})
        if verdict != "fits":
            loader = f"started by {bl1_path}" if bl1_path else "without a BL1"
            faults.append(f"{fw_path} {loader} on {c.ids_text([(chip_id, board)])}: {verdict}")

    for fw_path, image in firmware.items():
        ids = [pair for pair in dict.fromkeys(image.ids) if chip is None or pair[0] == chip["id"]]
        if not ids:
            faults.append(f"{fw_path}: 0x17: built for {c.ids_text(image.ids)}, not for {c.ids_text([(chip['id'], 0)])}")
        served = {path: c.common_ids(ids, other.ids) for path, other in bl1.items()}
        for path, pairs in served.items():
            for chip_id, board in pairs:
                used.add(path)
                row(fw_path, path, chip_id, board)
        for pair in ids:
            if not any(c.common_ids([pair], pairs) for pairs in served.values()):
                row(fw_path, None, *pair)
    for path in bl1:
        if path not in used:
            faults.append(f"{path}: built for {c.ids_text(bl1[path].ids)}; no firmware of this release runs there")
    return rows, faults


def image_faults(images, kind):
    """What is wrong with each file by itself, whatever it is combined with."""
    faults = []
    for path, image in images.items():
        code, text = c.check(image, kind, 0xFFFF, bl1=0xFFFFFFFF)
        faults += [f"{path}: {fault}" for fault in ([verdict_text(code, text)] if code else c.file_faults(image))]
    return faults


# ---- components ------------------------------------------------------------------------------------------------------
# ---- 구성 요소

def header_fields(image):
    """The header for a manifest: addresses and check values as text, everything else as numbers."""
    fields = {name: getattr(image, name) for name in ("type", "cpu", "version", "rollback", "min_bl1", "min_rom", "payload_size",
                                                      "sig_size", "stamp", "flags_opt", "flags_req")}
    fields.update({name: f"0x{getattr(image, name):08x}" for name in ("load_addr", "entry", "payload_crc", "hdr_crc")})
    fields["ids"] = [{"chip": f"0x{chip:04x}", "board": f"0x{board:04x}"} for chip, board in image.ids]
    fields["state"] = image.state_text()
    return fields


class Product:
    """The files of a release and what is known about them. `files`: {path in the release: content}."""

    def __init__(self, chip, rom_version):
        self.chip, self.rom_version = chip, rom_version
        self.files, self.warnings = {}, []
        self.components = {"rom": [], "bl1": [], "firmware": []}

    def add(self, part, path, data, role):
        self.files[path] = data
        entry = {"path": path, "role": role, "sha256": sha256(data), "bytes": len(data)}
        if role == "image":
            entry["header"] = header_fields(c.Image(data))
        self.components[part].append(entry)

    def images(self, part):
        return {entry["path"]: c.Image(self.files[entry["path"]]) for entry in self.components[part] if entry["role"] == "image"}

    def judge(self):
        """The contract checks. Returns the matrix or raises Refused with every reason."""
        firmware, bl1 = self.images("firmware"), self.images("bl1")
        faults = image_faults(firmware, c.FIRMWARE) + image_faults(bl1, c.BL1)
        rows = []
        if not faults:                                  # the combinations of a broken file say nothing
                                                        # 파일이 손상되면 해당 파일이 포함된 조합을 판단할 수 없다.
            rows, faults = build_matrix(firmware, bl1, self.chip, self.rom_version)
        faults += self.rom_faults()
        if faults:
            raise Refused(*faults)
        return rows

    def rom_faults(self):
        for entry in self.components["rom"]:
            if entry["path"] == "rom/rom.bin":
                if self.files[entry["path"]][:4] == b"KIMG":
                    return ["rom/rom.bin: this is an image for a slot, not a ROM"]
                if self.chip and entry["bytes"] != self.chip["rom"][1]:
                    return [f"rom/rom.bin: {entry['bytes']} bytes, the ROM of the chip has {self.chip['rom'][1]}"]
        return []

    def free_name(self, name):
        """`name`, or `name-2` ... if the release has a folder of that name already."""
        for ending in [""] + [f"-{n}" for n in range(2, len(self.files) + 3)]:
            if not any(path.startswith(name + ending + "/") for path in self.files):
                return name + ending
        raise AssertionError(name)


def image_folder(part, image):
    """Folder of a single image. Two builds of one identity and version may stand side by side: free_name() numbers them."""
    chip, board = image.ids[0] if image.ids else (0, 0)
    return f"{part}/{chip:04X}-{board:04X}-v{image.version}"


def add_rom(product, path, version_given):
    if not os.path.isdir(path):
        product.add("rom", "rom/rom.bin", read_file(path), "rom")
        return
    if not all(os.path.isfile(os.path.join(path, name)) for name in ("rom.bin", "MANIFEST.txt")):
        raise Refused(f"{path}: no frozen ROM: it needs rom.bin and MANIFEST.txt. Of a build directory name the file rom.bin")
    files = read_tree(path)
    lines = files["MANIFEST.txt"].decode("utf-8", "replace").splitlines()
    facts = dict(line.split(None, 1) for line in lines[1:] if len(line.split(None, 1)) == 2)
    if lines[:1] != [ROM_TITLE] or not {"version", "chip-id", "rom.bin"} <= set(facts):
        raise Refused(f"{path}/MANIFEST.txt: not a '{ROM_TITLE}'")
    try:
        version, chip_id = int(facts["version"], 0), int(facts["chip-id"], 0)
    except ValueError:
        raise Refused(f"{path}/MANIFEST.txt: version or chip-id is no number") from None
    if facts["rom.bin"] != sha256(files["rom.bin"]):
        raise Refused(f"{path}/rom.bin is not the ROM of its MANIFEST.txt")
    if version_given not in (None, version):
        raise Refused(f"{path}: this ROM has version {version}, --rom-version says {version_given}")
    if product.chip and product.chip["id"] != chip_id:
        raise Refused(f"{path}: this ROM is for chip 0x{chip_id:04X}, --chip is 0x{product.chip['id']:04X}")
    product.rom_version = version
    for name, data in sorted(files.items()):
        product.add("rom", "rom/" + name, data, "rom" if name == "rom.bin" else os.path.splitext(name)[1][1:] or "file")
    if any(line.startswith("placeholder ") for line in lines):
        product.warnings.append("rom: its manifest lists files with invented numbers: not fit for a mask")
    if facts.get("commit", "none").startswith("none"):
        product.warnings.append("rom: made as a trial, it names no commit")


def add_bl1(product, path):
    built = os.path.isdir(path)
    data = read_file(os.path.join(path, "bl1.img") if built else path)
    target = product.free_name(image_folder("bl1", c.Image(data)))
    product.add("bl1", f"{target}/bl1.img", data, "image")
    for role in ("elf", "map") if built else ():        # what a debugger and a reader need, if the build left it
                                                        # 빌드 후 파일이 남아 있으면 디버거와 읽는 사람에게 필요한 항목을 챙긴다.
        extra = os.path.join(path, "bl1." + role)
        if os.path.isfile(extra):
            product.add("bl1", f"{target}/bl1.{role}", read_file(extra), role)


def add_firmware(product, path):
    if not os.path.isdir(path):
        data = read_file(path)
        product.add("firmware", product.free_name(image_folder("firmware", c.Image(data))) + "/firmware.img", data, "image")
        return
    if not os.path.isfile(os.path.join(path, "manifest.json")):
        raise Refused(f"{path}: no release of the firmware: manifest.json is missing")
    files = read_tree(path)
    manifest, roles, faults = check_firmware_release(files, path)
    if faults:
        raise Refused(*faults)
    target = product.free_name("firmware/" + os.path.basename(os.path.abspath(path)))
    for name, data in sorted(files.items()):
        product.add("firmware", f"{target}/{name}", data, roles.get(name, "file"))
    if manifest.get("source", {}).get("dirty"):
        product.warnings.append(f"{target}: built from sources that were not committed")
    for board in manifest["boards"]:
        if board.get("placeholder"):
            product.warnings.append(f"{target}: board {board.get('board')} is placeholder hardware")


def check_firmware_release(files, what):
    """A release directory of the firmware project: every hash, and its manifest against the headers of its images.
    Returns (manifest, {path: role}, faults)."""
    manifest = read_json(files["manifest.json"], f"{what}/manifest.json")
    if manifest.get("format") != 1 or manifest.get("project") != "kw-rtos":
        raise Refused(f"{what}/manifest.json: not format 1 of project kw-rtos")
    roles, faults = {"manifest.json": "manifest", "SHA256SUMS": "sums"}, []
    try:
        faults += hash_faults({n: d for n, d in files.items() if n not in OWN_FILES}, manifest["files"], f"{what}/")
        if files.get("SHA256SUMS") != sums_text({n: d for n, d in files.items() if n != "SHA256SUMS"}):
            faults.append(f"{what}/SHA256SUMS: does not name every file with its SHA-256")
        for board in manifest["boards"]:
            for listed in board["images"]:
                for role, name in listed["files"].items():
                    roles[name] = "image" if role == "img" else role
                name = listed["files"]["img"]
                if name not in files:
                    faults.append(f"{what}/{name}: the image of board {board['board']} is missing")
                    continue
                header = header_fields(c.Image(files[name]))
                stated = {"version": listed["version"], "cpu": listed["cpu_kind"], "min_bl1": listed["min_bl1"],
                          "min_rom": listed["min_rom"], "ids": listed["runs_on"], "load_addr": listed["load"]["addr"],
                          "payload_size": listed["load"]["bytes"]}
                faults += [f"{what}/{name}: its header says {key} = {header[key]}, its manifest {value}"
                           for key, value in stated.items() if header[key] != value]
            for module in board.get("modules", []):
                roles[module["file"]] = "module"
        if "image" not in roles.values():
            faults.append(f"{what}: the release holds no image")
    except (KeyError, TypeError, AttributeError) as error:
        raise Refused(f"{what}/manifest.json: a part is missing or has the wrong form ({error})") from None
    return manifest, roles, faults


# ---- gates -----------------------------------------------------------------------------------------------------------
# ---- 통과 조건

def gate_lines(template, product, rows):
    """The command as lists of words, once for every pair of BL1 and firmware it names. A zero byte stands where the directory of
    the release goes: the manifest shows the words without it."""
    try:
        words = shlex.split(template)
    except ValueError as error:
        raise Usage(f"--gate {template!r}: {error}") from None
    if not words:
        raise Usage("--gate: empty command")
    if "{rom}" in template and "rom/rom.bin" not in product.files:
        raise Usage("--gate names {rom}, but there is no --rom")
    if "{bl1}" in template and any(row["bl1"] is None for row in rows):
        raise Usage("--gate names {bl1}, but a firmware of this release starts without one")
    lines = []
    for row in rows:
        line = [word.replace("{rom}", "\0rom/rom.bin").replace("{bl1}", f"\0{row['bl1']}").replace("{fw}", f"\0{row['firmware']}")
                for word in words]
        if line not in lines:
            lines.append(line)
    return lines


def run_gate(words, seconds):
    """Runs one command without a shell, shows its output, and ends its whole process group after `seconds`.
    Returns (status, SHA-256 of the output); status 124 = out of time, 127 = it could not be started."""
    digest = hashlib.sha256()
    try:
        process = subprocess.Popen(words, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   start_new_session=True)
    except OSError as error:
        print(f"{words[0]}: {error.strerror}")
        return 127, digest.hexdigest()
    late = threading.Event()

    def end():
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except (ProcessLookupError, PermissionError):   # nothing of the group is left
                                                        # 그룹에 아무것도 남지 않았다.
            pass
    timer = threading.Timer(seconds, lambda: (late.set(), end()))
    timer.start()
    try:
        for part in iter(lambda: process.stdout.read1(65536), b""):
            digest.update(part)
            sys.stdout.write(part.decode("utf-8", "replace"))
        status = process.wait()
    finally:
        timer.cancel()
        end()
        process.wait()
        process.stdout.close()
    return 124 if late.is_set() else status, digest.hexdigest()


def run_gates(templates, product, rows, directory, seconds):
    results, faults = [], []
    planned = [line for template in templates for line in gate_lines(template, product, rows)]
    for line in planned:
        shown = shlex.join(word.replace("\0", "") for word in line)
        print(f"gate: {shown}")
        sys.stdout.flush()
        status, digest = run_gate([word.replace("\0", directory + os.sep) for word in line], seconds)
        results.append({"command": shown, "status": status, "output_sha256": digest})
        if status:
            faults.append(f"gate: {shown}: " + (f"not finished after {seconds} s" if status == 124 else f"status {status}"))
    if faults:
        raise Refused(*faults)
    return results


# ---- commands --------------------------------------------------------------------------------------------------------
# ---- 명령

def not_checked(product):
    """What the contract asks for and this release could not be asked, in words."""
    missing = []
    if product.chip is None:
        missing.append("CPU kind, RAM addresses and loader area: no --chip")
    if product.rom_version is None:
        missing.append("ROM version: not given; no image asks for one")
    if not product.components["rom"]:
        missing.append("ROM: not part of this release")
    return missing


def assemble(args):
    out = os.path.abspath(args.output)
    if os.path.lexists(out):
        raise Refused(f"{args.output} exists already; a release is never replaced")
    if args.gate_seconds <= 0:
        raise Usage("--gate-seconds: a time above 0")
    product = Product(load_chip(args.chip), args.rom_version)
    if args.rom:
        add_rom(product, args.rom, args.rom_version)
    for path in args.bl1:
        add_bl1(product, path)
    for path in args.fw:
        add_firmware(product, path)
    rows = product.judge()
    for path, image in {**product.images("bl1"), **product.images("firmware")}.items():
        if any(chip in c.TEST_CHIPS for chip, _ in image.ids):
            product.warnings.append(f"{path}: runs on a test chip, which is never a real part")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    staging = tempfile.mkdtemp(prefix=os.path.basename(out) + ".tmp-", dir=os.path.dirname(out))
    try:
        for path, data in product.files.items():
            write_file(os.path.join(staging, path), data)
        gates = run_gates(args.gate, product, rows, staging, args.gate_seconds)
        if read_tree(staging) != product.files:         # the gates got the files themselves
                                                        # 검사에 파일 자체를 넘겼다.
            raise Refused("a gate changed the files of the release")
        manifest = {"format": 1, "project": "product", "name": args.name or os.path.basename(out), "chip": product.chip,
                    "rom_version": product.rom_version, "components": product.components, "matrix": rows, "gates": gates,
                    "not_checked": not_checked(product), "warnings": product.warnings, "files": listing(product.files)}
        product.files["manifest.json"] = json_bytes(manifest)
        write_file(os.path.join(staging, "manifest.json"), product.files["manifest.json"])
        write_file(os.path.join(staging, "SHA256SUMS"), sums_text(product.files))
        mask = os.umask(0)
        os.umask(mask)
        os.chmod(staging, 0o777 & ~mask)                # mkdtemp() makes a directory for this user only
                                                        # mkdtemp()는 이 사용자만 쓸 수 있는 디렉터리를 만든다.
        if os.path.lexists(out):
            raise Refused(f"{args.output} appeared while the release was made")
        os.rename(staging, out)
    finally:
        shutil.rmtree(staging, ignore_errors=True)
    show_manifest(manifest)
    print(f"written: {args.output}")


def write_file(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "xb") as file:
        file.write(data)


def verify(args):
    files = read_tree(args.directory)
    if "manifest.json" not in files:
        raise Refused(f"{args.directory}: manifest.json is missing")
    manifest = read_json(files["manifest.json"], "manifest.json")
    if manifest.get("format") != 1 or manifest.get("project") != "product":
        raise Refused("manifest.json: not format 1 of a product release")
    try:
        faults = hash_faults({n: d for n, d in files.items() if n not in OWN_FILES}, manifest["files"], "")
        if files.get("SHA256SUMS") != sums_text({n: d for n, d in files.items() if n != "SHA256SUMS"}):
            faults.append("SHA256SUMS: does not name every file with its SHA-256")
        if faults:
            raise Refused(*faults)
        chip = manifest["chip"]
        product = Product(chip and chip_facts(chip, "manifest.json: chip"), manifest["rom_version"])
        for part, entries in product.components.items():
            for entry in manifest["components"][part]:
                product.add(part, entry["path"], files[entry["path"]], entry["role"])
                faults += [f"{entry['path']}: the manifest describes it differently"] if entries[-1] != entry else []
        if set(product.files) != set(manifest["files"]):
            faults.append("manifest.json: a file belongs to no component")
        if product.judge() != manifest["matrix"]:
            faults.append("manifest.json: the matrix is not the one these images give")
        for path in [p for p in product.files if p.startswith("firmware/") and p.count("/") == 2 and p.endswith("/manifest.json")]:
            folder = path[:-len("manifest.json")]
            faults += check_firmware_release({p[len(folder):]: d for p, d in files.items() if p.startswith(folder)}, folder[:-1])[2]
        faults += [f"gate: {gate['command']}: status {gate['status']}" for gate in manifest["gates"] if gate["status"]]
    except (KeyError, TypeError, AttributeError, ValueError) as error:
        raise Refused(f"manifest.json: a part is missing or has the wrong form ({error})") from None
    if faults:
        raise Refused(*faults)
    print(f"{len(manifest['files'])} files and {len(manifest['matrix'])} combinations as the manifest says; "
          f"{len(manifest['gates'])} gates were run when it was made")


def table(rows):
    widths = [max(len(row[i]) for row in rows) for i in range(len(rows[0]) - 1)]
    for row in rows:
        print("  " + "  ".join([cell.ljust(width) for cell, width in zip(row, widths)] + [row[-1]]).rstrip())


def show_manifest(manifest):
    print(f"{manifest['name']}: " + (f"chip {manifest['chip']['name']} 0x{manifest['chip']['id']:04X}" if manifest["chip"]
                                     else "no chip file") + (f", ROM version {manifest['rom_version']}"
                                                             if manifest["rom_version"] is not None else ""))
    rows = [("part", "file", "bytes", "version", "runs on")]
    for part, entries in manifest["components"].items():
        for entry in entries:
            head = entry.get("header")
            rows.append((part, entry["path"], str(entry["bytes"]), str(head["version"]) if head else "",
                         ", ".join(f"{pair['chip']}:{pair['board']}" for pair in head["ids"]) if head else ""))
    table(rows)
    print("combinations")
    table([("firmware", "started by", "chip:board", "verdict")] + [
        (row["firmware"], row["bl1"] or "the ROM", f"{row['chip']}:{row['board']}", row["verdict"]) for row in manifest["matrix"]])
    for gate in manifest["gates"]:
        print(f"gate: status {gate['status']}: {gate['command']}")
    for text in manifest["not_checked"]:
        print(f"not checked: {text}")
    for text in manifest["warnings"]:
        print(f"WARNING: {text}")


def info(args):
    if os.path.isdir(args.path):
        manifest = read_json(read_file(os.path.join(args.path, "manifest.json")), "manifest.json")
        if manifest.get("project") != "product":
            raise Refused(f"{args.path}: no product release")
        try:
            show_manifest(manifest)
        except (KeyError, TypeError, AttributeError) as error:
            raise Refused(f"manifest.json: a part is missing or has the wrong form ({error})") from None
        return
    image = c.Image(read_file(args.path))
    if image.magic != c.MAGIC:
        raise Refused(f"{args.path}: 0x11: no image: the magic is missing")
    rows = [(name, f"0x{getattr(image, name):X}", str(getattr(image, name))) for name in c.FIELDS + ("hdr_crc",)]
    names = {"type": c.KIND.get(image.type, "unknown"), "cpu": c.CPU.get(image.cpu, "unknown")}
    table([(name, text, names.get(name, plain)) for name, text, plain in rows] +
          [("runs on", "", c.ids_text(image.ids)), ("state", "", image.state_text())])
    faults = image_faults({args.path: image}, image.type if image.type in c.KIND else c.FIRMWARE)
    if faults:
        raise Refused(*faults)
    print("the file is complete and both CRCs are right")


def medium(args):
    """The slots of a boot medium as files for the provisioning of a device [3]."""
    title, parts, places = c.MEDIA[args.layout]
    slots = {}
    for text in args.slot:
        name, _, path = text.partition("=")
        if name not in ("1", "2", "3", "4") or not path or int(name) in slots:
            raise Usage(f"--slot {text}: a slot 1 to 4, once each, as N=FILE")
        slots[int(name)] = path
    for slot in args.confirm:
        if slot not in slots:
            raise Usage(f"--confirm {slot}: slot {slot} is empty")
    if any(os.path.lexists(args.output + part[0]) for part in parts):
        raise Refused(f"{args.output} exists already")
    images = {slot: c.Image(read_file(path)) for slot, path in sorted(slots.items())}
    chip = load_chip(args.chip)
    faults = [fault for slot, image in images.items()
              for fault in image_faults({f"slot {slot}, {slots[slot]}": image}, c.SLOT_TYPE[slot])]
    if faults:
        raise Refused(*faults)
    shared = [(chip["id"], 0)] if chip else images[min(images)].ids
    for image in images.values():
        shared = c.common_ids(shared, image.ids)
    if not shared:
        raise Refused("no board of the chip runs all of these images: " +
                      "; ".join(f"slot {slot}: {c.ids_text(image.ids)}" for slot, image in images.items()))
    bl1 = {slot: image for slot, image in images.items() if c.SLOT_TYPE[slot] == c.BL1}
    firmware = {slot: image for slot, image in images.items() if slot not in bl1}
    for pair in shared:                                 # both copies of a BL1 must start both copies of a firmware [4.2]
                                                        # BL1 사본 두 개가 각각 펌웨어 사본 두 개를 모두 시작해야 한다 [4.2].
        for name, verdict in (
                [(f"slot {one}", bl1_verdict(bl1[one], *pair, chip, args.rom_version)) for one in bl1 if not firmware] +
                [(f"slot {two}" + (f" started by slot {one}" if one else " without a BL1"),
                  firmware_verdict(firmware[two], bl1.get(one), *pair, chip, args.rom_version))
                 for two in firmware for one in bl1 or [None]]):
            if verdict != "fits":
                faults.append(f"{name} on {c.ids_text([pair])}: {verdict}")
    if faults:
        raise Refused(*faults)

    contents = [bytearray(b"\xFF" * size) for _, _, size in parts]          # an empty slot is erased, whatever the device held
        # 장치에 무엇이 있었든 빈 slot은 지운 상태로 둔다.
    rows = [("slot", "file", "from", "bytes", "version", "state", "image")]
    for slot, image in images.items():
        image = image.confirmed() if slot in args.confirm else image
        part, offset = places[slot]
        contents[part][offset:offset + len(image.data)] = image.data
        rows.append((str(slot), args.output + parts[part][0], f"0x{offset:06X}", str(len(image.data)), str(image.version),
                     image.state_text(), slots[slot]))
    for (ending, _, _), content in zip(parts, contents):
        write_file(os.path.abspath(args.output + ending), bytes(content))
    print(f"{title}, for {c.ids_text(shared)}")
    table(rows)
    for (ending, start, size), content in zip(parts, contents):
        print(f"write {args.output}{ending} ({size} bytes, SHA-256 {sha256(bytes(content))}) to byte 0x{start:06X} of "
              + {1: f"boot area {ending[-1:]}", 2: "the user area", 3: "the SPI NOR"}[args.layout])


# ---- command line ----------------------------------------------------------------------------------------------------
# ---- 명령행

def build_parser():
    def value(text):
        result = int(text, 0)
        if not 0 <= result <= 0xFFFF:
            raise ValueError
        return result
    parser = argparse.ArgumentParser(prog="kwrelease.py", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True, metavar="COMMAND")
    one = commands.add_parser("assemble", help="check the files of the projects against the boot contract and join them")
    one.add_argument("-o", "--output", required=True, metavar="OUT", help="the release directory; it must not exist")
    one.add_argument("--fw", required=True, nargs="+", action="extend", metavar="DIR",
                     help="release directory of the firmware project, or a firmware image")
    one.add_argument("--bl1", nargs="+", action="extend", default=[], metavar="FILE|DIR", help="bl1.img, or the directory it is in")
    one.add_argument("--rom", metavar="FILE|DIR", help="rom.bin, or the directory of a frozen ROM")
    one.add_argument("--rom-version", type=value, metavar="N", help="version of the ROM; of several masks the lowest")
    one.add_argument("--chip", metavar="FILE.json", help="numbers of the chip, as in chips/; the product is for this chip only")
    one.add_argument("--gate", action="append", default=[], metavar="COMMAND",
                     help="run after the checks; {rom} {bl1} {fw} are the files; a status other than 0 refuses the release")
    one.add_argument("--gate-seconds", type=int, default=GATE_SECONDS, metavar="S", help="longest time of one gate (%(default)s)")
    one.add_argument("--name", help="name of the product (default: the last part of OUT)")
    one.set_defaults(run=assemble)
    one = commands.add_parser("verify", help="check a release again")
    one.add_argument("directory", metavar="DIR")
    one.set_defaults(run=verify)
    one = commands.add_parser("info", help="show an image or a release")
    one.add_argument("path", metavar="FILE|DIR")
    one.set_defaults(run=info)
    one = commands.add_parser("medium", help="the content of a boot medium from finished images")
    one.add_argument("--layout", type=int, choices=sorted(c.MEDIA), required=True,
                     help="medium code of the contract: " + ", ".join(f"{code} {m[0]}" for code, m in c.MEDIA.items()))
    one.add_argument("-o", "--output", required=True, metavar="OUT", help="the file; layout 1 gives OUT.boot1 and OUT.boot2")
    one.add_argument("--slot", nargs="+", action="extend", required=True, metavar="N=FILE", help="slots 1, 2: BL1; 3, 4: firmware")
    one.add_argument("--confirm", type=int, action="append", default=[], metavar="N",
                     help="write the confirm word of slot N in advance")
    one.add_argument("--chip", metavar="FILE.json", help="numbers of the chip, as in chips/")
    one.add_argument("--rom-version", type=value, metavar="N")
    one.set_defaults(run=medium)
    return parser


def main(arguments=None):
    parser = build_parser()
    args = parser.parse_args(arguments)
    try:
        args.run(args)
    except Refused as reasons:
        for reason in reasons.args:
            print(f"refused: {reason}", file=sys.stderr)
        return 1
    except Usage as problem:
        print(f"kwrelease.py: {problem}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
