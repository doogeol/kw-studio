"""kw doc: the documents that are made from tables of the tools. doc/SIZES.md is not among them: it needs the images of
every board (target doc-sizes)."""
import os
import re
import tempfile

from . import commands, port, tables
from .run import Stop


def write(path, text):
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)


def commands_md(ctx, path):
    write(path, commands.markdown())


def options_md(ctx, path):
    header = ctx.path(os.path.join(ctx.root, 'include', 'kw', 'kw_config.h'))
    ctx.must(ctx.python('kwconf.py', 'doc', '--header', header, '-o', ctx.path(path)))


def contract_md(ctx, path):
    write(path, port.contract_md())


def ports_md(ctx, path):
    write(path, port.status_md(ctx)[0])


# The runbook is written by hand, except its tables: what stands between two marks is made from the tables that the tools decode with.
# 운영 안내서는 표를 제외하고 직접 쓴다. 두 표시 사이는 도구가 해석에 쓰는 표에서 생성한다.
MARKS = re.compile(r'(<!-- kw doc: table (\w+) -->\n).*?(<!-- kw doc: end -->)', re.S)
RUNBOOK_TABLES = ('reset', 'how', 'reject', 'crash', 'recovery', 'result')


def table_md(root, table):
    """The rows of tables.read() as a Markdown table: number, name, meaning (a column that is empty everywhere is left out)."""
    rows = [[str(number), f'`{name}`', text.replace('|', '\\|')]
            for number, (name, text) in tables.read(root, table).items()]
    if table == 'reject':                                                       # the name is the number in hex
        # 번호의 16진수 표기가 이름이다.
        rows = [[name, text] for _, name, text in rows]
        head = ['Code', 'Meaning']
    else:
        head = ['Code', 'Name', 'Meaning']
        if not any(row[2] for row in rows):
            head, rows = head[:2], [row[:2] for row in rows]
    return ''.join('| ' + ' | '.join(row) + ' |\n' for row in (head, ['---'] * len(head), *rows))


def runbook_md(ctx, path):
    source = os.path.join(ctx.root, 'doc', 'ops', 'RUNBOOK.md')
    text = read(source)
    if text is None:
        raise Stop('doc/ops/RUNBOOK.md is missing: only its tables are generated')
    found = [m[2] for m in MARKS.finditer(text)]
    if sorted(found) != sorted(RUNBOOK_TABLES):
        raise Stop(f'doc/ops/RUNBOOK.md needs each table once: {" ".join(RUNBOOK_TABLES)}; it has: {" ".join(found) or "none"}', 1)
    write(path, MARKS.sub(lambda m: m[1] + table_md(ctx.root, m[2]) + m[3], text))


# name below doc/: function(ctx, path) that writes the document to path
# doc/ 아래 이름별로 문서를 path에 쓰는 function(ctx, path)를 둔다.
DOCUMENTS = {'COMMANDS.md': commands_md, 'OPTIONS.md': options_md, 'porting/CONTRACT.md': contract_md,
             'porting/STATUS.md': ports_md, 'ops/RUNBOOK.md': runbook_md}


def read(path):
    try:
        with open(path, encoding='utf-8') as f:
            return f.read()
    except FileNotFoundError:
        return None


def doc(ctx, a):
    stale = []
    with tempfile.TemporaryDirectory(prefix='kw-doc-') as scratch:
        for name, make in DOCUMENTS.items():
            target = os.path.join(ctx.root, 'doc', name)
            if ctx.dry:
                ctx.say(f'doc/{name}')
                if make is options_md:                                      # the only one that runs a command
                    # 명령을 실행하는 유일한 항목
                    make(ctx, target)
                continue
            new = os.path.join(scratch, name)
            os.makedirs(os.path.dirname(new), exist_ok=True)
            make(ctx, new)
            text = read(new)
            if text == read(target):
                continue
            stale.append(f'doc/{name}')
            if not a.check:
                write(target, text)
                print(f'doc/{name}')
    if a.check and stale:
        raise Stop(f'stale: {" ".join(stale)}. Write them anew: kw doc', 1)
    return 0
