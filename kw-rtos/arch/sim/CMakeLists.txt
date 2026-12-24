# Host simulation. include/ is on the path of every set.
# arch: what needs no kernel. Empty until step F3 brings the simulated register bus.
kw_component(arch)
# arch_kernel: the kernel port. Every simulated core and thread is a pthread.
kw_component(arch_kernel SOURCES kw_arch_sim.c INCLUDES . KINDS firmware host)
