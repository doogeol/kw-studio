/* A chip for the runner of the conformance images on the host: its console, its reset and its information block. */
#ifndef PORT_HOST_H
#define PORT_HOST_H
#include "../port.h"
#include <kw/boot.h>

struct host_item {
    char name[24];
    uint32_t level, code;
    char result;                        /* 'p', 'f' or 's' */
};
extern struct {
    struct host_item item[PORT_MAX_TESTS];  /* of the last start */
    uint32_t items, resets, bad_lines;
    uint32_t board, identity, ended;        /* lines of this kind in the last start */
    char end[32];                           /* the fields of the last one of the kind "end" */
} host;
/* The information block; version 0: there is none. */
extern struct kw_boot_info host_info;

/* Runs the table of the image through every reset that it asks for, `most` at most. keep_ram: whether the chip keeps its RAM. The
 * hook, which may be NULL, is called once per tick and says whether a watchdog has reset the chip since the last call. */
void host_run(int keep_ram, uint32_t most, int (*watchdog)(void));
/* The result of an item in the last start, 'p', 'f', 's' or 0 without one; *code, which may be NULL: its code. */
char host_result(const char *name, uint32_t *code);
/* Every item has a line, none failed, and exactly the items of `skips`, "name:code name:code ...", were skipped. */
void host_expect(const char *skips);

#endif /* PORT_HOST_H */
