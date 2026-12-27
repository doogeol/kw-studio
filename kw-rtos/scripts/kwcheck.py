#!/usr/bin/env python3
"""kwcheck: small checks of linker maps and sources.

  kwcheck.py discarded MAP [--sources LIST [--root DIR]...] [-o map.ok]
        fails when the linker threw away a section .kw_* or a symbol that a source of LIST marks KW_USED.  --root: this tree
        and those outside it; fails, too, when a driver of LIST below DIR/drivers leaves out its last storage check (DOORS)
  kwcheck.py inventory --baseline FILE.tsv [--renames FILE] [--removed FILE] FILE.c...
        fails when a CHECK() condition of the baseline is missing in the test sources
  kwcheck.py inventory --list FILE.c...           prints the inventory (file, line, function, condition)
  kwcheck.py sources ROOT [--rule NAME]...        source rules, see RULES and PLACES; removed-names: the names that
        ROOT/tests/removed-names.txt lists must not come back
  kwcheck.py chain ROOT --soc-variables A,B --board-variables C,D [--soc DIR]... [--board DIR]...
        mistakes in the files of a derived chip or board that would silently give it what its base has.  DIR: the
        directories of the chain, derivative first.  Prints "<name>=<file>" for every file that a source of the
        chains may include, <file> being the one that the include path finds
  kwcheck.py port ROOT --board NAME --tree DIR [--extra DIR]... [--app DIR] [--log FILE] [-o port-check.json] [--json] [--strict]
        compares a port with the porting contract, one line per item; DIR: the build tree with the image port_conf, whose
        build may have failed: FILE is its output then, and says what is missing.  scripts/kwport.py has the table and the rules
  kwcheck.py port-probe --config DIR --arch NAME -o DIR
        the sources of port_conf that use every item of the contract: probe.c, probe_asm.S and probe.map; --config: the
        directory of an object set

Exit status: 0 ok, 1 findings, 2 bad input.
"""
import argparse
import collections
import difflib
import fnmatch
import functools
import glob
import json
import os
import re
import sys

import kwport
from kwelf import remove_report, write_report

# Section names of arch/common/image.ld.in (kw/linker.h). .kw_noinit holds ordinary objects: ld may collect
# them like any other object. .kw_logstr holds the texts of log calls: those of a function that nobody calls go with it.
# arch/common/image.ld.in의 섹션 이름이다(kw/linker.h). .kw_noinit에는 일반 객체가 있어 ld가 다른 객체처럼 제거할 수 있다.
# .kw_logstr에는 로그 호출의 텍스트가 있다. 호출되지 않는 함수의 텍스트는 함수와 함께 제거된다.
COLLECTED = re.compile(r'\.kw_(noinit|logstr)(\..*)?$')
USED = re.compile(r'^(?:static\s+)?KW_USED\b((?:[^;{=(\[]*\(\s*\*)?[^;{=(\[]*)[;{=(\[]', re.M)      # (*name[]): a table of functions
    # (*name[])은 함수 테이블이다.
ATTRIBUTE = re.compile(r'__attribute__\s*\(\((?:[^()]|\([^()]*\))*\)\)')     # may stand between KW_USED and the name
    # KW_USED와 이름 사이에 올 수 있다.


class CheckError(Exception):
    pass


def read_text(path):
    with open(path, encoding='utf-8') as f:
        try:
            return f.read()
        except UnicodeDecodeError as e:
            raise CheckError(f'{path}: byte {e.start} is not UTF-8 text: is this the right file?') from None


def strip_comments(text):
    """C text whose comments are blanks; line numbers, strings and character literals stay."""
    def blank(m):
        return m.group() if m.group()[0] in '"\'' else re.sub(r'[^\n]', ' ', m.group())
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', blank, text, flags=re.S)


def blank_strings(text):
    """C text without comments: the contents of its string literals are blanks, every place stays."""
    return re.sub(r'"(?:\\.|[^"\\\n])*"', lambda m: '"' + ' ' * (len(m.group()) - 2) + '"', text)


def discarded(a):
    remove_report(a.output)
    with open(a.map, encoding='utf-8', errors='replace') as f:
        text = f.read()
    start, end = text.find('Discarded input sections'), text.find('Memory Configuration')
    if end < 0:
        raise CheckError(f'{a.map}: not a GNU ld map file: link the image with -Wl,-Map')
    used, listed = set(), list(filter(None, read_text(a.sources).split('\n'))) if a.sources else []
    for path in listed:
        marked = USED.findall(ATTRIBUTE.sub('', read_text(path)))
        used |= {words[-1] for words in (re.findall(r'\w+', m) for m in marked) if words}
    missing = drivers_without_check(listed, a.root)
    for line in missing:
        print(f'kwcheck: error: {line}', file=sys.stderr)
    findings, count = [], 0
    # " <section> <address> <size> <object>"; a long name stands alone and the rest follows on the next line
    # " <섹션> <주소> <크기> <오브젝트>" 형식이다. 긴 이름은 한 줄을 차지하고 나머지는 다음 줄에 온다.
    entries = re.findall(r'^ (\S+)\s+0x[0-9a-f]+\s+0x([0-9a-f]+)\s+(\S.*)$', text[start:end], re.M) if start >= 0 else []
    for section, size, where in entries:
        if not int(size, 16):
            continue
        count += 1
        name = section.rsplit('.', 1)[-1]
        if section.startswith('.kw_') and not COLLECTED.match(section):
            findings.append(f'section {section} of {where} was thrown away: nothing refers to it and image.ld.in does '
                            'not keep that name: correct the name or refer to the object')
        elif name in used:
            findings.append(f'{name} is marked KW_USED, but the linker threw it away ({where}): refer to it '
                            'or drop the mark')
    for line in findings:
        print(f'kwcheck: error: {a.map}: {line}', file=sys.stderr)
    if findings or missing:
        return 1
    if a.output:
        write_report(a.output, f'{a.map}: {count} sections discarded, none that must stay; '
                               f'KW_USED: {" ".join(sorted(used)) or "-"}\n')
    return 0


FUNCTION = re.compile(r'^(?:static\s+)?(?:const\s+)?[A-Za-z_][\w\s\*]*?\b(\w+)\s*\([^;]*$')


# "if (0)" or "while (0 && ...)": the statement behind it is compiled but never runs
# "if (0)" 또는 "while (0 && ...)" 뒤의 문장은 컴파일되지만 실행되지 않는다.
NEVER = re.compile(r'\b(?:if|while)\s*\(\s*(?:0|false)\s*(?:&&[^;{}]*?)?\)\s*')


def active(text):
    """The text with blanks for what "#if 0" (or the #else of "#if 1") and "if (0)" switch off. Every other condition
    counts as true: it depends on the variant of the test."""
    out, levels = [], []                        # per open #if: [this branch is hidden, the next #else or #elif is hidden]
                                                # 열린 #if마다 [현재 분기 숨김 여부, 다음 #else 또는 #elif 숨김 여부]를 둔다.
    for line in text.split('\n'):
        m = re.match(r'\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b\s*(.*)', line)
        word, condition = m.groups() if m else ('', '')
        never, always = re.fullmatch(r'\(?\s*0\s*\)?', condition.strip()), re.fullmatch(r'\(?\s*1\s*\)?', condition.strip())
        if word in ('if', 'ifdef', 'ifndef'):
            levels.append([word == 'if' and bool(never), word == 'if' and bool(always)])
        elif word in ('elif', 'else') and levels:
            levels[-1] = [levels[-1][1] or (word == 'elif' and bool(never)), levels[-1][1] or (word == 'elif' and bool(always))]
        elif word == 'endif' and levels:
            levels.pop()
        out.append('' if any(hidden for hidden, _ in levels) else line)
    text = '\n'.join(out)
    plain = blank_strings(text)
    for m in NEVER.finditer(plain):
        start = plain.rfind('\n', 0, m.start()) + 1
        while plain.endswith('\\\n', 0, start):
            start = plain.rfind('\n', 0, start - 1) + 1
        if re.match(r'\s*#', plain[start:]):     # do { ... } while (0) of a macro: what follows is not its statement
                                                 # 매크로의 do { ... } while (0) 다음에 오는 문장은 이 루프에 속하지 않는다.
            continue
        end, depth = m.end(), 0
        while end < len(plain):                 # to the end of the statement or of the block
                                                # 문장 또는 블록의 끝까지
            depth += (plain[end] == '{') - (plain[end] == '}')
            end += 1
            if depth <= 0 and plain[end - 1] in ';}':
                break
        text = text[:m.end()] + re.sub(r'[^\n]', ' ', text[m.end():end]) + text[end:]
    return text


def check_sites(path):
    """(file, line, enclosing function, condition) of every CHECK() that is compiled and can run; white space runs
    become one blank."""
    text = active(strip_comments(read_text(path)))
    lines, function, function_at = text.split('\n'), '', []
    for line in lines:
        if line and not line[0].isspace() and line[0] not in '#/}{':
            m = FUNCTION.match(line)
            if m and m.group(1) not in ('if', 'while', 'for', 'switch'):
                function = m.group(1)
        function_at.append(function)
    for m in re.finditer(r'\bCHECK\(', blank_strings(text)):
        number = text.count('\n', 0, m.start())
        if re.match(r'\s*#\s*define\b', lines[number]):
            continue
        i, depth = m.end(), 1
        try:
            while depth:
                c = text[i]
                if c in '"\'':                              # skip a string or character literal
                                                            # 문자열 또는 문자 리터럴을 건너뛴다.
                    i += 1
                    while text[i] != c:
                        i += 2 if text[i] == '\\' else 1
                depth += (c == '(') - (c == ')')
                i += 1
        except IndexError:
            raise CheckError(f'{path}:{number + 1}: the parenthesis of this CHECK( is never closed: close it') from None
        yield os.path.basename(path), number + 1, function_at[number], re.sub(r'\s+', ' ', text[m.end():i - 1]).strip()


def read_table(path, columns):
    """(line number, columns) of a file with tab-separated columns; empty lines and # comments are skipped."""
    rows = []
    for number, line in enumerate(read_text(path).split('\n') if path else (), 1):
        if not line.strip() or line.startswith('#'):
            continue
        row = line.split('\t')
        if len(row) != len(columns) or not all(cell.strip() for cell in (row[0], row[-1])):
            raise CheckError(f'{path}:{number}: expected {len(columns)} columns separated by tabs ({", ".join(columns)}): "{line}"')
        rows.append((number, row))
    return rows


INVENTORY = ('file', 'line', 'function', 'condition')


def inventory(a):
    sites = [s for path in a.files for s in check_sites(path)]
    if a.list:
        print('\t'.join(INVENTORY))
        for site in sites:
            print('%s\t%d\t%s\t%s' % site)
        return 0
    rows = read_table(a.baseline, INVENTORY)
    if not rows or rows[0][1] != list(INVENTORY):
        raise CheckError(f'{a.baseline}:1: no header line "{" ".join(INVENTORY)}": make the file with kwcheck.py inventory --list')
    renames, where = read_table(a.renames, ('old identifier', 'new identifier')), {}
    want = collections.Counter()
    for _, (file, line, function, condition) in rows[1:]:
        for _, (old, new) in renames:
            condition = re.sub(rf'\b{re.escape(old)}\b', new, condition)
        want[condition] += 1
        where.setdefault(condition, f'{file}:{line} ({function})')
    baseline = sum(want.values())
    bad = 0
    for number, (condition, _reason) in read_table(a.removed, ('condition', 'reason')):
        if want[condition] <= 0:
            print(f'kwcheck: error: {a.removed}:{number}: not in the baseline: {condition}: remove the line', file=sys.stderr)
            bad += 1
        want[condition] -= 1
    have = collections.Counter(s[3] for s in sites)
    missing = want - have
    for condition, n in sorted(missing.items()):
        print(f'kwcheck: error: lost check, {n} x: CHECK({condition}), baseline {where[condition]}: '
              f'restore it, or give the reason in the list of removed checks', file=sys.stderr)
    print(f'kwcheck: inventory: {baseline} baseline checks, {len(sites)} now, {sum(missing.values())} missing')
    return 1 if missing or bad else 0


TOPS = ('arch', 'boards', 'cmake', 'drivers', 'include', 'kernel', 'lib', 'samples', 'soc', 'subsys', 'tests')
# name: (files, exceptions, forbidden text, message)
RULES = {
    'atomic-builtin': (r'\.(c|h)$', r'^(arch/|tests/|include/kw/kw_atomic\.h$)', r'__atomic_\w+|__sync_\w+|\b_Atomic\b|<stdatomic\.h>',
                       'compiler atomics belong to kw/kw_atomic.h and arch/'),
    'module-flag': (r'\.(c|h|S|cmake)$', r'^$', r'#\s*if(def|ndef)\s+KW_MODULE\b|defined\s*\(?\s*KW_MODULE\b',
                    'a module build is recognised by KW_MODULE_BUILD (KW_MODULE() is a macro of kw/kw_module.h)'),
    'option-form': (r'\.(c|h|S|inc|in)$', r'^include/kw/kw_config\.h$', r'#\s*if(def|ndef)\s+KW_CFG_|defined\s*\(?\s*KW_CFG_',
                    'options are always defined: write #if KW_CFG_X, so that -Wundef finds a misspelt name'),
    'option-place': (r'\.(c|h|S|inc|in)$', r'^include/kw/kw_config\.h$', r'^\s*#\s*define\s+KW_CFG_\w+',
                     'options are declared in include/kw/kw_config.h only'),
    'chip-name': (r'^(kernel|drivers|subsys|lib|include/kw)/.*(\.(c|h|S|inc|cmake)|CMakeLists\.txt)$', r'^$',
                  r'\bKW_(SOC|BOARD)(_(?!HAS_)\w+)?\b|@NAMES@',
                  'shared code does not know chips or boards: ask for a devicetree property, driver match data or KW_SOC_HAS_*'),
    'native-first': (r'^samples/.*\.(c|h)$', r'^$',
                     r'#\s*include\s*[<"](?:(?:assert|dirent|errno|fcntl|pthread|sched|semaphore|stdio|time|unistd)\.h|sys/)',
                     'the firmware has no such functions: a sample shows its own calls (kw/app.h, kw/fmt.h)'),
    'soc-include': (r'\.(c|h|S|inc)$', r'^$', r'#\s*include\s*"kw_soc\w*\.',
                    'write #include <kw_soc.h>: a quoted include finds the file beside the source before the one of the derived SoC'),
}


# The rule removed-names looks at scripts and documents, too, but not at the lists that have to name what is gone.
# removed-names 규칙은 스크립트와 문서도 살펴보지만 없어진 이름을 적어야 하는 목록은 제외한다.
REMOVED = 'removed-names'
REMOVED_LIST = 'tests/removed-names.txt'
REMOVED_TOPS = (*TOPS, 'doc', 'dts', 'scripts')
REMOVED_NOT = re.compile(r'^tests/(removed-names\.txt|check-inventory\.\w+)$|(^|/)__pycache__/')


EXPORT_LINE = re.compile(r'\bKW_EXPORT(\w*)\s*\(([^;]*)\)\s*;')


def conditions(lines):
    """Per line the texts of the #if branches around it, outermost first."""
    levels, out = [], []
    for line in lines:
        m = re.match(r'\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b\s*(.*?)\s*$', line)
        word, text = m.groups() if m else ('', '')
        if word in ('if', 'ifdef', 'ifndef'):
            levels.append([f'{word} {text}'])
        elif word in ('elif', 'else') and levels:
            levels[-1] = [f'not {levels[-1][-1]}', f'{word} {text}']
        elif word == 'endif' and levels:
            levels.pop()
        out.append([c for level in levels for c in level])
    return out


def export_place(path, text):
    """(line, message) for every export line that does not stand where a reader looks for it."""
    if path == 'include/kw/kw_export.h' or 'KW_EXPORT' not in text:
        return
    text = blank_strings(strip_comments(text))
    around = conditions(text.split('\n'))
    text = re.sub(r'(?m)^[ \t]*#(?:.*\\\n)*.*$', lambda m: re.sub(r'[^\n]', ' ', m.group()), text)

    def number(at):
        return text.count('\n', 0, at) + 1

    if not path.endswith('.c'):
        for m in EXPORT_LINE.finditer(text):
            yield number(m.start()), 'an export line stands in a C source, behind its function; those of assembly in a C file of its component'
        return
    items, start, depth = [], 0, 0              # what stands at file scope: (kind, names, offset)
                                                # 파일 범위의 항목은 (종류, 이름들, 오프셋)이다.
    for m in re.finditer(r'[{};()]', text):
        c, body = m.group(), text[start:m.end()]
        depth += (c in '({') - (c in ')}')
        if c == '}' and text[m.start() - 1:m.start()] == '\n':
            depth = 0                           # the end of a function, whatever the branches of an #if in it did to the count
                                                # 내부 #if 분기 때문에 개수가 어떻게 바뀌든 함수의 끝이다.
        head = ATTRIBUTE.sub('', body.split('{')[0])
        function = c == '}' and '(' in head and '=' not in head
        if depth or not (c == ';' or function):
            continue
        line = EXPORT_LINE.search(body)
        inside = 'KW_EXPORT' in body[:line.start()] if line else 'KW_EXPORT' in body
        at = start + len(body) - len(body.lstrip())
        if inside or function and line:
            yield number(start + body.index('KW_EXPORT')), 'an export line inside a function or a declaration: write it at file scope'
        elif line:
            words = [w.strip() for w in line[2].split(',')]
            if line[1] not in ('_HEADER', '_RULE'):
                items.append(('thin' if line[1] == '_THIN' else 'line', {words[2 if line[1] in ('_AS', '_ATTR') and len(words) > 2 else -1]},
                              start + line.start()))
        elif function or '=' in head or not re.search(r'\(|\b(extern|typedef)\b', head):
            items.append(('code', set(re.findall(r'\w+', head.split('=')[0])), at))
        else:
            items.append(('other', set(), at))
        start = m.end()
    last = max((i for i, item in enumerate(items) if item[0] in ('code', 'other')), default=-1)
    for i, (kind, names, at) in enumerate(items):
        if kind not in ('line', 'thin'):
            continue
        name = ''.join(names)
        code = next((item for item in reversed(items[:i]) if item[0] in ('code', 'other')), ('', set(), 0))
        if i < last and name not in code[1]:
            yield number(at), f'the export line of {name} stands neither directly behind {name} nor in the block at the end of the file'
        places = [around[number(where) - 1] for k, n, where in items if k == 'code' and name in n]
        here = around[number(at) - 1]
        # KW_EXPORT_THIN makes the function itself, out of a body in a header: a body in this file belongs to other sets
        # KW_EXPORT_THIN은 헤더 본문으로 직접 함수를 만든다. 이 파일에 있는 본문은 다른 집합용이다.
        if kind != 'thin' and len(places) == 1 and not set(places[0]) <= set(here):
            yield number(at), f'{name} is compiled only with "{places[0][-1]}", its export line without: write it inside the same #if'


# Storage code (include/kw/guard.h): the sources whose range checks have to be those of kw/span.h ...
# 저장 장치 코드(include/kw/guard.h) 중 kw/span.h의 범위 검사를 써야 하는 소스와
STORAGE = re.compile(r'^(drivers/(flash|block|mmc)/.*|subsys/(emmc|storage)/.*|subsys/fs/kw_fs\.c|subsys/boot/kw_update\.c|lib/guard/.*)$')
NAME = r'[A-Za-z_][\w.]*(?:->[\w.]+)*'
SUM_COMPARED = re.compile(rf'{NAME}\s\+\s{NAME}\)?\s(?:<=?|>=?)\s')
SIZE_COMPARED = re.compile(r'(?:<=|(?<![->])>(?![>=]))\s*\(?\s*(?:\w+(?:->|\.))+(?:size|sec_count|boot_blocks|block_count|count|total|v)\b')
# ... and the functions through which every address leaves for a device: file: {function: (who may call it, what it calls itself)}.
# 장치로 가는 모든 주소가 거치는 함수다. 파일별로 {함수: (호출할 수 있는 곳, 자체 호출 대상)}을 둔다.
ISSUE = {
    'drivers/flash/spi_nor.c': {'kw_spi_mem_owner': ('nor_raw', ''), 'nor_raw': ('nor_io nor_addr_io nor_begin', 'kw_spi_mem_owner'),
                                'nor_addr_io': (None, 'nor_issue'), 'nor_begin': (None, 'nor_issue'), 'nor_issue': (None, 'nor_judge'),
                                'nor_breathe': (None, 'nor_ask')},
    'drivers/flash/spinor_cb.c': {'nor_addr_io': (None, 'nor_issue'), 'nor_issue': ('nor_addr_io', 'kw_guard_trip')},
    'drivers/block/ramdisk.c': {'ram_op': (None, 'ram_at'), 'ram_at': ('ram_op', 'kw_guard_trip')},
    'drivers/block/ramdev.c': {'ramdev_read': (None, 'ramdev_issue'), 'ramdev_write': (None, 'ramdev_issue kw_guard_write')},
    'subsys/emmc/kw_emmc.c': {'emmc_attempt': (None, 'kw_emmc_issue'), 'kw_emmc_issue': (None, 'kw_emmc_guard'),
                                'kw_emmc_transfer': (None, 'kw_emmc_may'),
                                'kw_emmc_attach': (None, 'kw_mmc_life'), 'kw_emmc_detach': (None, 'kw_mmc_life'),
                                'kw_mmc_owner_request': ('kw_emmc_cmd emmc_wake emmc_long_cmd kw_emmc_read_ext_csd emmc_attempt', '')},
    'drivers/mmc/mmc_core.c': {'kw_mmc_owner_request': (None, 'mmc_enter mmc_judge mmc_open mmc_close'),
                                 'kw_mmc_owner_set_ios': (None, 'mmc_enter mmc_open mmc_close'),
                                 'kw_mmc_owner_hw_reset': (None, 'mmc_enter mmc_open mmc_close'), 'mmc_open': (
                                     'kw_mmc_owner_request kw_mmc_owner_set_ios kw_mmc_owner_hw_reset', ''),
                                 'mmc_judge': ('kw_mmc_owner_request', 'mmc_arg_ok kw_seal_ok kw_span_ok kw_guard_latched kw_guard_write'),
                                 'kw_mmc_pass': (None, 'mmc_pass_open kw_guard_trip'),
                                 'kw_mmc_life': (None, 'mmc_row kw_dev_state kw_guard_trip')},
    'subsys/emmc/kw_emmc_erase.c': {'emmc_erase_piece': (None, 'kw_emmc_issue'), 'kw_emmc_erase': (None, 'kw_emmc_may')},
    'subsys/emmc/kw_emmc_storage.c': {'kw_emmc_begin': (None, 'kw_emmc_may kw_guard_latched'),
                                        'kw_emmc_may': (None, 'kw_guard_write kw_guard_latched')},
    'subsys/storage/kw_storage.c': {'kw_part_read': (None, 'inside'), 'kw_part_write': (None, 'inside'), 'kw_part_erase': (None, 'inside'),
                                    'inside': (None, 'attached part_issue'), 'pb_piece': (None, 'pb_issue')},
    'subsys/boot/kw_update.c': {'kw_part_read': ('slot_read', ''), 'kw_part_write': ('slot_write', ''), 'kw_part_erase': ('slot_erase', ''),
                                'kw_guard_open': ('guard_open', '')},
}
BODY = re.compile(r'^(?=[A-Za-z_])[^\n;{}=]*?\b(\w+)\s*\([^;{}]*\)\s*\{([^\n]*\}[ \t]*$|.*?^\})', re.M | re.S)
# Who may open an area that is closed for writing. A board that has such a command names its file here.
# 쓰기 차단 영역을 열 수 있는 곳이다. 이런 명령이 있는 보드는 여기에 파일을 적는다.
OPENERS = re.compile(r'^(lib/guard/|include/kw/guard\.h$|subsys/boot/kw_update\.c$|tests/)')
UNGUARDED = re.compile(r'^(include/kw/guard\.h$|arch/sim/|tests/)')


def functions(text):
    """[(name, offset, body)] of the functions at file scope; one that exists in two forms (#if) stands there twice."""
    return [(m[1], m.start(1), m[2]) for m in BODY.finditer(text)]


def storage_guard(path, text):
    """The rules of kw/guard.h that the compiler cannot see."""
    opens, storage, wanted = 'kw_guard_open' in text or 'KW_GUARD_MUT' in text, STORAGE.match(path), ISSUE.get(path)
    if not (opens or storage):
        return
    text = ATTRIBUTE.sub(lambda m: ' ' * len(m.group()), blank_strings(strip_comments(text)))

    def number(at):
        return text.count('\n', 0, at) + 1

    if not OPENERS.match(path):
        for m in re.finditer(r'\bkw_guard_open\s*\(', text):
            yield number(m.start()), 'an area that is closed for writing is opened by the updater and by nobody else in this tree (kw/guard.h)'
    if not UNGUARDED.match(path):
        for m in re.finditer(r'\bKW_GUARD_MUT\b', text):
            yield number(m.start()), 'KW_GUARD_MUT takes a storage guard out: tests only'
    if not storage:
        return
    if path != 'lib/guard/kw_guard.c':          # there it is a range of memory behind kw_span_mem()
                                                # 여기서는 kw_span_mem() 검사를 거친 메모리 범위다.
        for rule, message in ((SUM_COMPARED, 'a sum that is compared can wrap around: kw_span_ok() of kw/span.h'),
                              (SIZE_COMPARED, 'the end of a range is compared with a size by hand: kw_span_ok() of kw/span.h')):
            for m in rule.finditer(text):
                yield number(m.start()), message
    if wanted is None:
        return
    found = functions(text)
    for name, (callers, calls) in wanted.items():
        forms = [(at, body) for n, at, body in found if n == name]
        for callee in calls.split():
            if not any(re.search(rf'\b{callee}\s*\(', body) for _, body in forms):
                yield number(forms[0][0]) if forms else 1, f'{name}() has to call {callee}(): the check in front of the device'
        for caller, at, body in found:
            if callers is not None and caller not in callers.split() and re.search(rf'\b{name}\s*\(', body):
                yield number(at), f'{caller}() calls {name}() past the check in front of the device; only {callers} may'


# The chip select of a flash (drivers/spi/spi_owner.h): who may name the door of its driver and the pass, and who may look past the
# class core of spi. Tests may do all of it.
# 플래시의 칩 선택(drivers/spi/spi_owner.h)과 관련해 드라이버 진입점과 접근 허가를 참조할 수 있는 곳, spi 클래스 코어 안쪽을 볼 수
# 있는 곳을 정한다. 테스트는 모두 허용한다.
SPI_CORE, SPI_DOOR, SPI_HEADER = 'drivers/spi/spi_core.c', 'drivers/spi/spi_owner.h', 'include/kw/drivers/spi.h'
SPI_DRIVER = re.compile(r'\bstruct\s+kw_driver\s+\w+\s*=\s*\{([^}]*)\}')
SPI_TABLE = re.compile(r'\bstruct\s+kw_spi_ops\s+\w+\s*(?:\[[^\]]*\]\s*)?=\s*\{(.*?)\}\s*;', re.S)


def class_sources(root, kind, wanted=lambda binding: True):
    """The sources of the drivers of a class, by their bindings: those that are wanted."""
    out = set()
    for path in sorted(glob.glob(os.path.join(root, 'dts', 'bindings', kind, '*.json'))):
        try:
            b = json.loads(read_text(path))
        except ValueError as e:
            raise CheckError(f'{path}: not valid JSON: {e}') from None
        if isinstance(b, dict) and wanted(b):
            out |= {os.path.normpath(os.path.join('drivers', s)).replace(os.sep, '/') for s in b.get('sources', [])}
    return out


def flash_sources(root):
    """The sources of the drivers of flash chips on an SPI bus."""
    return class_sources(root, 'flash', lambda b: b.get('on-bus') == 'spi')


def spi_flash_cs(path, text, doors=frozenset()):
    """The bus API refuses the chip select of a flash; what the compiler cannot see of that."""
    if path.startswith('tests/') or 'spi' not in text:
        return
    text = ATTRIBUTE.sub(lambda m: ' ' * len(m.group()), strip_comments(text))

    def number(at):
        return text.count('\n', 0, at) + 1

    if path not in {SPI_CORE, SPI_DOOR, *doors}:
        for m in re.finditer(r'\bkw_spi_(?:mem_owner|flash_life)\b' + ('' if path in {DMA_CORE, DMA_DOOR} else r'|\bkw_spi_is_mine\b|\bspi_owner\.h\b'), text):
            yield number(m.start()), f'{m[0]} is the door of the drivers of flash chips: everybody else calls kw/drivers/flash.h'
    if path not in {SPI_CORE, SPI_HEADER}:
        for m in re.finditer(r'\bkw_spi_(pass|issue|held|not_held|life)\b', text):
            yield number(m.start()), f'{m[0]}() is a part of KW_SPI_{ {"pass": "ISSUE", "not_held": "HELD"}.get(m[1], m[1].upper()) }()'
        # A driver of a controller defines a table; whoever takes one, or a pointer to one, wants to call it.
        # 컨트롤러 드라이버는 테이블을 정의한다. 테이블이나 그 포인터를 받는 쪽은 호출하려는 것이다.
        use = r'\bKW_API\s*\([^;]*?\bstruct\s+kw_spi_ops\s*\)|\bstruct\s+kw_spi_ops\s*(?:const\s*)?\*' if path.startswith('drivers/') else r'\bstruct\s+kw_spi_ops\b'
        for m in re.finditer(use, text):
            yield number(m.start()), 'only the class core calls the operations of an SPI controller: it checks the chip select first and holds the lock'
    if path in doors:
        for m in re.finditer(r'\bkw_spi_(?!mem_owner\b)(mem|transfer|write_then_read)\w*\s*\(', text):
            yield number(m.start()), f'{m[0].rstrip("( ")}() refuses the chip select of a flash: its driver calls kw_spi_mem_owner()'
        for name, at in life_without(text, 'kw_spi_flash_life'):
            yield number(at), (f'{name}() has to ask kw_spi_flash_life() before anything else: a call by dev->drv would reset a chip that is '
                               'erasing')
    if not path.startswith('drivers/'):
        return
    bodies = {}
    for name, at, body in functions(text):
        bodies.setdefault(name, (at, body))
    writers, before = set(), None                   # functions that write a register, directly or not
                                                    # 직간접적으로 레지스터에 쓰는 함수
    while before != len(writers):
        before = len(writers)
        writers |= {name for name, (_, body) in bodies.items()
                    if re.search(r'\bkw_reg_\w*(write|modify|set|clear)\w*\s*\(', body) or
                    any(re.search(rf'\b{w}\s*\(', body) for w in writers)}
    operations = set()
    for m in SPI_TABLE.finditer(text):
        names = re.findall(r'\.\w+\s*=\s*(\w+)', m[1])
        operations |= set(names)
        if not names:
            yield number(m.start()), 'name the operations in the table (.transfer = ...): this check has to find them'
    life = {f for m in SPI_DRIVER.finditer(text) for f in re.findall(r'\.(?:probe|resume|suspend)\s*=\s*(\w+)', m[1])} if operations else set()
    for name in sorted(life & set(bodies)):
        at, body = bodies[name]
        first = re.search('|'.join((r'\bkw_(?:reg|clk|spi_bus|spi_dma)_\w+\s*\(', *(rf'\b{f}\s*\(' for f in sorted((writers | life) - {name})))), body)
        check = re.search(r'\bKW_SPI_LIFE\s*\(', body)
        if check is None or first and first.start() < check.start():
            yield number(at), f'{name}() has to ask KW_SPI_LIFE() before anything else: a call by dev->drv would reset the bus under a command of the flash'
    setups = {name for name in writers if name.endswith('_setup')} if operations else set()
    for name in sorted((operations | setups) & writers):
        at, body = bodies[name]
        def calls(names):
            return [m.start() for w in (r'kw_reg_\w*(?:write|modify|set|clear)\w*', *sorted(names)) for m in re.finditer(rf'\b{w}\s*\(', body)]
        held, writes = body.find('KW_SPI_HELD('), calls(writers - setups)
        if name in operations and not 0 <= held < min(calls(writers)):
            yield number(at), f'{name}() has to ask KW_SPI_HELD() before the set-up and its first register write: only the lock keeps a command for a flash whole'
        check = body.find('KW_SPI_ISSUE(')
        if writes and not 0 <= check < min(writes) or not writes and check < 0 and name in operations:
            yield number(at), (f'{name}() has to ask KW_SPI_ISSUE() before its first register write'
                               + ('' if name in setups else ' behind the set-up') + ': the last check of the chip select of a flash')


# A DMA channel reaches registers past every other check (kw/drivers/dma.h): who may look past the class core of dma, who may use the
# door of the SPI controllers (drivers/dma/dma_owner.h), and what a driver of a DMA controller asks first. Tests may do all of it.
# DMA 채널은 다른 모든 검사를 거치지 않고 레지스터에 접근할 수 있다(kw/drivers/dma.h). dma 클래스 코어 안쪽을 볼 수 있는 곳, SPI
# 컨트롤러 진입점(drivers/dma/dma_owner.h)을 쓸 수 있는 곳과 DMA 컨트롤러 드라이버가 먼저 확인할 항목을 정한다. 테스트는 모두
# 허용한다.
DMA_CORE, DMA_DOOR, DMA_HEADER, DMA_USER = 'drivers/dma/dma_core.c', 'drivers/dma/dma_owner.h', 'include/kw/drivers/dma.h', 'drivers/spi/spi_dma.c'
DMA_TABLE = re.compile(r'\bstruct\s+kw_dma_ops\s+\w+\s*(?:\[[^\]]*\]\s*)?=\s*\{(.*?)\}\s*;', re.S)
CALL = re.compile(r'\b(?!(?:if|for|while|switch|return|sizeof)\b)([A-Za-z_]\w*)\s*\(')
LIFE = r'\.(?:probe|resume|suspend|remove)\s*=\s*&?\s*(\w+)'


def life_without(text, question):
    """[(function, offset)] of the life cycle functions of the drivers in a source that do something, or call something, before they ask
    `question`. One that only passes on to another of them is right."""
    life = {f for m in SPI_DRIVER.finditer(text) for f in re.findall(LIFE, m[1])}
    out = []
    for name, at, body in functions(text):
        first = CALL.search(body)
        if name in life and (first is None or first[1] not in {question, *life} - {name} or writes_memory(body[:first.start()])):
            out.append((name, at))
    return out


def writes_memory(text):
    """1 if the text of some statements stores through a pointer or into an array."""
    return re.search(r'(?:->\s*\w+|\]|^\s*\*\s*\w+)\s*(?:[-+*/%&|^]|<<|>>)?=(?!=)', text, re.M) is not None


def dma_direct(path, text):
    """No transfer reaches a register block that is closed to DMA; what the compiler cannot see of that."""
    if path.startswith('tests/') or 'dma' not in text and 'drv' not in text:
        return
    text = ATTRIBUTE.sub(lambda m: ' ' * len(m.group()), strip_comments(text))

    def number(at):
        return text.count('\n', 0, at) + 1

    if not path.startswith('drivers/core/'):
        for m in re.finditer(r'(?:->|\.)\s*drv\s*->\s*(probe|resume|suspend|remove)\b|\bkw_drv_\w+\s*\.\s*(probe|resume|suspend|remove)\b', text):
            yield number(m.start()), f'only the driver core calls {m[1] or m[2]}() of a driver: the device may be in use (kw_pm_suspend(), kw_pm_resume())'
    if path not in {DMA_CORE, DMA_DOOR, DMA_USER}:
        for m in re.finditer(r'\bkw_dma_start_owner\b|\bdma_owner\.h\b', text):
            yield number(m.start()), f'{m[0]} is the door of the SPI controllers with a flash, for {DMA_USER} alone: everybody else calls kw_dma_start()'
    if path not in {DMA_CORE, DMA_HEADER}:
        for m in re.finditer(r'\bkw_dma_(?:issue|reissue|issue_cold|no_slot|life|pass_open|near)\b|\bKW_DMA_(?:F|PASS)_OWNER\b', text):
            yield number(m.start()), f'{m[0]} belongs to KW_DMA_ISSUE(), KW_DMA_REISSUE(), KW_DMA_SLOT() and KW_DMA_LIFE() of kw/drivers/dma.h'
        # A driver defines a table; whoever takes one, or a pointer to one, wants to call it.
        # 드라이버는 테이블을 정의한다. 테이블이나 그 포인터를 받는 쪽은 호출하려는 것이다.
        use = (r'\bKW_API\s*\([^;]*?\bstruct\s+kw_dma_ops\s*\)|\bstruct\s+kw_dma_ops\s*(?:const\s*)?\*' if path.startswith('drivers/')
               else r'\bstruct\s+kw_dma_ops\b')
        for m in re.finditer(use, text):
            yield number(m.start()), 'only the class core calls the operations of a DMA controller: it judges the addresses first (kw_dma_start())'
    starts, ends, tables = set(), set(), list(DMA_TABLE.finditer(text)) if path.startswith('drivers/') else []
    for m in tables:
        names = re.findall(r'\.start\s*=\s*&?\s*(\w+)', m[1])
        starts |= set(names)
        ends |= set(re.findall(r'\.(?:stop|left)\s*=\s*&?\s*(\w+)', m[1]))
        if not names:
            yield number(m.start()), 'name the operations in the table (.start = ...): this check has to find them'
    for name, at, body in functions(text):
        first = CALL.search(body)
        if name in starts and (first is None or first[1] != 'KW_DMA_ISSUE' or ';' in body[:first.start()]):
            yield number(at), f'{name}() has to ask KW_DMA_ISSUE() in its first statement: the last check of who starts a transfer, and where to'
        if name in ends and (first is None or first[1] != 'KW_DMA_SLOT' or ';' in body[:first.start()]):
            yield number(at), f'{name}() has to ask KW_DMA_SLOT() in its first statement: the registers of a channel that is not there are those of another device'
    for name, at in life_without(text, 'KW_DMA_LIFE') if tables else ():
        yield number(at), f'{name}() has to ask KW_DMA_LIFE() before anything else: a call by dev->drv would stop the channels that a flash uses'


# The commands of an eMMC (drivers/mmc/mmc_owner.h): who may name the door of the subsystem and what belongs to it, which operations of a
# host have to ask for the pass, and which functions of its life cycle whether the driver core calls. Tests may do all of it.
# eMMC 명령(drivers/mmc/mmc_owner.h)에 대해 하위 시스템의 진입점과 관련 항목을 참조할 수 있는 곳, 접근 허가를 확인해야 하는 호스트
# 연산, 드라이버 코어가 호출했는지 확인해야 하는 수명 주기 함수를 정한다. 테스트는 모두 허용한다.
MMC_CORE, MMC_DOOR = 'drivers/mmc/mmc_core.c', 'drivers/mmc/mmc_owner.h'
MMC_STACK = re.compile(r'^(drivers/mmc|subsys/emmc)/')
MMC_NAMES = re.compile(r'\bkw_mmc_(?:owner_\w+|pass|life|host_(?:init|lock|unlock|stuck)|door_\w+|test_host)\b|\bkw_emmc_(?:attach|detach)\b|'
                       r'\bmmc_owner\.h\b|\bkw_emmc_priv\.h\b')
MMC_TABLE = re.compile(r'\bstruct\s+kw_mmc_ops\s+\w+\s*=\s*\{([^}]*)\}')
MMC_DRIVER = re.compile(r'\bstruct\s+kw_driver\s+\w+\s*=\s*\{([^}]*)\}')


def emmc_commands(path, text, hosts=frozenset()):
    """Nobody but subsys/emmc sends a command to an eMMC; what the compiler cannot see of that."""
    if path.startswith('tests/') or 'mmc' not in text:
        return
    text = ATTRIBUTE.sub(lambda m: ' ' * len(m.group()), strip_comments(text))

    def number(at):
        return text.count('\n', 0, at) + 1

    if not MMC_STACK.match(path) and path not in hosts:
        for m in MMC_NAMES.finditer(text):
            yield number(m.start()), f'{m[0]} belongs to the eMMC subsystem and its host drivers: everybody else calls kw/emmc.h'
    if path not in {MMC_CORE, MMC_DOOR}:
        for m in re.finditer(r'\bKW_API\s*\([^;]*?\bstruct\s+kw_mmc_ops\s*\)', text):
            yield number(m.start()), 'only the door in drivers/mmc/mmc_core.c calls the operations of an eMMC host: it judges the command first'
    bodies = {}
    for name, at, body in functions(text):
        bodies.setdefault(name, (at, body))
    register = r'\b(?:kw_reg_\w+|KW_REG_\w+)\s*\('
    users, before = set(), None                     # functions that touch a register, directly or not
                                                    # 직간접적으로 레지스터에 접근하는 함수
    while before != len(users):
        before = len(users)
        users |= {name for name, (_, body) in bodies.items()
                  if re.search(register, body) or any(re.search(rf'\b{u}\s*\(', body) for u in users)}
    asked = {f for m in MMC_TABLE.finditer(text) for f in re.findall(r'\.(?:request|set_ios|hw_reset)\s*=\s*(\w+)', m[1])}
    for name in sorted(asked & set(bodies)):
        at, body = bodies[name]
        first = [m.start() for w in (register, *(rf'\b{u}\s*\(' for u in sorted(users - {name}))) for m in re.finditer(w, body)]
        check = re.search(r'\bkw_mmc_pass\s*\(', body)
        if check is None or first and min(first) < check.start():
            yield number(at), f'{name}() has to ask kw_mmc_pass() before it touches a register: the last check of who sends a command to the eMMC'
    started = {f for m in MMC_DRIVER.finditer(text) for f in re.findall(r'\.(?:probe|resume)\s*=\s*(\w+)', m[1])} if asked else set()
    for name in sorted(started & set(bodies)):
        at, body = bodies[name]
        work = '|'.join((register, r'\bkw_mmc_host_init\s*\(', r'\bkw_emmc_attach\s*\(', r'\bkw_clk_\w+\s*\(',
                         *(rf'\b{u}\s*\(' for u in sorted(users - {name}))))
        first, check = re.search(work, body), re.search(r'\bkw_mmc_life\s*\(', body)
        if check is None or first and first.start() < check.start():
            yield number(at), f'{name}() has to ask kw_mmc_life() before anything else: a call by dev->drv would start a device that is in use anew'


# Rules that need more than one line: {name: function(path, text) -> [(line, message)]}
# 여러 줄을 봐야 하는 규칙은 {이름: function(path, text) -> [(줄 번호, 메시지)]} 형식이다.
PLACES = {'export-place': export_place, 'storage-guard': storage_guard, 'spi-flash-cs': spi_flash_cs, 'emmc-commands': emmc_commands,
          'dma-direct': dma_direct}


# The rules about the last check in front of a storage device. They hold for the drivers of an image wherever they come from.
# 저장 장치 직전의 마지막 검사에 관한 규칙이다. 출처와 관계없이 이미지 안의 드라이버에 적용한다.
DOORS = ('spi-flash-cs', 'emmc-commands', 'dma-direct')


def drivers_without_check(listed, roots):
    """Findings of DOORS in those sources of an image that lie in the directory drivers/ of one of the trees."""
    roots = sorted({os.path.realpath(r) for r in roots}, key=len, reverse=True)       # a tree inside another one comes first
        # 다른 트리 안에 있는 트리를 먼저 본다.
    doors, hosts = set(), set()
    for root in roots:                          # the binding and the driver may be in different trees
                                                # 바인딩과 드라이버는 서로 다른 트리에 있을 수 있다.
        doors |= flash_sources(root)
        hosts |= class_sources(root, 'mmc')
    known = {'spi-flash-cs': {'doors': doors}, 'emmc-commands': {'hosts': hosts}}
    findings = []
    for source in listed:
        full = os.path.realpath(source)
        root = next((r for r in roots if full.startswith(os.path.join(r, ''))), None)
        path = os.path.relpath(full, root).replace(os.sep, '/') if root else ''
        if not path.startswith('drivers/'):
            continue
        with open(full, encoding='utf-8', errors='replace') as f:
            text = f.read()
        findings += [f'{source}:{n}: {name}: {message}' for name in DOORS for n, message in PLACES[name](path, text, **known.get(name, {}))]
    return findings


def tree_files(root, tops=TOPS):
    """Path below root of every file that the source rules look at, sorted."""
    for top in tops:
        for folder, folders, files in os.walk(os.path.join(root, top)):
            folders.sort()
            for file in sorted(files):
                yield os.path.relpath(os.path.join(folder, file), root)


def removed_names(root, asked):
    """Findings of the rule removed-names. asked: the rule was named, so a tree without the list is a mistake."""
    if not asked and not os.path.exists(os.path.join(root, REMOVED_LIST)):
        return []
    names, files = [], []
    for number, (what, instead) in read_table(os.path.join(root, REMOVED_LIST), ('name', 'what to use instead')):
        if what.startswith('file:'):
            files.append((what[5:], instead))
            continue
        try:
            names.append((re.compile(rf'(?<!\w)(?:{what})(?!\w)'), instead))
        except re.error as e:
            raise CheckError(f'{REMOVED_LIST}:{number}: "{what}" is no regular expression: {e}') from None
    if not names:
        raise CheckError(f'{REMOVED_LIST}: no name in it')
    findings = []
    top = sorted(f for f in os.listdir(root) if os.path.isfile(os.path.join(root, f)))
    for path in [*top, *tree_files(root, REMOVED_TOPS)]:
        if REMOVED_NOT.search(path.replace(os.sep, '/')):
            continue
        findings += [f'{path}: {REMOVED}: there is no file {pattern} any more; instead: {instead}' for pattern, instead in files
                     if fnmatch.fnmatch(os.path.basename(path), pattern)]
        with open(os.path.join(root, path), encoding='utf-8', errors='replace') as f:
            text = f.read()
        lines = text.split('\n') if any(name.search(text) for name, _ in names) else ()
        findings += [f'{path}:{n}: {REMOVED}: {m.group(0)} is gone; instead: {instead}' for n, line in enumerate(lines, 1)
                     for name, instead in names for m in name.finditer(line)]
    return findings


def sources(a):
    if not any(os.path.isdir(os.path.join(a.root, top)) for top in TOPS):       # else nothing would be a clean result
        # 그렇지 않으면 아무것도 없는 경우도 정상 결과가 된다.
        raise CheckError(f'{a.root}: none of the directories {", ".join(TOPS)}: give the root directory of a tree')
    chips = {name for kind in ('soc', 'boards') for name in (os.listdir(os.path.join(a.root, kind))
                                                             if os.path.isdir(os.path.join(a.root, kind)) else ())
             if os.path.isdir(os.path.join(a.root, kind, name))}
    chips = '|'.join(sorted(re.escape(n) for n in chips - {'sim'})) or '(?!)'         # sim: also arch/sim, kw_sim_*
        # sim에는 arch/sim과 kw_sim_*도 포함한다.
    findings, texts = [], {}

    def lines_of(path):
        if path not in texts:
            with open(os.path.join(a.root, path), encoding='utf-8', errors='replace') as f:
                texts[path] = f.read().split('\n')
        return texts[path]

    for name in a.rule or (*RULES, *PLACES, REMOVED):
        if name in PLACES:
            place = PLACES[name]
            if place is spi_flash_cs:
                place = functools.partial(place, doors=flash_sources(a.root))
            elif place is emmc_commands:
                place = functools.partial(place, hosts=class_sources(a.root, 'mmc'))
            for path in tree_files(a.root):
                if re.search(r'\.(c|h|S|inc)$', path):
                    findings += [f'{path}:{n}: {name}: {message}' for n, message in place(path.replace(os.sep, '/'), '\n'.join(lines_of(path)))]
            continue
        if name == REMOVED:
            findings += removed_names(a.root, bool(a.rule))
            continue
        files, exceptions, pattern, message = RULES[name]
        pattern = re.compile(pattern.replace('@NAMES@', rf'(?i:(?<![a-z0-9])({chips})(?![a-z0-9]))'))
        for path in tree_files(a.root):
            if not re.search(files, path) or re.search(exceptions, path):
                continue
            findings += [f'{path}:{n}: {name}: {message}' for n, line in enumerate(lines_of(path), 1) if pattern.search(line)]
    for line in findings:
        print(f'kwcheck: error: {line}', file=sys.stderr)
    return 1 if findings else 0


# Names in the directory of a chip or board that no source includes. Any other name counts: a file with an unusual
# ending is rather compiled once too often than missed.
# 칩이나 보드 디렉터리에서 어떤 소스도 포함하지 않는 이름이다. 그 밖의 이름은 모두 센다. 확장자가 특이한 파일도 빠뜨리기보다 한 번
# 더 컴파일하는 편이 낫다.
NOT_INCLUDED = re.compile(r'(^|/)[.]|(^|/)README$|~$|[.](c|S|cmake|conf|keys|md|txt|orig|rej|bak|swp)$')
SET = re.compile(r'^[ \t]*set[ \t\n]*\([ \t\n]*(kw_\w*)', re.M | re.I)
QUOTED = re.compile(r'^[ \t]*#[ \t]*include[ \t]*"([^"\n]+)"', re.M)
DEFINE = re.compile(r'^[ \t]*#[ \t]*define[ \t]+(\w+)', re.M)
UNDEF = re.compile(r'^[ \t]*#[ \t]*undef[ \t]+(KW_(?:SOC|BOARD)_\w+)', re.M)
ERRATUM = re.compile(r'\bKW_SOC_ERRATUM_\w+')


def nearest(name, names):
    close = difflib.get_close_matches(name, sorted(names), 1, 0.6)
    return f' (did you mean {close[0]}?)' if close else ''


QUOTED_DTS = re.compile(r'^[ \t]*(?:#[ \t]*|/)include/?[ \t]*"([^"\n]+)"', re.M)      # /include/, too
    # /include/도 포함한다.


def chain(a):
    findings, owner = [], {}

    def short(path):
        return path[len(a.root) + 1:] if path.startswith(a.root + '/') else path

    def finding(path, text, at, message):
        findings.append(f'{short(path)}:{text.count(chr(10), 0, at) + 1}: {message}')

    trees = []                                  # per chain: [(directory, {name below it: text without comments})]
                                                # 체인별로 [(디렉터리, {그 아래 이름: 주석을 뺀 텍스트})]를 둔다.
    for kind, folders, variables in (('soc', a.soc, a.soc_variables), ('board', a.board, a.board_variables)):
        names, tree = variables.split(','), []
        for folder in folders:
            path, texts = os.path.join(folder, kind + '.cmake'), {}
            text = re.sub(r'#[^\n]*', '', read_text(path))
            for m in SET.finditer(text):
                if m.group(1) not in names:
                    finding(path, text, m.start(1), f'{kind}.cmake sets no variable {m.group(1)}{nearest(m.group(1), names)}: '
                                                    f'it would have no effect. There are: {" ".join(names)}')
            for top, below, files in os.walk(folder):
                below.sort()
                for file in sorted(files):
                    path = os.path.join(top, file)
                    name = os.path.relpath(path, folder).replace(os.sep, '/')
                    if name.endswith(('.c', '.S', '.h', '.inc', '.dts', '.dtsi')) and not file.startswith('.'):
                        texts[name] = strip_comments(read_text(path))
                    if NOT_INCLUDED.search(name):
                        continue
                    other = owner.setdefault(name, (kind, path))
                    if other[0] != kind:
                        findings.append(f'{short(path)}: {short(other[1])} has the same name: a chip and its board need '
                                        'different names, else the include path finds only the one of the chip')
            tree.append((folder, texts))
        trees.append(tree)

    def headers(files):
        return [t for n, t in files.items() if n.endswith(('.h', '.inc'))]

    for tree in trees:
        oldest = {d for t in headers(tree[-1][1]) for d in DEFINE.findall(t)} if tree else set()
        for i, (folder, texts) in enumerate(tree):
            before = {d for _, files in tree[i + 1:] for t in headers(files) for d in DEFINE.findall(t)}
            for name, text in texts.items():
                path = os.path.join(folder, name)
                dts = name.endswith(('.dts', '.dtsi'))
                for m in (QUOTED_DTS if dts else QUOTED).finditer(text):
                    beside = os.path.normpath(os.path.join(os.path.dirname(name), m.group(1)))
                    # A board.dts names the soc.dtsi of the chip with quotes: no file beside it can come first.
                    # board.dts는 칩의 soc.dtsi를 따옴표로 지정한다. 옆에 있는 파일이 먼저 선택되면 안 된다.
                    hit = next((n for n in ((beside,) if dts else (beside, m.group(1))) if n in owner and (not dts or
                                os.path.isfile(os.path.join(folder, n)))), None)
                    if hit:
                        finding(path, text, m.start(1), f'write #include <{hit}>: a quoted include finds the file beside this '
                                                        'one before that of a derived chip or board')
                if not name.endswith(('.h', '.inc')) or i == len(tree) - 1:
                    continue
                told = set()
                for m in ERRATUM.finditer(text):
                    if m.group() not in oldest | told:
                        told.add(m.group())
                        finding(path, text, m.start(), f'the oldest chip, {short(tree[-1][0])}, does not define {m.group()}'
                                f'{nearest(m.group(), oldest)}: no code would read the flag. Define it there, as 0 or 1')
                for m in UNDEF.finditer(text):
                    here = DEFINE.findall(text, 0, m.start())
                    if m.group(1) not in before | {*here} and not ERRATUM.match(m.group(1)):
                        finding(path, text, m.start(1), f'no base defines {m.group(1)}{nearest(m.group(1), before)}: '
                                                        'nothing would change')
    for line in findings:
        print(f'kwcheck: error: {line}', file=sys.stderr)
    if findings:
        return 1
    for name, (_, path) in owner.items():
        print(f'{name}={short(path)}')
    return 0


def main():
    p = argparse.ArgumentParser(prog='kwcheck.py', description=__doc__.split('\n')[0])
    sub = p.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('discarded')
    s.set_defaults(fn=discarded)
    s.add_argument('map')
    s.add_argument('--sources')
    s.add_argument('--root', action='append', default=[], metavar='DIR')
    s.add_argument('-o', dest='output')
    s = sub.add_parser('inventory')
    s.set_defaults(fn=inventory)
    s.add_argument('--list', action='store_true')
    for name in ('baseline', 'renames', 'removed'):
        s.add_argument('--' + name)
    s.add_argument('files', nargs='+')
    s = sub.add_parser('sources')
    s.set_defaults(fn=sources)
    s.add_argument('root')
    s.add_argument('--rule', action='append', choices=sorted((*RULES, *PLACES, REMOVED)))
    s = sub.add_parser('chain')
    s.set_defaults(fn=chain)
    s.add_argument('root')
    for name in ('soc', 'board'):
        s.add_argument('--' + name, action='append', default=[], metavar='DIR')
        s.add_argument(f'--{name}-variables', required=True)
    s = sub.add_parser('port')
    s.set_defaults(fn=kwport.check)
    s.add_argument('root')
    s.add_argument('--board', required=True)
    s.add_argument('--tree', required=True)
    s.add_argument('--extra', action='append', default=[], metavar='DIR')
    s.add_argument('--app', metavar='DIR')
    s.add_argument('--log')
    s.add_argument('--contract', default=kwport.CONTRACT)
    s.add_argument('--json', action='store_true')
    s.add_argument('--strict', action='store_true')
    s.add_argument('-o', dest='output')
    s = sub.add_parser('port-probe')
    s.set_defaults(fn=kwport.write_probe)
    s.add_argument('--contract', default=kwport.CONTRACT)
    s.add_argument('--config', required=True)
    s.add_argument('--arch', required=True)
    s.add_argument('-o', dest='output', required=True)
    a = p.parse_args()
    if a.cmd == 'discarded' and a.root and not a.sources:
        p.error('discarded: --root needs --sources LIST')
    if a.cmd == 'inventory' and a.list == bool(a.baseline):
        p.error('inventory needs either --list or --baseline FILE.tsv')
    try:
        return a.fn(a)
    except (CheckError, kwport.PortError, OSError) as e:
        print(f'kwcheck: error: {e}', file=sys.stderr)
        return 2


if __name__ == '__main__':
    sys.exit(main())
