"""The driver rules a tool can check: kwdtgen.py lint -b <bindings> ... --source-dir <kw-rtos> [<file or dir> ...]"""
import os
import re

from . import DtError
from .source import read_text


def strip(text):
    """Blank out comments and string literals; line numbers stay. Names of included files stay."""
    out, i, n = [], 0, len(text)
    while i < n:
        two = text[i:i + 2]
        if two == '/*':
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r'[^\n]', ' ', text[i:j]))
        elif two == '//':
            j = text.find('\n', i)
            j = n if j < 0 else j
            out.append(' ' * (j - i))
        elif text[i] in '"\'' and not text[text.rfind('\n', 0, i) + 1:i].lstrip().startswith('#'):
            j = i + 1
            while j < n and text[j] != text[i] and text[j] != '\n':
                j += 2 if text[j] == '\\' else 1
            j = min(j + 1, n)
            out.append(text[i] + ' ' * (j - i - 2) + text[i] if j - i >= 2 else text[i:j])
        else:
            out.append(text[i])
            j = i + 1
        i = j
    return ''.join(out)


def unchecked_locks(text):
    """[(offset, function)] of the operations of a driver that take its mutex without asking kw_dev_is_ready() first.
    suspend(), remove() and what they call take it while the device is not ready."""
    bodies = {}
    for m in re.finditer(r'^[A-Za-z_][^;{}()]*?\b(\w+)\s*\([^;{}]*\)\s*(\{[^\n]*\}[ \t]*$|\{.*?^\})', text, re.S | re.M):
        bodies[m.group(1)] = (m.start(2), m.group(2))
    exempt, todo = set(), re.findall(r'\.(?:suspend|remove)\s*=\s*&?\s*(\w+)', text)
    while todo:
        f = todo.pop()
        if f in bodies and f not in exempt:
            exempt.add(f)
            todo += re.findall(r'\b(\w+)\s*\(', bodies[f][1])
    out = []
    for f, (at, body) in bodies.items():
        lock = re.search(r'\bkw_drv_mutex_lock\s*\(', body)
        if lock and f not in exempt and not re.search(r'\bkw_dev_is_ready\s*\(', body[:lock.start()]):
            out.append((at + lock.start(), f))
    return out


def lint_file(path, name, bindings=None):
    """Returns (['file:line: rule: text', ...], names of the drivers that the file defines).
    bindings: {driver: binding} of the bindings that name the file; None: not known, every driver has a table then."""
    text = strip(read_text(path))
    lines, bad = text.split('\n'), []

    def say(n, rule, what):
        bad.append('%s:%d: %s: %s' % (name, n, rule, what))
    for n, line in enumerate(lines, 1):
        if re.search(r'\bvolatile\b', line):
            say(n, 'reg-only', 'volatile: registers only through kw/reg.h')
        m = re.search(r'\(\s*(?:const\s+)?(?:struct\s+)?\w+\s*\*\s*\)\s*\(?\s*0[xX]([0-9A-Fa-f]+)', line)
        if m and int(m.group(1), 16) >= 0x1000:
            say(n, 'reg-only', 'literal address: the base comes from the configuration')
        if re.search(r'\b(__asm__|__asm|asm)\b', line):
            say(n, 'no-asm', 'inline assembly in a driver')
        m = re.match(r'\s*#\s*include\s*[<"]([^>"]+)', line)
        if m and re.search(r'^kw/arch/|kw_internal\.h|^kw/kw_arch\.h|^kw_arch_cpu\.h|^kw/drv_arch\.h|(^|/)arch/', m.group(1)):
            say(n, 'no-arch', 'architecture header %s' % m.group(1))
        if re.search(r'\bkw_arch_\w+\s*\(', line):
            say(n, 'no-arch', 'call into the architecture layer')

    def line_of(m):
        return line_at(m.start())

    def line_at(offset):
        return text.count('\n', 0, offset) + 1
    wake, waits = re.search(r'\bkw_drv_wake\s*\(', text), re.search(r'\bkw_drv_(?:mutex_lock|wait)\s*\(', text)
    # A callback given to kw_dma_request() runs with the lock of the DMA controller held, which does the same.
    # kw_dma_request()에 넘긴 콜백도 DMA 컨트롤러의 락을 잡은 채 실행하므로 같은 효과가 있다.
    if wake and not re.search(r'\bkw_drv_spin_lock\s*\(|\bkw_dma_request\s*\(', text):
        say(line_of(wake), 'wake-lock', 'kw_drv_wake() without kw_drv_spin_lock(): the handler holds the lock of the driver '
            'from before it reads the cause until after the wake-up')
    objects, callbacks = list(re.finditer(r'const\s+struct\s+kw_driver\s+(\w+)\s*=\s*\{(.*?)\n?\}\s*;', text, re.S)), True
    for m in objects:
        def without(names):
            return ', '.join('.' + c for c in names if not re.search(r'\.%s\s*=' % c, m.group(2)))
        driver = m.group(1)[7:] if m.group(1).startswith('kw_drv_') else None
        b = (bindings or {}).get(driver)
        table = driver is not None and (bindings is None if b is None else b['class'] != 'none')
        if without(('probe', 'api') if table else ('probe',)):
            say(line_of(m), 'mandatory', '%s does not name %s' % (m.group(1), without(('probe', 'api') if table else ('probe',))))
        elif table and not re.search(r'\.api\s*=\s*&\s*%s_api\b' % driver, m.group(2)):
            say(line_of(m), 'mandatory', '%s: .api must be &%s_api: the generated device objects point to that name' % (m.group(1), driver))
        if b is not None and b.get('isr') and without(('isr',)):
            say(line_of(m), 'mandatory', '%s does not name .isr, but its binding has "isr": true: the dispatch of the interrupt '
                'line calls it without a test' % m.group(1))
        if waits and without(('suspend', 'remove')):
            callbacks = False
            say(line_of(m), 'lock-callbacks', '%s does not name %s, but the driver uses %s: both callbacks take its lock and '
                'so wait for an operation in flight' % (m.group(1), without(('suspend', 'remove')),
                                                        waits.group(0).rstrip('( ') + '()'))
    for at, f in unchecked_locks(text) if objects and callbacks else ():     # without them it is not known who may lock
        # 이 정보가 없으면 누가 락을 잡을 수 있는지 알 수 없다.
        say(line_at(at), 'ready-first', '%s() takes the lock without asking kw_dev_is_ready() before: a device that was '
            'never probed has no lock yet' % f)
    return bad, set(re.findall(r'const\s+struct\s+kw_driver\s+kw_drv_(\w+)\s*=', text))


def lint(bindings, source_dir, paths=()):
    """Findings of all rules, sorted by file. paths: files or directories; none: drivers/ without its core/."""
    drivers = os.path.join(source_dir, 'drivers')
    of_source, bad, defined = {}, [], {}
    for b in {id(b): b for b in bindings.values() if b['driver']}.values():
        for s in b['sources']:
            of_source.setdefault(os.path.abspath(os.path.join(b['_drivers'] or drivers, s)), []).append(b)
    files = []
    for p in paths or [drivers]:
        if os.path.isfile(p):
            files.append(p)
        elif not os.path.isdir(p):
            raise DtError('%s: no such file or directory' % p)
        for cur, dirs, names in os.walk(p):
            dirs[:] = sorted(d for d in dirs if os.path.join(cur, d) != os.path.join(drivers, 'core'))
            files += [os.path.join(cur, f) for f in sorted(names) if f.endswith(('.c', '.h'))]
    for f in files:
        name = os.path.relpath(f, source_dir)
        users = of_source.get(os.path.abspath(f), [])
        out, objects = lint_file(f, name, {b['driver']: b for b in users})
        bad += out
        for d in objects:
            defined[d] = name
            if d not in [b['driver'] for b in users]:
                bad.append('%s:1: binding: defines kw_drv_%s, but no binding of driver "%s" names this file' % (name, d, d))
    looked_at = set(os.path.abspath(x) for x in files)
    for f, users in of_source.items():
        for b in users:
            if f in looked_at and b['driver'] not in defined and len(b['sources']) == 1:
                bad.append('%s:1: binding: binding of "%s" names this file, but it does not define kw_drv_%s'
                           % (os.path.relpath(f, source_dir), b['driver'], b['driver']))
    return bad
