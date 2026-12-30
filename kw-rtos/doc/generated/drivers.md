<!-- Generated: scripts/kwsize.py drivers --md (target doc-sizes). Do not edit. -->
# Sizes of the drivers

Bytes of code and constants of each source when all its functions are used, `-Os`, one device. A class costs its core and
the drivers that the devicetree names; a class without a device costs nothing. A device adds its configuration, 20 bytes
for its object, 4 bytes of RAM for its state, and the data of its driver.

The images are those of `tests/target/classes`, `tests/target/dma` and `tests/target/emmc`; their `CMakeLists.txt` say which
options are on. A source that is in no image of a column has a dash there.

| class | source | Cortex-M0 | Cortex-M0, options on | Cortex-M3 | Cortex-M3, options on |
|---|---|---:|---:|---:|---:|
| block | block_core.c | 128 | 120 | 120 | 116 |
| block | ramdev.c | 338 | 338 | 354 | 354 |
| clock | clk_reg.c | 1316 | 1316 | 1320 | 1320 |
| clock | clock_core.c | 236 | 136 | 204 | 116 |
| core | kw_device.c | 1222 | 1166 | 1204 | 1154 |
| core | kw_dma_map.c | 130 | 130 | 126 | 126 |
| core | kw_drv_wait.c | 656 | 644 | 612 | 604 |
| core | kw_irq.c | 328 | 308 | 334 | 312 |
| dma | dma250.c | 1414 | 1506 | 1266 | 1344 |
| dma | dma_core.c | 1852 | 1866 | 1836 | 1860 |
| dma | pl080.c | 1278 | 1770 | 1244 | 1734 |
| dma | pl330.c | 2624 | 2824 | 2574 | 2704 |
| flash | flash_core.c | 644 | 636 | 620 | 616 |
| flash | spi_nor.c | 10324 | 10324 | 10136 | 10136 |
| flash | spi_nor_parts.c | 842 | 842 | 832 | 832 |
| i2c | i2c_core.c | 668 | 640 | 636 | 606 |
| i2c | i2c_map.c | 4578 | - | 4478 | - |
| i2c | i2c_target.c | 1976 | - | 1956 | - |
| i2c | xi2c.c | 1834 | 1016 | 1756 | 982 |
| mmc | dw_mshc.c | 2852 | 2852 | 2778 | 2778 |
| mmc | dwcmshc.c | 2032 | - | 1968 | - |
| mmc | mmc_core.c | 1313 | 1317 | 1263 | 1279 |
| none | xpmic.c | 58 | 58 | 62 | 62 |
| serial | console.c | 28 | 28 | 24 | 24 |
| serial | serial_core.c | 1977 | 2631 | 2003 | 2673 |
| serial | xuart.c | 662 | 672 | 622 | 622 |
| spi | spi_core.c | 1224 | 1212 | 1192 | 1184 |
| spi | xqspi.c | 998 | 998 | 958 | 958 |
| spi | xspi.c | 1546 | 1546 | 1492 | 1492 |
| spmi | spmi_core.c | 910 | 904 | 914 | 912 |
| spmi | xspmi.c | 772 | 772 | 730 | 730 |
| subsys/emmc | kw_emmc.c | 3502 | 4208 | 3418 | 4096 |
| subsys/emmc | kw_emmc_erase.c | - | 380 | - | 356 |
| subsys/emmc | kw_emmc_storage.c | 724 | 852 | 736 | 864 |
| subsys/storage | kw_storage.c | 1646 | 1646 | 1484 | 1484 |
| timer | timer_core.c | 304 | 296 | 204 | 200 |
| timer | timer_mod.c | 156 | 156 | 156 | 156 |
| timer | xtimer.c | 748 | 748 | 734 | 734 |
| watchdog | watchdog_core.c | 252 | 692 | 208 | 636 |
| watchdog | xwdt.c | 754 | 754 | 742 | 742 |
