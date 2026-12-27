"""kw port check, report and doc: the porting contract (scripts/kwport.py) against a board, against the logs of its
conformance runs, and as a document."""
import collections
import glob
import json
import os
import re

import kwport
from kwport import MISSING, PLACEHOLDER

from . import boards, mline
from .run import Stop

EVIDENCE = os.path.join('doc', 'porting', 'evidence')
LOGS = {'port_conf': (1, 2, 3), 'port_drv': (4,)}   # image: the port levels that its items belong to
                                                    # 이미지별로 각 항목이 속하는 포팅 수준
NOT_NEEDED = {1: 'option off', 4: 'no fixture'}     # reasons for a skip that count only where the item does not apply
                                                    # 항목이 적용되지 않는 경우에만 인정하는 건너뛰기 사유
OPERATOR = 3
ELSEWHERE = {2: 'hardware absent', OPERATOR: 'needs the operator'}


# ---- check
# 검사

def check(ctx, a):
    board = boards.find(ctx, a.board)
    if board.arch == 'sim':
        raise Stop('the board sim is the host: its port is tested by "kw test"')
    tree = ctx.tree(a.board)
    log = os.path.join(tree, 'port-check.log')
    configured, failed = True, 0
    try:
        # The tree of an application has the conformance image only on this request (cmake/KwRtosConfig.cmake).
        # 애플리케이션 트리는 이 요청에 한해 적합성 검사 이미지를 갖는다(cmake/KwRtosConfig.cmake).
        ctx.configure(a.board, extra=['-DKW_PORT_CHECK=ON'] if ctx.app else [])
    except Stop as e:
        if e.status == 2:                                                   # no compiler for this board
            # 이 보드용 컴파일러가 없다.
            raise
        configured, failed = False, 1
    if configured:
        jobs = os.environ.get('CMAKE_BUILD_PARALLEL_LEVEL') or str(os.cpu_count())
        failed = ctx.run(['cmake', '--build', ctx.path(tree), '--target', kwport.IMAGE, '-j', jobs], hide=True)
    cmd = ctx.python('kwcheck.py', 'port', ctx.path(ctx.root), '--board', a.board, '--tree', ctx.path(tree))
    for root in ctx.roots:
        cmd += ['--extra', ctx.path(root)]
    if ctx.app:
        cmd += ['--app', ctx.path(ctx.app)]
    if failed:                                                              # the compiler names what is missing
        # 빠진 항목은 컴파일러가 알려 준다.
        os.makedirs(tree, exist_ok=True)
        with open(log, 'w', encoding='utf-8') as f:
            f.write(ctx.output)
        cmd += ['--log', ctx.path(log)]
    cmd += ['-o', ctx.path(os.path.join(tree, 'port-check.json'))]
    return ctx.run([*cmd, *(['--strict'] if a.strict else []), *(['--json'] if a.json else [])])


# ---- report
# 보고서

def badness(row):
    """Order of the results (result, code) of one item: a pass, a skip that always counts, any other skip, a failure."""
    result, code = row
    return 0 if result == 'pass' else 3 if result != 'skip' else 1 if code in ELSEWHERE else 2


class Run:
    """The $K lines of one console log. rows: {item: (result, code)}; levels: {item: level in its line}. An item that stands in the
    log more than once, as after a reset, counts with its worst result. problem: why the log does not count, or ''."""

    def __init__(self, path):
        self.path, self.board, self.identity, self.rows, self.build, self.problem = path, '', None, {}, '', ''
        self.flags, self.levels, ended, images = 0, {}, False, set()
        with open(path, 'rb') as f:
            data = f.read()
        reader = mline.Reader()
        for line in reader.feed(data + b'\n'):
            if not isinstance(line, mline.Line):
                continue
            if line.type == 'V' and len(line.fields) >= 7:
                n = line.numbers()
                self.identity, self.build, self.flags = (n[6] >> 16, n[6] & 0xFFFF), f'{n[2]:08x}{n[3]:08x}', n[5]
                images.add((self.identity, self.build))
            elif line.type == 'T' and line.fields[:1] == ['board'] and len(line.fields) >= 3:
                self.board = str(line.fields[2])
            elif line.type == 'T' and line.fields[:1] == ['end']:
                ended = True
            elif line.type == 'T' and len(line.fields) >= 4:
                item, row = str(line.fields[3]), (line.fields[1], line.number(2))
                self.rows[item] = max(self.rows.get(item, row), row, key=badness)
                self.levels[item] = line.number(0)
        self.damaged = reader.damaged
        if not self.board:
            self.problem = 'no line $KT,board'
        elif not images:
            self.problem = 'no line $KV: nothing says which image has run'
        elif len(images) > 1:
            self.problem = 'it holds the runs of several images: ' + ' '.join(sorted(build for _, build in images))
        elif not ended:
            self.problem = 'no line $KT,end: the run did not come to its end'


def level_of(check, runs, contract):
    """(level or None, failed items, skipped items, why the next level is not reached)."""
    items, tests = contract
    failed = sorted(i for r in runs for i, (result, _) in r.rows.items() if result == 'fail')
    skipped = sorted(i for r in runs for i, (result, _) in r.rows.items() if result == 'skip')
    if check is None:
        return None, failed, skipped, 'no port-check.json'
    if check['counts'][MISSING]:
        return None, failed, skipped, 'missing: ' + ' '.join(r['id'] for r in check['results'] if r['status'] == MISSING)
    rows = {i: r for run in runs for i, r in run.rows.items()}              # no item belongs to two images
        # 두 이미지에 동시에 속하는 항목은 없다.
    printed = {i: n for run in runs for i, n in run.levels.items()}
    for level in (1, 2, 3, 4):
        for name, test in tests.items():
            if test['level'] != level:
                continue
            result, code = rows.get(name, ('', 0))
            applies = name in check['tests']
            if result == 'pass' or result == 'skip' and (code in ELSEWHERE or code in NOT_NEEDED and not applies) or not result and not applies:
                continue
            why = {'': 'did not run', 'fail': f'failed in line {code}'}.get(result, f'skipped: {NOT_NEEDED.get(code, "no known reason")}, but it applies')
            return level - 1, failed, skipped, f'{name} {why}'
        # An item of another version of the table, whatever it says. A level that there is not counts as the first.
        # 내용에 관계없이 다른 버전의 표에 속한 항목이다. 없는 수준은 첫 수준으로 센다.
        strange = sorted(i for i in rows if i not in tests and (level == 1 if printed[i] not in (1, 2, 3, 4) else printed[i] == level))
        if strange:
            return level - 1, failed, skipped, f'the contract does not know {" ".join(strange)}'
    return 4, failed, skipped, ''


def status_md(ctx, extra=()):
    """(text of STATUS.md, findings in the logs)."""
    contract = kwport.load_contract()
    every, findings, runs = kwport.ports(ctx), [], collections.defaultdict(dict)
    tops = [ctx.root, *ctx.roots]                                           # a board outside the tree keeps its evidence beside itself
        # 트리 밖 보드는 자체 디렉터리 옆에 근거 자료를 둔다.
    paths = [p for top in tops for p in sorted(glob.glob(os.path.join(glob.escape(top), EVIDENCE, '*', '*.log')))]
    for path in (*paths, *extra):
        try:
            run = Run(path)
        except (OSError, ValueError) as e:
            findings.append(f'{ctx.path(path)}: {e}')
            continue
        name = ctx.path(path)
        if run.damaged:
            findings.append(f'{name}: {run.damaged} damaged lines are not counted')
        unknown = sorted(set(run.rows) - set(contract[1]))
        if unknown:
            findings.append(f'{name}: the contract does not know {" ".join(unknown)}')
        if not run.problem and run.board not in every:
            run.problem = f'there is no board {run.board}'
        folder = os.path.basename(os.path.dirname(path))
        if not run.problem and path in paths and folder != run.board:
            run.problem = f'it is a log of {run.board}, not of {folder}'
        if not run.problem and every[run.board].identity() != run.identity:
            run.problem = f'its image is for chip {run.identity[0]:#06x}, board {run.identity[1]:#06x}, not for {run.board}'
        if run.problem:
            findings.append(f'{name}: {run.problem}')
            continue
        levels = {contract[1][i]['level'] for i in run.rows if i in contract[1]}
        image = next((n for n, own in LOGS.items() if levels & set(own)), 'port_conf')
        runs[run.board][image] = run                                        # the last one counts: a log of the command line
            # 마지막 것이 적용된다. 명령줄 기록이다.
    out = ['# Ports', '',
           'Generated by `kw port report` from `doc/porting/evidence/<board>/`. Do not edit.', '',
           'Level: 0 the static check finds nothing missing, 1 the image boots, 2 one core works, 3 all cores, 4 drivers and boot chain.',
           'A level counts only when every item of it and of the levels below has passed or does not apply. `CONTRACT.md` lists the items.',
           'By hand: no log proves these items. The level counts only if somebody has checked them as `GUIDE.md` says.', '',
           '| Board | Base | Chip | CPU | Level | Next level | Failed | By hand | Skipped | Placeholders | Build | Hardware |',
           '|---|---|---|---|---|---|---|---|---|---|---|---|']
    for name, p in every.items():
        if p.arch == 'sim':
            continue
        check = None
        path = next((p for p in (os.path.join(top, EVIDENCE, name, 'port-check.json') for top in tops) if os.path.exists(p)), None)
        if path:
            with open(path, encoding='utf-8') as f:
                check = json.load(f)
        of_board = list(runs[name].values())
        level, failed, skipped, why = level_of(check, of_board, contract)
        by_hand = sorted(i for r in of_board for i, row in r.rows.items() if row == ('skip', OPERATOR))
        skipped = [i for i in skipped if i not in by_hand]
        hardware = 'emulated' if re.search('kwemu|qemu', p.values.get('KW_RUNNER_RUN', '')) else ''
        if check and check['placeholder']:
            hardware = 'placeholder hardware'
        out.append('| ' + ' | '.join([name, p.chain[-2] if len(p.chain) > 1 else '', ' <- '.join(reversed(p.soc_chain)), p.cpu,
                                      '-' if level is None else str(level), why, ' '.join(failed), ' '.join(by_hand), ' '.join(skipped),
                                      str(check['counts'][PLACEHOLDER]) if check else '', ' '.join(r.build for r in of_board if r.build), hardware]) + ' |')
    return '\n'.join(out) + '\n', findings


def report(ctx, a):
    text, findings = status_md(ctx, [os.path.abspath(p) for p in a.log])
    target = a.output or os.path.join(ctx.root, 'doc', 'porting', 'STATUS.md')
    if ctx.dry:
        print(ctx.path(target))
    else:
        with open(target, 'w', encoding='utf-8') as f:
            f.write(text)
        print(ctx.path(target))
    for line in findings:
        ctx.say(line)
    return 1 if findings else 0


# ---- the contract as a document
# 문서로 표현한 계약

HEADINGS = {'arch': 'Architecture', 'soc': 'Chip', 'board': 'Board'}
WHO = {'arch': 'Files of `arch/<arch>/`; what several architectures share is in `arch/common/`.',
       'soc': 'Files of `soc/<soc>/`. A derived chip provides only what differs from its base.',
       'board': 'Files of `boards/<board>/`. A derived board provides only what differs from its base.'}


def condition(when):
    return ', '.join(f'`{t}`' for t in when) or 'always'


def contract_md():
    items, tests = kwport.load_contract()
    out = ['# The porting contract', '',
           'Generated by `kw port doc` from `scripts/kwcli/data/port_contract.json`. Do not edit.', '',
           'What an architecture, a chip and a board have to provide. `kw port check BOARD` compares a port with this table;',
           '`kw new soc`, `kw new board` and `kw new arch` write stubs for it, marked with `KW_PORT_TODO("<id>")`. The headers named here have the',
           'full description of each function.', '',
           'Level: 0 builds, 1 boots, 2 one core, 3 all cores, 4 drivers and boot chain. Condition: the item applies when every term holds.', '',
           'Results of the check: `DONE`; `MISSING`; `PLACEHOLDER`, it is there but marked as unfinished; `SKIP`, it does not apply.']
    for layer, heading in HEADINGS.items():
        out += ['', f'## {heading}', '', WHO[layer], '', '| Id | What | Level | Condition | Tests | Description |', '|---|---|---|---|---|---|']
        for i in items.values():
            if i['layer'] != layer or i.get('kind') == 'rule':
                continue
            what = 'one of ' + ', '.join(f'`{o}`' for o in i['any_of']) if 'any_of' in i else \
                   'start-up rule' if i['kind'] == 'start' else f'`{i.get("decl", i["name"])}`' + (f' in `{i["header"]}`' if 'header' in i else '')
            kind = i.get('kind', '')
            note = {'macro': 'macro ', 'asm': 'assembler macro ', 'file': 'file ', 'set': 'variable ', 'dt': 'devicetree '}.get(kind, '')
            out.append(f'| `{i["id"]}` | {note}{what} | {i["level"]} | {condition(i["when"])} | {" ".join(i.get("tests", ()))} | '
                       + ('Optional. ' if i.get('optional') else '') + i['doc'].replace('|', '\\|') + ' |')
    out += ['', '## Rules of the static check', '', '| Id | Condition | Level | Good when |', '|---|---|---|---|']
    out += [f'| `{i["id"]}` | {condition(i["when"])} | {i["level"]} | {i["doc"]} |' for i in items.values() if i.get('kind') == 'rule']
    out += ['', '## Items of the conformance run', '',
            'A skip counts as a pass when the hardware is absent or the item needs the operator, and when its condition does not hold.',
            'Code 4, the board does not say what the item may use, stops the level (tests/port/drv/port_fix.h).', '', '| Item | Level | Condition | Passes when |', '|---|---|---|---|']
    out += [f'| `{t["name"]}` | {t["level"]} | {condition(t["when"])} | {t["doc"]} |' for t in tests.values()]
    return '\n'.join(out) + '\n'


def doc(ctx, a):
    target = os.path.join(ctx.root, 'doc', 'porting', 'CONTRACT.md')
    text = contract_md()
    if a.check:
        try:
            with open(target, encoding='utf-8') as f:
                same = f.read() == text
        except FileNotFoundError:
            same = False
        if not same:
            raise Stop('stale: doc/porting/CONTRACT.md. Write it anew: kw port doc', 1)
        return 0
    if not ctx.dry:
        os.makedirs(os.path.dirname(target), exist_ok=True)
        with open(target, 'w', encoding='utf-8') as f:
            f.write(text)
    print(ctx.path(target))
    return 0
