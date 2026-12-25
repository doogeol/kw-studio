"""kw doc: the documents that are made from tables of the tools. doc/SIZES.md is not among them: it needs the images of
every board (target doc-sizes)."""
import os
import tempfile

from . import commands, port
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


# name below doc/: function(ctx, path) that writes the document to path
DOCUMENTS = {'COMMANDS.md': commands_md, 'OPTIONS.md': options_md, 'porting/CONTRACT.md': contract_md,
             'porting/STATUS.md': ports_md}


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
