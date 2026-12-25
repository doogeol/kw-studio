<!-- Generated: scripts/kwsize.py report --md (target doc-sizes). Do not edit. -->
# Image sizes

Bytes. load: stored image against its region. ram: data RAM against the part behind the boot share block.

| board | cpu | image | code | rodata | data | bss | stacks | noinit | shared | load | ram | tightest limit |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| emu_m0 (placeholder) | cortex-m0 | classes | 58016 | 4308 | 32 | 15388 | 2048 | 256 | 28 | 62356 / 114688 | 17752 / 65472 | load 54 % |
| emu_m0 (placeholder) | cortex-m0 | classes_none | 6764 | 12 | 0 | 1952 | 2048 | 256 | 28 | 6776 / 114688 | 4284 / 65472 | ram 7 % |
| emu_m0 (placeholder) | cortex-m0 | classes_options | 53652 | 3768 | 32 | 15776 | 2048 | 256 | 28 | 57452 / 114688 | 18140 / 65472 | load 50 % |
| emu_m0 (placeholder) | cortex-m0 | diag_log | 19068 | 1824 | 96 | 5952 | 1024 | 1296 | 28 | 20988 / 114688 | 8396 / 65472 | load 18 % |
| emu_m0 (placeholder) | cortex-m0 | diag_shell | 19456 | 1988 | 192 | 4104 | 1024 | 520 | 28 | 21636 / 114688 | 5868 / 65472 | load 19 % |
| emu_m0 (placeholder) | cortex-m0 | dma | 15124 | 360 | 0 | 3076 | 1024 | 256 | 28 | 15484 / 114688 | 4384 / 65472 | load 14 % |
| emu_m0 (placeholder) | cortex-m0 | dma250 | 9584 | 144 | 0 | 2252 | 1024 | 256 | 28 | 9728 / 114688 | 3560 / 65472 | load 8 % |
| emu_m0 (placeholder) | cortex-m0 | dma250_all | 9744 | 144 | 0 | 2648 | 1024 | 256 | 28 | 9888 / 114688 | 3956 / 65472 | load 9 % |
| emu_m0 (placeholder) | cortex-m0 | dma_options | 16068 | 360 | 0 | 4144 | 1024 | 256 | 28 | 16428 / 114688 | 5452 / 65472 | load 14 % |
| emu_m0 (placeholder) | cortex-m0 | drv_1 | 28360 | 1584 | 32 | 4072 | 1024 | 128 | 0 | 29976 / 114688 | 5256 / 65472 | load 26 % |
| emu_m0 (placeholder) | cortex-m0 | drv_2 | 31724 | 1584 | 32 | 4472 | 2048 | 256 | 28 | 33340 / 114688 | 6836 / 65472 | load 29 % |
| emu_m0 (placeholder) | cortex-m0 | drvmod_1 | 22564 | 1432 | 48 | 2496 | 1024 | 128 | 0 | 24044 / 114688 | 3696 / 65472 | load 21 % |
| emu_m0 (placeholder) | cortex-m0 | drvmod_2 | 25968 | 1432 | 48 | 2900 | 2048 | 256 | 28 | 27448 / 114688 | 5280 / 65472 | load 24 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_dw_1 | 14700 | 284 | 0 | 10352 | 1024 | 128 | 0 | 14984 / 114688 | 11504 / 65472 | ram 18 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_dw_2 | 17928 | 284 | 0 | 10752 | 2048 | 256 | 28 | 18212 / 114688 | 13084 / 65472 | ram 20 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_dw_dma_1 | 15124 | 284 | 0 | 10488 | 1024 | 128 | 0 | 15408 / 114688 | 11640 / 65472 | ram 18 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_dw_dma_2 | 18360 | 284 | 0 | 10888 | 2048 | 256 | 28 | 18644 / 114688 | 13220 / 65472 | ram 20 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_sdhci_1 | 14732 | 284 | 0 | 10352 | 1024 | 128 | 0 | 15016 / 114688 | 11504 / 65472 | ram 18 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_sdhci_2 | 17960 | 284 | 0 | 10752 | 2048 | 256 | 28 | 18244 / 114688 | 13084 / 65472 | ram 20 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_sdhci_dma_1 | 15048 | 284 | 0 | 10392 | 1024 | 128 | 0 | 15332 / 114688 | 11544 / 65472 | ram 18 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_sdhci_dma_2 | 18288 | 284 | 0 | 10792 | 2048 | 256 | 28 | 18572 / 114688 | 13124 / 65472 | ram 20 % |
| emu_m0 (placeholder) | cortex-m0 | i2ct_1 | 21088 | 1128 | 4 | 15832 | 1024 | 128 | 0 | 22220 / 114688 | 16988 / 65472 | ram 26 % |
| emu_m0 (placeholder) | cortex-m0 | i2ct_2 | 24584 | 1128 | 4 | 16236 | 2048 | 256 | 28 | 25716 / 114688 | 18572 / 65472 | ram 28 % |
| emu_m0 (placeholder) | cortex-m0 | layout | 6428 | 12 | 4 | 816 | 1024 | 264 | 32 | 6444 / 114688 | 2140 / 65472 | load 6 % |
| emu_m0 (placeholder) | cortex-m0 | layout_lto | 5588 | 12 | 4 | 688 | 1024 | 264 | 32 | 5604 / 114688 | 2012 / 65472 | load 5 % |
| emu_m0 (placeholder) | cortex-m0 | modhost | 41412 | 4084 | 224 | 11208 | 512 | 128 | 0 | 45720 / 114688 | 12072 / 65472 | load 40 % |
| emu_m0 (placeholder) | cortex-m0 | native | 8044 | 444 | 0 | 3152 | 1024 | 256 | 28 | 8488 / 114688 | 4460 / 65472 | load 75 % |
| emu_m0 (placeholder) | cortex-m0 | paths | 38492 | 3208 | 64 | 5680 | 1024 | 8456 | 28 | 41764 / 114688 | 15252 / 65472 | load 36 % |
| emu_m0 (placeholder) | cortex-m0 | port_conf | 9384 | 196 | 32 | 1452 | 1024 | 256 | 28 | 9612 / 114688 | 2792 / 65472 | load 8 % |
| emu_m0 (placeholder) | cortex-m0 | smp_demo | 10152 | 36 | 0 | 17060 | 1024 | 256 | 28 | 10188 / 114688 | 18368 / 65472 | ram 78 % |
| emu_m0 (placeholder) | cortex-m0 | smp_demo_lto | 8752 | 36 | 0 | 16968 | 1024 | 256 | 28 | 8788 / 114688 | 18276 / 65472 | load 78 % |
| emu_m0 (placeholder) | cortex-m0 | trig_jobs_1 | 9856 | 80 | 0 | 2716 | 512 | 128 | 0 | 9936 / 114688 | 3356 / 65472 | load 9 % |
| emu_m0 (placeholder) | cortex-m0 | trig_jobs_2 | 13660 | 80 | 0 | 3116 | 1024 | 256 | 28 | 13740 / 114688 | 4424 / 65472 | load 12 % |
| emu_m0 (placeholder) | cortex-m0 | trig_list_1 | 8908 | 160 | 0 | 3988 | 512 | 128 | 0 | 9068 / 114688 | 4628 / 65472 | load 8 % |
| emu_m0 (placeholder) | cortex-m0 | trig_list_2 | 12752 | 160 | 0 | 4388 | 1024 | 256 | 28 | 12912 / 114688 | 5696 / 65472 | load 11 % |
| emu_m0 (placeholder) | cortex-m0 | trig_soft_1 | 11956 | 236 | 0 | 4524 | 1024 | 128 | 0 | 12192 / 114688 | 5676 / 65472 | load 11 % |
| emu_m0 (placeholder) | cortex-m0 | trig_soft_2 | 16360 | 252 | 0 | 4924 | 2048 | 256 | 28 | 16612 / 114688 | 7256 / 65472 | load 14 % |
| emu_m0 (placeholder) | cortex-m0 | trig_soft_any_1 | 10616 | 92 | 0 | 1984 | 1024 | 128 | 0 | 10708 / 114688 | 3136 / 65472 | load 9 % |
| emu_m0 (placeholder) | cortex-m0 | trig_soft_any_2 | 14372 | 92 | 0 | 2384 | 2048 | 256 | 28 | 14464 / 114688 | 4716 / 65472 | load 13 % |
| emu_m0 (placeholder) | cortex-m0 | trigmod_1 | 23908 | 1188 | 0 | 2636 | 1024 | 128 | 0 | 25096 / 114688 | 3788 / 65472 | load 22 % |
| emu_m0 (placeholder) | cortex-m0 | trigmod_2 | 27440 | 1188 | 0 | 3040 | 2048 | 256 | 28 | 28628 / 114688 | 5372 / 65472 | load 25 % |
| emu_m0 (placeholder) | cortex-m0 | two_users_1 | 25536 | 1660 | 32 | 3456 | 1024 | 128 | 0 | 27228 / 114688 | 4640 / 65472 | load 24 % |
| emu_m0 (placeholder) | cortex-m0 | two_users_2 | 28836 | 1660 | 32 | 3856 | 2048 | 256 | 28 | 30528 / 114688 | 6220 / 65472 | load 27 % |
| emu_m0 (placeholder) | cortex-m0 | upd_app | 30740 | 3292 | 64 | 6804 | 2048 | 256 | 28 | 34096 / 114688 | 9200 / 65472 | load 30 % |
| emu_m0 (placeholder) | cortex-m0 | upd_diag | 32668 | 3544 | 128 | 6804 | 2048 | 256 | 28 | 36340 / 114688 | 9264 / 65472 | load 32 % |
| emu_m0 (placeholder) | cortex-m0 | upd_virtual_chip | 26820 | 2680 | 64 | 8036 | 2048 | 256 | 28 | 29564 / 114688 | 10432 / 65472 | load 26 % |
| emu_m0_s (placeholder) | cortex-m0 | diag_log | 15716 | 1824 | 96 | 4664 | 512 | 1168 | 0 | 17636 / 81920 | 6440 / 49104 | load 22 % |
| emu_m0_s (placeholder) | cortex-m0 | diag_shell | 16396 | 1988 | 192 | 3748 | 512 | 392 | 0 | 18576 / 81920 | 4844 / 49104 | load 23 % |
| emu_m0_s (placeholder) | cortex-m0 | dma250 | 7172 | 144 | 0 | 1916 | 512 | 128 | 0 | 7316 / 81920 | 2556 / 49104 | load 9 % |
| emu_m0_s (placeholder) | cortex-m0 | dma250_all | 7308 | 144 | 0 | 2312 | 512 | 128 | 0 | 7452 / 81920 | 2952 / 49104 | load 9 % |
| emu_m0_s (placeholder) | cortex-m0 | drvmod_1 | 22496 | 1432 | 48 | 2496 | 1024 | 128 | 0 | 23976 / 81920 | 3696 / 49104 | load 29 % |
| emu_m0_s (placeholder) | cortex-m0 | i2ct_1 | 21020 | 1128 | 4 | 15832 | 1024 | 128 | 0 | 22152 / 81920 | 16988 / 49104 | ram 35 % |
| emu_m0_s (placeholder) | cortex-m0 | layout | 4048 | 12 | 4 | 480 | 512 | 136 | 4 | 4064 / 81920 | 1136 / 49104 | load 5 % |
| emu_m0_s (placeholder) | cortex-m0 | layout_lto | 3292 | 12 | 4 | 392 | 512 | 136 | 4 | 3308 / 81920 | 1048 / 49104 | load 4 % |
| emu_m0_s (placeholder) | cortex-m0 | modhost | 41344 | 4084 | 224 | 11208 | 512 | 128 | 0 | 45652 / 81920 | 12072 / 49104 | load 56 % |
| emu_m0_s (placeholder) | cortex-m0 | native | 5376 | 444 | 0 | 2816 | 512 | 128 | 0 | 5820 / 81920 | 3456 / 49104 | load 71 % |
| emu_m0_s (placeholder) | cortex-m0 | paths | 34868 | 3208 | 64 | 5268 | 512 | 8328 | 0 | 38140 / 81920 | 14172 / 49104 | load 47 % |
| emu_m0_s (placeholder) | cortex-m0 | port_conf | 5396 | 168 | 32 | 1116 | 512 | 128 | 0 | 5596 / 81920 | 1788 / 49104 | load 7 % |
| emu_m0_s (placeholder) | cortex-m0 | smp_demo | 7396 | 36 | 0 | 16720 | 512 | 128 | 0 | 7432 / 81920 | 17360 / 49104 | load 81 % |
| emu_m0_s (placeholder) | cortex-m0 | smp_demo_lto | 5984 | 36 | 0 | 16628 | 512 | 128 | 0 | 6020 / 81920 | 17268 / 49104 | ram 77 % |
| emu_m0_s (placeholder) | cortex-m0 | trig_cost | 12268 | 652 | 0 | 13508 | 1024 | 128 | 0 | 12920 / 81920 | 14660 / 49104 | ram 30 % |
| emu_m0_s (placeholder) | cortex-m0 | trig_jobs_1 | 9788 | 80 | 0 | 2716 | 512 | 128 | 0 | 9868 / 81920 | 3356 / 49104 | load 12 % |
| emu_m0_s (placeholder) | cortex-m0 | trig_list_1 | 8840 | 160 | 0 | 3988 | 512 | 128 | 0 | 9000 / 81920 | 4628 / 49104 | load 11 % |
| emu_m0_s (placeholder) | cortex-m0 | trig_rate | 11424 | 228 | 0 | 6476 | 1024 | 128 | 0 | 11652 / 81920 | 7628 / 49104 | ram 16 % |
| emu_m0_s (placeholder) | cortex-m0 | trig_soft_1 | 11888 | 236 | 0 | 4524 | 1024 | 128 | 0 | 12124 / 81920 | 5676 / 49104 | load 15 % |
| emu_m0_s (placeholder) | cortex-m0 | trig_soft_any_1 | 10548 | 92 | 0 | 1984 | 1024 | 128 | 0 | 10640 / 81920 | 3136 / 49104 | load 13 % |
| emu_m0_s (placeholder) | cortex-m0 | trigmod_1 | 23840 | 1188 | 0 | 2636 | 1024 | 128 | 0 | 25028 / 81920 | 3788 / 49104 | load 31 % |
| emu_m0p (placeholder) | cortex-m0plus | diag_log | 19288 | 1824 | 96 | 5952 | 1024 | 1424 | 28 | 21208 / 114688 | 8524 / 65472 | load 18 % |
| emu_m0p (placeholder) | cortex-m0plus | diag_shell | 19676 | 1988 | 192 | 4104 | 1024 | 648 | 28 | 21856 / 114688 | 5996 / 65472 | load 19 % |
| emu_m0p (placeholder) | cortex-m0plus | dma | 15328 | 360 | 0 | 3076 | 1024 | 384 | 28 | 15688 / 114688 | 4512 / 65472 | load 14 % |
| emu_m0p (placeholder) | cortex-m0plus | dma250 | 9788 | 144 | 0 | 2252 | 1024 | 384 | 28 | 9932 / 114688 | 3688 / 65472 | load 9 % |
| emu_m0p (placeholder) | cortex-m0plus | dma250_all | 9948 | 144 | 0 | 2648 | 1024 | 384 | 28 | 10092 / 114688 | 4084 / 65472 | load 9 % |
| emu_m0p (placeholder) | cortex-m0plus | dma_options | 16272 | 360 | 0 | 4144 | 1024 | 384 | 28 | 16632 / 114688 | 5580 / 65472 | load 15 % |
| emu_m0p (placeholder) | cortex-m0plus | drvmod_1 | 22756 | 1432 | 48 | 2496 | 1024 | 192 | 0 | 24236 / 114688 | 3760 / 65472 | load 21 % |
| emu_m0p (placeholder) | cortex-m0plus | i2ct_1 | 21284 | 1128 | 4 | 15832 | 1024 | 192 | 0 | 22416 / 114688 | 17052 / 65472 | ram 26 % |
| emu_m0p (placeholder) | cortex-m0plus | layout | 6608 | 12 | 4 | 816 | 1024 | 392 | 32 | 6624 / 114688 | 2268 / 65472 | load 6 % |
| emu_m0p (placeholder) | cortex-m0plus | layout_lto | 5756 | 12 | 4 | 688 | 1024 | 392 | 32 | 5772 / 114688 | 2140 / 65472 | load 5 % |
| emu_m0p (placeholder) | cortex-m0plus | modhost | 41604 | 4084 | 224 | 11208 | 512 | 192 | 0 | 45912 / 114688 | 12136 / 65472 | load 40 % |
| emu_m0p (placeholder) | cortex-m0plus | native | 8264 | 444 | 0 | 3152 | 1024 | 384 | 28 | 8708 / 114688 | 4588 / 65472 | load 77 % |
| emu_m0p (placeholder) | cortex-m0plus | port_conf | 9604 | 196 | 32 | 1452 | 1024 | 384 | 28 | 9832 / 114688 | 2920 / 65472 | load 9 % |
| emu_m0p (placeholder) | cortex-m0plus | smp_demo | 10384 | 36 | 0 | 17060 | 1024 | 384 | 28 | 10420 / 114688 | 18496 / 65472 | ram 79 % |
| emu_m0p (placeholder) | cortex-m0plus | smp_demo_lto | 8964 | 36 | 0 | 16968 | 1024 | 384 | 28 | 9000 / 114688 | 18404 / 65472 | load 80 % |
| emu_m0p (placeholder) | cortex-m0plus | trig_jobs_1 | 10052 | 80 | 0 | 2716 | 512 | 192 | 0 | 10132 / 114688 | 3420 / 65472 | load 9 % |
| emu_m0p (placeholder) | cortex-m0plus | trig_list_1 | 9104 | 160 | 0 | 3988 | 512 | 192 | 0 | 9264 / 114688 | 4692 / 65472 | load 8 % |
| emu_m0p (placeholder) | cortex-m0plus | trig_soft_1 | 12152 | 236 | 0 | 4524 | 1024 | 192 | 0 | 12388 / 114688 | 5740 / 65472 | load 11 % |
| emu_m0p (placeholder) | cortex-m0plus | trig_soft_any_1 | 10812 | 92 | 0 | 1984 | 1024 | 192 | 0 | 10904 / 114688 | 3200 / 65472 | load 10 % |
| emu_m0p (placeholder) | cortex-m0plus | trigmod_1 | 24100 | 1188 | 0 | 2636 | 1024 | 192 | 0 | 25288 / 114688 | 3852 / 65472 | load 22 % |
| emu_m3 (placeholder) | cortex-m3 | classes | 55656 | 4228 | 32 | 15388 | 2048 | 256 | 28 | 59916 / 114688 | 17752 / 65472 | load 52 % |
| emu_m3 (placeholder) | cortex-m3 | classes_none | 6448 | 12 | 0 | 1952 | 2048 | 256 | 28 | 6460 / 114688 | 4284 / 65472 | ram 7 % |
| emu_m3 (placeholder) | cortex-m3 | classes_options | 51484 | 3688 | 32 | 15776 | 2048 | 256 | 28 | 55204 / 114688 | 18140 / 65472 | load 48 % |
| emu_m3 (placeholder) | cortex-m3 | diag_log | 18256 | 1824 | 96 | 5952 | 1024 | 1296 | 28 | 20176 / 114688 | 8396 / 65472 | load 18 % |
| emu_m3 (placeholder) | cortex-m3 | diag_shell | 18664 | 1988 | 192 | 4104 | 1024 | 520 | 28 | 20844 / 114688 | 5868 / 65472 | load 18 % |
| emu_m3 (placeholder) | cortex-m3 | dma | 14560 | 360 | 0 | 3076 | 1024 | 256 | 28 | 14920 / 114688 | 4384 / 65472 | load 13 % |
| emu_m3 (placeholder) | cortex-m3 | dma250 | 9148 | 144 | 0 | 2252 | 1024 | 256 | 28 | 9292 / 114688 | 3560 / 65472 | load 8 % |
| emu_m3 (placeholder) | cortex-m3 | dma250_all | 9300 | 144 | 0 | 2648 | 1024 | 256 | 28 | 9444 / 114688 | 3956 / 65472 | load 8 % |
| emu_m3 (placeholder) | cortex-m3 | dma_options | 15404 | 360 | 0 | 4144 | 1024 | 256 | 28 | 15764 / 114688 | 5452 / 65472 | load 14 % |
| emu_m3 (placeholder) | cortex-m3 | drv_1 | 27244 | 1584 | 32 | 4072 | 1024 | 128 | 0 | 28860 / 114688 | 5256 / 65472 | load 25 % |
| emu_m3 (placeholder) | cortex-m3 | drv_2 | 30644 | 1584 | 32 | 4472 | 2048 | 256 | 28 | 32260 / 114688 | 6836 / 65472 | load 28 % |
| emu_m3 (placeholder) | cortex-m3 | drvmod_1 | 21160 | 1352 | 48 | 2496 | 1024 | 128 | 0 | 22560 / 114688 | 3696 / 65472 | load 20 % |
| emu_m3 (placeholder) | cortex-m3 | drvmod_2 | 24612 | 1352 | 48 | 2900 | 2048 | 256 | 28 | 26012 / 114688 | 5280 / 65472 | load 23 % |
| emu_m3 (placeholder) | cortex-m3 | emmc_dw_1 | 13848 | 284 | 0 | 10352 | 1024 | 128 | 0 | 14132 / 114688 | 11504 / 65472 | ram 18 % |
| emu_m3 (placeholder) | cortex-m3 | emmc_dw_dma_2 | 17400 | 284 | 0 | 10888 | 2048 | 256 | 28 | 17684 / 114688 | 13220 / 65472 | ram 20 % |
| emu_m3 (placeholder) | cortex-m3 | emmc_sdhci_1 | 13888 | 284 | 0 | 10352 | 1024 | 128 | 0 | 14172 / 114688 | 11504 / 65472 | ram 18 % |
| emu_m3 (placeholder) | cortex-m3 | emmc_sdhci_dma_2 | 17344 | 284 | 0 | 10792 | 2048 | 256 | 28 | 17628 / 114688 | 13124 / 65472 | ram 20 % |
| emu_m3 (placeholder) | cortex-m3 | i2ct_1 | 20212 | 1128 | 4 | 15832 | 1024 | 128 | 0 | 21344 / 114688 | 16988 / 65472 | ram 26 % |
| emu_m3 (placeholder) | cortex-m3 | i2ct_2 | 23640 | 1128 | 4 | 16236 | 2048 | 256 | 28 | 24772 / 114688 | 18572 / 65472 | ram 28 % |
| emu_m3 (placeholder) | cortex-m3 | layout | 6156 | 12 | 4 | 816 | 1024 | 264 | 32 | 6172 / 114688 | 2140 / 65472 | load 5 % |
| emu_m3 (placeholder) | cortex-m3 | layout_lto | 5288 | 12 | 4 | 688 | 1024 | 264 | 32 | 5304 / 114688 | 2012 / 65472 | load 5 % |
| emu_m3 (placeholder) | cortex-m3 | modhost | 39180 | 4004 | 224 | 11208 | 512 | 128 | 0 | 43408 / 114688 | 12072 / 65472 | load 38 % |
| emu_m3 (placeholder) | cortex-m3 | native | 7844 | 444 | 0 | 3152 | 1024 | 256 | 28 | 8288 / 114688 | 4460 / 65472 | load 74 % |
| emu_m3 (placeholder) | cortex-m3 | paths | 37392 | 3208 | 64 | 5680 | 1024 | 8456 | 28 | 40664 / 114688 | 15252 / 65472 | load 35 % |
| emu_m3 (placeholder) | cortex-m3 | port_conf | 8904 | 196 | 32 | 1452 | 1024 | 256 | 28 | 9132 / 114688 | 2792 / 65472 | load 8 % |
| emu_m3 (placeholder) | cortex-m3 | smp_demo | 9804 | 36 | 0 | 17060 | 1024 | 256 | 28 | 9840 / 114688 | 18368 / 65472 | load 80 % |
| emu_m3 (placeholder) | cortex-m3 | smp_demo_lto | 8384 | 36 | 0 | 16968 | 1024 | 256 | 28 | 8420 / 114688 | 18276 / 65472 | ram 78 % |
| emu_m3 (placeholder) | cortex-m3 | trig_jobs_1 | 9168 | 80 | 0 | 2716 | 512 | 128 | 0 | 9248 / 114688 | 3356 / 65472 | load 8 % |
| emu_m3 (placeholder) | cortex-m3 | trig_jobs_2 | 12892 | 80 | 0 | 3116 | 1024 | 256 | 28 | 12972 / 114688 | 4424 / 65472 | load 11 % |
| emu_m3 (placeholder) | cortex-m3 | trig_list_1 | 8452 | 160 | 0 | 3988 | 512 | 128 | 0 | 8612 / 114688 | 4628 / 65472 | load 8 % |
| emu_m3 (placeholder) | cortex-m3 | trig_list_2 | 12212 | 160 | 0 | 4388 | 1024 | 256 | 28 | 12372 / 114688 | 5696 / 65472 | load 11 % |
| emu_m3 (placeholder) | cortex-m3 | trig_soft_1 | 11764 | 260 | 0 | 4548 | 1024 | 128 | 0 | 12024 / 114688 | 5700 / 65472 | load 10 % |
| emu_m3 (placeholder) | cortex-m3 | trig_soft_2 | 15952 | 276 | 0 | 4948 | 2048 | 256 | 28 | 16228 / 114688 | 7280 / 65472 | load 14 % |
| emu_m3 (placeholder) | cortex-m3 | trig_soft_any_1 | 9920 | 92 | 0 | 1984 | 1024 | 128 | 0 | 10012 / 114688 | 3136 / 65472 | load 9 % |
| emu_m3 (placeholder) | cortex-m3 | trig_soft_any_2 | 13604 | 92 | 0 | 2384 | 2048 | 256 | 28 | 13696 / 114688 | 4716 / 65472 | load 12 % |
| emu_m3 (placeholder) | cortex-m3 | trigmod_1 | 22356 | 1108 | 0 | 2636 | 1024 | 128 | 0 | 23464 / 114688 | 3788 / 65472 | load 20 % |
| emu_m3 (placeholder) | cortex-m3 | trigmod_2 | 25900 | 1108 | 0 | 3040 | 2048 | 256 | 28 | 27008 / 114688 | 5372 / 65472 | load 24 % |
| emu_m3 (placeholder) | cortex-m3 | two_users_1 | 24412 | 1660 | 32 | 3456 | 1024 | 128 | 0 | 26104 / 114688 | 4640 / 65472 | load 23 % |
| emu_m3 (placeholder) | cortex-m3 | two_users_2 | 27676 | 1660 | 32 | 3856 | 2048 | 256 | 28 | 29368 / 114688 | 6220 / 65472 | load 26 % |
| emu_m3 (placeholder) | cortex-m3 | upd_app | 29876 | 3292 | 64 | 6804 | 2048 | 256 | 28 | 33232 / 114688 | 9200 / 65472 | load 29 % |
| emu_m3 (placeholder) | cortex-m3 | upd_diag | 31764 | 3544 | 128 | 6804 | 2048 | 256 | 28 | 35436 / 114688 | 9264 / 65472 | load 31 % |
| emu_m3_s (placeholder) | cortex-m3 | diag_log | 14952 | 1824 | 96 | 4664 | 512 | 1168 | 0 | 16872 / 81920 | 6440 / 49104 | load 21 % |
| emu_m3_s (placeholder) | cortex-m3 | diag_shell | 15616 | 1988 | 192 | 3748 | 512 | 392 | 0 | 17796 / 81920 | 4844 / 49104 | load 22 % |
| emu_m3_s (placeholder) | cortex-m3 | dma250 | 6704 | 144 | 0 | 1916 | 512 | 128 | 0 | 6848 / 81920 | 2556 / 49104 | load 8 % |
| emu_m3_s (placeholder) | cortex-m3 | dma250_all | 6876 | 144 | 0 | 2312 | 512 | 128 | 0 | 7020 / 81920 | 2952 / 49104 | load 9 % |
| emu_m3_s (placeholder) | cortex-m3 | drvmod_1 | 21088 | 1352 | 48 | 2496 | 1024 | 128 | 0 | 22488 / 81920 | 3696 / 49104 | load 27 % |
| emu_m3_s (placeholder) | cortex-m3 | i2ct_1 | 20140 | 1128 | 4 | 15832 | 1024 | 128 | 0 | 21272 / 81920 | 16988 / 49104 | ram 35 % |
| emu_m3_s (placeholder) | cortex-m3 | layout | 3860 | 12 | 4 | 480 | 512 | 136 | 4 | 3876 / 81920 | 1136 / 49104 | load 5 % |
| emu_m3_s (placeholder) | cortex-m3 | layout_lto | 3100 | 12 | 4 | 392 | 512 | 136 | 4 | 3116 / 81920 | 1048 / 49104 | load 4 % |
| emu_m3_s (placeholder) | cortex-m3 | modhost | 39108 | 4004 | 224 | 11208 | 512 | 128 | 0 | 43336 / 81920 | 12072 / 49104 | load 53 % |
| emu_m3_s (placeholder) | cortex-m3 | native | 5184 | 444 | 0 | 2816 | 512 | 128 | 0 | 5628 / 81920 | 3456 / 49104 | load 79 % |
| emu_m3_s (placeholder) | cortex-m3 | paths | 33664 | 3208 | 64 | 5268 | 512 | 8328 | 0 | 36936 / 81920 | 14172 / 49104 | load 45 % |
| emu_m3_s (placeholder) | cortex-m3 | port_conf | 4992 | 168 | 32 | 1116 | 512 | 128 | 0 | 5192 / 81920 | 1788 / 49104 | load 6 % |
| emu_m3_s (placeholder) | cortex-m3 | smp_demo | 7052 | 36 | 0 | 16720 | 512 | 128 | 0 | 7088 / 81920 | 17360 / 49104 | ram 77 % |
| emu_m3_s (placeholder) | cortex-m3 | smp_demo_lto | 5644 | 36 | 0 | 16628 | 512 | 128 | 0 | 5680 / 81920 | 17268 / 49104 | load 79 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_cost | 11560 | 652 | 0 | 13508 | 1024 | 128 | 0 | 12212 / 81920 | 14660 / 49104 | ram 30 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_jobs_1 | 9096 | 80 | 0 | 2716 | 512 | 128 | 0 | 9176 / 81920 | 3356 / 49104 | load 11 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_list_1 | 8380 | 160 | 0 | 3988 | 512 | 128 | 0 | 8540 / 81920 | 4628 / 49104 | load 10 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_rate | 10772 | 228 | 0 | 6476 | 1024 | 128 | 0 | 11000 / 81920 | 7628 / 49104 | ram 16 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_soft_1 | 11692 | 260 | 0 | 4548 | 1024 | 128 | 0 | 11952 / 81920 | 5700 / 49104 | load 15 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_soft_any_1 | 9848 | 92 | 0 | 1984 | 1024 | 128 | 0 | 9940 / 81920 | 3136 / 49104 | load 12 % |
| emu_m3_s (placeholder) | cortex-m3 | trigmod_1 | 22284 | 1108 | 0 | 2636 | 1024 | 128 | 0 | 23392 / 81920 | 3788 / 49104 | load 29 % |
| qemu_m3 | cortex-m3 | dma | 12564 | 448 | 32 | 2784 | 512 | 128 | 0 | 13044 / 4177920 | 3456 / 4194256 | load 11 % |
| qemu_m3 | cortex-m3 | dma250 | 8824 | 240 | 32 | 1960 | 512 | 128 | 0 | 9096 / 4177920 | 2632 / 4194256 | load 8 % |
| qemu_m3 | cortex-m3 | dma250_all | 9076 | 240 | 32 | 2356 | 512 | 128 | 0 | 9348 / 4177920 | 3028 / 4194256 | load 8 % |
| qemu_m3 | cortex-m3 | dma_options | 13512 | 448 | 32 | 3852 | 512 | 128 | 0 | 13992 / 4177920 | 4524 / 4194256 | load 12 % |
| qemu_m3 | cortex-m3 | layout | 6408 | 132 | 36 | 532 | 512 | 136 | 4 | 6576 / 4177920 | 1220 / 4194256 | load 6 % |
| qemu_m3 | cortex-m3 | layout_lto | 5016 | 128 | 4 | 440 | 512 | 136 | 4 | 5148 / 4177920 | 1096 / 4194256 | load 4 % |
| qemu_m3 | cortex-m3 | modhost | 42684 | 4272 | 256 | 11356 | 512 | 128 | 0 | 47212 / 4177920 | 12252 / 4194256 | load 41 % |
| qemu_m3 | cortex-m3 | native | 10308 | 1268 | 32 | 2868 | 512 | 128 | 0 | 11608 / 4177920 | 3540 / 4194256 | load 76 % |
| qemu_m3 | cortex-m3 | native_builtin | 11116 | 772 | 32 | 6556 | 1024 | 128 | 0 | 11920 / 4177920 | 7740 / 4194256 | ram 12 % |
| qemu_m3 | cortex-m3 | native_cost | 10268 | 272 | 32 | 2972 | 1024 | 128 | 0 | 10572 / 4177920 | 4156 / 4194256 | load 9 % |
| qemu_m3 | cortex-m3 | native_loader | 36536 | 1760 | 64 | 39312 | 512 | 128 | 0 | 38360 / 4177920 | 40016 / 4194256 | ram 61 % |
| qemu_m3 | cortex-m3 | native_mod | 24488 | 3664 | 80 | 21188 | 512 | 128 | 0 | 28232 / 4177920 | 21908 / 4194256 | ram 33 % |
| qemu_m3 | cortex-m3 | port_conf | 6716 | 260 | 32 | 1168 | 512 | 128 | 0 | 7008 / 4177920 | 1840 / 4194256 | load 6 % |
| qemu_m3 | cortex-m3 | smp_demo | 10232 | 876 | 32 | 16772 | 512 | 128 | 0 | 11140 / 4177920 | 17444 / 4194256 | load 78 % |
| qemu_m3 | cortex-m3 | smp_demo_lto | 8824 | 872 | 32 | 16676 | 512 | 128 | 0 | 9728 / 4177920 | 17348 / 4194256 | ram 77 % |
| qemu_m3 | cortex-m3 | trig_vsync | 15824 | 852 | 32 | 4864 | 1024 | 128 | 0 | 16708 / 4177920 | 6048 / 4194256 | load 80 % |
| qemu_m4f | cortex-m4f | dma | 12668 | 448 | 32 | 2784 | 512 | 256 | 0 | 13148 / 4177920 | 3584 / 4194256 | load 11 % |
| qemu_m4f | cortex-m4f | dma250 | 8932 | 240 | 32 | 1960 | 512 | 256 | 0 | 9204 / 4177920 | 2760 / 4194256 | load 8 % |
| qemu_m4f | cortex-m4f | dma250_all | 9188 | 240 | 32 | 2356 | 512 | 256 | 0 | 9460 / 4177920 | 3156 / 4194256 | load 8 % |
| qemu_m4f | cortex-m4f | dma_options | 13620 | 448 | 32 | 3852 | 512 | 256 | 0 | 14100 / 4177920 | 4652 / 4194256 | load 12 % |
| qemu_m4f | cortex-m4f | layout | 6512 | 132 | 36 | 532 | 512 | 264 | 4 | 6680 / 4177920 | 1348 / 4194256 | load 6 % |
| qemu_m4f | cortex-m4f | layout_lto | 5104 | 128 | 4 | 440 | 512 | 264 | 4 | 5236 / 4177920 | 1224 / 4194256 | load 5 % |
| qemu_m4f | cortex-m4f | modhost | 42828 | 4272 | 256 | 11356 | 512 | 256 | 0 | 47356 / 4177920 | 12380 / 4194256 | load 41 % |
| qemu_m4f | cortex-m4f | native | 10432 | 1268 | 32 | 2868 | 512 | 256 | 0 | 11732 / 4177920 | 3668 / 4194256 | load 76 % |
| qemu_m4f | cortex-m4f | native_builtin | 11236 | 772 | 32 | 6556 | 1024 | 256 | 0 | 12040 / 4177920 | 7868 / 4194256 | ram 12 % |
| qemu_m4f | cortex-m4f | native_cost | 10380 | 272 | 32 | 2972 | 1024 | 256 | 0 | 10684 / 4177920 | 4284 / 4194256 | load 9 % |
| qemu_m4f | cortex-m4f | native_loader | 36680 | 1760 | 64 | 39312 | 512 | 256 | 0 | 38504 / 4177920 | 40144 / 4194256 | ram 61 % |
| qemu_m4f | cortex-m4f | native_mod | 24632 | 3664 | 80 | 21188 | 512 | 256 | 0 | 28376 / 4177920 | 22036 / 4194256 | ram 34 % |
| qemu_m4f | cortex-m4f | port_conf | 6828 | 260 | 32 | 1168 | 512 | 256 | 0 | 7120 / 4177920 | 1968 / 4194256 | load 6 % |
| qemu_m4f | cortex-m4f | smp_demo | 10348 | 876 | 32 | 16772 | 512 | 256 | 0 | 11256 / 4177920 | 17572 / 4194256 | load 79 % |
| qemu_m4f | cortex-m4f | smp_demo_lto | 8956 | 872 | 32 | 16676 | 512 | 256 | 0 | 9860 / 4177920 | 17476 / 4194256 | ram 78 % |
| qemu_m4f | cortex-m4f | trig_vsync | 15952 | 852 | 32 | 4864 | 1024 | 256 | 0 | 16836 / 4177920 | 6176 / 4194256 | ram 80 % |
| qemu_m7f | cortex-m7f | dma | 13084 | 448 | 32 | 3020 | 512 | 256 | 0 | 13564 / 4177920 | 3820 / 4194256 | load 12 % |
| qemu_m7f | cortex-m7f | dma250 | 9264 | 240 | 32 | 1960 | 512 | 256 | 0 | 9536 / 4177920 | 2760 / 4194256 | load 8 % |
| qemu_m7f | cortex-m7f | dma250_all | 9520 | 240 | 32 | 2356 | 512 | 256 | 0 | 9792 / 4177920 | 3156 / 4194256 | load 9 % |
| qemu_m7f | cortex-m7f | dma_options | 14064 | 448 | 32 | 4108 | 512 | 256 | 0 | 14544 / 4177920 | 4908 / 4194256 | load 13 % |
| qemu_m7f | cortex-m7f | layout | 6660 | 132 | 36 | 532 | 512 | 264 | 4 | 6828 / 4177920 | 1348 / 4194256 | load 6 % |
| qemu_m7f | cortex-m7f | layout_lto | 5220 | 128 | 4 | 440 | 512 | 264 | 4 | 5352 / 4177920 | 1224 / 4194256 | load 5 % |
| qemu_m7f | cortex-m7f | modhost | 43168 | 4304 | 256 | 11356 | 512 | 256 | 0 | 47728 / 4177920 | 12380 / 4194256 | load 42 % |
| qemu_m7f | cortex-m7f | native | 10580 | 1268 | 32 | 2868 | 512 | 256 | 0 | 11880 / 4177920 | 3668 / 4194256 | load 77 % |
| qemu_m7f | cortex-m7f | native_builtin | 11388 | 772 | 32 | 6556 | 1024 | 256 | 0 | 12192 / 4177920 | 7868 / 4194256 | ram 12 % |
| qemu_m7f | cortex-m7f | native_cost | 10532 | 272 | 32 | 2972 | 1024 | 256 | 0 | 10836 / 4177920 | 4284 / 4194256 | load 9 % |
| qemu_m7f | cortex-m7f | native_loader | 36892 | 1760 | 64 | 39312 | 512 | 256 | 0 | 38716 / 4177920 | 40144 / 4194256 | ram 61 % |
| qemu_m7f | cortex-m7f | native_mod | 24860 | 3664 | 80 | 21188 | 512 | 256 | 0 | 28604 / 4177920 | 22036 / 4194256 | ram 34 % |
| qemu_m7f | cortex-m7f | port_conf | 7112 | 260 | 32 | 1360 | 512 | 256 | 0 | 7404 / 4177920 | 2160 / 4194256 | load 6 % |
| qemu_m7f | cortex-m7f | smp_demo | 10492 | 876 | 32 | 16772 | 512 | 256 | 0 | 11400 / 4177920 | 17572 / 4194256 | load 80 % |
| qemu_m7f | cortex-m7f | smp_demo_lto | 9072 | 872 | 32 | 16676 | 512 | 256 | 0 | 9976 / 4177920 | 17476 / 4194256 | ram 78 % |
| qemu_m7f | cortex-m7f | trig_vsync | 16092 | 852 | 32 | 4864 | 1024 | 256 | 0 | 16976 / 4177920 | 6176 / 4194256 | load 81 % |
| ref_m0 (placeholder) | cortex-m0 | modhost | 58204 | 5864 | 256 | 11492 | 512 | 128 | 0 | 64324 / 114688 | 12388 / 65448 | load 56 % |
| ref_m0 (placeholder) | cortex-m0 | native | 26792 | 2036 | 32 | 3340 | 1024 | 256 | 28 | 28860 / 114688 | 4680 / 65448 | load 81 % |
| ref_m0 (placeholder) | cortex-m0 | native_mod | 41596 | 4464 | 80 | 21668 | 1024 | 256 | 28 | 46140 / 114688 | 23056 / 65448 | load 40 % |
| ref_m0 (placeholder) | cortex-m0 | port_conf | 12672 | 592 | 32 | 1532 | 1024 | 256 | 28 | 13296 / 114688 | 2872 / 65448 | load 12 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo | 16176 | 884 | 32 | 17152 | 1024 | 256 | 28 | 17092 / 114688 | 18492 / 65448 | load 79 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo_lto | 14636 | 884 | 32 | 17056 | 1024 | 256 | 28 | 15552 / 114688 | 18396 / 65448 | load 80 % |
| ref_m3 (placeholder) | cortex-m3 | emmc_fs | 51288 | 2096 | 64 | 6300 | 2048 | 512 | 44 | 53448 / 114688 | 8968 / 65448 | load 47 % |
| ref_m3 (placeholder) | cortex-m3 | i2c_target | 42532 | 2508 | 36 | 11088 | 2048 | 512 | 44 | 45076 / 114688 | 13728 / 65448 | load 39 % |
| ref_m3 (placeholder) | cortex-m3 | modhost | 70432 | 6904 | 256 | 13360 | 512 | 128 | 0 | 77592 / 114688 | 14256 / 65448 | load 68 % |
| ref_m3 (placeholder) | cortex-m3 | native | 37532 | 2944 | 32 | 4416 | 2048 | 512 | 44 | 40508 / 114688 | 7052 / 65448 | load 79 % |
| ref_m3 (placeholder) | cortex-m3 | native_mod | 52548 | 5424 | 80 | 22744 | 2048 | 512 | 44 | 58052 / 114688 | 25428 / 65448 | load 51 % |
| ref_m3 (placeholder) | cortex-m3 | port_conf | 22528 | 1048 | 32 | 2580 | 2048 | 512 | 44 | 23608 / 114688 | 5216 / 65448 | load 21 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo | 15576 | 1284 | 32 | 17712 | 2048 | 512 | 44 | 16892 / 114688 | 20348 / 65448 | load 80 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo_lto | 14160 | 1284 | 32 | 17616 | 2048 | 512 | 44 | 15476 / 114688 | 20252 / 65448 | load 80 % |
| ref_m3 (placeholder) | cortex-m3 | two_users | 38776 | 1976 | 32 | 4464 | 2048 | 512 | 44 | 40784 / 114688 | 7100 / 65448 | load 36 % |
| ref_m3_b (placeholder) | cortex-m3 | emmc_fs | 52748 | 2124 | 64 | 6892 | 2048 | 512 | 44 | 54936 / 114688 | 9560 / 65448 | load 48 % |
| ref_m3_b (placeholder) | cortex-m3 | i2c_target | 43992 | 2536 | 36 | 11676 | 2048 | 512 | 44 | 46564 / 114688 | 14316 / 65448 | load 41 % |
| ref_m3_b (placeholder) | cortex-m3 | modhost | 71936 | 6928 | 256 | 13948 | 512 | 128 | 0 | 79120 / 114688 | 14844 / 65448 | load 69 % |
| ref_m3_b (placeholder) | cortex-m3 | native | 38992 | 2972 | 32 | 5008 | 2048 | 512 | 44 | 41996 / 114688 | 7644 / 65448 | load 82 % |
| ref_m3_b (placeholder) | cortex-m3 | native_mod | 54008 | 5452 | 80 | 23336 | 2048 | 512 | 44 | 59540 / 114688 | 26020 / 65448 | load 52 % |
| ref_m3_b (placeholder) | cortex-m3 | port_conf | 23988 | 1072 | 32 | 3172 | 2048 | 512 | 44 | 25092 / 114688 | 5808 / 65448 | load 22 % |
| ref_m3_b (placeholder) | cortex-m3 | smp_demo | 15584 | 1284 | 32 | 17712 | 2048 | 512 | 44 | 16900 / 114688 | 20348 / 65448 | load 81 % |
| ref_m3_b (placeholder) | cortex-m3 | smp_demo_lto | 14176 | 1284 | 32 | 17616 | 2048 | 512 | 44 | 15492 / 114688 | 20252 / 65448 | load 80 % |
| ref_m3_b (placeholder) | cortex-m3 | two_users | 40236 | 2004 | 32 | 5056 | 2048 | 512 | 44 | 42272 / 114688 | 7692 / 65448 | load 37 % |
| ref_m3_pio (placeholder) | cortex-m3 | emmc_fs | 49696 | 2096 | 64 | 6276 | 2048 | 512 | 44 | 51856 / 114688 | 8944 / 65448 | load 45 % |
| ref_m3_pio (placeholder) | cortex-m3 | i2c_target | 41032 | 2508 | 36 | 11064 | 2048 | 512 | 44 | 43576 / 114688 | 13704 / 65448 | load 38 % |
| ref_m3_pio (placeholder) | cortex-m3 | modhost | 69632 | 6900 | 256 | 13336 | 512 | 128 | 0 | 76788 / 114688 | 14232 / 65448 | load 67 % |
| ref_m3_pio (placeholder) | cortex-m3 | native | 36032 | 2944 | 32 | 4392 | 2048 | 512 | 44 | 39008 / 114688 | 7028 / 65448 | load 76 % |
| ref_m3_pio (placeholder) | cortex-m3 | native_mod | 51064 | 5424 | 80 | 22720 | 2048 | 512 | 44 | 56568 / 114688 | 25404 / 65448 | load 49 % |
| ref_m3_pio (placeholder) | cortex-m3 | port_conf | 22528 | 1048 | 32 | 2580 | 2048 | 512 | 44 | 23608 / 114688 | 5216 / 65448 | load 21 % |
| ref_m3_pio (placeholder) | cortex-m3 | smp_demo | 15584 | 1284 | 32 | 17712 | 2048 | 512 | 44 | 16900 / 114688 | 20348 / 65448 | load 81 % |
| ref_m3_pio (placeholder) | cortex-m3 | smp_demo_lto | 14176 | 1284 | 32 | 17616 | 2048 | 512 | 44 | 15492 / 114688 | 20252 / 65448 | load 80 % |
| ref_m3_pio (placeholder) | cortex-m3 | two_users | 37184 | 1976 | 32 | 4440 | 2048 | 512 | 44 | 39192 / 114688 | 7076 / 65448 | load 34 % |
| ref_m3_q (placeholder) | cortex-m3 | emmc_fs | 52344 | 2240 | 64 | 6424 | 2048 | 512 | 44 | 54648 / 114688 | 9092 / 65448 | load 48 % |
| ref_m3_q (placeholder) | cortex-m3 | i2c_target | 43588 | 2656 | 36 | 11212 | 2048 | 512 | 44 | 46280 / 114688 | 13852 / 65448 | load 40 % |
| ref_m3_q (placeholder) | cortex-m3 | modhost | 71456 | 7064 | 256 | 13484 | 512 | 128 | 0 | 78776 / 114688 | 14380 / 65448 | load 69 % |
| ref_m3_q (placeholder) | cortex-m3 | native | 38588 | 3092 | 32 | 4540 | 2048 | 512 | 44 | 41712 / 114688 | 7176 / 65448 | load 81 % |
| ref_m3_q (placeholder) | cortex-m3 | native_mod | 53604 | 5584 | 80 | 22872 | 2048 | 512 | 44 | 59268 / 114688 | 25556 / 65448 | load 52 % |
| ref_m3_q (placeholder) | cortex-m3 | port_conf | 25028 | 1128 | 32 | 2664 | 2048 | 512 | 44 | 26188 / 114688 | 5300 / 65448 | load 23 % |
| ref_m3_q (placeholder) | cortex-m3 | smp_demo | 15584 | 1284 | 32 | 17712 | 2048 | 512 | 44 | 16900 / 114688 | 20348 / 65448 | load 81 % |
| ref_m3_q (placeholder) | cortex-m3 | smp_demo_lto | 14176 | 1284 | 32 | 17616 | 2048 | 512 | 44 | 15492 / 114688 | 20252 / 65448 | load 80 % |
| ref_m3_q (placeholder) | cortex-m3 | two_users | 39832 | 2124 | 32 | 4588 | 2048 | 512 | 44 | 41988 / 114688 | 7224 / 65448 | load 37 % |
| ref_m3_r2 (placeholder) | cortex-m3 | emmc_fs | 51304 | 2096 | 64 | 6300 | 2048 | 512 | 44 | 53464 / 114688 | 8968 / 65448 | load 47 % |
| ref_m3_r2 (placeholder) | cortex-m3 | i2c_target | 42548 | 2508 | 36 | 11088 | 2048 | 512 | 44 | 45092 / 114688 | 13728 / 65448 | load 39 % |
| ref_m3_r2 (placeholder) | cortex-m3 | modhost | 70432 | 6904 | 256 | 13360 | 512 | 128 | 0 | 77592 / 114688 | 14256 / 65448 | load 68 % |
| ref_m3_r2 (placeholder) | cortex-m3 | native | 37548 | 2944 | 32 | 4416 | 2048 | 512 | 44 | 40524 / 114688 | 7052 / 65448 | load 79 % |
| ref_m3_r2 (placeholder) | cortex-m3 | native_mod | 52564 | 5424 | 80 | 22744 | 2048 | 512 | 44 | 58068 / 114688 | 25428 / 65448 | load 51 % |
| ref_m3_r2 (placeholder) | cortex-m3 | port_conf | 22560 | 1048 | 32 | 2580 | 2048 | 512 | 44 | 23640 / 114688 | 5216 / 65448 | load 21 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo | 15600 | 1284 | 32 | 17712 | 2048 | 512 | 44 | 16916 / 114688 | 20348 / 65448 | load 81 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo_lto | 14188 | 1284 | 32 | 17616 | 2048 | 512 | 44 | 15504 / 114688 | 20252 / 65448 | load 80 % |
| ref_m3_r2 (placeholder) | cortex-m3 | two_users | 38792 | 1976 | 32 | 4464 | 2048 | 512 | 44 | 40800 / 114688 | 7100 / 65448 | load 36 % |
| ref_m3_s (placeholder) | cortex-m3 | emmc_fs | 47956 | 1916 | 64 | 5600 | 1024 | 256 | 28 | 49936 / 114688 | 6972 / 32704 | load 44 % |
| ref_m3_s (placeholder) | cortex-m3 | i2c_target | 39288 | 2328 | 36 | 10388 | 1024 | 256 | 28 | 41652 / 114688 | 11732 / 32704 | load 36 % |
| ref_m3_s (placeholder) | cortex-m3 | modhost | 66860 | 6536 | 256 | 13212 | 512 | 128 | 0 | 73652 / 114688 | 14108 / 32704 | load 64 % |
| ref_m3_s (placeholder) | cortex-m3 | native | 34288 | 2764 | 32 | 3716 | 1024 | 256 | 28 | 37084 / 114688 | 5056 / 32704 | load 32 % |
| ref_m3_s (placeholder) | cortex-m3 | native_mod | 49084 | 5228 | 80 | 22044 | 1024 | 256 | 28 | 54392 / 114688 | 23432 / 32704 | ram 72 % |
| ref_m3_s (placeholder) | cortex-m3 | port_conf | 21516 | 968 | 32 | 1916 | 1024 | 256 | 28 | 22516 / 114688 | 3256 / 32704 | load 20 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo | 14884 | 1192 | 32 | 17140 | 1024 | 256 | 28 | 16108 / 114688 | 18480 / 32704 | ram 57 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo_lto | 13428 | 1188 | 32 | 17044 | 1024 | 256 | 28 | 14648 / 114688 | 18384 / 32704 | ram 56 % |
| ref_m3_s (placeholder) | cortex-m3 | two_users | 35444 | 1796 | 32 | 3764 | 1024 | 256 | 28 | 37272 / 114688 | 5104 / 32704 | load 32 % |
| ref_m4f (placeholder) | cortex-m4f | emmc_fs | 36404 | 992 | 64 | 5424 | 1024 | 512 | 28 | 37460 / 114688 | 7052 / 65448 | load 33 % |
| ref_m4f (placeholder) | cortex-m4f | i2c_target | 27852 | 1424 | 36 | 10212 | 1024 | 512 | 28 | 29312 / 114688 | 11812 / 65448 | load 26 % |
| ref_m4f (placeholder) | cortex-m4f | modhost | 53680 | 5224 | 256 | 13036 | 512 | 256 | 0 | 59160 / 114688 | 14060 / 65448 | load 52 % |
| ref_m4f (placeholder) | cortex-m4f | native | 22844 | 1856 | 32 | 3540 | 1024 | 512 | 28 | 24732 / 114688 | 5136 / 65448 | load 78 % |
| ref_m4f (placeholder) | cortex-m4f | native_mod | 37504 | 4288 | 80 | 21868 | 1024 | 512 | 28 | 41872 / 114688 | 23512 / 65448 | load 37 % |
| ref_m4f (placeholder) | cortex-m4f | port_conf | 20224 | 800 | 32 | 1836 | 1024 | 512 | 28 | 21056 / 114688 | 3432 / 65448 | load 18 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo | 15000 | 1192 | 32 | 17140 | 1024 | 512 | 28 | 16224 / 114688 | 18736 / 65448 | load 79 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo_lto | 13564 | 1188 | 32 | 17044 | 1024 | 512 | 28 | 14784 / 114688 | 18640 / 65448 | load 80 % |
| ref_m7f (placeholder) | cortex-m7f | emmc_fs | 46884 | 1896 | 64 | 5516 | 1024 | 512 | 28 | 48844 / 114688 | 7144 / 65448 | load 43 % |
| ref_m7f (placeholder) | cortex-m7f | modhost | 65044 | 6372 | 256 | 13128 | 512 | 256 | 0 | 71672 / 114688 | 14152 / 65448 | load 62 % |
| ref_m7f (placeholder) | cortex-m7f | native | 33884 | 2760 | 32 | 3632 | 1024 | 512 | 28 | 36676 / 114688 | 5228 / 65448 | load 81 % |
| ref_m7f (placeholder) | cortex-m7f | native_mod | 48780 | 5204 | 80 | 21960 | 1024 | 512 | 28 | 54064 / 114688 | 23604 / 65448 | load 47 % |
| ref_m7f (placeholder) | cortex-m7f | port_conf | 18332 | 900 | 32 | 1800 | 1024 | 512 | 28 | 19264 / 114688 | 3396 / 65448 | load 17 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo | 15756 | 1284 | 32 | 17152 | 1024 | 512 | 28 | 17072 / 114688 | 18748 / 65448 | load 79 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo_lto | 14296 | 1284 | 32 | 17056 | 1024 | 512 | 28 | 15612 / 114688 | 18652 / 65448 | load 80 % |

## Loadable modules

Bytes. file: the .kwm file. ram: image, bss and stack; the loader adds its entry of 40 bytes and the header of the block, and to a program the thread object.

| board | module | file | image | bss | stack | ram | tightest limit |
|---|---|---:|---:|---:|---:|---:|---:|
| emu_m0 (placeholder) | class_gate | 88 | 40 | 0 | 512 | 552 | ram 3 % |
| emu_m0 (placeholder) | class_user | 416 | 336 | 512 | 512 | 1360 | ram 8 % |
| emu_m0 (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m0 (placeholder) | drvmod_pair | 422 | 340 | 948 | 768 | 2056 | ram 13 % |
| emu_m0 (placeholder) | drvmod_xspmi | 974 | 872 | 0 | 0 | 872 | file 6 % |
| emu_m0 (placeholder) | hello_drv | 422 | 324 | 64 | 0 | 388 | file 3 % |
| emu_m0 (placeholder) | paths_module | 906 | 760 | 132 | 512 | 1404 | ram 9 % |
| emu_m0 (placeholder) | plain | 300 | 236 | 4 | 512 | 752 | ram 5 % |
| emu_m0 (placeholder) | shellcmd_drv | 250 | 184 | 4 | 0 | 188 | file 2 % |
| emu_m0 (placeholder) | trigmod_left | 346 | 268 | 236 | 0 | 504 | ram 3 % |
| emu_m0 (placeholder) | trigmod_scene | 366 | 288 | 80 | 0 | 368 | ram 2 % |
| emu_m0 (placeholder) | twofile_drv | 166 | 104 | 0 | 0 | 104 | file 1 % |
| emu_m0_s (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m0_s (placeholder) | drvmod_pair | 422 | 340 | 948 | 768 | 2056 | ram 13 % |
| emu_m0_s (placeholder) | drvmod_xspmi | 974 | 872 | 0 | 0 | 872 | file 6 % |
| emu_m0_s (placeholder) | hello_drv | 422 | 324 | 64 | 0 | 388 | file 3 % |
| emu_m0_s (placeholder) | paths_module | 906 | 760 | 132 | 512 | 1404 | ram 9 % |
| emu_m0_s (placeholder) | plain | 300 | 236 | 4 | 512 | 752 | ram 5 % |
| emu_m0_s (placeholder) | shellcmd_drv | 250 | 184 | 4 | 0 | 188 | file 2 % |
| emu_m0_s (placeholder) | trigmod_left | 346 | 268 | 236 | 0 | 504 | ram 3 % |
| emu_m0_s (placeholder) | trigmod_scene | 366 | 288 | 80 | 0 | 368 | ram 2 % |
| emu_m0_s (placeholder) | twofile_drv | 166 | 104 | 0 | 0 | 104 | file 1 % |
| emu_m0p (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m0p (placeholder) | drvmod_pair | 422 | 340 | 948 | 768 | 2056 | ram 13 % |
| emu_m0p (placeholder) | drvmod_xspmi | 974 | 872 | 0 | 0 | 872 | file 6 % |
| emu_m0p (placeholder) | hello_drv | 422 | 324 | 64 | 0 | 388 | file 3 % |
| emu_m0p (placeholder) | plain | 300 | 236 | 4 | 512 | 752 | ram 5 % |
| emu_m0p (placeholder) | shellcmd_drv | 250 | 184 | 4 | 0 | 188 | file 2 % |
| emu_m0p (placeholder) | trigmod_left | 346 | 268 | 236 | 0 | 504 | ram 3 % |
| emu_m0p (placeholder) | trigmod_scene | 366 | 288 | 80 | 0 | 368 | ram 2 % |
| emu_m0p (placeholder) | twofile_drv | 166 | 104 | 0 | 0 | 104 | file 1 % |
| emu_m3 (placeholder) | class_gate | 88 | 40 | 0 | 512 | 552 | ram 3 % |
| emu_m3 (placeholder) | class_user | 394 | 316 | 512 | 512 | 1340 | ram 8 % |
| emu_m3 (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m3 (placeholder) | drvmod_pair | 410 | 332 | 948 | 768 | 2048 | ram 12 % |
| emu_m3 (placeholder) | drvmod_xspmi | 922 | 820 | 0 | 0 | 820 | file 6 % |
| emu_m3 (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| emu_m3 (placeholder) | paths_module | 890 | 748 | 132 | 512 | 1392 | ram 8 % |
| emu_m3 (placeholder) | plain | 296 | 232 | 4 | 512 | 748 | ram 5 % |
| emu_m3 (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| emu_m3 (placeholder) | trigmod_left | 350 | 268 | 236 | 0 | 504 | ram 3 % |
| emu_m3 (placeholder) | trigmod_scene | 366 | 284 | 80 | 0 | 364 | file 2 % |
| emu_m3 (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| emu_m3_s (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m3_s (placeholder) | drvmod_pair | 410 | 332 | 948 | 768 | 2048 | ram 12 % |
| emu_m3_s (placeholder) | drvmod_xspmi | 922 | 820 | 0 | 0 | 820 | file 6 % |
| emu_m3_s (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| emu_m3_s (placeholder) | paths_module | 890 | 748 | 132 | 512 | 1392 | ram 8 % |
| emu_m3_s (placeholder) | plain | 296 | 232 | 4 | 512 | 748 | ram 5 % |
| emu_m3_s (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| emu_m3_s (placeholder) | trigmod_left | 350 | 268 | 236 | 0 | 504 | ram 3 % |
| emu_m3_s (placeholder) | trigmod_scene | 366 | 284 | 80 | 0 | 364 | file 2 % |
| emu_m3_s (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| qemu_m3 | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| qemu_m3 | heap_app_list | 276 | 224 | 0 | 768 | 992 | ram 6 % |
| qemu_m3 | heap_app_tlsf | 276 | 224 | 0 | 768 | 992 | ram 6 % |
| qemu_m3 | heap_drv_list | 444 | 376 | 4 | 0 | 380 | file 3 % |
| qemu_m3 | heap_drv_tlsf | 444 | 376 | 4 | 0 | 380 | file 3 % |
| qemu_m3 | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| qemu_m3 | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| qemu_m3 | native_crasher | 92 | 44 | 0 | 512 | 556 | ram 3 % |
| qemu_m3 | native_hello | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| qemu_m3 | native_holder | 218 | 148 | 228 | 1536 | 1912 | ram 12 % |
| qemu_m3 | native_quitter | 178 | 120 | 504 | 512 | 1136 | ram 7 % |
| qemu_m3 | native_talker | 232 | 176 | 688 | 512 | 1376 | ram 8 % |
| qemu_m3 | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| qemu_m3 | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| qemu_m4f | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| qemu_m4f | heap_app_list | 276 | 224 | 0 | 768 | 992 | ram 6 % |
| qemu_m4f | heap_app_tlsf | 276 | 224 | 0 | 768 | 992 | ram 6 % |
| qemu_m4f | heap_drv_list | 444 | 376 | 4 | 0 | 380 | file 3 % |
| qemu_m4f | heap_drv_tlsf | 444 | 376 | 4 | 0 | 380 | file 3 % |
| qemu_m4f | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| qemu_m4f | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| qemu_m4f | native_crasher | 92 | 44 | 0 | 512 | 556 | ram 3 % |
| qemu_m4f | native_hello | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| qemu_m4f | native_holder | 218 | 148 | 228 | 1536 | 1912 | ram 12 % |
| qemu_m4f | native_quitter | 178 | 120 | 504 | 512 | 1136 | ram 7 % |
| qemu_m4f | native_talker | 232 | 176 | 688 | 512 | 1376 | ram 8 % |
| qemu_m4f | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| qemu_m4f | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| qemu_m7f | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| qemu_m7f | heap_app_list | 276 | 224 | 0 | 768 | 992 | ram 6 % |
| qemu_m7f | heap_app_tlsf | 276 | 224 | 0 | 768 | 992 | ram 6 % |
| qemu_m7f | heap_drv_list | 444 | 376 | 4 | 0 | 380 | file 3 % |
| qemu_m7f | heap_drv_tlsf | 444 | 376 | 4 | 0 | 380 | file 3 % |
| qemu_m7f | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| qemu_m7f | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| qemu_m7f | native_crasher | 92 | 44 | 0 | 512 | 556 | ram 3 % |
| qemu_m7f | native_hello | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| qemu_m7f | native_holder | 218 | 148 | 228 | 1536 | 1912 | ram 12 % |
| qemu_m7f | native_quitter | 178 | 120 | 504 | 512 | 1136 | ram 7 % |
| qemu_m7f | native_talker | 232 | 176 | 688 | 512 | 1376 | ram 8 % |
| qemu_m7f | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| qemu_m7f | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| ref_m0 (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| ref_m0 (placeholder) | hello_app | 182 | 124 | 0 | 1024 | 1148 | ram 7 % |
| ref_m0 (placeholder) | hello_drv | 422 | 324 | 64 | 0 | 388 | file 3 % |
| ref_m0 (placeholder) | shellcmd_drv | 250 | 184 | 4 | 0 | 188 | file 2 % |
| ref_m0 (placeholder) | twofile_drv | 166 | 104 | 0 | 0 | 104 | file 1 % |
| ref_m3 (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| ref_m3 (placeholder) | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| ref_m3 (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| ref_m3 (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| ref_m3 (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| ref_m3_b (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| ref_m3_b (placeholder) | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| ref_m3_b (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| ref_m3_b (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| ref_m3_b (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| ref_m3_pio (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| ref_m3_pio (placeholder) | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| ref_m3_pio (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| ref_m3_pio (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| ref_m3_pio (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| ref_m3_q (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| ref_m3_q (placeholder) | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| ref_m3_q (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| ref_m3_q (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| ref_m3_q (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| ref_m3_r2 (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| ref_m3_r2 (placeholder) | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| ref_m3_r2 (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| ref_m3_r2 (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| ref_m3_r2 (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| ref_m3_s (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| ref_m3_s (placeholder) | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| ref_m3_s (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| ref_m3_s (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| ref_m3_s (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| ref_m4f (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| ref_m4f (placeholder) | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| ref_m4f (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| ref_m4f (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| ref_m4f (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| ref_m7f (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| ref_m7f (placeholder) | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| ref_m7f (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| ref_m7f (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| ref_m7f (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |

- 315 images kern_* are not listed: programs of the tests
- 172 images doc_* are not listed: programs of the tests
