/* What dma_suite.c lends to test_<ip>.c: checks, buffers, the usual steps of a case. One host thread, virtual time. */
#ifndef DMA_SUITE_H
#define DMA_SUITE_H

#include <stdint.h>
#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include "devicetree_generated.h"
#include "dma_bench.h"
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"

#define DMA (&kw_dev_dma0)

/* Counts a failed check and prints it with the case that runs. */
void suite_check(int ok, const char *file, int line, const char *what);
#define CHECK(c) suite_check(!!(c), __FILE__, __LINE__, #c)

/* A case: fresh(), any number of transfers, finish(). */

/* A new world, dma_bench_reset(variant), in which the caller is a thread and interrupts are taken. The controller works.
 * claims: channels that the consumer dmatest0 claims in its probe (DMATEST_*); a test uses only the others itself. */
void fresh(uint32_t variant, uint32_t claims);
/* Gives back what claim() and the consumer took, removes the driver, and checks that nobody broke a rule: no violation, no
 * mapping left. */
void finish(void);
void test_failed_resume_remove(void);

/* The channel is this test's from now on, with done() below as its callback; its reports go to `cb`. */
void claim(uint32_t chan, uint32_t req);
struct suite_cb {
    uint32_t calls, in_handler;     /* reports since claim() or cb_clear(); how many of them came in an interrupt handler */
    int      status;                /* the last one */
};
extern struct suite_cb cb;
void cb_clear(void);

/* Two buffers, aligned for DMA. src has a pattern without a period of a power of two; dst is EMPTY where nothing arrived. */
#define SUITE_BYTES (70000u * 8u)
#define EMPTY       0xEEu
extern uint8_t src[], dst[];
/* Maps the first len bytes of src for reading, of dst for writing, after setting the two as above. The bus addresses. */
struct suite_bus { uint32_t src, dst, len; };
struct suite_bus map_both(uint32_t len);
void unmap_both(const struct suite_bus *b);
/* 1: the first `len` bytes of dst are those of src, and the rest of the buffer up to `size` is untouched. After unmap_both(). */
int  arrived(uint32_t len, uint32_t size);

/* The start of a transfer of the whole mapping on a channel that is claimed: between the two buffers, or on the side of the
 * peripheral with its data register. The peripheral gets the shape: `width`, DMADEV_DEPTH_MAX units deep, threshold `burst`;
 * a receive finds as many units of src in its FIFO as fit. The requests are on. The result of kw_dma_start(). */
int  launch(uint32_t chan, uint32_t dir, const struct suite_bus *b, uint32_t width, uint32_t burst, uint32_t flags);

#endif /* DMA_SUITE_H */
