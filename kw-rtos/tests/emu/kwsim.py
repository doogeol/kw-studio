"""kwsim: the C models of IP blocks (tests/models) as devices of the instruction simulator (scripts/kwemu).

The same model sources that the simulated register bus of the host tests uses are built as one shared library and
loaded with ctypes. This module is their host: the complete struct kw_sim_env of arch/sim/kw_sim_model.h on top of a
kwemu Machine, with the rules of arch/sim/kw_sim_bus.h for bus masters. Device memory is the memory of the machine at
the bus address, so there are no DMA mappings to check here."""
import ctypes

# struct kw_sim_env, struct kw_sim_model_ops, struct kw_sim_model_cfg and struct kw_sim_model_desc of kw_sim_model.h:
# a change there needs the same change here.
# kw_sim_model.h의 struct kw_sim_env, struct kw_sim_model_ops, struct kw_sim_model_cfg, struct kw_sim_model_desc다. 그곳을 바꾸면
# 여기도 똑같이 바꿔야 한다.
NOW = ctypes.CFUNCTYPE(ctypes.c_uint64, ctypes.c_void_p)
IRQ = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_int)
MEMR = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32)
MEMW = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32)
VIOL = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32)
MASTR = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32))
MASTW = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32)
REQS = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_int)
REQG = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_uint32)
KW_EINVAL = -3                                  # kw/kw_err.h
                                                # kw/kw_err.h 참조


class Env(ctypes.Structure):
    _fields_ = [('host', ctypes.c_void_p), ('now_us', NOW), ('irq_set', IRQ), ('mem_read', MEMR),
                ('mem_write', MEMW), ('violation', VIOL), ('master_read', MASTR), ('master_write', MASTW),
                ('req_set', REQS), ('req_get', REQG)]


class Ops(ctypes.Structure):
    _fields_ = [('read', ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32)),
                ('write', ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32)),
                ('tick', ctypes.CFUNCTYPE(None, ctypes.c_void_p))]


class Cfg(ctypes.Structure):
    _fields_ = [('irq', ctypes.c_uint32 * 4), ('param', ctypes.c_uint32 * 8), ('link', ctypes.c_void_p * 2)]


class Desc(ctypes.Structure):
    _fields_ = [('name', ctypes.c_char_p), ('size', ctypes.c_uint32), ('ops', ctypes.POINTER(Ops)),
                ('init', ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.POINTER(Env), ctypes.POINTER(Cfg)))]


class KwSim:
    """Hosts C models on a kwemu Machine. Virtual time = cycles of core 0 / cycles_per_us.

    machine        the Machine; the interrupt lines of the models go to its core 0
    lib_path       shared library with the models: <name>_model_desc of each
    cycles_per_us  length of a microsecond in cycles
    time_reg       address of a 32-bit read-only register with the virtual time in microseconds, or None

    violations     texts, one for each rule that the program or a model has broken: a test ends with an empty list
    levels, reqs   {interrupt line: level}, {request line: level}
    dma_reads, dma_writes   accesses of the models to the memory of the machine"""

    def __init__(self, machine, lib_path, cycles_per_us=8, time_reg=None):
        self.machine, self.lib = machine, ctypes.CDLL(lib_path)
        self.cycles_per_us = cycles_per_us
        self.levels, self.violations, self.models = {}, [], []
        self.dma_reads = self.dma_writes = 0
        self.reqs = {}                          # request line -> level
                                                # 요청 라인별 신호 레벨
        self.ticking = self.mastering = None    # the model whose tick() runs; the model a master access has reached
                                                # tick()이 실행 중인 모델과 마스터 접근이 도달한 모델
        self.env = Env(None, NOW(self._now), IRQ(self._irq), MEMR(self._mem_read), MEMW(self._mem_write),
                       VIOL(self._violation), MASTR(self._master_read), MASTW(self._master_write),
                       REQS(self._req_set), REQG(self._req_get))
        if time_reg is not None:
            machine.map_mmio(time_reg, 4, lambda addr, size, core: self._now(None) & 0xFFFFFFFF, None)

    def _now(self, host):
        return self.machine.cores[0].cycles // self.cycles_per_us

    def _irq(self, host, line, level):
        self.levels[line] = level

    def _nested(self, addr):
        if self.mastering is not None:
            self.violations.append('a model reached by a bus master must not master the bus itself: 0x%08x' % addr)
        return self.mastering is not None

    def _master(self, addr, width, value=None):
        """One access of a bus master, with the rules of kw_sim_bus_master_read / write. Returns the value or None."""
        if self._nested(addr):
            return None
        if self.ticking is None:
            self.violations.append('bus master access outside tick(): 0x%08x' % addr)
            return None
        for name, model, ops, base, size in self.models:
            if base is not None and base <= addr and addr + width <= base + size:
                if model is self.ticking:
                    self.violations.append('bus master access to a register of the master itself: 0x%08x' % addr)
                    return None
                self.mastering = model
                if value is None:
                    value = ops.read(model, addr - base, width) & ((1 << (8 * width)) - 1)
                else:
                    ops.write(model, addr - base, width, value)
                self.mastering = None
                return value
        try:
            if value is None:
                self.dma_reads += 1
                return int.from_bytes(self.machine.read_bytes(addr, width), 'little')
            self.dma_writes += 1
            self.machine.write_bytes(addr, (value & ((1 << (8 * width)) - 1)).to_bytes(width, 'little'))
            return value
        except Exception as e:
            self.violations.append('bus master access to an unmapped address 0x%08x: %s' % (addr, e))
            return None

    def _master_read(self, host, addr, width, value):
        v = self._master(addr, width)
        value[0] = v or 0
        return KW_EINVAL if v is None else 0

    def _master_write(self, host, addr, width, value):
        return KW_EINVAL if self._master(addr, width, value) is None else 0

    def _req_set(self, host, req, level):
        self.reqs[req] = int(level != 0)

    def _req_get(self, host, req):
        return self.reqs.get(req, 0)

    def _mem_read(self, host, addr, buf, length):
        if self._nested(addr):
            return -1
        try:
            ctypes.memmove(buf, bytes(self.machine.read_bytes(addr, length)), length)
        except Exception as e:          # the device reaches memory that does not exist
                                        # 장치가 존재하지 않는 메모리에 접근한다.
            self.violations.append('device reads unmapped memory 0x%08x: %s' % (addr, e))
            return -1
        self.dma_reads += 1
        return 0

    def _mem_write(self, host, addr, buf, length):
        if self._nested(addr):
            return -1
        try:
            self.machine.write_bytes(addr, ctypes.string_at(buf, length))
        except Exception as e:
            self.violations.append('device writes unmapped memory 0x%08x: %s' % (addr, e))
            return -1
        self.dma_writes += 1
        return 0

    def _violation(self, host, what, a, b):
        self.violations.append('%s (0x%x, %u)' % (what.decode(), a, b))

    def _sync_irqs(self):
        """kwemu has pending bits, not levels: a line whose level is high is pended again after every access and tick."""
        for line, level in self.levels.items():
            if level:
                self.machine.cores[0].set_pending(line)

    def tick(self):
        """Tells every model, in the order of attach(), that time has passed, then updates the interrupt lines."""
        for name, model, ops, base, size in self.models:
            if ops is not None and ops.tick:
                self.ticking = model
                ops.tick(model)
                self.ticking = None
        self._sync_irqs()

    def run(self, max_steps, slice_steps=256):
        """machine.run() in slices of slice_steps machine steps with a tick() of the models between them, so that a
        model can raise an interrupt while the program does not touch it. Returns the reason."""
        left = max_steps
        while left > 0:
            reason = self.machine.run(min(slice_steps, left))
            if reason != 'max_steps':
                return reason
            left -= slice_steps
            self.tick()
        return 'max_steps'

    def attach(self, name, base=None, size=0, irqs=(), params=(), link=()):
        """Creates one instance of the model <name> as a register block at base, or, without a base, one that only other
        models reach (the card behind a host controller). irqs, params, link: kw_sim_model_cfg.irq, .param and .link; link
        holds objects that earlier calls have returned. Returns the object of the model."""
        desc = Desc.in_dll(self.lib, name + '_model_desc')
        ops = desc.ops.contents if desc.ops else None
        if base is not None and not (ops is not None and ops.read and ops.write):
            raise ValueError('model %s has no registers: attach it without an address' % name)
        if (base is None) != (size == 0):
            raise ValueError('model %s: an address and a size, or neither' % name)
        model = ctypes.create_string_buffer(desc.size)
        cfg = Cfg()
        for i, other in enumerate(link):
            if not any(other is m[1] for m in self.models):
                raise ValueError('model %s: link[%d] is no model of this simulation' % (name, i))
            cfg.link[i] = ctypes.addressof(other)
        for i, v in enumerate(irqs):
            cfg.irq[i] = v
        for i, v in enumerate(params):
            cfg.param[i] = v
        desc.init(model, ctypes.byref(self.env), ctypes.byref(cfg))
        self.models.append((name, model, ops, base, size))
        if base is None:
            return model

        def read(addr, size_, core):
            v = ops.read(model, addr - base, size_)
            self._sync_irqs()
            return v & ((1 << (8 * size_)) - 1)

        def write(addr, size_, value, core):
            ops.write(model, addr - base, size_, value)
            self._sync_irqs()

        self.machine.map_mmio(base, size, read, write)
        return model
