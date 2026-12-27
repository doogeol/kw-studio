"""Classes and bindings (JSON): validation, member layout, ids, kw/class.h, kw/dtcfg/<driver>.h."""
import difflib
import json
import os
import re

from kwid import id32

from . import DtError
from .source import read_text

SIG_VERSION = 'kwdt2'       # part of every compatible id. Bump it when struct kw_driver, kw_device, kw_devstate, kw_res
                            # or kw_clk_ref change (kw/device.h; kw_device.c has a static assertion that reminds)
                            # 모든 compatible ID에 들어간다. struct kw_driver, kw_device, kw_devstate, kw_res 또는 kw_clk_ref가
                            # 바뀌면 값을 올린다(kw/device.h 참조). kw_device.c의 정적 검사가 이를 알려 준다.

# type name -> (C type, rank for the member order, lowest value, highest value)
# 형식 이름별 (C 형식, 멤버 배치 순위, 최솟값, 최댓값)
INT_TYPES = {
    'u32': ('uint32_t', 1, 0, 0xFFFFFFFF), 'i32': ('int32_t', 1, -0x80000000, 0x7FFFFFFF),
    'u16': ('uint16_t', 2, 0, 0xFFFF), 'i16': ('int16_t', 2, -0x8000, 0x7FFF),
    'u8': ('uint8_t', 3, 0, 0xFF), 'i8': ('int8_t', 3, -0x80, 0x7F),
}
PTR_TYPES = {
    'res': 'struct kw_res', 'clk': 'struct kw_clk_ref', 'dev': 'const struct kw_device *', 'addr': 'uintptr_t',
}
ARRAY_TYPES = {'u8-array': 'u8', 'u16-array': 'u16', 'u32-array': 'u32'}
TABLE_KINDS = ('array', 'children')     # members that are the address of a generated table
                                        # 생성된 테이블의 주소를 담는 멤버
FLASH_CS = 'flash-cs'                   # one byte: the chip selects of an SPI controller that belong to a flash, bit n = line n
                                        # SPI 컨트롤러에서 플래시에 속한 칩 선택을 한 바이트로 표현한다. 비트 n은 라인 n이다.
DMA_DATA_DIRS = {'rx': 4, 'tx': 2, 'rx-tx': 6}   # "dma-data": name of a 'dmas' entry -> 1 << KW_DMA_DEV_TO_MEM | 1 << KW_DMA_MEM_TO_DEV
                                                 # "dma-data"는 'dmas' 항목 이름을 1 << KW_DMA_DEV_TO_MEM | 1 <<
                                                 # KW_DMA_MEM_TO_DEV에 대응시킨다.
OF_IMAGE = " (image '%s')"              # in the first line of a file that belongs to one image
                                        # 이미지 하나에 속하는 파일의 첫 줄에 쓴다.


# ---- JSON value types: (test, "what the value must be") ----
# JSON 값의 형식은 (검사, "값이 갖춰야 할 조건")이다.
def _is_int(v):
    return isinstance(v, int) and not isinstance(v, bool)


def _list_of(test):
    return lambda v: isinstance(v, list) and all(test(x) for x in v)


def _is_text(v):
    """Goes into a comment or a name of the generated C code."""
    return isinstance(v, str) and bool(re.fullmatch(r'[ -~]+', v)) and '*/' not in v and '/*' not in v


TEXT = (_is_text, 'a string of printable ASCII characters')
TEXTS = (_list_of(_is_text), 'a list of strings')
DOC = (lambda v: isinstance(v, str), 'a string')
INT = (_is_int, 'a whole number')
NAT = (lambda v: _is_int(v) and v >= 0, 'a whole number, not negative')
INTS = (lambda v: _list_of(_is_int)(v) and v != [], 'a list of whole numbers')
BOOL = (lambda v: isinstance(v, bool), 'true or false')
ENTRY = (lambda v: _is_int(v) and v >= 0 or _is_text(v), 'the number or the name of an entry')
PAIRS = (_list_of(lambda v: isinstance(v, list) and len(v) == 2 and _is_text(v[0]) and isinstance(v[1], str)),
         'a list of [string, "CONSTANT"] pairs')
NUMBERS = (lambda v: isinstance(v, dict) and v != {} and all(_is_text(k) and _is_int(x) for k, x in v.items()),
           'an object with whole numbers: {"<name>": n, ...}')
LIST = (lambda v: isinstance(v, list), 'a list')
CLASS_KEYS = {'id': INT, 'mandatory-ops': INT, 'sources': TEXTS, 'doc': DOC}
BINDING_KEYS = {
    'compatible': (lambda v: _is_text(v) or _list_of(_is_text)(v), 'a string or a list of strings'),
    'driver': (lambda v: v is None or _is_text(v), 'a string or null'),
    'class': TEXT, 'sources': TEXTS, 'header': TEXT, 'data': TEXT, 'data-words': INT, 'isr': BOOL, 'early': BOOL,
    'bus': TEXT, 'on-bus': TEXT, 'spi-mem': BOOL, 'spi-mem-only': BOOL, 'partition-unit': INT, 'exclusive': TEXT, 'cells': NUMBERS,
    'dma-data': NUMBERS,
    'fields': LIST, 'ignore': TEXTS, 'doc': DOC,
}
FIELD_TYPES = {
    'name': TEXT, 'type': TEXT, 'doc': DOC, 'reg': ENTRY, 'optional': BOOL, 'phandles': TEXT, 'entry': ENTRY,
    'phandle': TEXT, 'parent': (lambda v: v is True, 'true'), 'class': TEXT, 'width': TEXT, 'bits': PAIRS, 'prop': TEXT, 'min': INT, 'max': INT,
    'enum': INTS, 'scale': NAT, 'map': PAIRS, 'cell': NAT, 'part': TEXT, 'local': BOOL, 'const': INT, 'hex': BOOL,
    'by-compatible': NUMBERS, 'of': TEXT, 'fields': LIST,
    'clock': (lambda v: v is None or ENTRY[0](v), 'the number or the name of an entry, or null'),
    'default': (lambda v: _is_int(v) or _is_text(v), 'a whole number or, with "map", a string'),
}
FIELD_KEYS = {
    'res': {'reg', 'clock', 'optional'},
    'clk': {'clock', 'optional'},
    'dev': {'phandles', 'entry', 'phandle', 'parent', 'class', 'optional'},
    'addr': {'reg', 'optional'},
    'flags': {'width', 'bits'},
    'int': {'prop', 'default', 'min', 'max', 'enum', 'scale', 'map', 'phandles', 'entry', 'cell', 'reg', 'part',
            'local', 'const', 'hex', 'by-compatible'},
    'array': {'prop', 'optional'},
    'count': {'of'},
    FLASH_CS: set(),
    'children': {'fields'},
}
# Words that no member of a structure can have as its name: C11, and the two that GCC adds.
# 구조체 멤버 이름으로 쓸 수 없는 단어다. C11 키워드와 GCC가 추가한 두 단어다.
C_WORDS = frozenset('''asm auto break case char const continue default do double else enum extern float for goto if inline int long
register restrict return short signed sizeof static struct switch typedef typeof union unsigned void volatile while'''.split())
_IDENT_RE = re.compile(r'[a-z][a-z0-9_]*\Z')
_PROP_RE = re.compile(r'[A-Za-z0-9,._+?#-]{1,31}\Z')
_CONST_RE = re.compile(r'[A-Z][A-Z0-9_]*\Z')


def near(word, known):
    found = difflib.get_close_matches(word, sorted(known), 1)
    return " (did you mean '%s'?)" % found[0] if found else ''


def _check_keys(path, what, d, allowed, types):
    """Every key is known and its value has the right JSON type. what: '' for the file as a whole."""
    for key, value in d.items():
        if key not in allowed:
            raise DtError("%s: unknown key '%s' in %s%s" % (path, key, what or 'the binding', near(key, allowed)))
        if not types[key][0](value):
            raise DtError('%s: %s"%s" must be %s' % (path, what + ': ' if what else '', key, types[key][1]))


def load_json(path, name):
    def pairs(items):
        d = dict(items)
        if len(d) != len(items):
            keys = [k for k, _ in items]
            raise DtError("%s: key '%s' is written twice" % (name, next(k for k in keys if keys.count(k) > 1)))
        return d
    try:
        return json.loads(read_text(path), object_pairs_hook=pairs)
    except (ValueError, RecursionError) as e:
        raise DtError('%s: not valid JSON: %s' % (name, e))


def _check_files(path, files, drivers_dir):
    """Names in "sources" and "header" are relative to the drivers directory of the root the binding lies in."""
    for f in files:
        if os.path.isabs(f):
            raise DtError('%s: "%s": file names are relative to the drivers directory' % (path, f))
        if drivers_dir is not None and not os.path.isfile(os.path.join(drivers_dir, f)):
            raise DtError('%s: file %s does not exist below the drivers directory' % (path, f))


def _short(path, source_dir):
    """A path as messages and comments show it: relative to the kw-rtos directory when it is inside."""
    if source_dir is None:
        return path
    full, top = os.path.abspath(path), os.path.abspath(source_dir)
    return os.path.relpath(full, top) if full.startswith(top + os.sep) else path


def _drivers_of(root, source_dir):
    """(drivers directory for the bindings of `root`, is it outside of the kw-rtos directory?)
    <x>/dts/bindings belongs to <x>/drivers; any other directory of bindings to <kw-rtos>/drivers."""
    if source_dir is None:
        return None, False
    own, full = os.path.join(os.path.abspath(source_dir), 'drivers'), os.path.abspath(root)
    top, tail = os.path.split(os.path.dirname(full))
    if tail != 'dts' or os.path.basename(full) != 'bindings' or os.path.realpath(top) == os.path.realpath(source_dir):
        return own, False
    return os.path.join(top, 'drivers'), True


# ---- classes ------------------------------------------------------------------
# 클래스
def load_classes(roots, source_dir=None):
    """classes.json: {"<class>": {"id": n, "mandatory-ops": n, "sources": [...], "doc": "..."}}.
    Exactly one of the binding directories has the file. source_dir: the kw-rtos directory; None: files are not looked for."""
    for root in roots:
        if not os.path.isdir(root):
            raise DtError('binding directory %s does not exist' % root)
    found = [p for p in (os.path.join(r, 'classes.json') for r in roots) if os.path.isfile(p)]
    if len(found) != 1:
        raise DtError('expected exactly one classes.json in %s, found %d' % (', '.join(roots), len(found)))
    path = _short(found[0], source_dir)
    data = load_json(found[0], path)
    if not isinstance(data, dict):
        raise DtError('%s: the classes are a JSON object: {"<class>": {...}, ...}' % path)
    ids = {}
    for name, c in data.items():
        if not re.fullmatch(r'[a-z][a-z0-9_]{0,11}', name):
            raise DtError("%s: class name '%s': 1 to 12 characters from [a-z0-9_], starting with a letter" % (path, name))
        if not isinstance(c, dict):
            raise DtError("%s: class '%s' must be a JSON object" % (path, name))
        _check_keys(path, "class '%s'" % name, c, CLASS_KEYS, CLASS_KEYS)
        if 'id' not in c or not 0 <= c['id'] <= 254 or (c['id'] == 0) != (name == 'none'):
            raise DtError("%s: class '%s' needs \"id\": 1..254 (0 is reserved for class \"none\")" % (path, name))
        if c['id'] in ids:
            raise DtError("%s: classes '%s' and '%s' have the same id %d" % (path, ids[c['id']], name, c['id']))
        ids[c['id']] = name
        # A class without a mandatory operation would accept a driver without a table; the table of a device that waits for
        # its driver has 16 entries (KW_API_NONE_OPS in kw/device.h).
        # 필수 연산이 없는 클래스는 테이블 없는 드라이버도 허용하게 된다. 드라이버를 기다리는 장치의 테이블에는 항목이
        # 16개다(kw/device.h의 KW_API_NONE_OPS).
        low, high = (0, 0) if name == 'none' else (1, 16)
        if not low <= c.setdefault('mandatory-ops', 0) <= high:
            raise DtError("%s: class '%s': \"mandatory-ops\" must be %s" % (path, name, '1..16' if high else '0: class "none" has no operations'))
        c.setdefault('sources', [])
        _check_files(path, c['sources'], os.path.join(source_dir, 'drivers') if source_dir is not None else None)
    if 'none' not in data:
        raise DtError('%s: class "none" (id 0) is missing' % path)
    return data


def _check_unique(path, name, key, pairs):
    first = [p[0] for p in pairs]
    for text in first:
        if first.count(text) > 1:
            raise DtError("%s: field '%s': \"%s\" has \"%s\" twice" % (path, name, key, text))


def _check_range(path, name, f):
    """The numbers of the binding itself: limits within the type, fixed values and defaults within the limits."""
    ctype, _, low, high = INT_TYPES[f['type']]
    for key in ('min', 'max', 'enum'):
        for v in f.get(key, []) if key == 'enum' else [f[key]] if key in f else []:
            if not low <= v <= high:
                raise DtError("%s: field '%s': \"%s\" %d does not fit in %s" % (path, name, key, v, ctype))
    low, high = f.get('min', low), f.get('max', high)
    if low > high:
        raise DtError("%s: field '%s': \"min\" %d is larger than \"max\" %d" % (path, name, low, high))
    values = [(key, f[key]) for key in ('const', 'default') if _is_int(f.get(key))]
    for key, v in values + [('by-compatible', v) for v in f.get('by-compatible', {}).values()]:
        if not low <= v <= high or v not in f.get('enum', [v]):
            raise DtError("%s: field '%s': \"%s\" %d is not a value that the field can have (%s, %s)"
                          % (path, name, key, v, ctype, 'one of %s' % f['enum'] if 'enum' in f else '%d..%d' % (low, high)))


# ---- fields -> members ----------------------------------------------------------
# 필드에서 멤버로 변환
def _field_layout(path, prefix, fields, consts, compats, row=False):
    """Validate one field list. Returns the members in C order; appends (name, value)
    pairs of generated constants to consts. prefix: '<driver>', or '<driver>_<table>' for a row.
    compats: the compatible strings of the binding."""
    members, seen = [], set()
    up = prefix.upper()
    for f in fields:
        if not isinstance(f, dict) or 'name' not in f or 'type' not in f:
            raise DtError('%s: every entry of "fields" needs "name" and "type"' % path)
        name, typ = f['name'], f['type']
        if not isinstance(name, str) or not _IDENT_RE.match(name):
            raise DtError("%s: field name '%s' must be a lower-case C identifier" % (path, name))
        if name in C_WORDS:
            raise DtError("%s: field name '%s' is a word of the C language" % (path, name))
        if name in seen:
            raise DtError("%s: field '%s' is listed twice" % (path, name))
        seen.add(name)
        typ = typ if isinstance(typ, str) else json.dumps(typ)
        kind = (typ if typ in PTR_TYPES or typ in ('flags', 'count', 'children', FLASH_CS) else 'array' if typ in ARRAY_TYPES
                else 'int' if typ in INT_TYPES else None)
        if kind is None:
            raise DtError("%s: field '%s' has unknown type '%s' (allowed: %s)"
                          % (path, name, typ, ', '.join(list(PTR_TYPES) + ['flags'] + list(INT_TYPES) + list(ARRAY_TYPES)
                                                        + ['count', 'children', FLASH_CS])))
        if row and kind in ('res', 'array', 'count', 'children', FLASH_CS):
            raise DtError("%s: field '%s': type '%s' is not possible in a row of a \"children\" table" % (path, name, typ))
        _check_keys(path, "field '%s'" % name, f, FIELD_KEYS[kind] | {'name', 'type', 'doc'}, FIELD_TYPES)
        for key in ('prop', 'phandle', 'phandles'):
            if key in f and not _PROP_RE.match(f[key]):
                raise DtError("%s: field '%s': \"%s\" is no property name: '%s'" % (path, name, key, f[key]))
        if kind == 'flags':
            width = f.get('width', 'u32')
            if width not in ('u8', 'u16', 'u32'):
                raise DtError("%s: field '%s': \"width\" must be u8, u16 or u32" % (path, name))
            bits = f.get('bits')
            if not bits or len(bits) > {'u8': 8, 'u16': 16, 'u32': 32}[width]:
                raise DtError("%s: field '%s': \"bits\" must be a list of 1 to %s [property, NAME] pairs"
                              % (path, name, width[1:]))
            pre = '%s_F_' % up if name == 'flags' else '%s_%s_' % (up, name.upper())
            for i, pair in enumerate(bits):
                if not _CONST_RE.match(pair[1]):
                    raise DtError("%s: field '%s': each entry of \"bits\" is [\"property-name\", \"CONSTANT\"]" % (path, name))
                consts.append((pre + pair[1], 1 << i))
            _check_unique(path, name, 'bits', bits)
            f['_prefix'] = pre
            ctype, rank = INT_TYPES[width][0], INT_TYPES[width][1]
        elif kind == 'int':
            ctype, rank = INT_TYPES[typ][0], INT_TYPES[typ][1]
            sources = [k for k in ('prop', 'phandles', 'reg', 'const', 'by-compatible') if k in f]
            if len(sources) != 1:
                raise DtError("%s: field '%s' needs exactly one source: \"prop\", \"phandles\", \"reg\", \"const\" or "
                              "\"by-compatible\"" % (path, name))
            table = f.get('by-compatible', {})
            for c in compats if table else ():
                if c not in table:
                    raise DtError("field '%s' of %s: \"by-compatible\" has no entry for \"%s\"" % (name, path, c))
            for c in table:
                if c not in compats:
                    raise DtError("field '%s' of %s: \"by-compatible\" has an entry for \"%s\", which is no compatible string "
                                  "of this binding%s" % (name, path, c, near(c, compats)))
            if 'part' in f and f['part'] != 'size':
                raise DtError("%s: field '%s': \"part\" can only be \"size\"" % (path, name))
            if isinstance(f.get('default', 0), int) == ('map' in f and 'default' in f):
                raise DtError("%s: field '%s': \"default\" is a number, or with \"map\" one of its strings" % (path, name))
            if 'map' in f:
                if 'prop' not in f or not f['map']:
                    raise DtError("%s: field '%s': \"map\" is a list of [\"string value\", \"CONSTANT\"] pairs for a \"prop\"" % (path, name))
                pre = '%s_%s_' % (up, name.upper())
                for i, pair in enumerate(f['map']):
                    if not _CONST_RE.match(pair[1]):
                        raise DtError("%s: field '%s': each entry of \"map\" is [\"string value\", \"CONSTANT\"]" % (path, name))
                    consts.append((pre + pair[1], i))
                _check_unique(path, name, 'map', f['map'])
                f['_prefix'] = pre
            if 'phandles' in f and 'cell' not in f:
                raise DtError("%s: field '%s': a number taken from \"phandles\" needs \"cell\"" % (path, name))
            _check_range(path, name, f)
        elif kind == 'count':
            ctype, rank = 'uint16_t', 2
        elif kind == FLASH_CS:
            ctype, rank = 'uint8_t', 3
        elif kind == 'array':
            if 'prop' not in f:
                raise DtError("%s: field '%s' needs \"prop\": the property that holds the numbers" % (path, name))
            ctype, rank = 'const %s *' % INT_TYPES[ARRAY_TYPES[typ]][0], 0
        elif kind == 'children':
            if not f.get('fields'):
                raise DtError("%s: field '%s' needs \"fields\": the members of one row" % (path, name))
            f['_row'] = _field_layout(path, '%s_%s' % (prefix, name), f['fields'], consts, compats, row=True)
            f['_rowtype'] = 'struct %s_%s_row' % (prefix, name)
            ctype, rank = 'const %s *' % f['_rowtype'], 0
        else:
            ctype, rank = PTR_TYPES[typ], 0
            if typ == 'dev':
                if len([k for k in ('phandles', 'phandle', 'parent') if k in f]) != 1:
                    raise DtError("%s: field '%s' needs exactly one of \"phandles\", \"phandle\" or "
                                  "\"parent\": true" % (path, name))
                if 'class' not in f:
                    raise DtError("%s: field '%s' needs \"class\": the class of the device it points to" % (path, name))
            if typ == 'addr' and 'reg' not in f:
                raise DtError("%s: field '%s' needs \"reg\": index or name of the register block" % (path, name))
            if typ == 'clk' and f.get('clock') is None:
                raise DtError("%s: field '%s' needs \"clock\": index or name of the entry in 'clocks'" % (path, name))
        if kind in TABLE_KINDS and name in ('cfg', 'data', 'state'):
            raise DtError("%s: a table cannot be called '%s': the generated objects use that name" % (path, name))
        f['_kind'], f['_ctype'], f['_rank'] = kind, ctype, rank
        members.append(f)
    tables = [m['name'] for m in members if m['_kind'] in TABLE_KINDS]
    for m in members:
        if m['_kind'] == 'count' and m.get('of') not in tables:
            raise DtError("%s: field '%s': \"of\" must name an array or children field of this binding" % (path, m['name']))
    # Member order: pointer-sized members, then 32-bit, 16-bit, 8-bit; inside a
    # group the order of the binding. No padding between members on any target.
    # 멤버는 포인터 크기, 32비트, 16비트, 8비트 순으로 배치하고 같은 그룹에서는 바인딩의 순서를 따른다. 어떤 타깃에서도 멤버
    # 사이에 패딩이 없다.
    return sorted(members, key=lambda m: m['_rank'])


def id_text(b):
    """The layout signature of a binding (frozen binary interface)."""
    sig = ['%s\n' % SIG_VERSION, 'compatible=%s\n' % b['compatible'][0], 'class=%s\n' % b['class'],
           'data-words=%d\n' % b['data-words']]
    sig += ['%s %s;\n' % (m['_ctype'], m['name']) for m in b['_members']]
    for t in b['_members']:
        if t['_kind'] == 'children':
            sig += ['row=%s\n' % t['name']] + ['%s %s;\n' % (m['_ctype'], m['name']) for m in t['_row']]
    sig += ['%s=%d\n' % kv for kv in b['_consts']]
    return ''.join(sig)


def load_bindings(roots, classes, source_dir=None):
    """compatible string -> binding dict. One file <root>/<class>/<driver>.json per driver.
    source_dir: the kw-rtos directory; None: the files that bindings name are not looked for."""
    out, drivers = {}, {}
    for root in roots:
        drivers_dir, outside = _drivers_of(root, source_dir)
        for sub in sorted(os.listdir(root)):
            path = os.path.join(root, sub)
            if not os.path.isdir(path):
                if sub.endswith('.json') and sub != 'classes.json':
                    raise DtError('%s: a binding file belongs into the directory of its class' % _short(path, source_dir))
                continue
            for fn in sorted(os.listdir(path)):
                if fn.endswith('.json'):
                    b = load_json(os.path.join(path, fn), _short(os.path.join(path, fn), source_dir))
                    _load_one(b, _short(os.path.join(path, fn), source_dir), sub, fn[:-5], classes, drivers_dir, out, drivers)
                    b['_drivers'], b['_outside'] = drivers_dir, outside
                    b['_sources'] = [os.path.normpath(os.path.join(drivers_dir, s)) if outside else s for s in b.get('sources', [])]
    ids = {}
    for b in out.values():
        if b['driver'] is None:
            continue
        other = ids.setdefault(b['_id'], b)
        if other is not b:
            raise DtError('compatible ids collide: drivers "%s" and "%s" both give 0x%08x: change one field name'
                          % (other['driver'], b['driver'], b['_id']))
    return out


def _load_one(b, path, subdir, stem, classes, drivers_dir, out, drivers):
    if not isinstance(b, dict):
        raise DtError('%s: a binding is a JSON object' % path)
    _check_keys(path, '', b, BINDING_KEYS, BINDING_KEYS)
    for key in ('compatible', 'driver'):
        if key not in b:
            raise DtError("%s: binding has no '%s' entry" % (path, key))
    compats = b['compatible'] if isinstance(b['compatible'], list) else [b['compatible']]
    if not compats:
        raise DtError('%s: "compatible" is empty' % path)
    for c in compats:
        if compats.count(c) > 1:
            raise DtError('%s: "compatible" has "%s" twice' % (path, c))
    b['compatible'], drv = compats, b['driver']
    if drv is None:
        # Hardware that is described but needs no driver object.
        # 설명은 있지만 드라이버 객체가 필요 없는 하드웨어
        _check_keys(path, 'a binding without a driver', b, {'compatible', 'driver', 'doc'}, BINDING_KEYS)
        b['class'] = 'none'
    else:
        if not _IDENT_RE.match(drv):
            raise DtError("%s: \"driver\" must be a lower-case C identifier or null" % path)
        if drv in drivers:
            raise DtError('driver "%s" is defined by %s and by %s' % (drv, path, drivers[drv]))
        drivers[drv] = path
        if stem != drv:
            raise DtError('%s: the binding of driver "%s" must be called %s.json' % (path, drv, drv))
        b.setdefault('class', 'none')
        if b['class'] not in classes:
            raise DtError("%s: unknown class '%s'%s" % (path, b['class'], near(b['class'], classes)))
        b.setdefault('fields', [])
        b.setdefault('sources', [])
        b.setdefault('data-words', 0)
        if 'data' in b and 'header' not in b:
            raise DtError('%s: "data" needs "header": the file that declares %s' % (path, b['data']))
        if not 0 <= b['data-words'] <= 4096:
            raise DtError('%s: "data-words" must be 0..4096' % path)
        if not 1 <= b.get('partition-unit', 1) <= 1 << 20:
            raise DtError('%s: "partition-unit" must be 1..1048576' % path)
        if 'exclusive' in b and not re.fullmatch(r'[a-z][a-z0-9-]*', b['exclusive']):
            raise DtError('%s: "exclusive" is the name of a group: lower-case letters, digits and \'-\'' % path)
        _check_files(path, b['sources'] + ([b['header']] if 'header' in b else []), drivers_dir)
        b['_consts'] = []
        b['_members'] = _field_layout(path, drv, b['fields'], b['_consts'], compats)
        for m in [m for t in b['_members'] for m in [t] + t.get('_row', [])]:
            if m.get('class', 'none') not in classes:
                raise DtError("%s: field '%s': unknown class '%s'%s" % (path, m['name'], m['class'], near(m['class'], classes)))
        found = len([m for m in b['_members'] if m['_kind'] == FLASH_CS])
        if b.get('bus') == 'spi' and found != 1:
            raise DtError('%s: a controller with "bus": "spi" needs exactly one field of type "%s", this one has %d: its driver checks '
                          'with it that nobody but the driver of a flash selects that flash (KW_SPI_ISSUE of kw/drivers/spi.h)'
                          % (path, FLASH_CS, found))
        if b.get('bus') != 'spi' and found:
            raise DtError('%s: a field of type "%s" is for a controller with "bus": "spi"' % (path, FLASH_CS))
        entries = {m['entry'] for m in b['_members'] if m.get('phandles') == 'dmas' and isinstance(m.get('entry'), str)}
        for name, off in b.get('dma-data', {}).items():
            if b.get('bus') != 'spi' or name not in entries or name not in DMA_DATA_DIRS:
                raise DtError('%s: "dma-data": "%s": the key is for a controller with "bus": "spi" and names entries of \'dmas\' that a field '
                              'takes, one of %s' % (path, name, ', '.join('"%s"' % n for n in DMA_DATA_DIRS)))
            if off < 0 or off % 4:
                raise DtError('%s: "dma-data": "%s": %d is no offset of a register of 32 bits' % (path, name, off))
        names = [n for n, _ in b['_consts']] + [max_name(b, m) for m in b['_members'] if m['_kind'] == 'children']
        if len(set(names)) != len(names):
            raise DtError('%s: two generated constants have the same name' % path)
        b['_id'] = id32(b'kwdev\0' + id_text(b).encode('ascii'))
        if b['_id'] == 0:
            raise DtError('%s: the id of driver "%s" is 0: change one field name' % (path, drv))
    if b['class'] != subdir:
        raise DtError('%s: class \'%s\' does not match the directory \'%s\': move the file to %s/' % (path, b['class'], subdir, b['class']))
    for c in compats:
        if c in out:
            raise DtError('compatible "%s" has two bindings: %s and %s' % (c, out[c]['_file'], path))
        out[c] = b
    b['_file'] = path


# ---- generated headers that follow from the bindings alone -------------------------
# 바인딩만으로 생성하는 헤더
def _struct(name, members):
    o = ['%s {' % name]
    for m in members:
        decl = '%s%s%s;' % (m['_ctype'], '' if m['_ctype'].endswith('*') else ' ', m['name'])
        o.append('    %-35s /* %s */' % (decl, _member_comment(m)))
    return o + ['};', '']


def max_name(b, m):
    """Name of the constant with the number of rows of the largest table of a children member."""
    return '%s_%s_MAX' % (b['driver'].upper(), m['name'].upper())


def may_use_dma(b):
    """The binding leaves it to the board whether its devices have a DMA controller."""
    return any(m['_kind'] == 'dev' and m.get('phandles') == 'dmas' and m.get('optional') for m in b['_members'])


def is_spi_bus(b):
    """The binding is that of an SPI controller, which has to know the chip selects that belong to a flash."""
    return any(m['_kind'] == FLASH_CS for m in b['_members'])


def emit_dtcfg(b, rows=None, image=None, any_dma=False, any_flash_cs=False, closed=None):
    """Text of kw/dtcfg/<driver>.h. Without `rows`: everything that follows from the binding alone. rows: {children member:
    most rows of a device of the image}, any_dma: a device of the image has a DMA controller, any_flash_cs: a chip select of one
    belongs to a flash, closed: (first, last address) of the register blocks that are closed to DMA: the file of one image, which is
    found before the common one."""
    drv, up = b['driver'], b['driver'].upper()
    tables = [m for m in b['_members'] if m['_kind'] == 'children']
    o = ['/* GENERATED by kwdtgen.py from %s/%s.json%s. Do not edit. */' % (b['class'], drv, OF_IMAGE % image if rows is not None else ''),
         '#ifndef KW_DTCFG_%s_H' % up, '#define KW_DTCFG_%s_H' % up, '', '#include <kw/device.h>', '',
         '/* Id of "%s" and of the layout of struct %s_cfg below. */' % (b['compatible'][0], drv),
         '#define KW_DT_COMPAT_%s 0x%08xu' % (up, b['_id'])]
    if b['data-words']:
        o += ['/* Words of per-device data the firmware reserves when this driver is a loadable module. */',
              '#define KW_DT_DATA_WORDS_%s %du' % (up, b['data-words'])]
    o.append('')
    if b['_consts']:
        width = max(len(n) for n, _ in b['_consts'])
        o += ['#define %-*s 0x%08xu' % (width, n, v) for n, v in b['_consts']]
        o.append('')
    if tables and rows is None:
        o += ['/* %s: only in the file of this name that an image has of its own. A loadable'
              % ', '.join(max_name(b, m) for m in tables),
              ' * driver has none: it serves images with other tables. */', '']
    elif tables:
        o.append('/* Rows of the largest table of a device of this image, at least 1. */')
        o += ['#define %s %du' % (max_name(b, m), max(1, rows.get(m['name'], 0))) for m in tables] + ['']
    if may_use_dma(b) and rows is None:
        o += ['/* %s_ANY_DMA: only in the file of this name that an image has of its own. */' % up, '']
    elif may_use_dma(b):
        o += ['/* 1: a device of this image has a DMA controller. */', '#define %s_ANY_DMA %d' % (up, any_dma), '']
    if is_spi_bus(b) and rows is None:
        o += ['/* %s_ANY_FLASH_CS: only in the file of this name that an image has of its own. */' % up, '']
    elif is_spi_bus(b):
        o += ['/* 1: a chip select of a device of this image belongs to a flash. For KW_SPI_ISSUE() of kw/drivers/spi.h. */',
              '#define %s_ANY_FLASH_CS %d' % (up, any_flash_cs), '']
    if b['class'] == 'dma' and rows is None:
        o += ['/* %s_ANY_CLOSED: only in the file of this name that an image has of its own. A loadable driver has no check: it is refused' % up,
              ' * in an image with a register block that is closed to DMA. */', '#ifdef KW_MODULE_BUILD',
              '#define %s_ANY_CLOSED 0' % up, '#endif', '']
    elif b['class'] == 'dma':
        o += ['/* 1: this image has register blocks that are closed to DMA; they lie between these two addresses, which belong to them. For',
              ' * KW_DMA_ISSUE() of kw/drivers/dma.h. */', '#define %s_ANY_CLOSED %d' % (up, closed is not None),
              '#define %s_CLOSED_LO  0x%08xu' % (up, closed[0] if closed else 0), '#define %s_CLOSED_HI  0x%08xu' % (up, closed[1] if closed else 0), '']
    for t in tables:
        o += _struct(t['_rowtype'], t['_row'])
    if b['_members']:
        o += _struct('struct %s_cfg' % drv, b['_members'])
    o += ['#if KW_CFG_DRIVER_MODEL', 'extern const struct kw_driver kw_drv_%s;' % drv]
    if b['class'] != 'none':        # that class has no operations; the type may stay incomplete here
                                    # 이 클래스는 연산이 없어 여기서는 불완전한 형식으로 남겨도 된다.
        o.append('extern const struct kw_%s_ops %s_api;' % (b['class'], drv))
    o.append('#endif')
    o += ['', '#endif /* KW_DTCFG_%s_H */' % up, '']
    return '\n'.join(o)


def _member_comment(m):
    k = m['_kind']
    if k == 'res':
        clock = m.get('clock', 0)
        return 'reg %s; %s' % (json.dumps(m.get('reg', 0)),
                               'no clock' if clock is None else 'clocks %s' % json.dumps(clock))
    if k == 'clk':
        return 'clocks %s' % json.dumps(m['clock'])
    if k == 'dev':
        where = ('parent bus' if m.get('parent') else m['phandle'] if 'phandle' in m
                 else '%s %s' % (m['phandles'], json.dumps(m.get('entry', 0))))
        return '%s (class %s)%s' % (where, m['class'], ', NULL if absent' if m.get('optional') else '')
    if k == 'addr':
        return 'reg %s' % json.dumps(m['reg'])
    if k == 'flags':
        return '%s*' % m['_prefix']
    if k == 'array':
        return '%s%s' % (m['prop'], ', NULL if absent' if m.get('optional') else '')
    if k == 'count':
        return 'number of elements of %s' % m['of']
    if k == FLASH_CS:
        return 'chip selects that belong to a flash: bit n = line n'
    if k == 'children':
        return 'one row per child node, row number = its unit address; NULL if none'
    if 'const' in m:
        return 'always %s' % m['const']
    if 'by-compatible' in m:
        return 'by compatible: ' + ', '.join('"%s" %d' % kv for kv in m['by-compatible'].items())
    if 'map' in m:
        return '%s: %s*' % (m['prop'], m['_prefix'])
    if 'prop' in m:
        text = m['prop']
        if m.get('scale', 1) != 1:
            text += ' x %d' % m['scale']
        if 'default' in m:
            text += ', default %s' % m['default']
        if 'min' in m or 'max' in m:
            text += ', %s..%s' % (m.get('min', ''), m.get('max', ''))
        if 'enum' in m:
            text += ': ' + ', '.join(str(x) for x in m['enum'])
        return text
    if 'phandles' in m:
        return '%s %s, number %d' % (m['phandles'], json.dumps(m.get('entry', 0)), m['cell'])
    return 'reg %s%s' % (json.dumps(m['reg']), ' size' if m.get('part') == 'size' else '')


def emit_class_header(classes):
    o = ['/* GENERATED by kwdtgen.py from classes.json. Do not edit.',
         ' * Class numbers are binary interface: never renumber, only add. */',
         '#ifndef KW_CLASS_H', '#define KW_CLASS_H', '']
    for name, c in sorted(classes.items(), key=lambda kv: kv[1]['id']):
        o.append('#define %-20s %du' % ('KW_CLASS_' + name.upper(), c['id']))
    o += ['', '#endif /* KW_CLASS_H */', '']
    return '\n'.join(o)
