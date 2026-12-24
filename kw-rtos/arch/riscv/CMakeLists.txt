# RV32 machine mode. include/ is on the path of every set. Both components are empty until step F4 brings the
# sources (kw_rv_*.c, kw_rv_*.S).
# arch: what needs no kernel: reset code, trap entry, early console.
kw_component(arch)
# arch_kernel: the kernel port.
kw_component(arch_kernel KINDS firmware host)
