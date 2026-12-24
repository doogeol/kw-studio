/* The devices of scripts/kwemu/devices.py. */
#ifndef KW_SOC_EMU_M0_H
#define KW_SOC_EMU_M0_H

#define KW_SOC_CONSOLE_ADDR  0x40000000   /* +0 write a character, +4 write the exit code */
#define KW_SOC_CORE_ID_ADDR  0x40001000   /* index of the reading core */
#define KW_SOC_NUM_CORES_ADDR 0x40001004
#define KW_SOC_IPI_SET_ADDR  0x40001008   /* write 1 << core: pend line KW_SOC_IPI_LINE there */
#define KW_SOC_IPI_LINE      31

#endif /* KW_SOC_EMU_M0_H */
