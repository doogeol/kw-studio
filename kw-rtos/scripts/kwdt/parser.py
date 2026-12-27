"""Parser of the DTS subset (a strict subset of what dtc accepts)."""
import difflib
import re

from . import DtError
from .source import Source, expand_includes
from .tree import Node, Prop, Ref

MASK64 = (1 << 64) - 1
MAX_DEPTH = 48          # of nodes and parentheses: the parser calls itself for each, and Python has a limit
                        # 노드와 괄호마다 파서가 재귀 호출되며 Python에는 한도가 있다.
_NAME_CHARS = frozenset('abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789,._+*#?@-')
_LABEL_RE = re.compile(r'[A-Za-z_][A-Za-z0-9_]*')
_NODE_NAME_RE = re.compile(r'[A-Za-z][A-Za-z0-9,._+-]{0,30}\Z')
_UNIT_RE = re.compile(r'[A-Za-z0-9,._+-]+\Z')
_PROP_NAME_RE = re.compile(r'[A-Za-z0-9,._+?#-]{1,31}\Z')
_INT_RE = re.compile(r'(0[xX][0-9a-fA-F]+|[0-9]+)(ULL|UL|LL|U|L)?(?![A-Za-z0-9_])')
_HEX2_RE = re.compile(r'[0-9a-fA-F]{2}')
_CPP_WORDS = frozenset('#include #define #undef #if #ifdef #ifndef #elif #else #endif #pragma #error #warning'.split())
_UNSUPPORTED = {
    '/memreserve/': 'no DTB is produced, so a memory reservation has no meaning here: describe the region as a node',
    '/plugin/': 'overlay plug-in files are not supported: use "&label { ... };" in a later file instead',
    '/omit-if-no-ref/': 'not needed: nodes without an enabled driver are left out anyway',
    '/incbin/': 'binary includes are not supported',
}
_OPS = ['||', '&&', '==', '!=', '<=', '>=', '<<', '>>', '|', '^', '&', '<', '>', '+', '-', '*', '/', '%']
_LEVELS = [['||'], ['&&'], ['|'], ['^'], ['&'], ['==', '!='], ['<', '>', '<=', '>='], ['<<', '>>'],
           ['+', '-'], ['*', '/', '%']]


class Parser:
    def __init__(self, src):
        self.src, self.s, self.p = src, src.text, 0
        self.root = Node('/', None, src.loc(0))
        self.depth = 0                  # of nodes, and of operands inside an expression
                                        # 노드와 식 안 피연산자의 깊이
        self.root.created = []          # every node ever written, in the order of the text, deleted ones too
                                        # 삭제한 노드를 포함해 작성된 모든 노드를 텍스트 순서대로 둔다.
        self.labels = {}
        self.refs = []

    # -- low level ---------------------------------------------------------
    # 저수준 처리
    def loc(self, p=None):
        return self.src.loc(self.p if p is None else p)

    def err(self, msg, p=None):
        raise DtError(msg, self.loc(p))

    def ws(self):
        s, n = self.s, len(self.s)
        while self.p < n:
            c = s[self.p]
            if c in ' \t\r\n':
                self.p += 1
            elif s.startswith('/*', self.p):
                j = s.find('*/', self.p + 2)
                if j < 0:
                    self.err('comment opened with /* is never closed')
                self.p = j + 2
            elif s.startswith('//', self.p):
                j = s.find('\n', self.p)
                self.p = n if j < 0 else j
            else:
                break

    def at(self, lit):
        self.ws()
        return self.s.startswith(lit, self.p)

    def eat(self, lit):
        if self.at(lit):
            self.p += len(lit)
            return True
        return False

    def found(self):
        self.ws()
        if self.p >= len(self.s):
            return 'the end of the file'
        m = re.compile(r'[A-Za-z0-9_,.+#?@-]+|.').match(self.s, self.p)
        return "'%s'" % m.group(0)

    def expect(self, lit, after=''):
        if not self.eat(lit):
            self.err("expected '%s'%s, found %s" % (lit, after, self.found()))

    def name(self):
        self.ws()
        start = self.p
        while self.p < len(self.s) and self.s[self.p] in _NAME_CHARS:
            self.p += 1
        if self.p == start:
            self.err('expected a node or property name, found %s' % self.found())
        return self.s[start:self.p]

    def check_unsupported(self):
        for word, why in _UNSUPPORTED.items():
            if self.at(word):
                self.err('%s is not supported (%s)' % (word, why))

    def cpp_hint(self, tok, start):
        if tok in _CPP_WORDS:
            self.err("C preprocessor directive '%s' found: run this file through the C preprocessor "
                     "first (cc -E -x assembler-with-cpp -nostdinc -undef), or use /include/" % tok, start)

    # -- labels and references --------------------------------------------
    # 레이블과 참조
    def add_label(self, label, node, start):
        if len(label) > 31:
            self.err("label '%s' is longer than 31 characters" % label, start)
        other = self.labels.get(label)
        if other is not None and other is not node:
            self.err("label '%s' is already used by %s (%s:%d)"
                     % (label, other.path(), other.loc[0], other.loc[1]), start)
        self.labels[label] = node
        if label not in node.labels:
            node.labels.append(label)

    def ref(self):
        start = self.p
        self.p += 1                                   # the '&'
                                                      # '&' 문자
        if self.s.startswith('{', self.p):
            j = self.s.find('}', self.p)
            if j < 0 or '\n' in self.s[self.p:j]:
                self.err("'&{' without a closing '}'", start)
            path = self.s[self.p + 1:j]
            self.p = j + 1
            r = Ref('path', path, self.loc(start))
        else:
            m = _LABEL_RE.match(self.s, self.p)
            if not m:
                self.err("expected a label or {/path} after '&', found %s" % self.found(), start)
            self.p = m.end()
            r = Ref('label', m.group(0), self.loc(start))
        return r

    def lookup(self, r):
        if r.kind == 'label':
            node = self.labels.get(r.target)
            if node is None:
                near = difflib.get_close_matches(r.target, list(self.labels), 1)
                raise DtError("label '%s' is not defined%s" % (
                    r.target, " (did you mean '%s'?)" % near[0] if near else ''), r.loc)
            return node
        if not r.target.startswith('/'):
            raise DtError("path reference '&{%s}' must start with '/'" % r.target, r.loc)
        node = self.root
        for part in [x for x in r.target.split('/') if x]:
            nxt = node.children.get(part)
            if nxt is None:
                near = difflib.get_close_matches(part, list(node.children), 1)
                raise DtError("path '%s' does not exist: %s has no child '%s'%s" % (
                    r.target, node.path(), part, " (did you mean '%s'?)" % near[0] if near else ''), r.loc)
            node = nxt
        return node

    def delete_node(self, node, start):
        if node.parent is None:
            self.err('the root node cannot be deleted', start)
        del node.parent.children[node.name]
        for n in node.walk():
            for lab in n.labels:
                self.labels.pop(lab, None)

    # -- file level --------------------------------------------------------
    # -- 파일 수준 --------------------------------------------------------
    def parse(self):
        self.ws()
        if not self.at('/dts-v1/'):
            tok_start = self.p
            if self.p < len(self.s) and self.s[self.p] == '#':
                self.cpp_hint(self.name(), tok_start)
            self.p = tok_start
            self.err("the file must start with '/dts-v1/;' (found %s)" % self.found())
        while self.eat('/dts-v1/'):
            self.expect(';', " after '/dts-v1/'")
            self.check_unsupported()
        seen_root = False
        while True:
            self.ws()
            if self.p >= len(self.s):
                break
            start = self.p
            self.check_unsupported()
            if self.at('/dts-v1/'):
                self.err("'/dts-v1/;' is only allowed before the first node")
            if self.eat('/delete-node/'):
                self.ws()
                if not self.at('&'):
                    self.err("at file level /delete-node/ takes a reference: /delete-node/ &label;")
                node = self.lookup(self.ref())
                self.expect(';', ' after /delete-node/ &label')
                self.delete_node(node, start)
                continue
            if self.at('/delete-property/'):
                self.err('/delete-property/ is only allowed inside a node')
            if self.s[self.p] == '/':
                self.p += 1
                if not self.at('{'):
                    self.err("expected '{' after '/' (root node), found %s" % self.found())
                seen_root = True
                self.body(self.root)
                self.expect(';', " after '}'")
                continue
            labels = []
            while not self.at('&'):
                tok_start = self.p
                tok = self.name()
                self.cpp_hint(tok, tok_start)
                if not self.s.startswith(':', self.p) or not _LABEL_RE.fullmatch(tok):
                    self.err("expected '/ { ... };', '&label { ... };' or '/delete-node/ &label;' "
                             "at file level, found '%s'" % tok, tok_start)
                self.p += 1
                labels.append((tok, tok_start))
            node = self.lookup(self.ref())
            for lab, lab_start in labels:
                self.add_label(lab, node, lab_start)
            if not self.at('{'):
                self.err("expected '{' after a node reference at file level, found %s" % self.found())
            self.body(node)
            self.expect(';', " after '}'")
        if not seen_root and not self.root.children and not self.root.props:
            raise DtError("the file defines no root node '/ { ... };'", self.loc(0))
        for n in self.root.walk():              # only what is still in the tree: deleted and overridden text is gone
                                                # 트리에 남은 내용만 본다. 삭제하거나 덮어쓴 내용은 이미 빠졌다.
            for p in n.props.values():
                p.node = n
                for c in p.comps:
                    for r in ([c[1]] if c[0] == 'path' else c[2] if c[0] == 'cells' else []):
                        if isinstance(r, Ref):
                            r.node = self.lookup(r)
        return self.root

    # -- node body ---------------------------------------------------------
    # -- 노드 본문 --------------------------------------------------------
    def body(self, node):
        self.deeper(node.loc)
        self.node_body(node)
        self.depth -= 1

    def deeper(self, loc=None):
        self.depth += 1
        if self.depth > MAX_DEPTH:
            raise DtError('more than %d nodes or parentheses inside each other' % MAX_DEPTH, loc or self.loc())

    def node_body(self, node):
        self.expect('{')
        seen_props, seen_nodes, in_nodes = set(), set(), False
        while True:
            self.ws()
            if self.p >= len(self.s):
                self.err("missing '}' for node %s opened at %s:%d" % (node.path(), node.loc[0], node.loc[1]))
            if self.eat('}'):
                return
            start = self.p
            self.check_unsupported()
            if self.eat('/delete-property/'):
                nm = self.name()
                self.expect(';', ' after /delete-property/ name')
                if in_nodes:
                    self.err('/delete-property/ must come before the child nodes of %s' % node.path(), start)
                if nm not in node.props:
                    self.err("/delete-property/ %s: node %s has no such property" % (nm, node.path()), start)
                del node.props[nm]
                continue
            if self.eat('/delete-node/'):
                nm = self.name()
                self.expect(';', ' after /delete-node/ name')
                in_nodes = True
                if nm not in node.children:
                    self.err("/delete-node/ %s: node %s has no such child" % (nm, node.path()), start)
                self.delete_node(node.children[nm], start)
                continue
            for word in ('/bits/', '/include/', '/dts-v1/'):
                if self.at(word):
                    self.err("%s is not allowed here" % word)
            labels = []
            while True:
                tok_start = self.p
                tok = self.name()
                if self.s.startswith(':', self.p):
                    if not _LABEL_RE.fullmatch(tok):
                        self.err("'%s' is not a valid label (letters, digits and '_', not starting "
                                 "with a digit)" % tok, tok_start)
                    self.p += 1
                    labels.append((tok, tok_start))
                    continue
                break
            self.ws()
            c = self.s[self.p:self.p + 1]
            if c == '{':
                in_nodes = True
                base, _, unit = tok.partition('@')
                if not _NODE_NAME_RE.match(base):
                    self.err("bad node name '%s': 1 to 31 characters from [A-Za-z0-9,._+-], "
                             "starting with a letter" % base, tok_start)
                if '@' in tok and not _UNIT_RE.match(unit):
                    self.err("bad unit address in node name '%s'" % tok, tok_start)
                if tok in seen_nodes:
                    self.err("node '%s' is defined twice inside the same { } of %s" % (tok, node.path()), tok_start)
                seen_nodes.add(tok)
                child = node.children.get(tok)
                if child is None:
                    child = Node(tok, node, self.loc(tok_start))
                    node.children[tok] = child
                    self.root.created.append(child)
                for lab, lab_start in labels:
                    self.add_label(lab, child, lab_start)
                self.body(child)
                self.expect(';', " after '}'")
            elif c in ('=', ';'):
                if in_nodes:
                    self.err("property '%s' comes after a child node: inside a node, properties must "
                             "be written before child nodes" % tok, tok_start)
                if labels:
                    self.err("labels on properties are not supported", labels[0][1])
                if not _PROP_NAME_RE.match(tok):
                    self.err("bad property name '%s': 1 to 31 characters from [A-Za-z0-9,._+?#-]" % tok, tok_start)
                if tok in seen_props:
                    self.err("property '%s' is defined twice inside the same { } of %s" % (tok, node.path()), tok_start)
                seen_props.add(tok)
                prop = Prop(tok, self.loc(tok_start))
                if self.eat('='):
                    prop.comps = self.value()
                self.expect(';', " at the end of property '%s'" % tok)
                node.props[tok] = prop
            else:
                self.cpp_hint(tok, tok_start)
                self.err("expected '{', '=' or ';' after '%s', found %s" % (tok, self.found()), tok_start)

    # -- property values ---------------------------------------------------
    # -- 속성값 -----------------------------------------------------------
    def value(self):
        comps = []
        while True:
            self.ws()
            start = self.p
            self.check_unsupported()
            if self.eat('/bits/'):
                self.ws()
                bits = self.int_literal()
                if bits not in (8, 16, 32, 64):
                    self.err('/bits/ must be 8, 16, 32 or 64', start)
                if not self.at('<'):
                    self.err("expected '<' after '/bits/ %d', found %s" % (bits, self.found()))
                comps.append(self.cells(bits))
            elif self.at('<'):
                comps.append(self.cells(32))
            elif self.at('"'):
                comps.append(('str', self.string()))
            elif self.at('['):
                comps.append(('bytes', self.bytestring()))
            elif self.at('&'):
                r = self.ref()
                self.refs.append(r)
                comps.append(('path', r))
            else:
                m = _LABEL_RE.match(self.s, self.p)
                if m and self.s.startswith(':', m.end()):
                    self.err('labels inside property values are not supported')
                if m:
                    self.err("unexpected '%s' in a property value (an undefined macro, or a missing "
                             "#include?)" % m.group(0))
                if self.at("'"):
                    self.err('character literals are not supported: write the number')
                self.err('expected a property value (<cells>, "string", [bytes] or &label), found %s' % self.found())
            if not self.eat(','):
                return comps

    def cells(self, bits):
        self.expect('<')
        items = []
        while True:
            self.ws()
            start = self.p
            if self.eat('>'):
                return ('cells', bits, items)
            c = self.s[self.p:self.p + 1]
            if c == '&':
                if bits != 32:
                    self.err('a &reference is only allowed in a 32-bit cell list, not after /bits/ %d' % bits)
                r = self.ref()
                self.refs.append(r)
                items.append(r)
            elif c == '(':
                self.p += 1
                v = self.expr()
                self.expect(')', ' to close the expression')
                items.append(self.fit(v, bits, start))
            elif c.isdigit():
                items.append(self.fit(self.int_literal(), bits, start))
            elif c == '-':
                self.err('a negative number or an operator must be inside parentheses: write <(-1)>')
            elif c == "'":
                self.err('character literals are not supported: write the number')
            elif c == '':
                self.err("missing '>'")
            else:
                m = _LABEL_RE.match(self.s, self.p)
                if m and self.s.startswith(':', m.end()):
                    self.err('labels inside property values are not supported')
                if m:
                    self.err("unexpected '%s' in a cell list (an undefined macro, or a missing #include?)" % m.group(0))
                self.err("expected a number, '(expression)', '&label' or '>', found %s" % self.found())

    def fit(self, v, bits, start):
        lim = 1 << bits
        if bits == 64 or v < lim:
            return v
        if v >= (1 << 64) - (lim >> 1):            # a small negative number
                                                   # 절댓값이 작은 음수
            return v & (lim - 1)
        self.err('value 0x%x does not fit in %d bits' % (v, bits), start)

    def int_literal(self):
        m = _INT_RE.match(self.s, self.p)
        if not m:
            self.err('malformed number, found %s' % self.found())
        txt = m.group(1)
        if len(txt) > 1 and txt[0] == '0' and txt[1] not in 'xX':
            self.err("number '%s' has a leading zero (dtc reads that as octal): write it in decimal "
                     "without the zero, or in hexadecimal with 0x" % txt)
        self.p = m.end()
        v = int(txt, 0)
        if v > MASK64:
            self.err('number does not fit in 64 bits')
        return v

    def string(self):
        start = self.p
        self.p += 1
        out = []
        while True:
            if self.p >= len(self.s) or self.s[self.p] == '\n':
                self.err('string is not closed on the same line', start)
            c = self.s[self.p]
            if c == '"':
                self.p += 1
                return ''.join(out)
            if c == '\\':
                d = self.s[self.p + 1:self.p + 2]
                if d not in ('"', '\\'):
                    self.err("escape '\\%s' in a string is not supported (only \\\" and \\\\)" % d)
                out.append(d)
                self.p += 2
                continue
            if not ' ' <= c <= '~':
                self.err('only printable ASCII characters are allowed in a string')
            out.append(c)
            self.p += 1

    def bytestring(self):
        self.expect('[')
        out = bytearray()
        while True:
            self.ws()
            if self.eat(']'):
                return bytes(out)
            m = _HEX2_RE.match(self.s, self.p)
            if not m:
                self.err("expected two hexadecimal digits or ']' in a byte string, found %s" % self.found())
            out.append(int(m.group(0), 16))
            self.p = m.end()

    # -- integer expressions (same operators and precedence as dtc) --------
    # -- 정수식 (연산자와 우선순위는 dtc와 같다) --------
    def expr(self):
        self.deeper()
        value = self.binary(0)
        if self.eat('?'):
            a = self.expr()
            self.expect(':', " in a '?:' expression")
            b = self.expr()
            value = a if value else b
        self.depth -= 1
        return value

    def operator(self):
        self.ws()
        for op in _OPS:
            if self.s.startswith(op, self.p):
                return op
        return None

    def binary(self, level):
        if level == len(_LEVELS):
            return self.unary()
        left = self.binary(level + 1)
        while True:
            op = self.operator()
            if op not in _LEVELS[level]:
                return left
            start = self.p
            self.p += len(op)
            right = self.binary(level + 1)
            left = self.apply(op, left, right, start)

    def apply(self, op, a, b, start):
        if op in ('/', '%') and b == 0:
            self.err('division by zero in an expression', start)
        r = {
            '||': lambda: int(bool(a) or bool(b)), '&&': lambda: int(bool(a) and bool(b)),
            '|': lambda: a | b, '^': lambda: a ^ b, '&': lambda: a & b,
            '==': lambda: int(a == b), '!=': lambda: int(a != b),
            '<': lambda: int(a < b), '>': lambda: int(a > b),
            '<=': lambda: int(a <= b), '>=': lambda: int(a >= b),
            '<<': lambda: (a << b) if b < 64 else 0, '>>': lambda: (a >> b) if b < 64 else 0,
            '+': lambda: a + b, '-': lambda: a - b, '*': lambda: a * b,
            '/': lambda: a // b, '%': lambda: a % b,
        }[op]()
        return r & MASK64

    def unary(self):
        self.ws()
        for sign, value in (('-', lambda v: -v & MASK64), ('~', lambda v: ~v & MASK64), ('!', lambda v: int(not v))):
            if self.eat(sign):
                self.deeper()
                v = value(self.unary())
                self.depth -= 1
                return v
        if self.eat('('):
            v = self.expr()
            self.expect(')', ' to close the expression')
            return v
        c = self.s[self.p:self.p + 1]
        if c.isdigit():
            return self.int_literal()
        m = _LABEL_RE.match(self.s, self.p)
        if m:
            self.err("unexpected '%s' in an expression (an undefined macro, or a missing #include?)" % m.group(0))
        self.err("expected a number or '(' in an expression, found %s" % self.found())


def parse_text(text, name='<input>'):
    return Parser(Source(text, name)).parse()


def parse_files(paths, incdirs=(), files=None):
    """Parse one or more files as ONE input: later files extend / override
    earlier ones (board file first, then overlays). No file: a tree without nodes.
    files: a list that takes the path of every file that is read, those of /include/ too."""
    if not paths:
        return parse_text('/dts-v1/;\n/ { };\n', '<no board file>')
    text = '\n'.join(expand_includes(p, incdirs, files=files) for p in paths)
    return Parser(Source(text, paths[0])).parse()
