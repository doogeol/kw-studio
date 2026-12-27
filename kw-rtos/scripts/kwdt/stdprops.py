"""Meaning of the standard properties: status, reg, ranges, interrupts, specifier lists, *-names."""
import re

from . import DtError
from .tree import Ref


def status(node):
    if node.dropped:
        return 'disabled'
    p = node.props.get('status')
    if p is None:
        return 'okay'
    s = p.string()
    if s not in ('okay', 'disabled', 'reserved', 'fail') and not s.startswith('fail-'):
        raise DtError("status = \"%s\" in %s: must be \"okay\", \"disabled\", \"reserved\", \"fail\" or "
                      "\"fail-...\"" % (s, node.path()), p.loc)
    return s


def why_disabled(node):
    """None when the node and all its ancestors are enabled, else a reason."""
    if node.dropped:
        return 'the image has only early devices'
    if status(node) != 'okay':
        return 'status = "%s"' % status(node)
    for a in node.ancestors():
        if status(a) != 'okay':
            return 'parent %s has status = "%s"' % (a.path(), status(a))
    return None


def cell_count(node, name, child):
    p = node.props.get(name)
    if p is None:
        raise DtError("%s has a 'reg' property, so its parent %s must define %s"
                      % (child.path(), node.path(), name), child.props['reg'].loc)
    v = p.u32()
    limit = (1, 2) if name == '#address-cells' else (0, 2)
    if not limit[0] <= v <= limit[1]:
        raise DtError('%s = <%d> in %s is not supported (allowed: %d to %d)'
                      % (name, v, node.path(), limit[0], limit[1]), p.loc)
    return v


def reg_entries(node):
    """[(address, size), ...] in the address space of the parent bus."""
    p = node.props.get('reg')
    if p is None:
        if node.unit is not None:
            raise DtError("node %s has a unit address but no 'reg' property" % node.path(), node.loc)
        return []
    na = cell_count(node.parent, '#address-cells', node)
    ns = cell_count(node.parent, '#size-cells', node)
    cells = p.ints()
    if not cells or len(cells) % (na + ns):
        raise DtError("'reg' of %s has %d cells; expected a multiple of %d (#address-cells = %d and "
                      "#size-cells = %d in %s)" % (node.path(), len(cells), na + ns, na, ns,
                                                   node.parent.path()), p.loc)
    out = []
    for i in range(0, len(cells), na + ns):
        addr = size = 0
        for c in cells[i:i + na]:
            addr = (addr << 32) | c
        for c in cells[i + na:i + na + ns]:
            size = (size << 32) | c
        out.append((addr, size))
    if node.unit is None:
        raise DtError("node %s has 'reg' but no unit address: name it %s@%x"
                      % (node.path(), node.name, cells[0] if na > 1 else out[0][0]), node.loc)
    if not re.fullmatch(r'0|[1-9a-f][0-9a-f]*', node.unit):
        raise DtError("unit address '@%s' of %s must be lowercase hexadecimal without '0x' and without "
                      "leading zeros" % (node.unit, node.path()), node.loc)
    # The unit address is the first address of reg. On a bus with two address
    # cells whose first cell alone names the device (SPMI), only that cell.
    # 단위 주소는 reg의 첫 주소다. 주소 셀이 두 개이고 첫 셀만으로 장치를 구분하는 버스(SPMI)에서는 첫 셀만 쓴다.
    if int(node.unit, 16) not in (out[0][0], cells[0]):
        raise DtError("unit address of %s is 0x%s but the first address in 'reg' is 0x%x"
                      % (node.path(), node.unit, out[0][0]), node.loc)
    return out


def cpu_address(node, addr):
    """Translate a bus address to a CPU address. None: the parent bus is not
    memory mapped (I2C, SPI, ...). Only 'ranges;' (identity) is supported."""
    n = node.parent
    while n is not None and n.parent is not None:
        r = n.props.get('ranges')
        if r is None:
            return None
        if r.comps:
            raise DtError("non-empty 'ranges' in %s is not supported: only 'ranges;' (child addresses "
                          "= parent addresses)" % n.path(), r.loc)
        n = n.parent
    return addr


def interrupt_parent(node):
    n = node
    while n is not None:
        p = n.props.get('interrupt-parent')
        if p is not None:
            return p.target()
        n = n.parent
        if n is not None and 'interrupt-controller' in n.props:
            return n
    raise DtError("%s has 'interrupts' but no interrupt controller: set 'interrupt-parent' in it or in "
                  "one of its parents" % node.path(), node.props['interrupts'].loc)


def interrupt_list(node):
    """[[cell, ...], ...]: one specifier per interrupt."""
    if 'interrupts-extended' in node.props:
        raise DtError("'interrupts-extended' is not supported: use 'interrupts' and 'interrupt-parent'",
                      node.props['interrupts-extended'].loc)
    p = node.props.get('interrupts')
    if p is None:
        return []
    ctrl = interrupt_parent(node)
    c = ctrl.props.get('#interrupt-cells')
    if c is None or 'interrupt-controller' not in ctrl.props:
        raise DtError("interrupt parent %s of %s needs 'interrupt-controller;' and '#interrupt-cells'"
                      % (ctrl.path(), node.path()), p.loc)
    n = c.u32()
    cells = p.ints()
    if not cells or n == 0 or len(cells) % n:
        raise DtError("'interrupts' of %s has %d cells; expected a multiple of %d (#interrupt-cells of %s)"
                      % (node.path(), len(cells), n, ctrl.path()), p.loc)
    return [cells[i:i + n] for i in range(0, len(cells), n)]


def cells_name_for(prop_name):
    """clocks -> #clock-cells, dmas -> #dma-cells, resets -> #reset-cells."""
    base = prop_name[:-1] if prop_name.endswith('s') else prop_name
    return '#%s-cells' % base


def names_for(prop_name):
    """clocks -> clock-names, dmas -> dma-names, reg -> reg-names."""
    special = {'reg': 'reg-names', 'interrupts': 'interrupt-names'}
    if prop_name in special:
        return special[prop_name]
    base = prop_name[:-1] if prop_name.endswith('s') else prop_name
    return base + '-names'


def specifier_list(node, prop_name):
    """Decode 'clocks = <&a 1>, <&b>;' -> [(provider node, [cells])]."""
    p = node.props.get(prop_name)
    if p is None:
        return []
    cname = cells_name_for(prop_name)
    items, out, i = p.cells(), [], 0
    while i < len(items):
        r = items[i]
        if not isinstance(r, Ref):
            raise DtError("entry %d of '%s' in %s must start with a &reference to the provider"
                          % (len(out), prop_name, node.path()), p.loc)
        c = r.node.props.get(cname)
        if c is None:
            raise DtError("%s is used in '%s' of %s but has no %s property"
                          % (r.node.path(), prop_name, node.path(), cname), r.loc)
        n = c.u32()
        spec = items[i + 1:i + 1 + n]
        if len(spec) != n or any(isinstance(x, Ref) for x in spec):
            raise DtError("entry %d of '%s' in %s: %s needs %d number(s) after the reference (%s = <%d>)"
                          % (len(out), prop_name, node.path(), r.node.path(), n, cname, n), r.loc)
        out.append((r.node, spec))
        i += 1 + n
    return out


def index_of(node, prop_name, key, count):
    """Entry index from an integer or from a name in the '*-names' property."""
    if isinstance(key, int):
        return key if key < count else None
    nprop = node.props.get(names_for(prop_name))
    if nprop is None:
        return None
    names = nprop.strings()
    if len(names) != count:
        raise DtError("'%s' of %s has %d name(s) but '%s' has %d entr%s"
                      % (nprop.name, node.path(), len(names), prop_name, count, 'y' if count == 1 else 'ies'),
                      nprop.loc)
    return names.index(key) if key in names else None


