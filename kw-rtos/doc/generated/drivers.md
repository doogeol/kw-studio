<!-- Generated: scripts/kwsize.py drivers --md (target doc-sizes). Do not edit. -->
# Sizes of the drivers

Bytes of code and constants of each source when all its functions are used, `-Os`, one device. A class costs its core and
the drivers that the devicetree names; a class without a device costs nothing. A device adds its configuration, 20 bytes
for its object, 4 bytes of RAM for its state, and the data of its driver.

The images are those of `tests/target/classes`, `tests/target/dma` and `tests/target/emmc`; their `CMakeLists.txt` say which
options are on. A source that is in no image of a column has a dash there.

| class | source | Cortex-M0 | Cortex-M0, options on | Cortex-M3 | Cortex-M3, options on |
|---|---|---:|---:|---:|---:|
| block | block_core.c | 56 | 48 | 46 | 42 |
| block | ramdev.c | 196 | 196 | 198 | 198 |
| clock | clk_reg.c | 1294 | 1294 | 1310 | 1310 |
| clock | clock_core.c | 58 | 10 | 36 | 6 |
| core | kw_device.c | 1170 | 1114 | 1172 | 1122 |
| core | kw_drv_wait.c | 656 | 644 | 612 | 604 |
| core | kw_irq.c | 340 | 304 | 356 | 324 |
| dma | dma250.c | 1484 | 1586 | 1334 | 1432 |
| dma | dma_core.c | 1168 | 1182 | 1162 | 1186 |
| dma | pl080.c | 1048 | 1610 | 1038 | 1580 |
| dma | pl330.c | 2582 | 2802 | 2516 | 2672 |
| flash | flash_core.c | 258 | 250 | 214 | 210 |
| flash | spi_nor.c | 8670 | 8670 | 8516 | 8516 |
| flash | spi_nor_parts.c | 842 | 842 | 832 | 832 |
| i2c | i2c_core.c | 642 | 614 | 610 | 580 |
| i2c | i2c_map.c | 4558 | - | 4466 | - |
| i2c | i2c_target.c | 1920 | - | 1874 | - |
| i2c | xi2c.c | 1852 | 1026 | 1768 | 992 |
| mmc | dw_mshc.c | 2080 | 2504 | 2010 | 2428 |
| mmc | dwcmshc.c | 2014 | - | 1938 | - |
| mmc | mmc_core.c | 74 | 68 | 68 | 64 |
| none | xpmic.c | 58 | 58 | 62 | 62 |
| serial | console.c | 28 | 28 | 24 | 24 |
| serial | serial_core.c | 1867 | 2525 | 1873 | 2525 |
| serial | xuart.c | 684 | 692 | 634 | 634 |
| spi | spi_core.c | 638 | 632 | 618 | 614 |
| spi | xqspi.c | 800 | 800 | 720 | 720 |
| spi | xspi.c | 1200 | 1200 | 1162 | 1162 |
| spmi | spmi_core.c | 898 | 892 | 900 | 898 |
| spmi | xspmi.c | 774 | 774 | 732 | 732 |
| subsys/emmc | kw_emmc.c | 3000 | 3654 | 2894 | 3522 |
| subsys/emmc | kw_emmc_erase.c | - | 294 | - | 292 |
| subsys/emmc | kw_emmc_storage.c | 462 | 572 | 462 | 570 |
| subsys/storage | kw_storage.c | 1040 | 1040 | 1024 | 1024 |
| timer | timer_core.c | 238 | 230 | 146 | 142 |
| timer | timer_mod.c | 142 | 142 | 148 | 148 |
| timer | xtimer.c | 758 | 758 | 738 | 738 |
| watchdog | watchdog_core.c | 140 | 552 | 100 | 492 |
| watchdog | xwdt.c | 752 | 752 | 726 | 726 |
