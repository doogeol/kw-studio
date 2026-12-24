# Small routines that need neither kernel nor chip; one component each. The exception is print: formatted text to a serial
# device needs fmt, and the serial class, which comes with the devicetree of the board.
kw_component(crc SOURCES kw_crc.c)
# Lines for programs, checked with crc.
kw_component(mline SOURCES kw_mline.c)
kw_component(fmt SOURCES kw_fmt.c)
kw_component(err SOURCES kw_err.c)
kw_component(print SOURCES kw_print.c)
