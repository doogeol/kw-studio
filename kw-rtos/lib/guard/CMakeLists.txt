# The last check before an address leaves for a storage device (kw/guard.h). No list has to name it: kw_add_objects() adds it to
# every set with the component fs or storage or with a device of class flash, block, mmc or dma.
kw_component(guard SOURCES kw_guard.c kw_guard_area.c)
