/* CPU kinds: one byte, shared by the header of a packed firmware image, the .kwm header and the build
 * (KW_CPU_KIND in kw_autoconf.h). An image or a module runs only on exactly its kind.
 * scripts/kwconf.py reads the rows: the first word of each comment is the name that KW_CPU and
 * --cpu take. The table KINDS of scripts/kwmod.py repeats name and number, because that script is
 * also shipped without the tree; its test compares them. cmake/kw_cpu.cmake holds the compiler flags of every row. */
#ifndef KW_CPU_KIND_H
#define KW_CPU_KIND_H

#define KW_CPU_KIND_NONE     0x00u  /* never valid */
#define KW_CPU_KIND_CM0      0x01u  /* cortex-m0      -mcpu=cortex-m0 -mthumb */
#define KW_CPU_KIND_CM0P     0x02u  /* cortex-m0plus  -mcpu=cortex-m0plus -mthumb */
#define KW_CPU_KIND_CM3      0x03u  /* cortex-m3      -mcpu=cortex-m3 -mthumb */
#define KW_CPU_KIND_CM4      0x04u  /* cortex-m4      -mcpu=cortex-m4 -mthumb -mfloat-abi=soft */
#define KW_CPU_KIND_CM4F     0x05u  /* cortex-m4f     ... -mfloat-abi=hard -mfpu=fpv4-sp-d16 */
#define KW_CPU_KIND_CM7      0x06u  /* cortex-m7      -mcpu=cortex-m7 -mthumb -mfloat-abi=soft */
#define KW_CPU_KIND_CM7F     0x07u  /* cortex-m7f     ... -mfloat-abi=hard -mfpu=fpv5-sp-d16 */
#define KW_CPU_KIND_CM7FD    0x08u  /* cortex-m7fd    ... -mfloat-abi=hard -mfpu=fpv5-d16 */
#define KW_CPU_KIND_RV32IMC  0x10u  /* rv32imc        -march=rv32imc_zicsr_zifencei -mabi=ilp32 */
#define KW_CPU_KIND_HOST     0x7Fu  /* host           simulation */

/* Function addresses of this kind carry bit 0. */
#define KW_CPU_KIND_IS_THUMB(k) ((k) >= 0x01u && (k) <= 0x0Fu)

#endif /* KW_CPU_KIND_H */
