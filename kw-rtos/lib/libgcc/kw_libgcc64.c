/* The unsigned 64-bit division of Arm for modules: 564 bytes on Cortex-M0, 752 on Cortex-M3, if nothing else in the image
 * divides 64-bit numbers. A module of an image without this line brings its own copy.
 * 모듈용 Arm 부호 없는 64비트 나눗셈이다. 이미지의 다른 곳에서 64비트 나눗셈을 쓰지 않을 때 Cortex-M0에서 564바이트,
 * Cortex-M3에서 752바이트다. 이 행이 없는 이미지의 모듈은 자체 사본을 가져온다. */
#include <kw/kw_export.h>

KW_EXPORT_ATTR(libgcc64, __aeabi_uldivmod, __aeabi_uldivmod, "nodecl");
