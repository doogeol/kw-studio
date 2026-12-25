/* What scripts/kwcheck.py port-probe writes into probe.c: one function per item of the porting contract that this image
 * needs. The table keeps them in the image, so that the linker looks for every function of the port. */
#ifndef PORT_PROBE_H
#define PORT_PROBE_H

/* One function per item, and one that leaves numbers for the checker. Never call them: one of them resets the chip. */
extern void (*const kw_port_uses[])(void);
extern const unsigned kw_port_use_count;

#endif /* PORT_PROBE_H */
