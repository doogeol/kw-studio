#!/usr/bin/env python3
"""kwmod.py - exports of firmware images, imports and files of loadable modules.

  exports   the export lines (kw/kw_export.h) in the C sources of an image -> exports.json, exports.keys, exports.abi
  table     exports.json + the groups that the image chooses -> kw_exports.c, the table that the image links
  stubs     objects of a module + exports.keys -> assembly file with the keys of the imports, veneers where needed
  pack      linked module ELF -> .kwm file
  info      print a .kwm file
  check     would the firmware that wrote this key file load this .kwm file? With the key file of the SDK that the module
            was built with (--built) it says why not: what is missing, what is declared in another way
  abidiff   compare two key files

A module is linked at address 0 with scripts/kwmod.ld and keeps its relocation records (-Wl,-q). Module files have
format 2.
Every message is one line "kwmod: <file>[:<line>]: <text>" on standard error; exit status 1 on errors, a damaged
input file included. The same input gives byte-identical output. Python standard library only."""
import argparse
import json
import os
import re
import struct
import subprocess
import sys
import zlib

from kwelf import (EM_ARM, EM_RISCV, ET_REL, SHF_ALLOC, SHN_ABS, SHN_UNDEF, SHT_NOBITS, SHT_REL, SHT_RELA, Elf,
                   ElfError, read_archive)
from kwid import id32

ABI = 2                         # KW_MOD_ABI
                                # KW_MOD_ABI 값
TAGALG = 1                      # version of the tag text below; 0 = no digests
                                # 아래 태그 텍스트의 버전이다. 0이면 다이제스트가 없다.
CRC_GOOD = 0x2144DF1C           # CRC-32 of a file that ends with its own CRC-32
                                # 끝에 자신의 CRC-32가 붙은 파일의 CRC-32
MAX_IMAGE, MAX_BSS = 0x20000, 0x3FFFC
PRIO_DEFAULT = 0xFF             # KW_MOD_PRIO_DEFAULT: the firmware chooses
                                # KW_MOD_PRIO_DEFAULT이면 펌웨어가 정한다.
HEADER = struct.Struct("<2sBBHHHHHHHBBHBB")
INFO = struct.Struct("<16sIHHIIII")                     # kw_mod_info_t
                                                        # kw_mod_info_t 형식
VENEERS_PER_TAIL = 250
JSON_FORMAT = 1                 # of exports.json
                                # exports.json의 값

# The numbers are those of kw/cpu_kind.h (tests/subsys/module/test_kwmod.py compares them); an SDK carries this file.
# kind: number, machine, veneer, ELF flags (mask, value), build attributes (None = absent)
# 번호는 kw/cpu_kind.h와 같다(tests/subsys/module/test_kwmod.py에서 비교). SDK에는 이 파일이 들어 있다. 종류별로 번호, 머신,
# veneer, ELF 플래그(마스크, 값), 빌드 속성(None이면 없음)을 둔다.
SOFT, HARD = (0x600, 0x200), (0x600, 0x400)
KINDS = {
    "cortex-m0":     (0x01, EM_ARM, "v6m", SOFT, {6: (11, 12), 10: None}),
    "cortex-m0plus": (0x02, EM_ARM, "v6m", SOFT, {6: (11, 12), 10: None}),
    "cortex-m3":     (0x03, EM_ARM, "v7m", SOFT, {6: (10,), 7: (77,), 10: None}),
    "cortex-m4":     (0x04, EM_ARM, "v7m", SOFT, {6: (13,), 10: None}),
    "cortex-m4f":    (0x05, EM_ARM, "v7m", HARD, {6: (13,), 10: (6,), 27: (1,), 28: (1,)}),
    "cortex-m7":     (0x06, EM_ARM, "v7m", SOFT, {6: (13,), 10: None}),
    "cortex-m7f":    (0x07, EM_ARM, "v7m", HARD, {6: (13,), 10: (8,), 27: (1,), 28: (1,)}),
    "cortex-m7fd":   (0x08, EM_ARM, "v7m", HARD, {6: (13,), 10: (8,), 27: None, 28: (1,)}),
    "rv32imc":       (0x10, EM_RISCV, "rv32", (0x0F, 0x01), {}),
    "host":          (0x7F, None, None, None, {}),
}

# relocation classes: "word", "branch", "pcrel", "low" (second half of a pcrel pair), "none"; others: refused
# 재배치 종류는 "word", "branch", "pcrel", "low"(pcrel 쌍의 뒷부분), "none"이다. 그 외는 거부한다.
RELOC = {
    EM_ARM: {2: "word", 38: "word", 10: "branch", 30: "branch", 51: "branch", 102: "branch", 103: "branch",
             3: "pcrel", 42: "pcrel", 11: "pcrel", 53: "pcrel", 54: "pcrel", 0: "none", 40: "none"},
    EM_RISCV: {1: "word", 16: "branch", 17: "branch", 18: "branch", 19: "branch", 44: "branch", 45: "branch",
               23: "pcrel", 57: "pcrel", 59: "pcrel", 24: "low", 25: "low", 0: "none", 43: "none", 51: "none",
               52: "none", 60: "none", 61: "none", **{n: "none" for n in (*range(33, 41), *range(53, 57))}},
}
REFUSED = {
    EM_ARM: "compile with -mword-relocations and without -fPIC",
    EM_RISCV: "compile with -mcmodel=medany -fno-pic -mno-relax and link with --no-relax",
}


def include_line(header):
    """A public header (kw/...) in the form <>, one of an application or a library in quotes."""
    return f'#include <{header}>' if header.startswith('kw/') else f'#include "{header}"'


class Fail(Exception):
    pass


def warn(text):
    print(f"kwmod: warning: {text}", file=sys.stderr)


def read(path):
    with open(path, "rb") as f:
        return f.read()


def read_text(path):
    try:
        return read(path).decode("utf-8")
    except UnicodeDecodeError:
        raise Fail(f"{path}: not a text file (UTF-8)") from None


def write(path, data):
    with open(path, "wb") as f:
        f.write(data if isinstance(data, bytes) else data.encode())


def write_if_changed(path, data):
    if not os.path.exists(path) or read(path) != data.encode():
        write(path, data)


# ---- key files --------------------------------------------------------------------------------------------
# ---- 키 파일
class Keys:
    """exports.keys: {name: (key, "func" | "data", v)}"""

    def __init__(self, path):
        lines = read_text(path).splitlines()
        head = re.fullmatch(r"kwkeys 1 cpu=(\S+) tagalg=(\d+)(?: prios=(\d+))?", lines[0] if lines else "")
        if not head:
            raise Fail(f"{path}: not a key file of version 1")
        self.path, self.cpu, self.tagalg, self.names = path, head[1], int(head[2]), {}
        self.prios = int(head[3]) if head[3] else 256       # priority levels of the firmware; 256: the file does not say
                                                            # 펌웨어의 우선순위 단계 수다. 256이면 파일에 명시하지 않았다.
        for n, line in enumerate(lines[1:], 2):
            line = line.split("#")[0].strip()
            f = re.fullmatch(r"([0-9a-f]{8}) (func|data) ([A-Za-z_]\w*)(?: v=(\d+))?", line, re.ASCII)
            if f:
                self.names[f[3]] = (int(f[1], 16), f[2], int(f[4] or 0))
            elif line:
                raise Fail(f"{path}:{n}: malformed line")

    def need_cpu(self, cpu):
        if self.cpu != cpu:
            raise Fail(f"{self.path}: made for CPU kind {self.cpu}, not {cpu}")

    def bad_prio(self, mtype, prio):
        """Why the loader of this firmware refuses a program with this priority, or None."""
        if mtype == 2 and self.prios <= prio < PRIO_DEFAULT:
            return f"priority {prio}: the firmware has 0 to {self.prios - 1}"
        return None


def compare_keys(old, new):
    """-> [(problem text, name)]; a changed key is accepted if the manifest line got a higher v=."""
    if old.cpu != new.cpu or old.tagalg != new.tagalg:
        raise Fail(f"{old.path}: cpu={old.cpu} tagalg={old.tagalg}, but {new.path} has cpu={new.cpu} "
                   f"tagalg={new.tagalg}: not comparable")
    out = [("removed", n) for n in sorted(old.names) if n not in new.names]
    changed = [n for n in sorted(old.names) if n in new.names and old.names[n][0] != new.names[n][0]]
    if changed and len(changed) == len([n for n in old.names if n in new.names]) > 8:
        warn(f"every key differs from {old.path}: has the compiler's dump format changed?")
    return out + [("changed", n) for n in changed if new.names[n][2] <= old.names[n][2]]


# ---- export lines ----------------------------------------------------------------------------------------
# Inside this tool the lines of a group are text, one item per line:
#   include HEADER          declares exports of the group
#   opaque NAME...          structure tags or typedef names whose layout modules do not see
#   nofollow NAME...        types that other structures point to and modules never follow
#   const NAME...           integer constants: their values enter every key of the group
#   NAME [= TARGET] {data | nodecl | v=N | uses=TYPE[,TYPE...]}
# ---- 내보내기 행. 이 도구는 그룹의 항목을 한 줄에 하나씩 텍스트로 다룬다. include HEADER는 그룹에서 내보낼 항목을 선언한다.
# opaque NAME...은 모듈에 내부 배치를 공개하지 않는 구조체 태그나 typedef 이름이다. nofollow NAME...은 다른 구조체가 가리키지만
# 모듈이 포인터를 따라가지 않는 타입이다. const NAME...은 값이 그룹의 모든 키에 들어가는 정수 상수다. 나머지 형식은 NAME [=
# TARGET] {data | nodecl | v=N | uses=TYPE[,TYPE...]}이다.
class Export:
    def __init__(self, name, target, group, where):
        self.name, self.target, self.group, self.where = name, target, group, where
        self.kind, self.nodecl, self.v, self.uses, self.consts = "func", False, 0, [], []


class Manifests:
    """groups: {group: [(text, file, line)]}, in the order in which the sources of the image have them."""
    IDENT = re.compile(r"[A-Za-z_]\w*\Z", re.ASCII)

    def __init__(self, groups):
        self.exports, self.opaque, self.nofollow, self.files = [], set(), set(), []
        self.lines = {}                         # header or constant: (file, line) that names it first
                                                # 헤더나 상수를 처음 명시한 (파일, 줄)
        seen = {}
        for group, lines in groups.items():
            headers, consts, mine, place = [], [], [], None
            for text, path, n in lines:
                w = text.split("#")[0].replace("=", " = ").split()
                where = f"{path}:{n}"
                if not w:
                    raise Fail(f"{where}: an export line without text")
                if w[0] == "include" and len(w) == 2:
                    headers += [w[1]] if w[1] not in headers else []
                    self.lines.setdefault(w[1], (path, n))
                elif w[0] in ("opaque", "nofollow") and len(w) > 1 and w[1] != "=":
                    (self.opaque if w[0] == "opaque" else self.nofollow).update(w[1:])
                elif w[0] == "const" and len(w) > 1 and w[1] != "=":
                    self.identifiers(w[1:], where)
                    if place and place[0] != path:      # else the keys would follow the order of the sources
                                                        # 그렇지 않으면 소스 순서에 따라 키가 달라진다.
                        raise Fail(f"{where}: the constants of group {group} stand in {place[0]}:{place[1]}: write all "
                                   "const rules of a group into one file")
                    place = place or (path, n)
                    consts.extend(w[1:])
                    for name in w[1:]:
                        self.lines.setdefault(name, (path, n))
                else:
                    mine.append(self.export(w, group, where))
                    if mine[-1].name in seen:
                        raise Fail(f"{where}: {mine[-1].name} is exported already ({seen[mine[-1].name]})")
                    seen[mine[-1].name] = where
            for e in mine:
                e.consts = consts
            self.exports += mine
            self.files.append((group, headers, consts))

    def identifiers(self, names, where):
        for name in names:
            if not self.IDENT.match(name):
                raise Fail(f"{where}: '{name}' is not a C identifier")

    def export(self, w, group, where):
        e = Export(w[0], w[0], group, where)
        w = w[1:]
        if len(w) > 1 and w[0] == "=" and not (len(w) > 2 and w[2] == "="):
            e.target, w = w[1], w[2:]
        while w:
            if len(w) > 2 and w[1] == "=" and w[0] == "v" and w[2].isdigit():
                e.v, w = int(w[2]), w[3:]
            elif len(w) > 2 and w[1] == "=" and w[0] == "uses":
                e.uses, w = w[2].split(","), w[3:]
            elif w[0] == "data":
                e.kind, w = "data", w[1:]
            elif w[0] == "nodecl":
                e.nodecl, w = True, w[1:]
            else:
                raise Fail(f"{where}: unknown word '{w[0]}'")
        self.identifiers((e.name, e.target, *e.uses), where)
        return e


# ---- ABI text from GCC's -fdump-go-spec ------------------------------------------------------------------
# ---- GCC의 -fdump-go-spec이 출력한 ABI 텍스트
class Dump:
    TOKEN = re.compile(r"\s*(\.\.\.interface\{\}|[A-Za-z_][A-Za-z0-9_.\-]*|\d+|[*\[\]{}(),;+])")
    BASE = re.compile(r"(u?int(8|16|32|64)?|uintptr|float(32|64)|complex(64|128)|bool|byte)\Z")

    def __init__(self, text, opaque=(), blind=(), nofollow=()):
        self.types, self.funcs, self.vars, self.sizes, self.consts = {}, {}, {}, {}, {}
        self.opaque, self.blind, self.blind_seen, self.trees = set(opaque), set(blind), set(), {}
        self.nofollow, self.links, self.found, self.unsaid = set(nofollow), {}, set(), set()
        self.shown = set()                          # structures whose layout is in the text of the export at work
                                                    # 현재 내보내는 항목의 텍스트에 내부 배치가 포함된 구조체
        for line in text.splitlines():
            m = re.match(r'(// )?func _(\w+) (\(.*?)(?: __asm__\("(\w+)"\))?$', line)
            if m and m[1]:
                self.unsaid.add(m[4] or m[2])   # commented out: GCC cannot express one of its types
                                                # GCC가 타입 중 하나를 표현할 수 없어 주석으로 처리했다.
            elif m:
                self.funcs[m[4] or m[2]] = "func" + m[3]
            elif line.startswith("// var _"):
                self.unsaid.add(line[8:].split(" ", 1)[0])
            elif line.startswith("type _"):
                name, self.types[name] = line[6:].split(" ", 1)[0], line[6:].split(" ", 1)[1]
            elif line.startswith("var _"):
                name, self.vars[name] = line[5:].split(" ", 1)[0], line[5:].split(" ", 1)[1]
            elif line.startswith("const _sizeof_"):
                name, value = line[14:].split(" = ")
                self.sizes[name] = int(value)
            elif line.startswith("const _kwabi_c"):
                name, value = line[7:].split(" = ", 1)
                self.consts[name] = value

    def name_structures(self, aliases, returned):
        """GCC 10 writes the members of a structure for each typedef of it, and for `const struct tag *` as the type of a
        result; later versions write the name. With the name in its place all give one text, and an export has one key."""
        for name, tag in returned:
            text, members = self.funcs.get(name, ""), self.types.get(tag, "")
            if members.startswith("struct {") and text.endswith(") *" + members):
                self.funcs[name] = text[:-len(members)] + "_" + tag
        for name, target in aliases:
            text = self.types.get(name, "")
            if name != target and text.startswith("struct {") and text == self.types.get(target):
                self.types[name] = "_" + target

    def parse(self, text):
        """TYPE text -> tree: ("base", b) ("named", N) ("ptr", t) ("array", n, t) ("struct", [(f, t)])
        ("func", [t], t | None)"""
        if text not in self.trees:
            tok = self.TOKEN.findall(text)
            if "".join(tok) != text.replace(" ", ""):
                raise Fail(f"cannot read '{text[:60]}'")
            tok.append(None)
            try:
                tree = self._type(tok)
            except (IndexError, TypeError, ValueError):     # the text ended early
                                                            # 텍스트가 도중에 끝났다.
                tree = None
            if tree is None or tok != [None]:
                raise Fail(f"cannot read '{text[:60]}'")
            self.trees[text] = tree
        return self.trees[text]

    def _type(self, tok):
        t = tok.pop(0)
        if t == "*":
            return "ptr", self._type(tok)
        if t == "[":
            n = 0
            while tok[0] != "]":
                x = tok.pop(0)
                n += int(x) if x != "+" else 0
            tok.pop(0)
            return "array", n, self._type(tok)
        if t == "struct" and tok[0] == "{":
            tok.pop(0)
            fields = []
            while tok[0] != "}":
                name = tok.pop(0)
                fields.append((name, self._type(tok)))
                if tok.pop(0) != ";":
                    raise Fail("';' expected in a struct")
            tok.pop(0)
            return "struct", fields
        if t == "func" and tok[0] == "(":
            tok.pop(0)
            params = []
            while tok[0] != ")":
                params.append(("base", "...") if tok[0] == "...interface{}" and tok.pop(0) else self._type(tok))
                if tok[0] == ",":
                    tok.pop(0)
            tok.pop(0)
            return "func", params, None if tok[0] in (None, ";", ",", ")", "}") else self._type(tok)
        if t and t[0] == "_" and t[1:] in self.types:
            return "named", t[1:]
        if t and self.BASE.match(t):
            return "base", t
        raise Fail(f"a type that the dump cannot express ('{t}')")

    def resolve(self, t):
        """Follow typedefs of typedefs: -> (last name or None, tree)."""
        name = None
        while t[0] == "named":
            name, t = t[1], self.parse(self.types[t[1]])
        return name, t

    def op_table(self, t):
        """A named struct whose members are all function pointers."""
        name, s = self.resolve(t)

        def fn(m):
            m = self.resolve(m)[1]
            return m[0] == "func" or m[0] == "ptr" and fn(m[1])
        return name is not None and s[0] == "struct" and bool(s[1]) and all(fn(m) for _, m in s[1])

    def canon(self, t, direct, stack=()):
        kind = t[0]
        if kind == "base":
            return t[1]
        if kind == "ptr":
            u = t[1]
            if direct or u[0] != "named":
                return "*" + self.canon(u, direct, stack)
            if self.op_table(u) and not self.opaque & {u[1], self.resolve(u)[0]} and \
                    self.resolve(u)[0] not in stack:
                return "*" + self.canon(u, True, stack)
            name, tree = self.resolve(u)
            if tree[0] == "struct" and tree[1] and not {u[1], name} & (self.opaque | self.nofollow | set(stack)):
                self.found.add(name)            # a link to a complete struct: this text does not cover it
                                                # 완전한 구조체를 가리키지만 이 텍스트에는 그 구조체가 없다.
            return "*" + u[1]
        if kind == "array":
            return f"[{t[1]}]" + self.canon(t[2], direct, stack)
        if kind == "func":
            return "func(" + ",".join(self.canon(p, True, stack) for p in t[1]) + ")" + \
                (self.canon(t[2], True, stack) if t[2] else "")
        if kind == "struct":
            return "{" + "".join(f"{n} {self.canon(m, False, stack)};" for n, m in t[1]) + "}"
        name = t[1]
        if name in self.opaque or name in stack:
            return name
        if name in self.blind:
            self.blind_seen.add(name)
        tree = self.parse(self.types[name])
        if tree[0] == "struct":
            self.shown.add(name)
            return f"{name}{self.canon(tree, False, stack + (name,))}#{self.sizes.get(name, '?')}"
        return self.canon(tree, direct, stack + (name,))

    def text(self, e):
        """Canonical text of an export: its module-facing declaration, then the types of uses=."""
        table = self.vars if e.kind == "data" else self.funcs
        other = self.funcs if e.kind == "data" else self.vars
        try:
            if e.name not in table:
                raise Fail(f"{e.name} is declared as a {'function' if e.kind == 'data' else 'variable'}"
                           if e.name in other else
                           f"GCC cannot describe a type in the declaration of {e.name} (a struct with an "
                           "alignment attribute, or a typedef of a function type): change the type"
                           if e.name in self.unsaid else f"no included header declares {e.name}")
            self.found, self.shown = set(), set()
            text = self.canon(self.parse(table[e.name]), e.kind == "func")
            for u in e.uses:
                if u not in self.types:
                    raise Fail(f"no included header defines the type {u}")
                opaque = self.opaque                # named here, the layout belongs to this export all the same
                                                    # 여기에 이름이 있으므로 내부 배치도 이 항목에 포함한다.
                self.opaque = opaque - {u, self.resolve(("named", u))[0]}
                text += ";" + self.canon(("named", u), True)
                self.opaque = opaque
            for name in self.found - self.shown:    # the type of a pointer may be laid open elsewhere in the text
                                                    # 포인터가 가리키는 타입의 정의가 텍스트의 다른 곳에 나올 수 있다.
                self.links.setdefault(name, e.name)
        except Fail as x:
            raise Fail(f"{e.where}: {x}; or mark the export nodecl") from None
        return ("var " if e.kind == "data" else "") + text


def c_tokens(source):
    """The tokens of preprocessed C without its attributes"""
    source = re.sub(r"__attribute__\s*\(\((?:[^()]|\((?:[^()]|\([^()]*\))*\))*\)\)", "",
                    re.sub(r"(?m)^#.*$", "", source))
    return re.findall(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|[A-Za-z_]\w*|\d[\w.]*|\S', source)


def type_aliases(tok):
    """typedefs of a named type, the last ones first -> [(name, structure tag or typedef name that it stands for)]"""
    found = []
    for i, t in enumerate(tok):
        if t != "typedef":
            continue
        i += 1
        while tok[i] in ("const", "volatile", "__extension__"):
            i += 1
        i += tok[i] in ("struct", "union")
        target, i = tok[i], i + 1
        if not re.match(r"[A-Za-z_]", target):
            continue                            # a structure without a tag
                                                # 태그 없는 구조체
        if tok[i] == "{":
            depth = 1
            while depth:
                i += 1
                depth += (tok[i] == "{") - (tok[i] == "}")
            i += 1
        declarators = [[]]
        while tok[i] != ";":
            declarators.append([]) if tok[i] == "," else declarators[-1].append(tok[i])
            i += 1
        found += [(d[0], target) for d in declarators if len(d) == 1]       # not: a pointer, an array, a function
            # 포인터, 배열, 함수는 제외한다.
    return found[::-1]


def returned_tags(tok):
    """Functions with a pointer to a tagged structure as their result -> [(function, tag)]"""
    return [(tok[i + 3], tok[i + 1]) for i in range(len(tok) - 4) if tok[i] == "struct" and tok[i + 2] == "*" and tok[i + 4] == "("]


def blind_types(tok):
    """Names of the types in the tokens of preprocessed C whose definition holds a union or a bit-field: the dump
    shows neither. -> set of struct / union tags and typedef names"""
    blind, frames = set(), []                   # frame: [is struct or union, tag, blind, paren depth]
                                                # 프레임은 [struct 또는 union 여부, 태그, blind, 괄호 깊이]다.
    for i, t in enumerate(tok):
        if t == "{":
            j, tag = i - 1, None
            if tok[j] not in ("struct", "union"):
                j, tag = i - 2, tok[i - 1]
            is_type = tok[j] in ("struct", "union")
            frames.append([is_type, tag if is_type else None, is_type and tok[j] == "union", 0])
        elif t == "}" and frames:
            is_type, tag, bad, _ = frames.pop()
            if is_type and bad:
                if tag:
                    blind.add(tag)
                elif not frames:                # typedef struct { ... } name, *name2;
                                                # typedef struct { ... } name, *name2; 형태의 선언
                    blind.update(n for n in tok[i + 1:tok.index(";", i)] if re.match(r"[A-Za-z_]", n))
                if frames:                      # the struct around it is blind, too
                                                # 바깥 구조체도 blind 상태다.
                    frames[-1][2] = True
        elif frames and frames[-1][0]:
            f = frames[-1]
            f[3] += (t in ("(", "[")) - (t in (")", "]"))
            if f[3] == 0 and t in (":", "union"):
                f[2] = True
    return blind


# ---- exports ---------------------------------------------------------------------------------------------
# ---- 내보내기
def compiler(*cmd):
    return subprocess.run(cmd, capture_output=True, encoding="utf-8", errors="replace")


STRING = r'"(?:[^"\\\n]|\\.)*"'
MARKER = re.compile(rf"__kw_export__\s*({STRING})\s*(\d+)\s*((?:{STRING}\s*)+);")
GROUP = re.compile(r"\bKW_XG_(\w+)\b(?:\s*=\s*\w+)?\s*,?\s*/\*\s*(.*?)\s*(\(by name\))?\s*\*/")


def markers(text, source):
    """The export lines in one preprocessed C source -> [(group, text, file, line)]"""
    def join(strings):
        return "".join(re.sub(r"\\(.)", r"\1", x[1:-1]) for x in re.findall(STRING, strings))

    found, at = [], 0
    while True:
        at = text.find("__kw_export__", at)
        if at < 0:
            return found
        m = MARKER.match(text, at)
        if not m:
            line = re.match(rf"__kw_export__\s*{STRING}\s*(\d+)", text[at:at + 5000])
            raise Fail(f"{source}{':' + line[1] if line else ''}: the last argument of this export line is not a string")
        group, _, item = join(m[3]).partition(" ")
        found.append((group, item, join(m[1]), int(m[2])))
        at = m.end()


def read_deps(path):
    """The files that a depfile of the compiler names"""
    text = re.split(r":\s", read_text(path), maxsplit=1)[-1].replace("\\\n", " ")
    return [re.sub(r"\\([ #])", r"\1", d).replace("$$", "$") for d in re.findall(r"(?:\\.|\S)+", text)]


def write_deps(path, target, deps):
    def quote(name):
        return re.sub(r"([ #])", r"\\\1", name.replace("$", "$$"))
    write(path, f"{quote(target)}:" + "".join(f" \\\n  {quote(d)}" for d in deps) + "\n")


def scan_sources(args, cflags, base):
    """Preprocess every source with an export line -> ({group of kw/kw_export.h: (owner, in ALL)},
    {group: [(text, file, line)]}, the files that were read)"""
    own, deps = base + ".c", {}
    # Without the options that shorten paths: __FILE__ of a line in a source is then the name that this tool gives.
    # 경로를 줄이는 옵션을 뺀다. 그러면 소스의 각 줄에서 __FILE__이 이 도구가 지정한 이름과 같다.
    cc = [args.cc, *(a for a in cflags if not re.match(r"-f(file|macro)-prefix-map=", a)), "-w", "-E", "-P",
          "-DKW_EXPORT_SCAN=1", "-MD", "-MF", base + ".d", "-MT", "x"]

    def preprocess(source):
        r = compiler(*cc, source)
        if r.returncode:
            raise Fail(f"{source}: cannot be preprocessed:\n{r.stderr.strip()}")
        files = [d for d in read_deps(base + ".d") if d != own]
        deps.update(dict.fromkeys(files))
        return r.stdout, files

    write_if_changed(own, '/* generated by kwmod.py exports */\n#include <kw/kw_export.h>\n')
    header = next(d for d in preprocess(own)[1] if d.replace(os.sep, "/").endswith("kw/kw_export.h"))
    known = {name: (owner, not by_name) for name, owner, by_name in GROUP.findall(read_text(header))}
    if not known:
        raise Fail(f"{header}: no group KW_XG_<name>, /* owner */ in this file")

    drivers, groups = set(), {}
    if args.driver_sources:
        drivers = {os.path.realpath(line) for line in read_text(args.driver_sources).splitlines() if line}
    for source in filter(None, read_text(args.sources).splitlines()):
        data = read(source)
        if not source.endswith(".c"):
            if re.search(rb"(?m)^\s*KW_EXPORT\w*\s*\(", data):
                raise Fail(f"{source}: export lines stand in C sources: write those of assembly into a C file of its "
                           "component, with nodecl")
        elif b"KW_EXPORT" in data:
            for group, text, path, n in markers(preprocess(source)[0], source):
                if path != source:
                    raise Fail(f"{path}:{n}: an export line in a file that {source} includes: write it in the C source, "
                               "behind the function")
                if os.path.realpath(source) in drivers:
                    raise Fail(f"{path}:{n}: an export line in the source of a driver: modules call the functions of its class")
                if group not in known:
                    raise Fail(f"{path}:{n}: '{group}' is no group of {header}")
                groups.setdefault(group, []).append((text, path, n))
    return known, groups, list(deps)


def short_name(path, cflags):
    """A source as exports.json names it: like the compiler with -ffile-prefix-map, so without the build machine."""
    for a in reversed(cflags):
        m = re.match(r"-f(?:file|macro)-prefix-map=(.*)=(.*)", a)
        if m and path.startswith(m[1]):
            return os.path.normpath(m[2] + path[len(m[1]):]).replace(os.sep, "/")
    return path


def probe(man, args, cflags, base):
    """Compile the headers of the export lines as a module sees them, with the compiler line of the image
    -> (Dump, the files that were read)"""
    consts = list(dict.fromkeys(c for _, _, cs in man.files for c in cs))
    headers = list(dict.fromkeys(h for _, hs, _ in man.files for h in hs))

    def at(name):                               # the compiler reports errors for the export line
                                                # 컴파일러가 내보내기 행을 기준으로 오류를 보고한다.
        path, n = man.lines[name]
        return '#line {} "{}"'.format(n, path.replace("\\", "\\\\").replace('"', '\\"'))

    lines = ["/* generated by kwmod.py exports */"]
    for h in headers:
        lines += [at(h), include_line(h)]
    if consts:
        lines += ["enum {"]
        for i, c in enumerate(consts):
            lines += [at(c), f"    kwabi_c{i} = ({c}),"]
        lines += ["};"]
    lines += ["#ifdef KW_CFG_PRIO_LEVELS", "enum { kwabi_cprios = (KW_CFG_PRIO_LEVELS) };", "#endif"]
    write_if_changed(base + ".c", "\n".join(lines) + "\n")
    cc = [args.cc, *cflags, "-DKW_MODULE_BUILD=1", "-fno-lto", "-w", "-x", "c"]
    dep = ["-MD", "-MF", base + ".d", "-MT", "x"]
    for extra in (["-S", "-o", base + ".s", f"-fdump-go-spec={base}.go", *dep], ["-E", "-P", "-o", base + ".i"]):
        r = compiler(*cc, *extra, base + ".c")
        if r.returncode:
            raise Fail(f"{base}.c: the probe does not compile:\n{r.stderr.strip()}")
    deps = [d for d in read_deps(base + ".d") if d != base + ".c"]
    if args.sdk_include:
        sdk_headers(args, cflags, deps)
    try:
        source = c_tokens(read_text(base + ".i"))
        dump = Dump(read_text(base + ".go"), man.opaque, blind_types(source), man.nofollow)
        dump.name_structures(type_aliases(source), returned_tags(source))
    except (IndexError, ValueError) as x:
        raise Fail(f"{base}.go: cannot read the type dump of this compiler ({x})") from None
    for i, c in enumerate(consts):
        if not re.fullmatch(r"-?(\d+|0x[0-9a-fA-F]+)", dump.consts.get(f"kwabi_c{i}", "")):
            raise Fail("{}:{}: {} is not an integer constant".format(*man.lines[c], c))
        dump.consts[c] = int(dump.consts[f"kwabi_c{i}"], 0)
    return dump, deps


def sdk_headers(args, cflags, deps):
    """Copy every header that the probe read through an include directory of the image to
    --sdk-include/<its path below that directory>: the SDK then holds what the headers of the export lines
    include, public or not. Headers of the compiler stay out, and so does everything below a directory of
    --sdk-skip (what the build copies itself; chip and board headers, which no key covers)."""
    roots = []
    for a, b in zip(cflags, cflags[1:] + [""]):
        if a in ("-I", "-isystem", "-iquote"):
            roots.append(os.path.realpath(b))
        elif a.startswith("-I"):
            roots.append(os.path.realpath(a[2:]))
    skip = tuple(os.path.realpath(d) + os.sep for d in args.sdk_skip or ())
    for path in sorted({os.path.realpath(d) for d in deps}):
        for root in roots if not path.startswith(skip) else ():
            if path.startswith(root + os.sep):          # under every root: the name used is not known
                                                        # 어떤 이름을 썼는지 몰라 모든 루트 아래에서 찾는다.
                to = os.path.join(args.sdk_include, os.path.relpath(path, root))
                data = read(path)
                if not os.path.exists(to) or read(to) != data:
                    os.makedirs(os.path.dirname(to), exist_ok=True)
                    write(to, data)


def check_libgcc(man, path):
    """A libgcc member that is exported in part would be linked into a module next to its own imports."""
    names = {e.name: e for e in man.exports}
    for member, elf in read_archive(path):
        at = {}                                  # strong global definitions by address: aliases are one function
                                                 # 주소별 강한 전역 정의다. 별칭은 같은 함수로 센다.
        for y in elf.symbols:
            if y.bind == 1 and y.shndx not in (SHN_UNDEF, SHN_ABS) and y.name:
                at.setdefault((y.shndx, y.value), []).append(y.name)
        have = [n for group in at.values() for n in group if n in names]
        lack = [group[0] for group in at.values() if not any(n in names for n in group)]
        if have and lack:
            raise Fail(f"{names[have[0]].where}: {have[0]} is exported without {', '.join(sorted(lack))} "
                       f"(same libgcc member {member}): export both or neither")


def cmd_exports(args):
    if os.path.exists(args.json):               # an error leaves none, so the next build runs this step again
                                                # 오류가 나면 남기지 않아 다음 빌드 때 이 단계를 다시 실행한다.
        os.unlink(args.json)
    cflags = [a for a in read_text(args.cflags_file).splitlines() if a]
    base = os.path.join(os.path.dirname(os.path.abspath(args.json)), "kwabi_")
    known, groups, deps = scan_sources(args, cflags, base + "scan")
    man, dump = Manifests(groups), None
    if not args.no_digest:
        dump, more = probe(man, args, cflags, base + "probe")
        deps = list(dict.fromkeys(deps + more))
    tags, by_key = {}, {}
    for e in man.exports:
        text = dump.text(e) if dump and not e.nodecl else ""
        consts = "".join(f"{c}={dump.consts[c]}," for c in e.consts) if dump else ""
        tags[e.name] = f"v={e.v};{e.kind};{text};{consts}"
        e.key = id32(f"{e.name}\0{tags[e.name]}".encode()) | 1
        if e.key == 1 or e.key in by_key:
            raise Fail(f"{e.where}: {e.name} has the key of {by_key.get(e.key, 'no symbol')}: "
                       f"add v={e.v + 1} to one of them")
        by_key[e.key] = e.name
    libgcc = args.libgcc
    if not libgcc and dump:
        r = compiler(args.cc, *cflags, "-print-libgcc-file-name")
        libgcc = r.stdout.strip()
        if r.returncode or not libgcc:
            raise Fail(f"{args.cc} does not name its libgcc: {r.stderr.strip()}")
    if libgcc:
        check_libgcc(man, libgcc)
    for name in sorted(dump.blind_seen) if dump else ():
        print(f"abi-blind: {name}")
    for name in sorted(dump.links) if dump else ():
        print(f"abi-link: {name} (a pointer member leads to it; first in the declaration of {dump.links[name]})")
    by_name = sorted(man.exports, key=lambda e: e.name)
    prios = f" prios={int(dump.consts['kwabi_cprios'], 0)}" if dump and "kwabi_cprios" in dump.consts else ""
    write_if_changed(args.keys, f"kwkeys 1 cpu={args.cpu} tagalg={TAGALG if dump else 0}{prios}\n" + "".join(
        f"{e.key:08x} {e.kind} {e.name}{f' v={e.v}' if e.v else ''}\n" for e in by_name))
    if args.abi_text:
        write_if_changed(args.abi_text, "".join(f"{e.name} {e.key:08x} {tags[e.name]}\n" for e in by_name))
    if args.baseline:
        problems = compare_keys(Keys(args.baseline), Keys(args.keys))
        for what, name in problems:
            print(f"kwmod: {args.baseline}: {what}: {name}", file=sys.stderr)
        if problems and args.strict:
            raise Fail(f"{args.baseline}: {len(problems)} exports break modules in the field: raise v= in the "
                       "export line, or replace the baseline on purpose")
    if args.depfile:
        write_deps(args.depfile, args.json, deps)
    headers = {group: names for group, names, _ in man.files}

    def record(e):
        path, line = e.where.rsplit(":", 1)
        return {"name": e.name, "target": e.target, "group": e.group, "owner": known[e.group][0],
                "file": short_name(path, cflags), "line": int(line), "key": f"0x{e.key:08x}", "v": e.v, "kind": e.kind,
                "nodecl": e.nodecl}

    write(args.json, json.dumps({
        "format": JSON_FORMAT, "cpu": args.cpu, "tagalg": TAGALG if dump else 0,
        "groups": {g: {"all": known[g][1], "headers": headers.get(g, [])} for g in known},
        "exports": [record(e) for e in by_name]}, indent=1) + "\n")
    print(f"exports: {len(man.exports)} symbols in {len(groups)} groups")


# ---- table -----------------------------------------------------------------------------------------------
# ---- 테이블
def read_exports(path):
    """exports.json -> (the whole object, its exports); a file of another shape is an error with its name."""
    try:
        d = json.loads(read_text(path))
        good = d["format"] == JSON_FORMAT and d["cpu"] in KINDS and all(
            isinstance(g["all"], bool) and all(isinstance(h, str) for h in g["headers"]) for g in d["groups"].values())
        for e in d["exports"]:
            good = good and all(Manifests.IDENT.match(e[k]) for k in ("name", "target")) and e["group"] in d["groups"] and \
                re.fullmatch(r"0x[0-9a-f]{7}[13579bdf]", e["key"]) and isinstance(e["nodecl"], bool)
    except (KeyError, TypeError, ValueError, AttributeError):
        good = False
    if not good:
        raise Fail(f"{path}: not an exports.json of this tool: build the image again")
    return d, d["exports"]


def select(d, exports, groups, modules):
    """The exports that the tables of an image hold: those of `groups` ("ALL", names of groups, separated by commas) and, if
    `modules` names module files, of them only what these files import."""
    chosen, words = set(), [w for w in groups.split(",") if w]
    for word in words:
        if word == "ALL":
            chosen |= {g for g, x in d["groups"].items() if x["all"]}
        elif word in d["groups"]:
            chosen.add(word)
            if not any(e["group"] == word for e in exports):
                print(f"note: this image has nothing of group {word}")
        else:
            raise Fail(f"'{word}' is no group: ALL {' '.join(d['groups'])}")
    left = {e["group"] for e in exports} - chosen
    taken = [e for e in exports if e["group"] in chosen]
    if modules:
        by_key, wanted = {int(e["key"], 16): e for e in exports}, set()
        for path in modules.split(","):
            m = Kwm(path)
            if m.fault or m.cpu != KINDS[d["cpu"]][0]:
                raise Fail(f"{path}: {m.fault or f'made for another CPU than ' + d['cpu']}")
            for _, key, _ in m.imports:
                e = by_key.get(key | 1)
                if key & 1 and not e:
                    raise Fail(f"{path}: import 0x{key:08x} is no export of this image: build the module against its SDK")
                if key & 1 and e["group"] not in chosen:
                    raise Fail(f"{path}: imports {e['name']} of group {e['group']}, which EXPORTS does not name")
                wanted.add(key | 1)
        taken = [e for e in taken if int(e["key"], 16) in wanted]
    elif words and left:
        print(f"note: not in the table, but in the SDK: group {' '.join(sorted(left))}")
    return taken


def cmd_table(args):
    d, exports = read_exports(args.json)
    taken = select(d, exports, args.groups, args.modules)
    write_table(args, d, taken, [w for w in args.groups.split(",") if w])
    print(f"table: {len(taken)} of {len(exports)} exports, {8 * max(1, len(taken)) + 4} bytes")


def write_table(args, d, exports, words):
    alias = [e for e in exports if e["name"] != e["target"] and not e["nodecl"]]
    out = ["/* Generated by kwmod.py table from " + os.path.basename(args.json) + ", groups: " + " ".join(words or ["none"]) +
           (", for " + " ".join(os.path.basename(p) for p in args.modules.split(",")) if args.modules else "") +
           ". Do not edit. */", '#include <kw/kw_export.h>']
    groups = [g for g in d["groups"] if any(e["group"] == g for e in alias)]
    out += [include_line(h) for h in dict.fromkeys(h for g in groups for h in d["groups"][g]["headers"])]
    out += ["#define KW_EXP_STR2(x) #x", "#define KW_EXP_STR(x) KW_EXP_STR2(x)", "#define KW_EXP(n, sym) \\",
            "    extern const char kw_exp_##n[] __asm__(KW_EXP_STR(__USER_LABEL_PREFIX__) sym)", ""]
    out += [f'_Static_assert(__builtin_types_compatible_p(__typeof__({e["name"]}), __typeof__({e["target"]})),\n'
            f'               "export {e["name"]}: prototype differs from {e["target"]}");' for e in alias]
    order = sorted(exports, key=lambda e: int(e["key"], 16))
    out += [f'KW_EXP({n}, "{e["target"]}");' for n, e in enumerate(order)]
    out += ["", "const kw_export_t kw_export_table[] = {"]
    out += [f'    {{ {e["key"]}u, kw_exp_{n} }},      /* {e["name"]}' +
            (f' = {e["target"]}' if e["target"] != e["name"] else "") + " */" for n, e in enumerate(order)]
    out += [] if order else ["    { 0u, 0 }                         /* C has no empty arrays */"]
    out += ["};", f"const uint32_t kw_export_count = {len(order)}u;", ""]
    write(args.output, "\n".join(out))          # always: a build tool compares its time stamp
                                                # 빌드 도구가 타임스탬프를 비교하므로 매번 처리한다.


# ---- stubs -----------------------------------------------------------------------------------------------
# How the key of an import gets into a module. One of the words that hold the address of the import is its slot: it holds
# the key in the file and the address after loading. On Arm that is a word of the module itself, normally the literal
# from which a function loads the address before its call; stubs only hands the key over, in the absolute symbol
# __kwk_NAME, and pack writes it. stubs makes a word __kwi_NAME for the key
#   - behind a veneer, for an import that is the target of a branch (assembly, helpers that the compiler calls so),
#   - for an import whose words all carry an addend (&table[1]): none of them can hold the key,
#   - for an import that C code names through __kwi_NAME (KW_IMPORTED(), KW_IMPORT_DATA()),
#   - for every import on RISC-V.
# ---- 스텁. 가져올 항목의 주소를 담는 워드 중 하나가 slot이다. 파일에서는 키를 담고 로드 후에는 주소를 담는다. Arm에서는 보통
# 모듈 자체의 워드로, 함수가 호출 전에 주소를 읽는 리터럴이다. stubs는 절대 심벌 __kwk_NAME으로 키만 넘기고 pack이 키를 쓴다. 다음
# 경우에는 stubs가 키를 담을 __kwi_NAME 워드를 만든다. 분기 대상(어셈블리나 컴파일러가 분기로 호출하는 도우미)이면 veneer 뒤에
# 만든다. 모든 워드에 가산값이 있어(&table[1]) 키를 담을 자리가 없는 경우와 C 코드가 __kwi_NAME으로 참조하는 경우(KW_IMPORTED(),
# KW_IMPORT_DATA())에도 만든다. RISC-V에서는 가져오는 모든 항목에 만든다.
class Use:
    """What the objects of a module do with one undefined name."""

    def __init__(self):
        self.weak = True                        # every reference is weak
                                                # 모든 참조가 weak다.
        self.branch = False                     # target of a branch
                                                # 분기 대상
        self.used = False                       # some loaded word or instruction refers to it
                                                # 로드되는 워드나 명령 중 하나가 참조한다.
        self.slot = False                       # named through __kwi_NAME
                                                # __kwi_NAME을 통해 지정했다.
        self.plain = False                      # there is a word that is its address without an addend
                                                # 가산값 없이 주소만 담은 워드가 있다.


def scan(elf, cpu, defined, und):
    """Add what one object defines and leaves undefined; -> names it refers to strongly"""
    machine = KINDS[cpu][1]
    if elf.machine != machine or elf.type != ET_REL:
        raise Fail(f"{elf.path}: not an object for {cpu}")
    classes, branch, used, plain, strong = RELOC[machine], set(), set(), set(), set()
    for sec, off, rtype, sym, addend in elf.relocations():
        if sec.flags & SHF_ALLOC:
            used.add(sym.name)
            if classes.get(rtype) == "branch":
                branch.add(sym.name)
            elif classes.get(rtype) == "word" and addend is None:
                if not any(elf.data[sec.offset + off:sec.offset + off + 4]):
                    plain.add(sym.name)
    for y in elf.symbols:
        if not y.name or y.bind == 0:
            continue
        if not re.fullmatch(r"[A-Za-z_.$][\w.$]*", y.name, re.ASCII):       # it may go into the assembly file
            # 어셈블리 파일에 들어갈 수 있다.
            raise Fail(f"{elf.path}: {y.name!r} is not a name that an assembler accepts")
        if y.shndx != SHN_UNDEF:
            defined.add(y.name)
            continue
        via_slot = y.name.startswith("__kwi_")
        u = und.setdefault(y.name[6:] if via_slot else y.name, Use())
        u.weak &= y.bind == 2
        u.branch |= not via_slot and y.name in branch
        u.used |= via_slot or y.name in used
        u.slot |= via_slot
        u.plain |= not via_slot and y.name in plain
        if y.bind != 2 and y.name in used:
            strong.add(y.name)
    return strong


# What kwmod.ld defines: the unwind tables of libgcc.a name them, and nothing else does.
# kwmod.ld가 정의하며 libgcc.a의 언와인드 테이블만 참조한다.
LINKER_GIVES = "__aeabi_unwind_cpp_pr0", "__aeabi_unwind_cpp_pr1"


def cmd_stubs(args):
    keys = Keys(args.keys)
    keys.need_cpu(args.cpu)
    veneer = KINDS[args.cpu][2]
    if not veneer:
        raise Fail(f"modules cannot be built for {args.cpu}")
    defined, und, todo = set(LINKER_GIVES), {}, set()
    for path in args.object:
        todo |= scan(Elf(path), args.cpu, defined, und)
    if args.libgcc:                 # what the linker will take from libgcc may use exported helpers, too
                                    # 링커가 libgcc에서 가져올 코드도 내보낸 도우미 함수를 쓸 수 있다.
        members = read_archive(args.libgcc)
        index = {}
        for n, (_, elf) in enumerate(members):
            for y in elf.symbols:
                if y.bind and y.shndx != SHN_UNDEF:
                    index.setdefault(y.name, n)
        taken = set()
        while todo:
            name = todo.pop()
            if name not in keys.names and name not in defined and index.get(name, -1) not in taken | {-1}:
                taken.add(index[name])
                todo |= scan(members[index[name]][1], args.cpu, defined, und)
    calls, slots, words, parked = [], [], [], []
    for name in sorted(set(und) - defined):
        u = und[name]
        if name not in keys.names:
            if u.weak and u.used:
                warn(f"weak reference to '{name}', which {keys.path} does not have: always absent")
                keys.names[name] = (1, "func" if u.branch else "data", 0)
            elif u.slot:
                raise Fail(f"{name} is not exported by this firmware ({keys.path})")
            else:
                continue            # from libgcc, or "undefined reference" at the link
                                    # libgcc에서 가져오거나 링크할 때 "undefined reference" 오류가 난다.
        key, kind, _ = keys.names[name]
        if u.branch and kind == "data":
            raise Fail(f"{name} is exported as data but called as a function")
        (calls if u.branch else parked if not u.used else slots if u.slot or not u.plain or veneer == "rv32" else
         words).append((name, key & ~1 if u.weak else key))
    write_if_changed(args.output, stub_text(veneer, calls, slots, words, parked))
    print(f"stubs: {len(calls)} veneers, {len(slots)} slots, {len(words)} literals")


def stub_text(veneer, calls, slots, words, parked):
    arm = veneer != "rv32"
    fn, at = ("%function", "%progbits") if arm else ("@function", "@progbits")
    out = ["/* generated by kwmod.py stubs: do not edit */"]
    out += ["\t.syntax unified", "\t.thumb"] if arm else ["\t.option norelax", "\t.option norvc"]
    out += [f'\t.section .kwm.imp, "ax", {at}']
    for i, (name, key) in enumerate(calls):
        tail = i // VENEERS_PER_TAIL
        if veneer == "v6m" and i % VENEERS_PER_TAIL == 0:
            out += ["\t.balign 4", "\t.thumb_func", f"__kwm_tail{tail}:", "\tpush\t{r0, r1}", "\tmov\tr0, ip",
                    "\tldr\tr0, [r0]", "\tstr\tr0, [sp, #4]", "\tpop\t{r0, pc}"]
        out += ["\t.balign 4", f"\t.global {name}"] + ["\t.thumb_func"] * arm + [f"\t.type {name}, {fn}", f"{name}:"]
        out += {"v6m": ["\tmov\tip, pc", f"\tb\t__kwm_tail{tail}"], "v7m": ["\tldr.w\tpc, [pc]"],
                "rv32": [f"1:\tauipc\tt1, %pcrel_hi(__kwi_{name})", "\tlw\tt1, %pcrel_lo(1b)(t1)", "\tjr\tt1",
                         "\t.balign 4"]}[veneer]
        out += [f"\t.global __kwi_{name}", f"__kwi_{name}:", f"\t.word 0x{key:08x}"]
    for name, key in slots:
        out += ["\t.balign 4", f"\t.global {name}", f"\t.global __kwi_{name}", f"{name}:", f"__kwi_{name}:",
                f"\t.word 0x{key:08x}"]
    for name, key in words:                     # pack writes the key into a word of the module
                                                # pack이 모듈의 워드에 키를 쓴다.
        out += [f"\t.global {name}", f"\t.set {name}, 0", f"\t.global __kwk_{name}", f"\t.set __kwk_{name}, 0x{key:08x}"]
    for name, _ in parked:                      # mentioned by the compiler, used by nothing
                                                # 컴파일러가 언급했지만 쓰는 곳은 없다.
        out += [f"\t.global {name}", f"\t.set {name}, 0"]
    return "\n".join(out) + "\n"


# ---- pack ------------------------------------------------------------------------------------------------
# ---- 패킹(pack)
def check_target(elf, cpu):
    number, machine, _, (mask, value), tags = KINDS[cpu]
    if elf.machine != machine or elf.type != 2:
        raise Fail(f"{elf.path}: not a linked module for {cpu}")
    if elf.flags & mask != value:
        raise Fail(f"{elf.path}: ELF flags 0x{elf.flags:x} do not fit {cpu} (float ABI)")
    have = elf.attributes() or {}
    for tag, want in tags.items():
        if want is None and have.get(tag, 0) or want is not None and have.get(tag) not in want:
            raise Fail(f"{elf.path}: compiled for another CPU than {cpu} (build attribute {tag} = {have.get(tag)})")
    return number


def cmd_pack(args):
    if not KINDS[args.cpu][1]:
        raise Fail(f"modules cannot be built for {args.cpu}")
    elf = Elf(args.elf)
    cpu = check_target(elf, args.cpu)

    def fail(text):
        return Fail(f"{args.elf}: {text}")

    alloc = [s for s in elf.sections if s.flags & SHF_ALLOC and s.size]
    loaded = [s for s in alloc if s.type != SHT_NOBITS]
    zeroed = [s for s in alloc if s.type == SHT_NOBITS]
    if not any(s.addr == 0 for s in loaded):
        raise fail("the image does not start at address 0")
    image_size = (max(s.addr + s.size for s in loaded) + 3) & ~3
    if any(s.addr < image_size for s in zeroed):
        raise fail("a zero-filled section lies inside the image")
    align = max([8] + [s.align for s in alloc])
    if align not in (8, 16, 32):
        raise fail(f"alignment {align} is not supported (at most 32)")
    bss_size = ((max([image_size] + [s.addr + s.size for s in zeroed]) + 3) & ~3) - image_size
    if image_size > MAX_IMAGE or bss_size > MAX_BSS:
        raise fail(f"image {image_size} bytes, bss {bss_size} bytes: more than {MAX_IMAGE} or {MAX_BSS}")
    text_size = elf.symbol("__kwm_text_end")
    if text_size is None or text_size & 3 or text_size > image_size:
        raise fail("not linked with kwmod.ld")
    image = bytearray(image_size)
    for s in loaded:
        image[s.addr:s.addr + s.size] = elf.contents(s)
    slot = {y.name[6:]: y.value for y in elf.symbols if y.name.startswith("__kwi_")}
    for name in slot:
        if slot[name] & 3 or slot[name] + 4 > text_size:
            raise fail(f"the slot of import '{name}' is not a word of the text part")
    given = {y.name[6:]: y.value for y in elf.symbols if y.name.startswith("__kwk_") and y.shndx == SHN_ABS}
    base, site = relocate(elf, image, slot, given, image_size, fail)
    for name in sorted(site.keys() - slot.keys()):      # the first word without an addend becomes the slot
                                                        # 가산값이 없는 첫 워드가 slot이 된다.
        words = sorted(site[name])
        slot[name] = next((off for off in words if image[off:off + 4] == bytes(4)), None)
        if slot[name] is None:
            raise fail(f"no word can hold the key of import '{name}': each one carries an addend, but {args.elf} was linked "
                       "with stubs of other objects")
        site[name].remove(slot[name])
        struct.pack_into("<I", image, slot[name], given[name])
    for name in slot:
        if not struct.unpack_from("<I", image, slot[name])[0]:
            warn(f"{args.elf}: weak import '{name}' is in no key file: always absent")
    units = [off // 4 for off in base]
    for name in sorted(slot, key=slot.get):
        units.append(0x8000 | slot[name] // 4)
        units += [off // 4 for off in sorted(site[name])]
    if len(units) != len({u & 0x7FFF for u in units}):
        raise fail("a word has two fix-ups")
    if len(units) > 0xFFFF:
        raise fail("more than 65,535 fix-ups")
    name, version, mtype, prio, stack, entry, exit_ = describe(elf, args, slot, text_size, fail)
    if args.keys and Keys(args.keys).bad_prio(mtype, prio):
        raise fail(Keys(args.keys).bad_prio(mtype, prio))
    body = HEADER.pack(b"KW", ABI, cpu, image_size // 4, text_size // 4, bss_size // 4, len(units), entry // 2,
                       exit_, stack // 4, mtype, prio, version, align.bit_length() - 1, 0)
    body += name.ljust(16, b"\0") + image + struct.pack(f"<{len(units)}H", *units)
    write(args.output, body + struct.pack("<I", zlib.crc32(body)))
    print(f"{args.output}: {len(body) + 4} bytes, image {image_size} (text {text_size}), bss {bss_size}, "
          f"{len(slot)} imports, {len(units)} fix-ups")


def relocate(elf, image, slot, given, image_size, fail):
    """Classify every relocation record of a loaded section -> (offsets of internal address words, ascending;
    {import: [offsets of the words that hold its address]}); the words of the latter become the addend.
    slot: {import with a word of its own: offset}; given: {import without one: key}"""
    base, site, classes = set(), {n: [] for n in slot}, RELOC[elf.machine]
    kind_ok = SHT_REL if elf.machine == EM_ARM else SHT_RELA
    if any(s.type in (SHT_REL, SHT_RELA) and s.type != kind_ok for s in elf.sections):
        raise fail("relocation records of the wrong form (REL / RELA)")
    for sec, off, rtype, sym, addend in elf.relocations():
        cls = classes.get(rtype, "refused")
        if not sec.flags & SHF_ALLOC or cls in ("none", "low"):
            continue
        target = sym.name or (elf.sections[sym.shndx].name if sym.shndx < len(elf.sections) else "")
        where = f"{sec.name}+0x{off - sec.addr:x}, symbol '{target}'"
        if cls == "refused":
            raise fail(f"unsupported relocation type {rtype} at {where}: {REFUSED[elf.machine]}")
        imported = sym.name in slot or sym.name in given and sym.shndx == SHN_ABS
        if sym.shndx in (SHN_UNDEF, SHN_ABS) and (not imported or cls == "branch"):
            raise fail(f"reference to something outside the module at {where}")
        if cls == "branch":
            continue
        if cls == "pcrel":
            if imported:
                raise fail(f"address of an import formed by code at {where}: use KW_IMPORT_ADDR() for a "
                           "function, KW_IMPORT_DATA() and KW_DATA() for a variable")
            continue
        if off & 3 or off + 4 > image_size:
            raise fail(f"address word that is not aligned, or outside the image, at {where}")
        word, = struct.unpack_from("<I", image, off)
        if imported:
            if addend is None:              # REL: the linker has stored S + A, with the Thumb bit of a function
                                            # REL에서는 링커가 S + A를 저장했다. 함수라면 Thumb 비트도 포함한다.
                addend = (word & ~1) - (sym.value & ~1) if sym.type == 2 else word - sym.value
            struct.pack_into("<I", image, off, addend & 0xFFFFFFFF)
            site.setdefault(sym.name, []).append(off)
        else:
            base.add(off)
    return sorted(base), site


def describe(elf, args, slot, text_size, fail):
    """Name, entry points and so on, from .kwm.info or from the command line."""
    given = [o for o in ("type", "name", "stack", "prio", "version") if getattr(args, o) is not None]
    sec = next((s for s in elf.sections if s.name == ".kwm.info" and s.size), None)
    if sec is None:
        main = next((y for y in elf.symbols if y.name == "main" and y.shndx not in (SHN_UNDEF, SHN_ABS)), None)
        if args.type != "app" or not args.name or args.stack is None:
            raise fail("no KW_MODULE() or KW_APP(); a plain main() needs --type app --name NAME --stack BYTES")
        if main is None:
            raise fail("no main()")
        name, version, mtype, stack = args.name.encode(), args.version or 0, 2, args.stack
        prio, entry, exit_ = PRIO_DEFAULT if args.prio is None else args.prio, main.value & ~1, None
    else:
        if given:
            raise fail(f"--{given[0]}: the module describes itself with KW_MODULE() or KW_APP()")
        data = elf.contents(sec)
        if len(data) != INFO.size:
            raise fail("more than one KW_MODULE() or KW_APP()")
        name, version, mtype, prio, stack, *given_fn = INFO.unpack(data)
        name, fn = name.split(b"\0")[0] if name[15] == 0 else name, {}
        for rsec, off, _, sym, addend in elf.relocations():
            if rsec.index == sec.index:
                at = off - sec.addr
                if at not in (28, 32, 36) or sym.name in slot or sym.shndx in (SHN_UNDEF, SHN_ABS):
                    raise fail("init(), exit() and main() must be functions of the module, not imports")
                fn[at] = (struct.unpack_from("<I", data, at)[0] if addend is None else sym.value + addend) & ~1
        if any(value and at not in fn for at, value in zip((28, 32, 36), given_fn)):
            raise fail("init(), exit() and main() must be functions of the module, not numbers")
        entry, exit_ = fn.get(28 if mtype == 1 else 36), fn.get(32) if mtype == 1 else None
        if mtype == 1 and (prio or stack):
            raise fail("a driver module has no stack and no priority")
    if not re.fullmatch(rb"[\x21-\x7e]{1,15}", name):
        raise fail("the module name needs 1 to 15 printable characters without blanks")
    if mtype not in (1, 2) or entry is None:
        raise fail("no init() or main()")
    if mtype == 2 and (stack % 16 or not 256 <= stack <= 262128):
        raise fail(f"stack size {stack}: a multiple of 16 from 256 to 262128 is needed")
    if version > 0xFFFF or prio > 0xFF:
        raise fail("version above 65535 or priority above 255")
    for what, at in (("entry point", entry), ("exit()", exit_)):
        if at is not None and not 0 <= at < text_size:
            raise fail(f"{what} is not in the code of the module")
    return name, version, mtype, prio, stack, entry, 0xFFFF if exit_ is None else exit_ // 2


# ---- info, check, abidiff --------------------------------------------------------------------------------
# ---- 정보, 검사, ABI 차이(info, check, abidiff)
class Kwm:
    """A module file. `fault`: why the loader would refuse it as damaged (KW_ENOEXEC), or None."""

    def __init__(self, path):
        d = self.data = read(path)
        if d[:4] == b"KWM1":
            raise Fail(f"{path}: a module file of the old format KWM1, which this tool and the loader of format {ABI} do "
                       "not read: build the module again")
        if len(d) < 44 or d[:2] != b"KW":
            raise Fail(f"{path}: not a module file")
        if d[2] != ABI:
            raise Fail(f"{path}: a module file of format {d[2]}; this tool reads format {ABI}")
        (_, self.abi, self.cpu, iw, tw, bw, nu, entry, exit_, sw, self.type, self.prio, self.version, self.align,
         self.flags) = HEADER.unpack_from(d)
        self.name = "".join(chr(c) if 0x20 < c < 0x7F else f"\\x{c:02x}" for c in d[24:40].split(b"\0")[0])
        self.image, self.text, self.bss, self.stack = 4 * iw, 4 * tw, 4 * bw, 4 * sw
        self.kind = next((k for k, v in KINDS.items() if v[0] == self.cpu), "unknown")
        self.entry, self.exit = 2 * entry, None if exit_ == 0xFFFF else 2 * exit_
        self.base, self.imports = [], []            # imports: [slot offset, key, [site offsets]]
                                                    # 가져올 항목은 [slot 오프셋, 키, [참조 위치 오프셋]]이다.
        self.fault = self.judge(44 + self.image + 2 * nu)
        for u in struct.unpack_from(f"<{nu}H", d, 40 + self.image) if not self.fault else ():
            off = 4 * (u & 0x7FFF)
            if off >= self.image:
                self.fault = "a fix-up outside the image"
                break
            word = struct.unpack_from("<I", d, 40 + off)[0]
            if u & 0x8000:
                self.imports.append((off, word, []))
            else:
                (self.imports[-1][2] if self.imports else self.base).append((off, word))

    def judge(self, size):
        """The checks of the loader that need nothing but the file; the length and the CRC come first."""
        if len(self.data) != size:
            return f"damaged: {len(self.data)} bytes instead of {size}"
        if zlib.crc32(self.data) != CRC_GOOD:
            return "damaged: wrong CRC"
        for wrong, text in (
                (not 0 < self.image <= MAX_IMAGE or self.text > self.image, "size of the image or of its text"),
                (self.type not in (1, 2), f"type {self.type}"),
                (self.entry >= self.text, "entry point outside the text"),
                (self.type == 1 and self.exit is not None and self.exit >= self.text, "exit() outside the text"),
                (self.type == 2 and (self.stack % 16 or self.stack < 256), f"stack size {self.stack}"),
                (self.align not in (3, 4, 5), f"alignment code {self.align}"),
                (not self.data[24] or self.data[39], "module name")):
            if wrong:
                return f"malformed: {text}"
        return None


def cmd_info(args):
    m = Kwm(args.kwm)
    names = {k: n for n, (k, _, _) in Keys(args.keys).names.items()} if args.keys else {}
    print(f"{m.name}: {'driver' if m.type == 1 else 'program'}, version {m.version}, abi {m.abi}, "
          f"cpu 0x{m.cpu:02x} ({m.kind}), flags {m.flags}, {m.fault or 'CRC and length ok'}")
    print(f"  file {len(m.data)}  image {m.image} (text {m.text})  bss {m.bss}  align {1 << m.align}  stack {m.stack}"
          f"  prio {m.prio}  entry 0x{m.entry:x}  exit {'none' if m.exit is None else hex(m.exit)}")
    print(f"  {len(m.base)} internal address words: " + " ".join(f"0x{o:x}" for o, _ in m.base))
    for off, key, sites in m.imports:
        name = names.get(key | 1, "?") if key else "in no key file"
        print(f"  import 0x{key | 1:08x} {name}{'' if key & 1 else ' (weak)'}: slot 0x{off:x}"
              + (", address words " + " ".join(f"0x{o:x}+{w}" for o, w in sites) if sites else ""))


def abi_text(keys):
    """{name: tag} of the file exports.abi beside a key file; empty without one."""
    path = os.path.join(os.path.dirname(keys.path), "exports.abi")
    if not os.path.exists(path):
        return {}
    return {f[0]: f[2] for f in (line.split(" ", 2) for line in read_text(path).splitlines()) if len(f) == 3}


def difference(old, new):
    """The place where two tags part, with a little text around it."""
    n = next((i for i, (a, b) in enumerate(zip(old, new)) if a != b), min(len(old), len(new)))
    start = max(n - 30, 0)
    return tuple(("..." if start else "") + t[start:n + 40] + ("..." if n + 40 < len(t) else "") for t in (old, new))


def why_missing(key, keys, built):
    """Text about an import that the firmware of `keys` does not have; `built`: the keys the module was built with, or None."""
    text = f"import 0x{key:08x}"
    name = next((n for n, (k, _, _) in built.names.items() if k == key), None) if built else None
    if name is None:
        return f"{text} is not exported" + (f", and it is not in {built.path}" if built else "")
    if name not in keys.names:
        return f"{text} {name}: this firmware does not export it"
    text += f" {name}: declared in another way here (0x{keys.names[name][0]:08x})"
    old, new = abi_text(built).get(name), abi_text(keys).get(name)
    if old and new and old != new:
        text += ". The module has `{}`, the firmware `{}`".format(*difference(old, new))
    return text


def cmd_check(args):
    m, keys, bad = Kwm(args.kwm), Keys(args.keys), []
    built = Keys(args.built) if args.built else None
    number = KINDS.get(keys.cpu, (None,))[0]
    if m.cpu != number or m.flags:
        bad.append(f"abi {m.abi}, cpu 0x{m.cpu:02x} ({m.kind}), flags {m.flags}: the firmware has abi {ABI}, cpu {keys.cpu}")
    if m.fault:
        bad.append(m.fault)
    elif keys.bad_prio(m.type, m.prio):
        bad.append(keys.bad_prio(m.type, m.prio))
    if m.cpu == number:                                 # else no key means anything
                                                        # 그렇지 않으면 어떤 키도 의미가 없다.
        known = {k for k, _, _ in keys.names.values()}
        bad += [why_missing(key, keys, built) for _, key, _ in m.imports if key & 1 and key not in known]
    for text in bad:
        print(f"kwmod: {args.kwm}: {text}", file=sys.stderr)
    if bad:
        raise Fail(f"{args.kwm}: would not load")
    print(f"{args.kwm}: ok")


def cmd_abidiff(args):
    problems = compare_keys(Keys(args.old), Keys(args.new))
    for what, name in problems:
        print(f"{what}: {name}")
    if problems:
        raise Fail(f"{args.new}: {len(problems)} exports break modules built against {args.old}")


# ---- command line ----------------------------------------------------------------------------------------
# ---- 명령행
def main():
    ap = argparse.ArgumentParser(prog="kwmod.py", description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    cpu = dict(required=True, choices=list(KINDS), metavar="KIND")
    p = sub.add_parser("exports")
    p.add_argument("--cpu", **cpu)
    p.add_argument("--json", required=True, metavar="OUT.json")
    p.add_argument("--keys", required=True)
    p.add_argument("--abi-text")
    p.add_argument("--depfile")
    p.add_argument("--cc", required=True)
    p.add_argument("--cflags-file", required=True)
    p.add_argument("--no-digest", action="store_true")
    p.add_argument("--libgcc")
    p.add_argument("--sdk-include")
    p.add_argument("--sdk-skip", action="append")
    p.add_argument("--baseline")
    p.add_argument("--strict", action="store_true")
    p.add_argument("--driver-sources", metavar="LIST")
    p.add_argument("--sources", required=True, metavar="LIST")
    p = sub.add_parser("table")
    p.add_argument("--json", required=True)
    p.add_argument("--groups", required=True, metavar="ALL|GROUP[,...]")
    p.add_argument("--for", dest="modules", metavar="A.kwm[,...]")
    p.add_argument("-o", dest="output", required=True, metavar="TABLE.c")
    p = sub.add_parser("stubs")
    p.add_argument("--cpu", **cpu)
    p.add_argument("--keys", required=True)
    p.add_argument("--libgcc")
    p.add_argument("-o", dest="output", required=True, metavar="STUBS.S")
    p.add_argument("object", nargs="+")
    p = sub.add_parser("pack")
    p.add_argument("--cpu", **cpu)
    p.add_argument("-o", dest="output", required=True, metavar="OUT.kwm")
    p.add_argument("--keys", help="key file of the firmware: refuses a priority that it does not have")
    p.add_argument("--type", choices=["app"])
    p.add_argument("--name")
    for o in ("--stack", "--prio", "--version"):
        p.add_argument(o, type=int)
    p.add_argument("elf")
    p = sub.add_parser("info")
    p.add_argument("--keys")
    p.add_argument("kwm")
    p = sub.add_parser("check")
    p.add_argument("--keys", required=True, metavar="FIRMWARE.keys")
    p.add_argument("--built", metavar="SDK.keys", help="keys of the SDK that the module was built with: names what is missing")
    p.add_argument("kwm")
    p = sub.add_parser("abidiff")
    p.add_argument("old")
    p.add_argument("new")
    args = ap.parse_args()
    if args.cmd == "exports" and args.cpu == "host" and not args.no_digest:
        ap.error("--cpu host needs --no-digest: only GCC for a target describes the declarations")
    if args.cmd == "exports" and args.sdk_include and args.no_digest:
        ap.error("--sdk-include needs the declarations: not with --no-digest")
    try:
        {"exports": cmd_exports, "table": cmd_table, "stubs": cmd_stubs, "pack": cmd_pack, "info": cmd_info,
         "check": cmd_check, "abidiff": cmd_abidiff}[args.cmd](args)
    except (Fail, ElfError, OSError) as x:
        print(f"kwmod: {x}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
