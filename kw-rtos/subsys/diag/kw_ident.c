/* The identity of the image (kw/ident.h) and the command version. STAND-IN: the block of section .kw_info and the $KV line are
 * not in this tree yet. */
#include "diag.h"
#include <kw/ident.h>
#include <kw/kw_err.h>

_Static_assert(sizeof(struct kw_image_info) == 28, "tools read this layout, and the build id follows it");

#if KW_CFG_DIAG_SHELL
int kw_diag_cmd_version(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    (void)argc;
    (void)argv;
    return KW_ENOTSUP;
}
#endif
