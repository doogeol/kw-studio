/* What the module loader needs from outside in a host test: an export table and the addresses of module functions. Every
 * executable with the component module gets this file; these stand-ins are weak, a test of modules brings its own. */
#include <stdlib.h>
#include "kw_test.h"
#include <kw/kw_export.h>

/* An empty table, as an image without exports has it. */
__attribute__((weak)) const kw_export_t kw_export_table[1] = { { 0, NULL } };
__attribute__((weak)) const uint32_t kw_export_count = 0;

/* A module file of the host holds no code: the loader asks here for its entry and exit functions. */
uintptr_t kw_mod_host_fn(uint32_t index);
__attribute__((weak)) uintptr_t kw_mod_host_fn(uint32_t index)
{
    printf("this test has no function %u for a module\n", (unsigned)index);
    exit(2);
}
