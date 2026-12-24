# A derived chip, as an example: emu_m0 with one core and less RAM. Runs on scripts/kwemu.
set(KW_SOC_BASE   emu_m0)
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP)
