#!/usr/bin/env python3
"""kwgate.py - what an isolated program may do with the exports of a firmware (KW_CFG_USERSPACE=1).

  kwgate.py gen --json exports.json --groups ALL[,GROUP...]|GROUP[,...] [--for A.kwm[,...]] --keys exports.keys
                --abi exports.abi --classes classes.json --arch arm|riscv|host -o DIR FILE.gates...
        reads the *.gates files of the components of an image and writes DIR/kw_gates.c and DIR/kw_gate_stubs.S
        (host: DIR/kw_gate_stubs.c).  exports.json, exports.keys and exports.abi come from "kwmod.py exports",
        classes.json is the list of the driver classes (dts/bindings).
        --groups, --for: the choice of "kwmod.py table". The tables hold the names of the export table and the gates
        that these names need, no others, so that a function which only other names need is not linked

A *.gates file stands beside the sources of its component. Every name that the image exports, chosen or not, has exactly
one line in one of the files. A line for a name that this image does not export is skipped, so the lines need no #if. '#'
starts a comment.

  deny NAME...                      no isolated program may use these names: loading one that does ends with KW_ENOSYM.
                                    The same file loads without isolation. Right for everything that nobody has examined
  NAME gate TARGET SPEC...          a system call: the kernel checks the arguments and calls TARGET, a function with the
                                    prototype of NAME. A bad argument is answered with -1 and errno
  NAME gate:num TARGET SPEC...      the same; a bad argument is answered with the error number (pthread_*)
  NAME gate:null TARGET SPEC...     the same; a bad argument is answered with a null pointer and errno (opendir)
  NAME gate:kw TARGET SPEC...       the same; a bad argument is answered with KW_EINVAL, and errno stays (native functions)
  NAME pure                         the function itself runs with the rights of the program: it uses its arguments and its
                                    stack, and no variable of the firmware
  NAME ufn TARGET                   TARGET does so in its place, and reaches the kernel through gates (printf)
  keep NAME...                      gates that the start code of the firmware enters: they are in the tables of every image
                                    that exports the names

+NAME... at the end of a gate or ufn line: the gates that TARGET itself enters through their stubs. They get their number
with this line, also where NAME is not chosen: printf ufn kw_user_printf +write

One SPEC per parameter of NAME, at most four; a function with "..." may have more SPECs than named parameters:

  val          an integer
  ptr          a pointer that TARGET checks itself, or that nobody follows
  str          a string: TARGET gets a copy (at most two per line)
  in:WORDS     a structure of WORDS x 4 bytes, 1 to 8, that TARGET reads: it gets a copy (at most one per line). Pointers
               inside the structure are not checked: TARGET does that
  inopt:WORDS  the same; a null pointer is passed on
  out:WORDS    WORDS x 4 bytes, 1 to 31, that TARGET writes; the pointer must be a multiple of 4
  rbuf:ARG     bytes that TARGET reads; their number is argument ARG, counted from 0
  wbuf:ARG     bytes that TARGET writes; their number is argument ARG
  dev:CLASS    a device (const struct kw_device *) of this class of classes.json that a built-in driver serves; dev:any: of
               any class. Nothing else is allowed for such a parameter: the functions of a class jump through a table that
               they find in the device, and a program could hand over a device of its own making

Every message is one line "kwgate: <file>:<line>: <text>" on standard error; exit status 1 on errors, and no output file
is left then. The same input gives the same output, in whatever order the files are named. Python standard library only."""
import argparse
import json
import os
import re
import sys

import kwmod
from kwmod import Fail

GATES_MAX = 254                 # numbers 254 and 255 are SVC numbers of the kernel (kw/user.h)
IN_WORDS, OUT_WORDS = 8, 31     # struct of the dispatcher that holds a copy; the 5 bits of a description byte
CLASS_MAX = 31                  # the same 5 bits
STYLES = ("gate", "gate:num", "gate:null", "gate:kw")   # in the order of the gate numbers
KINDS = {"val": 0, "ptr": 0, "str": 1, "in": 2, "inopt": 3, "out": 4, "rbuf": 5, "wbuf": 6, "dev": 7}   # KW_GA_* of kw/user.h
SPEC = re.compile(r"(val|ptr|str)|(in|inopt|out|rbuf|wbuf):(\d{1,4})|dev:(\w+)", re.ASCII)
IDENT = kwmod.Manifests.IDENT
INTEGER = re.compile(r"u?int(8|16|32)?|uintptr|bool|byte")
WIDE = re.compile(r"u?int64|complex\d+|float\d+")
DEVICE = re.compile(r"\*kw_device(?!\w)", re.ASCII)
FORMS = "the forms of a line are in kwgate.py --help"


class Line:
    """What one line says about one name."""

    def __init__(self, name, what, where):
        self.name, self.what, self.where, self.target = name, what, where, None
        self.spec, self.enters = [], []         # [(kind, parameter)]; names of the gates that the target enters


# ---- input -----------------------------------------------------------------------------------------------
def read_classes(path):
    """classes.json -> {class: parameter of dev:CLASS}. The devicetree generator checks the file; class none, number 0, has no
    functions, and 0 stands for a device of any class."""
    try:
        ids = {name: c["id"] for name, c in json.loads(kwmod.read_text(path)).items() if c["id"] != 0}
    except (AttributeError, KeyError, TypeError, ValueError):
        raise Fail(f"{path}: not a list of driver classes") from None
    return {"any": 0, **ids}


def parse_line(words, where, bad, classes):
    """Words of a line -> [Line]; what is wrong whatever the image exports goes to bad(where, text)"""
    def identifiers(names):
        wrong = [n for n in names if not IDENT.match(n)]
        for n in wrong:
            bad(where, f"'{n}' is not a C identifier; {FORMS}")
        return not wrong

    if words[0] in ("deny", "keep"):
        if len(words) == 1:
            bad(where, f"{words[0]} without a name")
        return [Line(n, words[0], where) for n in words[1:]] if identifiers(words[1:]) else []
    if len(words) == 1:
        bad(where, f"nothing is said about {words[0]}: write 'deny {words[0]}' or a class behind it; {FORMS}")
        return []
    line = Line(words[0], words[1], where)
    rest = words[2:]
    if line.what not in ("pure", "ufn", *STYLES):
        bad(where, f"'{line.what}' is no class: {', '.join(STYLES)}, pure or ufn, or a line 'deny NAME...'")
        return []
    if line.what == "pure":
        if rest:
            bad(where, f"nothing stands behind pure, but here '{rest[0]}'")
        return [line] if identifiers(words[:1]) else []
    while rest and rest[-1].startswith("+"):
        line.enters.insert(0, rest.pop()[1:])
    if not rest:
        bad(where, f"{line.what} needs the name of the function that is called for {line.name}")
        return []
    line.target = rest[0]
    if line.what == "ufn" and rest[1:]:
        bad(where, f"a ufn has no SPEC, but here '{rest[1]}': the function runs with the rights of the program")
    if not identifiers([line.name, line.target, *line.enters]):
        return []
    if line.what != "ufn":
        for word in rest[1:]:
            m = SPEC.fullmatch(word)
            if not m:
                bad(where, f"'{word}' is no SPEC: val ptr str in:WORDS inopt:WORDS out:WORDS rbuf:ARG wbuf:ARG dev:CLASS")
            elif m[4] and m[4] not in classes:
                bad(where, f"{word}: '{m[4]}' is no class with functions: {' '.join(classes)}")
                m = None
            line.spec.append(("dev", classes[m[4]]) if m and m[4] else (m[1] or m[2], int(m[3] or 0)) if m else None)
        check_spec(line, bad)
    return [line]


def check_spec(line, bad):
    kinds = [s[0] for s in line.spec if s]
    if len(line.spec) > 4:
        bad(line.where, f"{line.name} has {len(line.spec)} SPECs, but a gate passes at most four arguments")
    for kind, n in filter(None, line.spec):
        if kind in ("in", "inopt") and not 1 <= n <= IN_WORDS:
            bad(line.where, f"{kind}:{n}: the kernel copies 1 to {IN_WORDS} words")
        if kind == "out" and not 1 <= n <= OUT_WORDS:
            bad(line.where, f"out:{n}: 1 to {OUT_WORDS} words")
        if kind == "dev" and n > CLASS_MAX:
            bad(line.where, f"dev: the class has number {n} in classes.json, but a gate can name only 1 to {CLASS_MAX}")
        if kind in ("rbuf", "wbuf") and (n >= len(line.spec) or line.spec[n] and line.spec[n][0] != "val"):
            bad(line.where, f"{kind}:{n}: argument {n}, the number of bytes, is not an integer parameter (the first is 0)")
    if sum(k in ("in", "inopt") for k in kinds) > 1:
        bad(line.where, "two 'in' in one line: the kernel copies one structure per call")
    if kinds.count("str") > 2:
        bad(line.where, "three 'str' in one line: the kernel copies two strings per call")


def read_gates(paths, bad, classes):
    """-> ({name: [Line]}, [Line of a name behind keep]). A path that is named twice is one file."""
    lines, keep = {}, []
    for path in sorted({os.path.realpath(p): p for p in paths}.values()):
        for n, text in enumerate(kwmod.read_text(path).splitlines(), 1):
            words = text.split("#")[0].split()
            for line in parse_line(words, f"{path}:{n}", bad, classes) if words else ():
                if line.what == "keep":
                    keep.append(line)
                else:
                    lines.setdefault(line.name, []).append(line)
    return lines, keep


def read_abi(path, keys):
    """exports.abi -> {name: tag}"""
    tags = {}
    for n, text in enumerate(kwmod.read_text(path).splitlines(), 1):
        m = re.fullmatch(r"(\w+) ([0-9a-f]{8}) (v=\d+;(?:func|data);.*)", text, re.ASCII)
        if not m:
            raise Fail(f"{path}:{n}: malformed line")
        if m[1] not in keys.names or keys.names[m[1]][0] != int(m[2], 16):
            raise Fail(f"{path}:{n}: {m[1]} has another key in {keys.path}: the two files are not of one build")
        tags[m[1]] = m[3]
    lack = sorted(keys.names.keys() - tags.keys())
    if lack:
        raise Fail(f"{path}: no line for {lack[0]}, which {keys.path} has: the two files are not of one build")
    return tags


def prototype(tag):
    """Tag of a function -> ([type of a parameter], type of the result or ""), or None if the export has no declaration.
    The text is that of Dump.canon() in kwmod.py; the braces of a structure and the parentheses of a function nest."""
    text = tag.split(";", 2)[2]
    if not text.startswith("func("):
        return None
    parts, start, depth, end = [], 5, 1, None
    for i, c in enumerate(text[5:], 5):
        depth += (c in "([{") - (c in ")]}")
        if end is None and (depth == 0 or depth == 1 and c == ","):
            parts.append(text[start:i])
            start = i + 1
            end = i if depth == 0 else None
        elif end is not None and depth == 0 and c == ";":
            return [p for p in parts if p], text[end + 1:i]
    if end is None or depth:
        raise Fail(f"cannot read the declaration '{text[:60]}'")
    return [p for p in parts if p], text[end + 1:]


def is_pointer(t):
    return t.startswith(("*", "func("))         # the compiler writes a pointer to a function without the star


def check_gate(line, tag, bad):
    """The line against the declaration of the export."""
    def no(text):
        bad(line.where, f"{line.name}: {text}")

    proto = prototype(tag)
    if not proto:
        return no("it is exported without a declaration (nodecl), so its arguments cannot be checked: only pure, ufn or deny")
    params, result = proto
    named = [p for p in params if p != "..."]
    for what, t in [(f"parameter {i}", p) for i, p in enumerate(named)] + [("the result", result)]:
        if t and not is_pointer(t) and not INTEGER.fullmatch(t):
            size = "a floating point number" if t.startswith("float") else \
                "of 64 bits" if WIDE.fullmatch(t) else "of a structure type"
            no(f"{what} is {size}: a gate passes 32-bit integers and pointers only")
    if len(named) > 4:
        return no(f"it has {len(named)} parameters, but a gate passes at most four")
    if len(line.spec) != len(named) and not (len(params) > len(named) and len(named) < len(line.spec)):
        return no(f"{len(line.spec)} SPECs for {len(named)} parameters: one per parameter")
    for i, (t, spec) in enumerate(zip(named, line.spec)):
        if not spec:
            continue
        device = DEVICE.match(t)
        if spec[0] == "dev" and not device:
            no(f"parameter {i} is no const struct kw_device *, so it cannot be a dev:")
        elif device and spec[0] != "dev":
            no(f"parameter {i} is a device: write dev:CLASS or dev:any, not {spec[0]}: a program could hand over a structure "
               "of its own, and the kernel would jump where that says")
        elif is_pointer(t) and spec[0] == "val":
            no(f"parameter {i} is a pointer, and val lets it through unchecked: write how it is used, or ptr if "
               f"{line.target} checks it itself")
        elif INTEGER.fullmatch(t) and spec[0] not in ("val", "dev"):
            no(f"parameter {i} is an integer: write val, not {spec[0]}")
        if spec[0] in ("rbuf", "wbuf") and len(named) <= spec[1] < len(line.spec):
            no(f"{spec[0]}:{spec[1]}: the number of bytes is not an integer parameter: that argument stands for '...'")
    if line.what == "gate:num" and result not in ("int", "int32"):
        no("gate:num answers with an error number, but the result is not int")
    if line.what == "gate:kw" and result not in ("int", "int32", ""):       # without a result nobody sees the answer
        no("gate:kw answers with KW_EINVAL, but the result is not int")
    if line.what == "gate:null" and not is_pointer(result):
        no("gate:null answers with a null pointer, but the result is not a pointer")


def advice(name, place, gates):
    """Message for an export that no line names, for the author of its component."""
    folder = os.path.dirname(place.rsplit(":", 1)[0])
    # exports.json names a source of the tree by its path below the root, and any other one by its whole path
    beside = sorted(g for g in gates if folder and os.path.dirname(os.path.abspath(g)).endswith("/" + folder.lstrip("/")))
    file = " or ".join(beside) if beside else \
        f"a new file {folder}/{os.path.basename(folder)}.gates beside this source (for one in SOURCES of kw_add_image() " \
        "also named there, behind GATES)" if folder else "the .gates file beside its source"
    return f"{name} is exported, but no .gates file says what an isolated program may do with it: write 'deny {name}' into " \
           f"{file} if none may use it, else its gate; {FORMS}"


def check(args, bad):
    """Reads everything and checks every line that this image needs or could need
    -> ({export: Line}, [Line of a gate for keep], the names of the export table, {export: key})"""
    keys, (d, exports) = kwmod.Keys(args.keys), kwmod.read_exports(args.json)
    arch = "host" if keys.cpu == "host" else "riscv" if keys.cpu.startswith("rv") else "arm"
    if args.arch not in (arch, "host"):         # tests on the host may take the keys of a chip
        raise Fail(f"{args.keys}: made for CPU kind {keys.cpu}, not for --arch {args.arch}")
    tags, (lines, keep) = read_abi(args.abi, keys), read_gates(args.gates, bad, read_classes(args.classes))
    source = {e["name"]: e for e in exports}
    for name in [*keys.names, *source]:
        if name not in source or name not in keys.names or int(source[name]["key"], 16) != keys.names[name][0]:
            raise Fail(f"{args.json}: {name} has another key in {keys.path}: the two files are not of one build")
    if not keys.tagalg and any(line.spec for name in keys.names for line in lines.get(name, ())):
        print("note: these keys come from a compiler that describes no declarations: the SPECs are not compared with them")
    of = {}
    for name in sorted(keys.names):
        mine = lines.get(name, [])
        if not mine:
            place = f"{source[name].get('file')}:{source[name].get('line')}"
            bad(place, advice(name, place, args.gates))
            continue
        for more in mine[1:]:
            bad(more.where, f"{name} has a line already ({mine[0].where}): every export stands in exactly one")
        line = of[name] = mine[0]
        if line.what != "deny" and keys.names[name][1] == "data":
            bad(line.where, f"{name} is a variable: a program with isolation cannot use it: 'deny {name}'")
        elif line.what in STYLES and keys.tagalg:
            check_gate(line, tags[name], bad)
        if line.what == "pure":
            line.target = source[name]["target"]

    def gate(name, where, word):
        """The Line of a gate that another line names; None: there is none in this image."""
        if not any(line.what in STYLES for line in lines.get(name, ())):
            bad(where, f"{word}{name}: no .gates file has a gate line for {name}")
        elif name not in of and word == "+":
            bad(where, f"+{name}: this image does not export {name}, so it has no such gate")
        return of.get(name)

    for line in of.values():
        line.enters = [gate(name, line.where, "+") for name in line.enters]
    keep = [gate(line.name, line.where, "keep ") for line in keep]
    table = {e["name"] for e in kwmod.select(d, exports, args.groups, args.modules, say=lambda text: None)}
    return of, [line for line in keep if line], table, {name: k for name, (k, _, _) in keys.names.items()}


def with_entered(lines):
    """The gates among these lines and those that their functions enter, in the order of their numbers."""
    todo, gates = list(lines), {}
    while todo:
        line = todo.pop()
        if line.name not in gates:
            gates[line.name] = line
            todo += line.enters
    return sorted((line for line in gates.values() if line.what in STYLES), key=lambda line: (STYLES.index(line.what), line.name))


# ---- output ----------------------------------------------------------------------------------------------
def tables(gates, usable, keys):
    """Text of kw_gates.c. The targets are declared under names of this file with the symbol as their assembler name: the
    declarations in kw/user.h and those that a hosted compiler has built in would contradict one type for all of them."""
    entries = []
    for line in usable:
        gate = line.what in STYLES
        note = f"gate {gates.index(line)}" if gate else line.what
        entries.append((keys[line.name], f"kw_gate_{line.name}" if gate else line.target, f"{line.name}: {note}"))
    symbols = sorted({line.target for line in gates} | {symbol for _, symbol, _ in entries})
    styles = [sum(line.what in STYLES[:n] for line in gates) for n in (1, 2, 3)]
    out = ["/* Generated by kwgate.py gen. Do not edit. */", '#include "kw/user.h"', "",
           "#define KW_GS_STR2(x) #x", "#define KW_GS_STR(x) KW_GS_STR2(x)",
           "#define KW_GS(sym) extern void kw_gs_##sym(void) __asm__(KW_GS_STR(__USER_LABEL_PREFIX__) #sym)", ""]
    out += [f"KW_GS({s});" for s in symbols]
    out += ["", "const struct kw_gate kw_gates[] = {"]
    for n, line in enumerate(gates):
        spec = [KINDS[k] << 5 | par for k, par in line.spec] + [0] * (4 - len(line.spec))
        out.append(f"    /* {n:3} {line.name} */ {{ (kw_gate_fn)kw_gs_{line.target}, {{ " +
                   ", ".join(f"0x{b:02X}" for b in spec) + " } },")
    out += [] if gates else ["    { 0, { 0, 0, 0, 0 } }     /* C has no empty arrays */"]
    out += ["};", f"const uint8_t kw_ngates = {len(gates)};",
            f"const uint8_t kw_gate_style[3] = {{ {', '.join(map(str, styles))} }};", "",
            "const struct kw_gate_key kw_gate_keys[] = {"]
    out += [f"    {{ 0x{key:08x}u, (uintptr_t)kw_gs_{symbol} }}, /* {note} */" for key, symbol, note in sorted(entries)]
    out += [] if entries else ["    { 0u, 0 }                 /* C has no empty arrays */"]
    return "\n".join([*out, "};", f"const uint16_t kw_ngate_keys = {len(entries)};", ""])


def stubs(gates, arch):
    """Text of the file with one stub per gate, in the order of the numbers."""
    out = ["/* Generated by kwgate.py gen. Do not edit. */"]
    if arch == "host":
        out += ['#include "kw/user.h"']
        for n, line in enumerate(gates):
            head = f"intptr_t kw_gate_{line.name}(uintptr_t a0, uintptr_t a1, uintptr_t a2, uintptr_t a3)"
            out += ["", f"{head};", head, "{", "    uintptr_t uf[4] = { a0, a1, a2, a3 };", "",
                    f"    return kw_user_dispatch({n}, uf);", "}"]
        return "\n".join([*out, ""])
    out += ["    .syntax unified", "    .thumb"] if arch == "arm" else ["    .option push", "    .option norvc"]
    out += ['    .section .text.kw_gates, "ax", %progbits' if arch == "arm" else '    .section .text.kw_gates, "ax", @progbits',
            "    .balign 4", "    .global kw_gate_stubs", "kw_gate_stubs:"]
    for n, line in enumerate(gates):            # Arm: 4 bytes each, so the address of a stub is its number
        name = f"kw_gate_{line.name}"
        out += [f"    .global {name}"]
        out += [f"    .type {name}, %function", "    .thumb_func", f"{name}:", f"    svc   #{n}", "    bx    lr"] if arch == "arm" \
            else [f"    .type {name}, @function", f"{name}:", f"    li    t0, {n}", "    ecall", "    ret"]
    return "\n".join([*out, *(["    .option pop"] if arch == "riscv" else []), ""])


def cmd_gen(args):
    tables_file, *stub_files = (os.path.join(args.output, n) for n in ("kw_gates.c", "kw_gate_stubs.S", "kw_gate_stubs.c"))
    for path in (tables_file, *stub_files):     # an error leaves none, so the next build runs this step again
        if os.path.exists(path):
            os.unlink(path)
    errors = []
    of, keep, table, keys = check(args, lambda where, text: errors.append(f"{where}: {text}"))
    if not errors:
        usable = [of[name] for name in sorted(table) if of[name].what != "deny"]
        gates = with_entered(usable + keep)
        if len(gates) > GATES_MAX:
            errors.append(f"{args.keys}: {len(gates)} gates, but there are only {GATES_MAX} numbers")
    for text in errors:
        print(f"kwgate: {text}", file=sys.stderr)
    if errors:
        return 1
    os.makedirs(args.output, exist_ok=True)
    kwmod.write(tables_file, tables(gates, usable, keys))
    kwmod.write(stub_files[args.arch == "host"], stubs(gates, args.arch))
    free = sum(line.what not in STYLES for line in usable)
    print(f"gates: {len(gates)} gates, {free} functions without a gate, {len(table) - len(usable)} names denied")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    gen = parser.add_subparsers(dest="command", required=True).add_parser(
        "gen", help="write the gate tables and stubs of an image", description="The files are described in kwgate.py --help.")
    gen.add_argument("--json", required=True, metavar="exports.json")
    gen.add_argument("--groups", required=True, metavar="ALL|GROUP[,...]", help="the groups of the export table")
    gen.add_argument("--for", dest="modules", metavar="A.kwm[,...]", help="only what these module files import")
    gen.add_argument("--keys", required=True, metavar="exports.keys")
    gen.add_argument("--abi", required=True, metavar="exports.abi")
    gen.add_argument("--classes", required=True, metavar="classes.json")
    gen.add_argument("--arch", required=True, choices=("arm", "riscv", "host"))
    gen.add_argument("-o", dest="output", required=True, metavar="DIR")
    gen.add_argument("gates", nargs="*", metavar="FILE.gates")
    args = parser.parse_args()
    try:
        return cmd_gen(args)
    except Fail as x:
        print(f"kwgate: {x}", file=sys.stderr)
    except OSError as x:
        print(f"kwgate: {x.filename}: {x.strerror}", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
