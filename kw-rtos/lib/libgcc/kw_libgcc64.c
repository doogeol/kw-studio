/* The unsigned 64-bit division of Arm for modules: 564 bytes on Cortex-M0, 752 on Cortex-M3, if nothing else in the image
 * divides 64-bit numbers. A module of an image without this line brings its own copy. */
#include "kw/kw_export.h"

KW_EXPORT_ATTR(libgcc64, __aeabi_uldivmod, __aeabi_uldivmod, "nodecl");
