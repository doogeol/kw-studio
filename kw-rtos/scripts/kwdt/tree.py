"""The tree: references, properties, nodes."""
from . import DtError


class Ref:
    """&label or &{/path}. `node` is filled in when the whole input is read."""

    def __init__(self, kind, target, loc):
        self.kind, self.target, self.loc, self.node = kind, target, loc, None

    def __repr__(self):
        return '&' + (self.target if self.kind == 'label' else '{%s}' % self.target)


class Prop:
    """One property. `comps` is the list of comma-separated components:
    ('cells', bits, [int | Ref ...]) | ('str', text) | ('bytes', b'..') | ('path', Ref)."""

    def __init__(self, name, loc):
        self.name, self.loc, self.comps, self.node = name, loc, [], None

    def bad(self, what):
        raise DtError("property '%s' of %s must be %s" % (self.name, self.node.path(), what), self.loc)

    def cells(self):
        out = []
        for c in self.comps:
            if c[0] != 'cells' or c[1] != 32:
                self.bad('a list of 32-bit cells <...>')
            out.extend(c[2])
        return out

    def ints(self):
        out = self.cells()
        if any(isinstance(x, Ref) for x in out):
            self.bad('numbers only (no &reference)')
        return out

    def u32(self):
        v = self.ints()
        if len(v) != 1:
            self.bad('exactly one cell <n>')
        return v[0]

    def strings(self):
        if not self.comps or any(c[0] != 'str' for c in self.comps):
            self.bad('one or more "strings"')
        return [c[1] for c in self.comps]

    def string(self):
        v = self.strings()
        if len(v) != 1:
            self.bad('exactly one "string"')
        return v[0]

    def flag(self):
        if self.comps:
            self.bad('empty (a flag: write just "%s;")' % self.name)
        return True

    def target(self):
        """A node named by &label / &{/path} outside <>, or by <&label>."""
        if len(self.comps) == 1 and self.comps[0][0] == 'path':
            return self.comps[0][1].node
        if len(self.comps) == 1 and self.comps[0][0] == 'cells':
            items = self.comps[0][2]
            if len(items) == 1 and isinstance(items[0], Ref):
                return items[0].node
        self.bad('one node reference (&label)')


class Node:
    def __init__(self, name, parent, loc):
        self.name, self.parent, self.loc = name, parent, loc
        self.props, self.children, self.labels = {}, {}, []
        self.dropped = False    # this image leaves it out (--devices early)
                                # 이 이미지에서는 제외한다(--devices early).

    @property
    def base_name(self):
        return self.name.split('@')[0]

    @property
    def unit(self):
        return self.name.split('@', 1)[1] if '@' in self.name else None

    def path(self):
        if self.parent is None:
            return '/'
        p = self.parent.path()
        return p + self.name if p == '/' else p + '/' + self.name

    def walk(self):
        yield self
        for c in self.children.values():
            yield from c.walk()

    def ancestors(self):
        n = self.parent
        while n is not None:
            yield n
            n = n.parent
