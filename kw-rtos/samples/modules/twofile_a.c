/* Example driver module in two source files. Its other half may use a function that the firmware does not have. */
#include <kw/kw_module.h>
#include "modhost.h"
#include "twofile.h"

static const demo_ops_t ops = { "twofile", twofile_call };

static int twofile_init(void) { return demo_dev_register(&ops); }
static void twofile_exit(void) { demo_dev_unregister(&ops); }

KW_MODULE("twofile", 1, twofile_init, twofile_exit);
