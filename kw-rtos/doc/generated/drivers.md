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
| clock | clk_reg.c | 1296 | 1296 | 1300 | 1300 |
| clock | clock_core.c | 58 | 10 | 36 | 6 |
| core | kw_device.c | 1142 | 1082 | 1132 | 1082 |
| core | kw_drv_wait.c | 656 | 644 | 612 | 604 |
| core | kw_irq.c | 340 | 304 | 356 | 324 |
| dma | dma250.c | 1358 | 1476 | 1238 | 1326 |
| dma | dma_core.c | 1046 | 1060 | 1050 | 1074 |
| dma | pl080.c | 968 | 1536 | 970 | 1504 |
| dma | pl330.c | 2330 | 2526 | 2298 | 2452 |
| flash | flash_core.c | 258 | 250 | 214 | 210 |
| flash | spi_nor.c | 7924 | 7924 | 7712 | 7712 |
| flash | spi_nor_parts.c | 842 | 842 | 832 | 832 |
| i2c | i2c_core.c | 642 | 614 | 610 | 580 |
| i2c | i2c_map.c | 4558 | - | 4466 | - |
| i2c | i2c_target.c | 1920 | - | 1874 | - |
| i2c | xi2c.c | 1844 | 1008 | 1766 | 974 |
| mmc | dw_mshc.c | 2052 | 2472 | 1984 | 2394 |
| mmc | dwcmshc.c | 1988 | - | 1916 | - |
| mmc | mmc_core.c | 74 | 68 | 68 | 64 |
| none | xpmic.c | 58 | 58 | 62 | 62 |
| serial | console.c | 28 | 28 | 24 | 24 |
| serial | serial_core.c | 1721 | 2383 | 1723 | 2391 |
| serial | xuart.c | 684 | 692 | 634 | 634 |
| spi | spi_core.c | 624 | 618 | 606 | 602 |
| spi | xqspi.c | 802 | 802 | 724 | 724 |
| spi | xspi.c | 1200 | 1200 | 1162 | 1162 |
| spmi | spmi_core.c | 898 | 892 | 900 | 898 |
| spmi | xspmi.c | 726 | 726 | 688 | 688 |
| subsys/emmc | kw_emmc.c | 2900 | 3468 | 2832 | 3362 |
| subsys/emmc | kw_emmc_erase.c | - | 294 | - | 292 |
| subsys/emmc | kw_emmc_storage.c | 460 | 570 | 464 | 572 |
| subsys/storage | kw_storage.c | 926 | 926 | 892 | 892 |
| timer | timer_core.c | 238 | 230 | 146 | 142 |
| timer | timer_mod.c | 106 | 106 | 130 | 130 |
| timer | xtimer.c | 750 | 750 | 722 | 722 |
| watchdog | watchdog_core.c | 140 | 548 | 100 | 488 |
| watchdog | xwdt.c | 752 | 752 | 726 | 726 |
