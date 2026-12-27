"""Command line: board, bindings, check, lint."""
import argparse
import os
import sys

from . import DtError
from .binding import OF_IMAGE, emit_class_header, emit_dtcfg, load_bindings, load_classes
from .emit import emit, write_if_changed
from .lint import lint
from .model import Generator
from .parser import parse_files


def main(argv=None):
    ap = argparse.ArgumentParser(prog='kwdtgen.py', description='kw-rtos devicetree generator')
    sub = ap.add_subparsers(dest='cmd', required=True)

    def common(p, dts=None):
        if dts:
            p.add_argument('dts', nargs=dts, help='board .dts (or its preprocessed form) first, then overlay files'
                           + ('; none: a board without devices' if dts == '*' else ''))
            p.add_argument('-I', dest='incdirs', action='append', default=[], help='directory for /include/')
        p.add_argument('-b', '--bindings', action='append', required=True,
                       help='binding directory: <class>/<driver>.json; exactly one of them has classes.json')
        p.add_argument('--source-dir', help='the kw-rtos directory: file names in comments are made relative to it, '
                       'and the files a binding names must exist below <dir>/drivers (binding directory '
                       '<root>/dts/bindings of another root: below <root>/drivers)')

    p = sub.add_parser('board', help='generate the devicetree files of one image')
    common(p, '*')
    p.add_argument('--image', default='firmware', help='name of the image (for messages and comments)')
    p.add_argument('--modules', default='', help='comma list of drivers that are loadable modules')
    p.add_argument('--devices', choices=('all', 'early'), default='all', help='early: only the devices that kw_dev_init(0) '
                   'starts, for an image that never calls kw_dev_init(1); the others count as disabled')
    p.add_argument('--irq-prio-default', type=int, help='priority of interrupts written without one (default: lowest)')
    p.add_argument('--name', help='name of the board file in comments (default: the first input file)')
    p.add_argument('--files', metavar='FILE', help='write the paths of all devicetree files that were read, those of /include/ '
                   'too, one in a line: a build system watches them')
    p.add_argument('-o', '--out-dir', required=True)
    p = sub.add_parser('bindings', help='write kw/dtcfg/<driver>.h and kw/class.h for every binding')
    common(p)
    p.add_argument('-o', '--out-dir', required=True, help='include directory; files go to <dir>/kw/')
    p = sub.add_parser('check', help='read a board and report errors; writes nothing')
    common(p, '+')
    p.add_argument('--modules', default='')
    p = sub.add_parser('lint', help='check driver sources against the driver rules')
    common(p)
    p.add_argument('paths', nargs='*', help='files or directories (default: <source-dir>/drivers without core)')
    args = ap.parse_args(argv)
    try:
        classes = load_classes(args.bindings, args.source_dir)
        bindings = load_bindings(args.bindings, classes, args.source_dir)
        if args.cmd == 'lint':
            bad = lint(bindings, args.source_dir or '.', args.paths)
            sys.stderr.write(''.join(x + '\n' for x in bad))
            return 1 if bad else 0
        if args.cmd == 'bindings':
            out = os.path.join(args.out_dir, 'kw')
            os.makedirs(os.path.join(out, 'dtcfg'), exist_ok=True)
            write_if_changed(os.path.join(out, 'class.h'), emit_class_header(classes))
            done = set()
            for b in bindings.values():
                if b['driver'] and b['driver'] not in done:
                    done.add(b['driver'])
                    write_if_changed(os.path.join(out, 'dtcfg', b['driver'] + '.h'), emit_dtcfg(b))
            return 0
        files = []
        root = parse_files(args.dts, args.incdirs, files)
        modules = [m for m in args.modules.split(',') if m]
        if args.cmd == 'check':
            Generator(root, bindings, classes, modules=modules).run()
            return 0
        gen = Generator(root, bindings, classes, modules=modules, irq_prio_default=args.irq_prio_default, image=args.image).run()
        if args.devices == 'early' and gen.drop_late():
            gen = Generator(root, bindings, classes, modules=modules, irq_prio_default=args.irq_prio_default, image=args.image).run()
        name = args.name or (args.dts[0] if args.dts else 'no board file')
        if os.path.isabs(name):
            name = os.path.relpath(name, args.source_dir or '.')
        outs = emit(gen, name, args.source_dir or '.')
    except DtError as e:
        sys.stderr.write(str(e) + '\n')
        return 1
    if args.files:
        write_if_changed(args.files, ''.join(os.path.abspath(f) + '\n' for f in dict.fromkeys(files)))
    own = os.path.join(args.out_dir, 'kw', 'dtcfg')
    for fname in sorted(os.listdir(own)) if os.path.isdir(own) else ():
        path = os.path.join(own, fname)     # of an earlier run: it would hide the common file of a binding that has no table now
                                            # 이전 실행의 파일이다. 지금은 표가 없는 바인딩의 공통 파일을 가리게 된다.
        if 'kw/dtcfg/' + fname not in outs and fname.endswith('.h') and is_of_image(path):
            os.remove(path)
    for fname, text in sorted(outs.items()):
        path = os.path.join(args.out_dir, *fname.split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        write_if_changed(path, text)
    return 0


def is_of_image(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        return OF_IMAGE.split('%')[0] in f.readline()
