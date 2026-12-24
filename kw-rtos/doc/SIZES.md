<!-- Generated: scripts/kwsize.py report --md (target doc-sizes). Do not edit. -->
# Image sizes

Bytes. load: stored image against its region. ram: data RAM against the part behind the boot share block.

| board | cpu | image | code | rodata | data | bss | stacks | noinit | shared | load | ram | tightest limit |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| emu_m0 (placeholder) | cortex-m0 | classes | 56908 | 4308 | 32 | 15344 | 2048 | 256 | 28 | 61248 / 114688 | 17708 / 65472 | load 53 % |
| emu_m0 (placeholder) | cortex-m0 | classes_none | 6764 | 12 | 0 | 1952 | 2048 | 256 | 28 | 6776 / 114688 | 4284 / 65472 | ram 7 % |
| emu_m0 (placeholder) | cortex-m0 | classes_options | 52456 | 3768 | 32 | 15732 | 2048 | 256 | 28 | 56256 / 114688 | 18096 / 65472 | load 49 % |
| emu_m0 (placeholder) | cortex-m0 | dma | 14708 | 360 | 0 | 3032 | 1024 | 256 | 28 | 15068 / 114688 | 4340 / 65472 | load 13 % |
| emu_m0 (placeholder) | cortex-m0 | dma250 | 9428 | 144 | 0 | 2248 | 1024 | 256 | 28 | 9572 / 114688 | 3556 / 65472 | load 8 % |
| emu_m0 (placeholder) | cortex-m0 | dma250_all | 9616 | 144 | 0 | 2644 | 1024 | 256 | 28 | 9760 / 114688 | 3952 / 65472 | load 9 % |
| emu_m0 (placeholder) | cortex-m0 | dma_options | 15660 | 360 | 0 | 4100 | 1024 | 256 | 28 | 16020 / 114688 | 5408 / 65472 | load 14 % |
| emu_m0 (placeholder) | cortex-m0 | drv_1 | 27432 | 1584 | 32 | 4060 | 1024 | 128 | 0 | 29048 / 114688 | 5244 / 65472 | load 25 % |
| emu_m0 (placeholder) | cortex-m0 | drv_2 | 30840 | 1584 | 32 | 4460 | 2048 | 256 | 28 | 32456 / 114688 | 6824 / 65472 | load 28 % |
| emu_m0 (placeholder) | cortex-m0 | drvmod_1 | 22520 | 1432 | 48 | 2464 | 1024 | 128 | 0 | 24000 / 114688 | 3664 / 65472 | load 21 % |
| emu_m0 (placeholder) | cortex-m0 | drvmod_2 | 25948 | 1432 | 48 | 2868 | 2048 | 256 | 28 | 27428 / 114688 | 5248 / 65472 | load 24 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_dw_1 | 14604 | 284 | 0 | 10352 | 1024 | 128 | 0 | 14888 / 114688 | 11504 / 65472 | ram 18 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_dw_2 | 17836 | 284 | 0 | 10752 | 2048 | 256 | 28 | 18120 / 114688 | 13084 / 65472 | ram 20 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_dw_dma_1 | 15020 | 284 | 0 | 10488 | 1024 | 128 | 0 | 15304 / 114688 | 11640 / 65472 | ram 18 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_dw_dma_2 | 18256 | 284 | 0 | 10888 | 2048 | 256 | 28 | 18540 / 114688 | 13220 / 65472 | ram 20 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_sdhci_1 | 14636 | 284 | 0 | 10352 | 1024 | 128 | 0 | 14920 / 114688 | 11504 / 65472 | ram 18 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_sdhci_2 | 17868 | 284 | 0 | 10752 | 2048 | 256 | 28 | 18152 / 114688 | 13084 / 65472 | ram 20 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_sdhci_dma_1 | 14944 | 284 | 0 | 10392 | 1024 | 128 | 0 | 15228 / 114688 | 11544 / 65472 | ram 18 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_sdhci_dma_2 | 18192 | 284 | 0 | 10792 | 2048 | 256 | 28 | 18476 / 114688 | 13124 / 65472 | ram 20 % |
| emu_m0 (placeholder) | cortex-m0 | i2ct_1 | 21084 | 1128 | 4 | 15832 | 1024 | 128 | 0 | 22216 / 114688 | 16988 / 65472 | ram 26 % |
| emu_m0 (placeholder) | cortex-m0 | i2ct_2 | 24580 | 1128 | 4 | 16236 | 2048 | 256 | 28 | 25712 / 114688 | 18572 / 65472 | ram 28 % |
| emu_m0 (placeholder) | cortex-m0 | layout | 6428 | 12 | 4 | 816 | 1024 | 264 | 32 | 6444 / 114688 | 2140 / 65472 | load 6 % |
| emu_m0 (placeholder) | cortex-m0 | layout_lto | 5588 | 12 | 4 | 688 | 1024 | 264 | 32 | 5604 / 114688 | 2012 / 65472 | load 5 % |
| emu_m0 (placeholder) | cortex-m0 | modhost | 41376 | 4076 | 224 | 11208 | 512 | 128 | 0 | 45676 / 114688 | 12072 / 65472 | load 40 % |
| emu_m0 (placeholder) | cortex-m0 | native | 8044 | 432 | 0 | 3152 | 1024 | 256 | 28 | 8476 / 114688 | 4460 / 65472 | load 75 % |
| emu_m0 (placeholder) | cortex-m0 | paths | 37544 | 3208 | 64 | 5636 | 1024 | 8456 | 28 | 40816 / 114688 | 15208 / 65472 | load 36 % |
| emu_m0 (placeholder) | cortex-m0 | smp_demo | 10048 | 36 | 0 | 17060 | 1024 | 256 | 28 | 10084 / 114688 | 18368 / 65472 | ram 78 % |
| emu_m0 (placeholder) | cortex-m0 | smp_demo_lto | 8712 | 36 | 0 | 16968 | 1024 | 256 | 28 | 8748 / 114688 | 18276 / 65472 | load 78 % |
| emu_m0 (placeholder) | cortex-m0 | two_users_1 | 24756 | 1660 | 32 | 3444 | 1024 | 128 | 0 | 26448 / 114688 | 4628 / 65472 | load 23 % |
| emu_m0 (placeholder) | cortex-m0 | two_users_2 | 28088 | 1660 | 32 | 3844 | 2048 | 256 | 28 | 29780 / 114688 | 6208 / 65472 | load 26 % |
| emu_m0 (placeholder) | cortex-m0 | upd_app | 30120 | 3284 | 64 | 6804 | 2048 | 256 | 28 | 33468 / 114688 | 9200 / 65472 | load 29 % |
| emu_m0 (placeholder) | cortex-m0 | upd_virtual_chip | 26728 | 2672 | 64 | 8036 | 2048 | 256 | 28 | 29464 / 114688 | 10432 / 65472 | load 26 % |
| emu_m0_s (placeholder) | cortex-m0 | dma250 | 6996 | 144 | 0 | 1912 | 512 | 128 | 0 | 7140 / 81920 | 2552 / 49104 | load 9 % |
| emu_m0_s (placeholder) | cortex-m0 | dma250_all | 7192 | 144 | 0 | 2308 | 512 | 128 | 0 | 7336 / 81920 | 2948 / 49104 | load 9 % |
| emu_m0_s (placeholder) | cortex-m0 | drvmod_1 | 22452 | 1432 | 48 | 2464 | 1024 | 128 | 0 | 23932 / 81920 | 3664 / 49104 | load 29 % |
| emu_m0_s (placeholder) | cortex-m0 | i2ct_1 | 21016 | 1128 | 4 | 15832 | 1024 | 128 | 0 | 22148 / 81920 | 16988 / 49104 | ram 35 % |
| emu_m0_s (placeholder) | cortex-m0 | layout | 4048 | 12 | 4 | 480 | 512 | 136 | 4 | 4064 / 81920 | 1136 / 49104 | load 5 % |
| emu_m0_s (placeholder) | cortex-m0 | layout_lto | 3292 | 12 | 4 | 392 | 512 | 136 | 4 | 3308 / 81920 | 1048 / 49104 | load 4 % |
| emu_m0_s (placeholder) | cortex-m0 | modhost | 41308 | 4076 | 224 | 11208 | 512 | 128 | 0 | 45608 / 81920 | 12072 / 49104 | load 56 % |
| emu_m0_s (placeholder) | cortex-m0 | native | 5376 | 432 | 0 | 2816 | 512 | 128 | 0 | 5808 / 81920 | 3456 / 49104 | load 71 % |
| emu_m0_s (placeholder) | cortex-m0 | paths | 33896 | 3208 | 64 | 5224 | 512 | 8328 | 0 | 37168 / 81920 | 14128 / 49104 | load 45 % |
| emu_m0_s (placeholder) | cortex-m0 | smp_demo | 7280 | 36 | 0 | 16720 | 512 | 128 | 0 | 7316 / 81920 | 17360 / 49104 | load 79 % |
| emu_m0_s (placeholder) | cortex-m0 | smp_demo_lto | 5924 | 36 | 0 | 16628 | 512 | 128 | 0 | 5960 / 81920 | 17268 / 49104 | ram 77 % |
| emu_m0p (placeholder) | cortex-m0plus | dma | 14912 | 360 | 0 | 3032 | 1024 | 384 | 28 | 15272 / 114688 | 4468 / 65472 | load 13 % |
| emu_m0p (placeholder) | cortex-m0plus | dma250 | 9632 | 144 | 0 | 2248 | 1024 | 384 | 28 | 9776 / 114688 | 3684 / 65472 | load 9 % |
| emu_m0p (placeholder) | cortex-m0plus | dma250_all | 9820 | 144 | 0 | 2644 | 1024 | 384 | 28 | 9964 / 114688 | 4080 / 65472 | load 9 % |
| emu_m0p (placeholder) | cortex-m0plus | dma_options | 15864 | 360 | 0 | 4100 | 1024 | 384 | 28 | 16224 / 114688 | 5536 / 65472 | load 14 % |
| emu_m0p (placeholder) | cortex-m0plus | drvmod_1 | 22712 | 1432 | 48 | 2464 | 1024 | 192 | 0 | 24192 / 114688 | 3728 / 65472 | load 21 % |
| emu_m0p (placeholder) | cortex-m0plus | i2ct_1 | 21280 | 1128 | 4 | 15832 | 1024 | 192 | 0 | 22412 / 114688 | 17052 / 65472 | ram 26 % |
| emu_m0p (placeholder) | cortex-m0plus | layout | 6608 | 12 | 4 | 816 | 1024 | 392 | 32 | 6624 / 114688 | 2268 / 65472 | load 6 % |
| emu_m0p (placeholder) | cortex-m0plus | layout_lto | 5756 | 12 | 4 | 688 | 1024 | 392 | 32 | 5772 / 114688 | 2140 / 65472 | load 5 % |
| emu_m0p (placeholder) | cortex-m0plus | modhost | 41568 | 4076 | 224 | 11208 | 512 | 192 | 0 | 45868 / 114688 | 12136 / 65472 | load 40 % |
| emu_m0p (placeholder) | cortex-m0plus | native | 8264 | 432 | 0 | 3152 | 1024 | 384 | 28 | 8696 / 114688 | 4588 / 65472 | load 77 % |
| emu_m0p (placeholder) | cortex-m0plus | smp_demo | 10268 | 36 | 0 | 17060 | 1024 | 384 | 28 | 10304 / 114688 | 18496 / 65472 | ram 79 % |
| emu_m0p (placeholder) | cortex-m0plus | smp_demo_lto | 8916 | 36 | 0 | 16968 | 1024 | 384 | 28 | 8952 / 114688 | 18404 / 65472 | load 79 % |
| emu_m3 (placeholder) | cortex-m3 | classes | 54504 | 4228 | 32 | 15344 | 2048 | 256 | 28 | 58764 / 114688 | 17708 / 65472 | load 51 % |
| emu_m3 (placeholder) | cortex-m3 | classes_none | 6448 | 12 | 0 | 1952 | 2048 | 256 | 28 | 6460 / 114688 | 4284 / 65472 | ram 7 % |
| emu_m3 (placeholder) | cortex-m3 | classes_options | 50220 | 3688 | 32 | 15732 | 2048 | 256 | 28 | 53940 / 114688 | 18096 / 65472 | load 47 % |
| emu_m3 (placeholder) | cortex-m3 | dma | 14192 | 360 | 0 | 3032 | 1024 | 256 | 28 | 14552 / 114688 | 4340 / 65472 | load 13 % |
| emu_m3 (placeholder) | cortex-m3 | dma250 | 9008 | 144 | 0 | 2248 | 1024 | 256 | 28 | 9152 / 114688 | 3556 / 65472 | load 8 % |
| emu_m3 (placeholder) | cortex-m3 | dma250_all | 9172 | 144 | 0 | 2644 | 1024 | 256 | 28 | 9316 / 114688 | 3952 / 65472 | load 8 % |
| emu_m3 (placeholder) | cortex-m3 | dma_options | 15044 | 360 | 0 | 4100 | 1024 | 256 | 28 | 15404 / 114688 | 5408 / 65472 | load 13 % |
| emu_m3 (placeholder) | cortex-m3 | drv_1 | 26264 | 1584 | 32 | 4060 | 1024 | 128 | 0 | 27880 / 114688 | 5244 / 65472 | load 24 % |
| emu_m3 (placeholder) | cortex-m3 | drv_2 | 29632 | 1584 | 32 | 4460 | 2048 | 256 | 28 | 31248 / 114688 | 6824 / 65472 | load 27 % |
| emu_m3 (placeholder) | cortex-m3 | drvmod_1 | 21104 | 1352 | 48 | 2464 | 1024 | 128 | 0 | 22504 / 114688 | 3664 / 65472 | load 20 % |
| emu_m3 (placeholder) | cortex-m3 | drvmod_2 | 24580 | 1352 | 48 | 2868 | 2048 | 256 | 28 | 25980 / 114688 | 5248 / 65472 | load 23 % |
| emu_m3 (placeholder) | cortex-m3 | emmc_dw_1 | 13760 | 284 | 0 | 10352 | 1024 | 128 | 0 | 14044 / 114688 | 11504 / 65472 | ram 18 % |
| emu_m3 (placeholder) | cortex-m3 | emmc_dw_dma_2 | 17308 | 284 | 0 | 10888 | 2048 | 256 | 28 | 17592 / 114688 | 13220 / 65472 | ram 20 % |
| emu_m3 (placeholder) | cortex-m3 | emmc_sdhci_1 | 13804 | 284 | 0 | 10352 | 1024 | 128 | 0 | 14088 / 114688 | 11504 / 65472 | ram 18 % |
| emu_m3 (placeholder) | cortex-m3 | emmc_sdhci_dma_2 | 17260 | 284 | 0 | 10792 | 2048 | 256 | 28 | 17544 / 114688 | 13124 / 65472 | ram 20 % |
| emu_m3 (placeholder) | cortex-m3 | i2ct_1 | 20192 | 1128 | 4 | 15832 | 1024 | 128 | 0 | 21324 / 114688 | 16988 / 65472 | ram 26 % |
| emu_m3 (placeholder) | cortex-m3 | i2ct_2 | 23628 | 1128 | 4 | 16236 | 2048 | 256 | 28 | 24760 / 114688 | 18572 / 65472 | ram 28 % |
| emu_m3 (placeholder) | cortex-m3 | layout | 6156 | 12 | 4 | 816 | 1024 | 264 | 32 | 6172 / 114688 | 2140 / 65472 | load 5 % |
| emu_m3 (placeholder) | cortex-m3 | layout_lto | 5288 | 12 | 4 | 688 | 1024 | 264 | 32 | 5304 / 114688 | 2012 / 65472 | load 5 % |
| emu_m3 (placeholder) | cortex-m3 | modhost | 39144 | 3996 | 224 | 11208 | 512 | 128 | 0 | 43364 / 114688 | 12072 / 65472 | load 38 % |
| emu_m3 (placeholder) | cortex-m3 | native | 7844 | 432 | 0 | 3152 | 1024 | 256 | 28 | 8276 / 114688 | 4460 / 65472 | load 73 % |
| emu_m3 (placeholder) | cortex-m3 | paths | 36352 | 3208 | 64 | 5636 | 1024 | 8456 | 28 | 39624 / 114688 | 15208 / 65472 | load 35 % |
| emu_m3 (placeholder) | cortex-m3 | smp_demo | 9708 | 36 | 0 | 17060 | 1024 | 256 | 28 | 9744 / 114688 | 18368 / 65472 | load 79 % |
| emu_m3 (placeholder) | cortex-m3 | smp_demo_lto | 8336 | 36 | 0 | 16968 | 1024 | 256 | 28 | 8372 / 114688 | 18276 / 65472 | ram 78 % |
| emu_m3 (placeholder) | cortex-m3 | two_users_1 | 23576 | 1660 | 32 | 3444 | 1024 | 128 | 0 | 25268 / 114688 | 4628 / 65472 | load 22 % |
| emu_m3 (placeholder) | cortex-m3 | two_users_2 | 26836 | 1660 | 32 | 3844 | 2048 | 256 | 28 | 28528 / 114688 | 6208 / 65472 | load 25 % |
| emu_m3 (placeholder) | cortex-m3 | upd_app | 29164 | 3284 | 64 | 6804 | 2048 | 256 | 28 | 32512 / 114688 | 9200 / 65472 | load 28 % |
| emu_m3_s (placeholder) | cortex-m3 | dma250 | 6596 | 144 | 0 | 1912 | 512 | 128 | 0 | 6740 / 81920 | 2552 / 49104 | load 8 % |
| emu_m3_s (placeholder) | cortex-m3 | dma250_all | 6760 | 144 | 0 | 2308 | 512 | 128 | 0 | 6904 / 81920 | 2948 / 49104 | load 8 % |
| emu_m3_s (placeholder) | cortex-m3 | drvmod_1 | 21032 | 1352 | 48 | 2464 | 1024 | 128 | 0 | 22432 / 81920 | 3664 / 49104 | load 27 % |
| emu_m3_s (placeholder) | cortex-m3 | i2ct_1 | 20120 | 1128 | 4 | 15832 | 1024 | 128 | 0 | 21252 / 81920 | 16988 / 49104 | ram 35 % |
| emu_m3_s (placeholder) | cortex-m3 | layout | 3860 | 12 | 4 | 480 | 512 | 136 | 4 | 3876 / 81920 | 1136 / 49104 | load 5 % |
| emu_m3_s (placeholder) | cortex-m3 | layout_lto | 3100 | 12 | 4 | 392 | 512 | 136 | 4 | 3116 / 81920 | 1048 / 49104 | load 4 % |
| emu_m3_s (placeholder) | cortex-m3 | modhost | 39072 | 3996 | 224 | 11208 | 512 | 128 | 0 | 43292 / 81920 | 12072 / 49104 | load 53 % |
| emu_m3_s (placeholder) | cortex-m3 | native | 5184 | 432 | 0 | 2816 | 512 | 128 | 0 | 5616 / 81920 | 3456 / 49104 | load 78 % |
| emu_m3_s (placeholder) | cortex-m3 | paths | 32656 | 3208 | 64 | 5224 | 512 | 8328 | 0 | 35928 / 81920 | 14128 / 49104 | load 44 % |
| emu_m3_s (placeholder) | cortex-m3 | smp_demo | 6932 | 36 | 0 | 16720 | 512 | 128 | 0 | 6968 / 81920 | 17360 / 49104 | ram 77 % |
| emu_m3_s (placeholder) | cortex-m3 | smp_demo_lto | 5584 | 36 | 0 | 16628 | 512 | 128 | 0 | 5620 / 81920 | 17268 / 49104 | load 78 % |
| qemu_m3 | cortex-m3 | dma | 12224 | 448 | 32 | 2740 | 512 | 128 | 0 | 12704 / 4177920 | 3412 / 4194256 | load 11 % |
| qemu_m3 | cortex-m3 | dma250 | 8696 | 240 | 32 | 1956 | 512 | 128 | 0 | 8968 / 4177920 | 2628 / 4194256 | load 8 % |
| qemu_m3 | cortex-m3 | dma250_all | 8940 | 240 | 32 | 2352 | 512 | 128 | 0 | 9212 / 4177920 | 3024 / 4194256 | load 8 % |
| qemu_m3 | cortex-m3 | dma_options | 13160 | 448 | 32 | 3808 | 512 | 128 | 0 | 13640 / 4177920 | 4480 / 4194256 | load 12 % |
| qemu_m3 | cortex-m3 | layout | 6388 | 132 | 36 | 532 | 512 | 136 | 4 | 6556 / 4177920 | 1220 / 4194256 | load 6 % |
| qemu_m3 | cortex-m3 | layout_lto | 4996 | 128 | 4 | 440 | 512 | 136 | 4 | 5128 / 4177920 | 1096 / 4194256 | load 4 % |
| qemu_m3 | cortex-m3 | modhost | 42456 | 4264 | 256 | 11324 | 512 | 128 | 0 | 46976 / 4177920 | 12220 / 4194256 | load 41 % |
| qemu_m3 | cortex-m3 | native | 10224 | 1260 | 32 | 2868 | 512 | 128 | 0 | 11516 / 4177920 | 3540 / 4194256 | load 75 % |
| qemu_m3 | cortex-m3 | native_builtin | 11028 | 764 | 32 | 6556 | 1024 | 128 | 0 | 11824 / 4177920 | 7740 / 4194256 | ram 12 % |
| qemu_m3 | cortex-m3 | native_cost | 10180 | 272 | 32 | 2972 | 1024 | 128 | 0 | 10484 / 4177920 | 4156 / 4194256 | load 9 % |
| qemu_m3 | cortex-m3 | native_loader | 36328 | 1752 | 64 | 39280 | 512 | 128 | 0 | 38144 / 4177920 | 39984 / 4194256 | ram 61 % |
| qemu_m3 | cortex-m3 | native_mod | 24280 | 3656 | 80 | 21156 | 512 | 128 | 0 | 28016 / 4177920 | 21876 / 4194256 | ram 33 % |
| qemu_m3 | cortex-m3 | smp_demo | 10096 | 876 | 32 | 16772 | 512 | 128 | 0 | 11004 / 4177920 | 17444 / 4194256 | ram 77 % |
| qemu_m3 | cortex-m3 | smp_demo_lto | 8736 | 872 | 32 | 16676 | 512 | 128 | 0 | 9640 / 4177920 | 17348 / 4194256 | ram 77 % |
| qemu_m4f | cortex-m4f | dma | 12336 | 448 | 32 | 2740 | 512 | 256 | 0 | 12816 / 4177920 | 3540 / 4194256 | load 11 % |
| qemu_m4f | cortex-m4f | dma250 | 8800 | 240 | 32 | 1956 | 512 | 256 | 0 | 9072 / 4177920 | 2756 / 4194256 | load 8 % |
| qemu_m4f | cortex-m4f | dma250_all | 9056 | 240 | 32 | 2352 | 512 | 256 | 0 | 9328 / 4177920 | 3152 / 4194256 | load 8 % |
| qemu_m4f | cortex-m4f | dma_options | 13280 | 448 | 32 | 3808 | 512 | 256 | 0 | 13760 / 4177920 | 4608 / 4194256 | load 12 % |
| qemu_m4f | cortex-m4f | layout | 6492 | 132 | 36 | 532 | 512 | 264 | 4 | 6660 / 4177920 | 1348 / 4194256 | load 6 % |
| qemu_m4f | cortex-m4f | layout_lto | 5088 | 128 | 4 | 440 | 512 | 264 | 4 | 5220 / 4177920 | 1224 / 4194256 | load 5 % |
| qemu_m4f | cortex-m4f | modhost | 42600 | 4264 | 256 | 11324 | 512 | 256 | 0 | 47120 / 4177920 | 12348 / 4194256 | load 41 % |
| qemu_m4f | cortex-m4f | native | 10344 | 1260 | 32 | 2868 | 512 | 256 | 0 | 11636 / 4177920 | 3668 / 4194256 | load 76 % |
| qemu_m4f | cortex-m4f | native_builtin | 11152 | 764 | 32 | 6556 | 1024 | 256 | 0 | 11948 / 4177920 | 7868 / 4194256 | ram 12 % |
| qemu_m4f | cortex-m4f | native_cost | 10296 | 272 | 32 | 2972 | 1024 | 256 | 0 | 10600 / 4177920 | 4284 / 4194256 | load 9 % |
| qemu_m4f | cortex-m4f | native_loader | 36472 | 1752 | 64 | 39280 | 512 | 256 | 0 | 38288 / 4177920 | 40112 / 4194256 | ram 61 % |
| qemu_m4f | cortex-m4f | native_mod | 24420 | 3656 | 80 | 21156 | 512 | 256 | 0 | 28156 / 4177920 | 22004 / 4194256 | ram 34 % |
| qemu_m4f | cortex-m4f | smp_demo | 10208 | 876 | 32 | 16772 | 512 | 256 | 0 | 11116 / 4177920 | 17572 / 4194256 | ram 78 % |
| qemu_m4f | cortex-m4f | smp_demo_lto | 8860 | 872 | 32 | 16676 | 512 | 256 | 0 | 9764 / 4177920 | 17476 / 4194256 | ram 78 % |
| qemu_m7f | cortex-m7f | dma | 12728 | 448 | 32 | 2756 | 512 | 256 | 0 | 13208 / 4177920 | 3556 / 4194256 | load 12 % |
| qemu_m7f | cortex-m7f | dma250 | 9136 | 240 | 32 | 1956 | 512 | 256 | 0 | 9408 / 4177920 | 2756 / 4194256 | load 8 % |
| qemu_m7f | cortex-m7f | dma250_all | 9388 | 240 | 32 | 2352 | 512 | 256 | 0 | 9660 / 4177920 | 3152 / 4194256 | load 8 % |
| qemu_m7f | cortex-m7f | dma_options | 13700 | 448 | 32 | 3816 | 512 | 256 | 0 | 14180 / 4177920 | 4616 / 4194256 | load 12 % |
| qemu_m7f | cortex-m7f | layout | 6640 | 132 | 36 | 532 | 512 | 264 | 4 | 6808 / 4177920 | 1348 / 4194256 | load 6 % |
| qemu_m7f | cortex-m7f | layout_lto | 5204 | 128 | 4 | 440 | 512 | 264 | 4 | 5336 / 4177920 | 1224 / 4194256 | load 5 % |
| qemu_m7f | cortex-m7f | modhost | 42940 | 4296 | 256 | 11324 | 512 | 256 | 0 | 47492 / 4177920 | 12348 / 4194256 | load 41 % |
| qemu_m7f | cortex-m7f | native | 10496 | 1260 | 32 | 2868 | 512 | 256 | 0 | 11788 / 4177920 | 3668 / 4194256 | load 77 % |
| qemu_m7f | cortex-m7f | native_builtin | 11300 | 764 | 32 | 6556 | 1024 | 256 | 0 | 12096 / 4177920 | 7868 / 4194256 | ram 12 % |
| qemu_m7f | cortex-m7f | native_cost | 10444 | 272 | 32 | 2972 | 1024 | 256 | 0 | 10748 / 4177920 | 4284 / 4194256 | load 9 % |
| qemu_m7f | cortex-m7f | native_loader | 36684 | 1752 | 64 | 39280 | 512 | 256 | 0 | 38500 / 4177920 | 40112 / 4194256 | ram 61 % |
| qemu_m7f | cortex-m7f | native_mod | 24648 | 3656 | 80 | 21156 | 512 | 256 | 0 | 28384 / 4177920 | 22004 / 4194256 | ram 34 % |
| qemu_m7f | cortex-m7f | smp_demo | 10356 | 876 | 32 | 16772 | 512 | 256 | 0 | 11264 / 4177920 | 17572 / 4194256 | load 79 % |
| qemu_m7f | cortex-m7f | smp_demo_lto | 8980 | 872 | 32 | 16676 | 512 | 256 | 0 | 9884 / 4177920 | 17476 / 4194256 | ram 78 % |
| ref_m0 (placeholder) | cortex-m0 | modhost | 57336 | 5856 | 256 | 11448 | 512 | 128 | 0 | 63448 / 114688 | 12344 / 65448 | load 55 % |
| ref_m0 (placeholder) | cortex-m0 | native | 26088 | 2028 | 32 | 3328 | 1024 | 256 | 28 | 28148 / 114688 | 4668 / 65448 | load 79 % |
| ref_m0 (placeholder) | cortex-m0 | native_mod | 40772 | 4456 | 80 | 21624 | 1024 | 256 | 28 | 45308 / 114688 | 23012 / 65448 | load 40 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo | 26060 | 1644 | 32 | 17236 | 1024 | 256 | 28 | 27736 / 114688 | 18576 / 65448 | load 80 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo_lto | 24436 | 1644 | 32 | 17140 | 1024 | 256 | 28 | 26112 / 114688 | 18480 / 65448 | load 80 % |
| ref_m3 (placeholder) | cortex-m3 | emmc_fs | 50292 | 2096 | 64 | 6284 | 2048 | 512 | 44 | 52452 / 114688 | 8952 / 65448 | load 46 % |
| ref_m3 (placeholder) | cortex-m3 | i2c_target | 41588 | 2508 | 36 | 11072 | 2048 | 512 | 44 | 44132 / 114688 | 13712 / 65448 | load 38 % |
| ref_m3 (placeholder) | cortex-m3 | modhost | 69304 | 6892 | 256 | 13312 | 512 | 128 | 0 | 76452 / 114688 | 14208 / 65448 | load 67 % |
| ref_m3 (placeholder) | cortex-m3 | native | 36524 | 2936 | 32 | 4400 | 2048 | 512 | 44 | 39492 / 114688 | 7036 / 65448 | load 77 % |
| ref_m3 (placeholder) | cortex-m3 | native_mod | 51444 | 5416 | 80 | 22696 | 2048 | 512 | 44 | 56940 / 114688 | 25380 / 65448 | load 50 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo | 37136 | 2552 | 32 | 18316 | 2048 | 512 | 44 | 39720 / 114688 | 20952 / 65448 | load 76 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo_lto | 34940 | 2552 | 32 | 18224 | 2048 | 512 | 44 | 37524 / 114688 | 20860 / 65448 | load 76 % |
| ref_m3 (placeholder) | cortex-m3 | two_users | 37716 | 1976 | 32 | 4448 | 2048 | 512 | 44 | 39724 / 114688 | 7084 / 65448 | load 35 % |
| ref_m3_b (placeholder) | cortex-m3 | emmc_fs | 51620 | 2124 | 64 | 6844 | 2048 | 512 | 44 | 53808 / 114688 | 9512 / 65448 | load 47 % |
| ref_m3_b (placeholder) | cortex-m3 | i2c_target | 42916 | 2536 | 36 | 11628 | 2048 | 512 | 44 | 45488 / 114688 | 14268 / 65448 | load 40 % |
| ref_m3_b (placeholder) | cortex-m3 | modhost | 70660 | 6920 | 256 | 13868 | 512 | 128 | 0 | 77836 / 114688 | 14764 / 65448 | load 68 % |
| ref_m3_b (placeholder) | cortex-m3 | native | 37852 | 2964 | 32 | 4960 | 2048 | 512 | 44 | 40848 / 114688 | 7596 / 65448 | load 80 % |
| ref_m3_b (placeholder) | cortex-m3 | native_mod | 52772 | 5440 | 80 | 23256 | 2048 | 512 | 44 | 58292 / 114688 | 25940 / 65448 | load 51 % |
| ref_m3_b (placeholder) | cortex-m3 | smp_demo | 38464 | 2580 | 32 | 18876 | 2048 | 512 | 44 | 41076 / 114688 | 21512 / 65448 | load 79 % |
| ref_m3_b (placeholder) | cortex-m3 | smp_demo_lto | 36288 | 2580 | 32 | 18780 | 2048 | 512 | 44 | 38900 / 114688 | 21416 / 65448 | load 79 % |
| ref_m3_b (placeholder) | cortex-m3 | two_users | 39044 | 2004 | 32 | 5008 | 2048 | 512 | 44 | 41080 / 114688 | 7644 / 65448 | load 36 % |
| ref_m3_pio (placeholder) | cortex-m3 | emmc_fs | 48784 | 2096 | 64 | 6260 | 2048 | 512 | 44 | 50944 / 114688 | 8928 / 65448 | load 44 % |
| ref_m3_pio (placeholder) | cortex-m3 | i2c_target | 40172 | 2508 | 36 | 11048 | 2048 | 512 | 44 | 42716 / 114688 | 13688 / 65448 | load 37 % |
| ref_m3_pio (placeholder) | cortex-m3 | modhost | 68504 | 6892 | 256 | 13288 | 512 | 128 | 0 | 75652 / 114688 | 14184 / 65448 | load 66 % |
| ref_m3_pio (placeholder) | cortex-m3 | native | 35108 | 2936 | 32 | 4376 | 2048 | 512 | 44 | 38076 / 114688 | 7012 / 65448 | load 74 % |
| ref_m3_pio (placeholder) | cortex-m3 | native_mod | 50012 | 5412 | 80 | 22672 | 2048 | 512 | 44 | 55504 / 114688 | 25356 / 65448 | load 48 % |
| ref_m3_pio (placeholder) | cortex-m3 | smp_demo | 35628 | 2552 | 32 | 18292 | 2048 | 512 | 44 | 38212 / 114688 | 20928 / 65448 | ram 76 % |
| ref_m3_pio (placeholder) | cortex-m3 | smp_demo_lto | 33492 | 2552 | 32 | 18200 | 2048 | 512 | 44 | 36076 / 114688 | 20836 / 65448 | ram 75 % |
| ref_m3_pio (placeholder) | cortex-m3 | two_users | 36208 | 1976 | 32 | 4424 | 2048 | 512 | 44 | 38216 / 114688 | 7060 / 65448 | load 33 % |
| ref_m3_q (placeholder) | cortex-m3 | emmc_fs | 51308 | 2240 | 64 | 6408 | 2048 | 512 | 44 | 53612 / 114688 | 9076 / 65448 | load 47 % |
| ref_m3_q (placeholder) | cortex-m3 | i2c_target | 42604 | 2656 | 36 | 11196 | 2048 | 512 | 44 | 45296 / 114688 | 13836 / 65448 | load 39 % |
| ref_m3_q (placeholder) | cortex-m3 | modhost | 70292 | 7056 | 256 | 13436 | 512 | 128 | 0 | 77604 / 114688 | 14332 / 65448 | load 68 % |
| ref_m3_q (placeholder) | cortex-m3 | native | 37540 | 3080 | 32 | 4524 | 2048 | 512 | 44 | 40652 / 114688 | 7160 / 65448 | load 79 % |
| ref_m3_q (placeholder) | cortex-m3 | native_mod | 52460 | 5576 | 80 | 22824 | 2048 | 512 | 44 | 58116 / 114688 | 25508 / 65448 | load 51 % |
| ref_m3_q (placeholder) | cortex-m3 | smp_demo | 38152 | 2700 | 32 | 18440 | 2048 | 512 | 44 | 40884 / 114688 | 21076 / 65448 | load 78 % |
| ref_m3_q (placeholder) | cortex-m3 | smp_demo_lto | 35956 | 2700 | 32 | 18348 | 2048 | 512 | 44 | 38688 / 114688 | 20984 / 65448 | load 79 % |
| ref_m3_q (placeholder) | cortex-m3 | two_users | 38732 | 2124 | 32 | 4572 | 2048 | 512 | 44 | 40888 / 114688 | 7208 / 65448 | load 36 % |
| ref_m3_r2 (placeholder) | cortex-m3 | emmc_fs | 50308 | 2096 | 64 | 6284 | 2048 | 512 | 44 | 52468 / 114688 | 8952 / 65448 | load 46 % |
| ref_m3_r2 (placeholder) | cortex-m3 | i2c_target | 41604 | 2508 | 36 | 11072 | 2048 | 512 | 44 | 44148 / 114688 | 13712 / 65448 | load 38 % |
| ref_m3_r2 (placeholder) | cortex-m3 | modhost | 69304 | 6892 | 256 | 13312 | 512 | 128 | 0 | 76452 / 114688 | 14208 / 65448 | load 67 % |
| ref_m3_r2 (placeholder) | cortex-m3 | native | 36540 | 2936 | 32 | 4400 | 2048 | 512 | 44 | 39508 / 114688 | 7036 / 65448 | load 77 % |
| ref_m3_r2 (placeholder) | cortex-m3 | native_mod | 51460 | 5416 | 80 | 22696 | 2048 | 512 | 44 | 56956 / 114688 | 25380 / 65448 | load 50 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo | 37152 | 2552 | 32 | 18316 | 2048 | 512 | 44 | 39736 / 114688 | 20952 / 65448 | load 76 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo_lto | 34952 | 2552 | 32 | 18224 | 2048 | 512 | 44 | 37536 / 114688 | 20860 / 65448 | load 76 % |
| ref_m3_r2 (placeholder) | cortex-m3 | two_users | 37732 | 1976 | 32 | 4448 | 2048 | 512 | 44 | 39740 / 114688 | 7084 / 65448 | load 35 % |
| ref_m3_s (placeholder) | cortex-m3 | emmc_fs | 47092 | 1916 | 64 | 5588 | 1024 | 256 | 28 | 49072 / 114688 | 6960 / 32704 | load 43 % |
| ref_m3_s (placeholder) | cortex-m3 | i2c_target | 38480 | 2328 | 36 | 10376 | 1024 | 256 | 28 | 40844 / 114688 | 11720 / 32704 | ram 36 % |
| ref_m3_s (placeholder) | cortex-m3 | modhost | 65800 | 6528 | 256 | 13168 | 512 | 128 | 0 | 72584 / 114688 | 14064 / 32704 | load 63 % |
| ref_m3_s (placeholder) | cortex-m3 | native | 33412 | 2756 | 32 | 3704 | 1024 | 256 | 28 | 36200 / 114688 | 5044 / 32704 | load 32 % |
| ref_m3_s (placeholder) | cortex-m3 | native_mod | 48084 | 5216 | 80 | 22000 | 1024 | 256 | 28 | 53380 / 114688 | 23388 / 32704 | ram 72 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo | 33932 | 2372 | 32 | 17612 | 1024 | 256 | 28 | 36336 / 114688 | 18952 / 32704 | ram 58 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo_lto | 31772 | 2372 | 32 | 17520 | 1024 | 256 | 28 | 34176 / 114688 | 18860 / 32704 | ram 58 % |
| ref_m3_s (placeholder) | cortex-m3 | two_users | 34512 | 1796 | 32 | 3752 | 1024 | 256 | 28 | 36340 / 114688 | 5092 / 32704 | load 32 % |
| ref_m4f (placeholder) | cortex-m4f | emmc_fs | 36304 | 992 | 64 | 5412 | 1024 | 512 | 28 | 37360 / 114688 | 7040 / 65448 | load 33 % |
| ref_m4f (placeholder) | cortex-m4f | i2c_target | 27804 | 1424 | 36 | 10200 | 1024 | 512 | 28 | 29264 / 114688 | 11800 / 65448 | load 26 % |
| ref_m4f (placeholder) | cortex-m4f | modhost | 53384 | 5212 | 256 | 12992 | 512 | 256 | 0 | 58852 / 114688 | 14016 / 65448 | load 51 % |
| ref_m4f (placeholder) | cortex-m4f | native | 22732 | 1848 | 32 | 3528 | 1024 | 512 | 28 | 24612 / 114688 | 5124 / 65448 | load 78 % |
| ref_m4f (placeholder) | cortex-m4f | native_mod | 37260 | 4280 | 80 | 21824 | 1024 | 512 | 28 | 41620 / 114688 | 23468 / 65448 | load 36 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo | 23252 | 1464 | 32 | 17436 | 1024 | 512 | 28 | 24748 / 114688 | 19032 / 65448 | load 78 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo_lto | 21360 | 1464 | 32 | 17344 | 1024 | 512 | 28 | 22856 / 114688 | 18940 / 65448 | load 80 % |
| ref_m7f (placeholder) | cortex-m7f | emmc_fs | 45948 | 1896 | 64 | 5500 | 1024 | 512 | 28 | 47908 / 114688 | 7128 / 65448 | load 42 % |
| ref_m7f (placeholder) | cortex-m7f | modhost | 63976 | 6364 | 256 | 13080 | 512 | 256 | 0 | 70596 / 114688 | 14104 / 65448 | load 62 % |
| ref_m7f (placeholder) | cortex-m7f | native | 32936 | 2748 | 32 | 3616 | 1024 | 512 | 28 | 35716 / 114688 | 5212 / 65448 | load 79 % |
| ref_m7f (placeholder) | cortex-m7f | native_mod | 47732 | 5196 | 80 | 21912 | 1024 | 512 | 28 | 53008 / 114688 | 23556 / 65448 | load 46 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo | 32904 | 2368 | 32 | 17524 | 1024 | 512 | 28 | 35304 / 114688 | 19120 / 65448 | load 78 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo_lto | 31036 | 2368 | 32 | 17432 | 1024 | 512 | 28 | 33436 / 114688 | 19028 / 65448 | load 80 % |

## Loadable modules

Bytes. file: the .kwm file. ram: image, bss and stack; the loader adds its entry of 40 bytes and the header of the block, and to a program the thread object.

| board | module | file | image | bss | stack | ram | tightest limit |
|---|---|---:|---:|---:|---:|---:|---:|
| emu_m0 (placeholder) | class_gate | 88 | 40 | 0 | 512 | 552 | ram 3 % |
| emu_m0 (placeholder) | class_user | 416 | 336 | 512 | 512 | 1360 | ram 8 % |
| emu_m0 (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m0 (placeholder) | drvmod_pair | 422 | 340 | 948 | 768 | 2056 | ram 13 % |
| emu_m0 (placeholder) | drvmod_xspmi | 918 | 820 | 0 | 0 | 820 | file 6 % |
| emu_m0 (placeholder) | hello_drv | 422 | 324 | 64 | 0 | 388 | file 3 % |
| emu_m0 (placeholder) | paths_module | 906 | 760 | 132 | 512 | 1404 | ram 9 % |
| emu_m0 (placeholder) | plain | 300 | 236 | 4 | 512 | 752 | ram 5 % |
| emu_m0 (placeholder) | shellcmd_drv | 250 | 184 | 4 | 0 | 188 | file 2 % |
| emu_m0 (placeholder) | twofile_drv | 166 | 104 | 0 | 0 | 104 | file 1 % |
| emu_m0_s (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m0_s (placeholder) | drvmod_pair | 422 | 340 | 948 | 768 | 2056 | ram 13 % |
| emu_m0_s (placeholder) | drvmod_xspmi | 918 | 820 | 0 | 0 | 820 | file 6 % |
| emu_m0_s (placeholder) | hello_drv | 422 | 324 | 64 | 0 | 388 | file 3 % |
| emu_m0_s (placeholder) | paths_module | 906 | 760 | 132 | 512 | 1404 | ram 9 % |
| emu_m0_s (placeholder) | plain | 300 | 236 | 4 | 512 | 752 | ram 5 % |
| emu_m0_s (placeholder) | shellcmd_drv | 250 | 184 | 4 | 0 | 188 | file 2 % |
| emu_m0_s (placeholder) | twofile_drv | 166 | 104 | 0 | 0 | 104 | file 1 % |
| emu_m0p (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m0p (placeholder) | drvmod_pair | 422 | 340 | 948 | 768 | 2056 | ram 13 % |
| emu_m0p (placeholder) | drvmod_xspmi | 918 | 820 | 0 | 0 | 820 | file 6 % |
| emu_m0p (placeholder) | hello_drv | 422 | 324 | 64 | 0 | 388 | file 3 % |
| emu_m0p (placeholder) | plain | 300 | 236 | 4 | 512 | 752 | ram 5 % |
| emu_m0p (placeholder) | shellcmd_drv | 250 | 184 | 4 | 0 | 188 | file 2 % |
| emu_m0p (placeholder) | twofile_drv | 166 | 104 | 0 | 0 | 104 | file 1 % |
| emu_m3 (placeholder) | class_gate | 88 | 40 | 0 | 512 | 552 | ram 3 % |
| emu_m3 (placeholder) | class_user | 394 | 316 | 512 | 512 | 1340 | ram 8 % |
| emu_m3 (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m3 (placeholder) | drvmod_pair | 410 | 332 | 948 | 768 | 2048 | ram 12 % |
| emu_m3 (placeholder) | drvmod_xspmi | 862 | 764 | 0 | 0 | 764 | file 5 % |
| emu_m3 (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| emu_m3 (placeholder) | paths_module | 890 | 748 | 132 | 512 | 1392 | ram 8 % |
| emu_m3 (placeholder) | plain | 296 | 232 | 4 | 512 | 748 | ram 5 % |
| emu_m3 (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| emu_m3 (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| emu_m3_s (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m3_s (placeholder) | drvmod_pair | 410 | 332 | 948 | 768 | 2048 | ram 12 % |
| emu_m3_s (placeholder) | drvmod_xspmi | 862 | 764 | 0 | 0 | 764 | file 5 % |
| emu_m3_s (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| emu_m3_s (placeholder) | paths_module | 890 | 748 | 132 | 512 | 1392 | ram 8 % |
| emu_m3_s (placeholder) | plain | 296 | 232 | 4 | 512 | 748 | ram 5 % |
| emu_m3_s (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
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
