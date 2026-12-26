<!-- Generated: scripts/kwsize.py report --md (target doc-sizes). Do not edit. -->
# Image sizes

Bytes. load: stored image against its region. ram: data RAM against the part behind the boot share block.

| board | cpu | image | code | rodata | data | bss | stacks | noinit | shared | load | ram | tightest limit |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| emu_m0 (placeholder) | cortex-m0 | classes | 62768 | 4492 | 32 | 15608 | 2048 | 256 | 28 | 67292 / 114688 | 17972 / 65472 | load 59 % |
| emu_m0 (placeholder) | cortex-m0 | classes_none | 6768 | 12 | 0 | 1952 | 2048 | 256 | 28 | 6780 / 114688 | 4284 / 65472 | ram 7 % |
| emu_m0 (placeholder) | cortex-m0 | classes_options | 58096 | 3920 | 32 | 15860 | 2048 | 256 | 28 | 62048 / 114688 | 18224 / 65472 | load 54 % |
| emu_m0 (placeholder) | cortex-m0 | crash | 50688 | 3936 | 352 | 16576 | 1024 | 512 | 28 | 54976 / 114688 | 18492 / 65472 | load 48 % |
| emu_m0 (placeholder) | cortex-m0 | diag_log | 19316 | 1852 | 96 | 5956 | 1024 | 1712 | 28 | 21264 / 114688 | 8816 / 65472 | load 19 % |
| emu_m0 (placeholder) | cortex-m0 | diag_shell | 21676 | 2028 | 192 | 4216 | 1024 | 936 | 28 | 23896 / 114688 | 6396 / 65472 | load 21 % |
| emu_m0 (placeholder) | cortex-m0 | dma | 15824 | 384 | 0 | 3096 | 1024 | 256 | 28 | 16208 / 114688 | 4404 / 65472 | load 14 % |
| emu_m0 (placeholder) | cortex-m0 | dma250 | 10080 | 168 | 0 | 2268 | 1024 | 256 | 28 | 10248 / 114688 | 3576 / 65472 | load 9 % |
| emu_m0 (placeholder) | cortex-m0 | dma250_all | 10256 | 168 | 0 | 2664 | 1024 | 256 | 28 | 10424 / 114688 | 3972 / 65472 | load 9 % |
| emu_m0 (placeholder) | cortex-m0 | dma_options | 16788 | 384 | 0 | 4164 | 1024 | 256 | 28 | 17172 / 114688 | 5472 / 65472 | load 15 % |
| emu_m0 (placeholder) | cortex-m0 | drv_1 | 30764 | 1688 | 32 | 4128 | 1024 | 128 | 0 | 32484 / 114688 | 5312 / 65472 | load 28 % |
| emu_m0 (placeholder) | cortex-m0 | drv_2 | 34192 | 1688 | 32 | 4528 | 2048 | 256 | 28 | 35912 / 114688 | 6892 / 65472 | load 31 % |
| emu_m0 (placeholder) | cortex-m0 | drvmod_1 | 22936 | 1472 | 48 | 2496 | 1024 | 128 | 0 | 24456 / 114688 | 3696 / 65472 | load 21 % |
| emu_m0 (placeholder) | cortex-m0 | drvmod_2 | 26360 | 1472 | 48 | 2900 | 2048 | 256 | 28 | 27880 / 114688 | 5280 / 65472 | load 24 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_dw_1 | 17056 | 372 | 0 | 10408 | 1024 | 128 | 0 | 17428 / 114688 | 11560 / 65472 | ram 18 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_dw_2 | 20340 | 372 | 0 | 10808 | 2048 | 256 | 28 | 20712 / 114688 | 13140 / 65472 | ram 20 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_dw_dma_1 | 17952 | 396 | 0 | 10544 | 1024 | 128 | 0 | 18348 / 114688 | 11696 / 65472 | ram 18 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_dw_dma_2 | 21248 | 396 | 0 | 10944 | 2048 | 256 | 28 | 21644 / 114688 | 13276 / 65472 | ram 20 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_sdhci_1 | 17084 | 372 | 0 | 10408 | 1024 | 128 | 0 | 17456 / 114688 | 11560 / 65472 | ram 18 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_sdhci_2 | 20372 | 372 | 0 | 10808 | 2048 | 256 | 28 | 20744 / 114688 | 13140 / 65472 | ram 20 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_sdhci_dma_1 | 17828 | 396 | 0 | 10448 | 1024 | 128 | 0 | 18224 / 114688 | 11600 / 65472 | ram 18 % |
| emu_m0 (placeholder) | cortex-m0 | emmc_sdhci_dma_2 | 21128 | 396 | 0 | 10848 | 2048 | 256 | 28 | 21524 / 114688 | 13180 / 65472 | ram 20 % |
| emu_m0 (placeholder) | cortex-m0 | i2ct_1 | 21204 | 1128 | 4 | 15832 | 1024 | 128 | 0 | 22336 / 114688 | 16988 / 65472 | ram 26 % |
| emu_m0 (placeholder) | cortex-m0 | i2ct_2 | 24696 | 1128 | 4 | 16236 | 2048 | 256 | 28 | 25828 / 114688 | 18572 / 65472 | ram 28 % |
| emu_m0 (placeholder) | cortex-m0 | layout | 6432 | 12 | 4 | 816 | 1024 | 264 | 32 | 6448 / 114688 | 2140 / 65472 | load 6 % |
| emu_m0 (placeholder) | cortex-m0 | layout_lto | 5592 | 12 | 4 | 688 | 1024 | 264 | 32 | 5608 / 114688 | 2012 / 65472 | load 5 % |
| emu_m0 (placeholder) | cortex-m0 | modhost | 42876 | 4224 | 224 | 11236 | 512 | 128 | 0 | 47324 / 114688 | 12100 / 65472 | load 41 % |
| emu_m0 (placeholder) | cortex-m0 | native | 8048 | 468 | 0 | 3152 | 1024 | 256 | 28 | 8516 / 114688 | 4460 / 65472 | load 76 % |
| emu_m0 (placeholder) | cortex-m0 | paths | 45092 | 3648 | 64 | 16116 | 1024 | 8456 | 28 | 48804 / 114688 | 25688 / 65472 | load 43 % |
| emu_m0 (placeholder) | cortex-m0 | port_conf | 18596 | 1288 | 48 | 4948 | 2048 | 352 | 28 | 19932 / 114688 | 7424 / 65472 | load 17 % |
| emu_m0 (placeholder) | cortex-m0 | port_drv | 11280 | 632 | 32 | 3044 | 1024 | 352 | 28 | 11944 / 114688 | 4480 / 65472 | load 10 % |
| emu_m0 (placeholder) | cortex-m0 | smp_demo | 10156 | 36 | 0 | 17060 | 1024 | 256 | 28 | 10192 / 114688 | 18368 / 65472 | ram 78 % |
| emu_m0 (placeholder) | cortex-m0 | smp_demo_lto | 8756 | 36 | 0 | 16968 | 1024 | 256 | 28 | 8792 / 114688 | 18276 / 65472 | load 78 % |
| emu_m0 (placeholder) | cortex-m0 | trig_jobs_1 | 9848 | 80 | 0 | 2716 | 512 | 128 | 0 | 9928 / 114688 | 3356 / 65472 | load 9 % |
| emu_m0 (placeholder) | cortex-m0 | trig_jobs_2 | 13684 | 80 | 0 | 3116 | 1024 | 256 | 28 | 13764 / 114688 | 4424 / 65472 | load 12 % |
| emu_m0 (placeholder) | cortex-m0 | trig_list_1 | 8892 | 160 | 0 | 3988 | 512 | 128 | 0 | 9052 / 114688 | 4628 / 65472 | load 8 % |
| emu_m0 (placeholder) | cortex-m0 | trig_list_2 | 12736 | 160 | 0 | 4388 | 1024 | 256 | 28 | 12896 / 114688 | 5696 / 65472 | load 11 % |
| emu_m0 (placeholder) | cortex-m0 | trig_soft_1 | 11948 | 236 | 0 | 4524 | 1024 | 128 | 0 | 12184 / 114688 | 5676 / 65472 | load 11 % |
| emu_m0 (placeholder) | cortex-m0 | trig_soft_2 | 16388 | 252 | 0 | 4924 | 2048 | 256 | 28 | 16640 / 114688 | 7256 / 65472 | load 15 % |
| emu_m0 (placeholder) | cortex-m0 | trig_soft_any_1 | 10608 | 92 | 0 | 1984 | 1024 | 128 | 0 | 10700 / 114688 | 3136 / 65472 | load 9 % |
| emu_m0 (placeholder) | cortex-m0 | trig_soft_any_2 | 14396 | 92 | 0 | 2384 | 2048 | 256 | 28 | 14488 / 114688 | 4716 / 65472 | load 13 % |
| emu_m0 (placeholder) | cortex-m0 | trigmod_1 | 24092 | 1228 | 0 | 2636 | 1024 | 128 | 0 | 25320 / 114688 | 3788 / 65472 | load 22 % |
| emu_m0 (placeholder) | cortex-m0 | trigmod_2 | 27652 | 1228 | 0 | 3040 | 2048 | 256 | 28 | 28880 / 114688 | 5372 / 65472 | load 25 % |
| emu_m0 (placeholder) | cortex-m0 | two_users_1 | 27596 | 1740 | 32 | 3516 | 1024 | 128 | 0 | 29368 / 114688 | 4700 / 65472 | load 26 % |
| emu_m0 (placeholder) | cortex-m0 | two_users_2 | 30932 | 1740 | 32 | 3916 | 2048 | 256 | 28 | 32704 / 114688 | 6280 / 65472 | load 29 % |
| emu_m0 (placeholder) | cortex-m0 | upd_app | 34592 | 3468 | 64 | 6852 | 2048 | 256 | 28 | 38124 / 114688 | 9248 / 65472 | load 33 % |
| emu_m0 (placeholder) | cortex-m0 | upd_diag | 36532 | 3720 | 128 | 6860 | 2048 | 256 | 28 | 40380 / 114688 | 9320 / 65472 | load 35 % |
| emu_m0_s (placeholder) | cortex-m0 | crash | 47156 | 3936 | 352 | 16220 | 512 | 384 | 0 | 51444 / 81920 | 17468 / 49104 | load 63 % |
| emu_m0_s (placeholder) | cortex-m0 | diag_log | 15940 | 1852 | 96 | 4672 | 512 | 1376 | 0 | 17888 / 81920 | 6656 / 49104 | load 22 % |
| emu_m0_s (placeholder) | cortex-m0 | diag_shell | 18440 | 2028 | 192 | 3796 | 512 | 600 | 0 | 20660 / 81920 | 5100 / 49104 | load 25 % |
| emu_m0_s (placeholder) | cortex-m0 | dma250 | 7648 | 168 | 0 | 1932 | 512 | 128 | 0 | 7816 / 81920 | 2572 / 49104 | load 10 % |
| emu_m0_s (placeholder) | cortex-m0 | dma250_all | 7824 | 168 | 0 | 2328 | 512 | 128 | 0 | 7992 / 81920 | 2968 / 49104 | load 10 % |
| emu_m0_s (placeholder) | cortex-m0 | drvmod_1 | 22868 | 1472 | 48 | 2496 | 1024 | 128 | 0 | 24388 / 81920 | 3696 / 49104 | load 30 % |
| emu_m0_s (placeholder) | cortex-m0 | i2ct_1 | 21136 | 1128 | 4 | 15832 | 1024 | 128 | 0 | 22268 / 81920 | 16988 / 49104 | ram 35 % |
| emu_m0_s (placeholder) | cortex-m0 | layout | 4056 | 12 | 4 | 480 | 512 | 136 | 4 | 4072 / 81920 | 1136 / 49104 | load 5 % |
| emu_m0_s (placeholder) | cortex-m0 | layout_lto | 3308 | 12 | 4 | 392 | 512 | 136 | 4 | 3324 / 81920 | 1048 / 49104 | load 4 % |
| emu_m0_s (placeholder) | cortex-m0 | modhost | 42808 | 4224 | 224 | 11236 | 512 | 128 | 0 | 47256 / 81920 | 12100 / 49104 | load 58 % |
| emu_m0_s (placeholder) | cortex-m0 | native | 5384 | 468 | 0 | 2816 | 512 | 128 | 0 | 5852 / 81920 | 3456 / 49104 | load 71 % |
| emu_m0_s (placeholder) | cortex-m0 | paths | 41216 | 3648 | 64 | 15700 | 512 | 8328 | 0 | 44928 / 81920 | 24604 / 49104 | load 55 % |
| emu_m0_s (placeholder) | cortex-m0 | port_conf | 13940 | 1260 | 48 | 4508 | 1024 | 224 | 0 | 15248 / 81920 | 5804 / 49104 | load 19 % |
| emu_m0_s (placeholder) | cortex-m0 | port_drv | 8408 | 636 | 32 | 2700 | 512 | 224 | 0 | 9076 / 81920 | 3468 / 49104 | load 11 % |
| emu_m0_s (placeholder) | cortex-m0 | smp_demo | 7392 | 36 | 0 | 16720 | 512 | 128 | 0 | 7428 / 81920 | 17360 / 49104 | load 81 % |
| emu_m0_s (placeholder) | cortex-m0 | smp_demo_lto | 6000 | 36 | 0 | 16628 | 512 | 128 | 0 | 6036 / 81920 | 17268 / 49104 | ram 77 % |
| emu_m0_s (placeholder) | cortex-m0 | trig_cost | 12300 | 652 | 0 | 13508 | 1024 | 128 | 0 | 12952 / 81920 | 14660 / 49104 | ram 30 % |
| emu_m0_s (placeholder) | cortex-m0 | trig_jobs_1 | 9780 | 80 | 0 | 2716 | 512 | 128 | 0 | 9860 / 81920 | 3356 / 49104 | load 12 % |
| emu_m0_s (placeholder) | cortex-m0 | trig_list_1 | 8824 | 160 | 0 | 3988 | 512 | 128 | 0 | 8984 / 81920 | 4628 / 49104 | load 11 % |
| emu_m0_s (placeholder) | cortex-m0 | trig_rate | 11584 | 228 | 0 | 6480 | 1024 | 128 | 0 | 11812 / 81920 | 7632 / 49104 | ram 16 % |
| emu_m0_s (placeholder) | cortex-m0 | trig_soft_1 | 11880 | 236 | 0 | 4524 | 1024 | 128 | 0 | 12116 / 81920 | 5676 / 49104 | load 15 % |
| emu_m0_s (placeholder) | cortex-m0 | trig_soft_any_1 | 10540 | 92 | 0 | 1984 | 1024 | 128 | 0 | 10632 / 81920 | 3136 / 49104 | load 13 % |
| emu_m0_s (placeholder) | cortex-m0 | trigmod_1 | 24024 | 1228 | 0 | 2636 | 1024 | 128 | 0 | 25252 / 81920 | 3788 / 49104 | load 31 % |
| emu_m0p (placeholder) | cortex-m0plus | crash | 50908 | 3936 | 352 | 16576 | 1024 | 640 | 28 | 55196 / 114688 | 18620 / 65472 | load 48 % |
| emu_m0p (placeholder) | cortex-m0plus | diag_log | 19536 | 1852 | 96 | 5956 | 1024 | 1840 | 28 | 21484 / 114688 | 8944 / 65472 | load 19 % |
| emu_m0p (placeholder) | cortex-m0plus | diag_shell | 21896 | 2028 | 192 | 4216 | 1024 | 1064 | 28 | 24116 / 114688 | 6524 / 65472 | load 21 % |
| emu_m0p (placeholder) | cortex-m0plus | dma | 16028 | 384 | 0 | 3096 | 1024 | 384 | 28 | 16412 / 114688 | 4532 / 65472 | load 14 % |
| emu_m0p (placeholder) | cortex-m0plus | dma250 | 10284 | 168 | 0 | 2268 | 1024 | 384 | 28 | 10452 / 114688 | 3704 / 65472 | load 9 % |
| emu_m0p (placeholder) | cortex-m0plus | dma250_all | 10460 | 168 | 0 | 2664 | 1024 | 384 | 28 | 10628 / 114688 | 4100 / 65472 | load 9 % |
| emu_m0p (placeholder) | cortex-m0plus | dma_options | 16992 | 384 | 0 | 4164 | 1024 | 384 | 28 | 17376 / 114688 | 5600 / 65472 | load 15 % |
| emu_m0p (placeholder) | cortex-m0plus | drvmod_1 | 23128 | 1472 | 48 | 2496 | 1024 | 192 | 0 | 24648 / 114688 | 3760 / 65472 | load 21 % |
| emu_m0p (placeholder) | cortex-m0plus | i2ct_1 | 21400 | 1128 | 4 | 15832 | 1024 | 192 | 0 | 22532 / 114688 | 17052 / 65472 | ram 26 % |
| emu_m0p (placeholder) | cortex-m0plus | layout | 6612 | 12 | 4 | 816 | 1024 | 392 | 32 | 6628 / 114688 | 2268 / 65472 | load 6 % |
| emu_m0p (placeholder) | cortex-m0plus | layout_lto | 5760 | 12 | 4 | 688 | 1024 | 392 | 32 | 5776 / 114688 | 2140 / 65472 | load 5 % |
| emu_m0p (placeholder) | cortex-m0plus | modhost | 43068 | 4224 | 224 | 11236 | 512 | 192 | 0 | 47516 / 114688 | 12164 / 65472 | load 41 % |
| emu_m0p (placeholder) | cortex-m0plus | native | 8268 | 468 | 0 | 3152 | 1024 | 384 | 28 | 8736 / 114688 | 4588 / 65472 | load 78 % |
| emu_m0p (placeholder) | cortex-m0plus | port_conf | 18956 | 1288 | 48 | 4948 | 2048 | 480 | 28 | 20292 / 114688 | 7552 / 65472 | load 18 % |
| emu_m0p (placeholder) | cortex-m0plus | port_drv | 11500 | 632 | 32 | 3044 | 1024 | 480 | 28 | 12164 / 114688 | 4608 / 65472 | load 11 % |
| emu_m0p (placeholder) | cortex-m0plus | smp_demo | 10376 | 36 | 0 | 17060 | 1024 | 384 | 28 | 10412 / 114688 | 18496 / 65472 | ram 79 % |
| emu_m0p (placeholder) | cortex-m0plus | smp_demo_lto | 8960 | 36 | 0 | 16968 | 1024 | 384 | 28 | 8996 / 114688 | 18404 / 65472 | load 80 % |
| emu_m0p (placeholder) | cortex-m0plus | trig_jobs_1 | 10044 | 80 | 0 | 2716 | 512 | 192 | 0 | 10124 / 114688 | 3420 / 65472 | load 9 % |
| emu_m0p (placeholder) | cortex-m0plus | trig_list_1 | 9088 | 160 | 0 | 3988 | 512 | 192 | 0 | 9248 / 114688 | 4692 / 65472 | load 8 % |
| emu_m0p (placeholder) | cortex-m0plus | trig_soft_1 | 12144 | 236 | 0 | 4524 | 1024 | 192 | 0 | 12380 / 114688 | 5740 / 65472 | load 11 % |
| emu_m0p (placeholder) | cortex-m0plus | trig_soft_any_1 | 10804 | 92 | 0 | 1984 | 1024 | 192 | 0 | 10896 / 114688 | 3200 / 65472 | load 10 % |
| emu_m0p (placeholder) | cortex-m0plus | trigmod_1 | 24284 | 1228 | 0 | 2636 | 1024 | 192 | 0 | 25512 / 114688 | 3852 / 65472 | load 22 % |
| emu_m3 (placeholder) | cortex-m3 | classes | 60164 | 4412 | 32 | 15608 | 2048 | 256 | 28 | 64608 / 114688 | 17972 / 65472 | load 56 % |
| emu_m3 (placeholder) | cortex-m3 | classes_none | 6456 | 12 | 0 | 1952 | 2048 | 256 | 28 | 6468 / 114688 | 4284 / 65472 | ram 7 % |
| emu_m3 (placeholder) | cortex-m3 | classes_options | 55680 | 3840 | 32 | 15860 | 2048 | 256 | 28 | 59552 / 114688 | 18224 / 65472 | load 52 % |
| emu_m3 (placeholder) | cortex-m3 | crash | 48708 | 3856 | 352 | 16576 | 1024 | 512 | 28 | 52916 / 114688 | 18492 / 65472 | load 46 % |
| emu_m3 (placeholder) | cortex-m3 | diag_log | 18508 | 1852 | 96 | 5956 | 1024 | 1712 | 28 | 20456 / 114688 | 8816 / 65472 | load 18 % |
| emu_m3 (placeholder) | cortex-m3 | diag_shell | 20836 | 2028 | 192 | 4216 | 1024 | 936 | 28 | 23056 / 114688 | 6396 / 65472 | load 20 % |
| emu_m3 (placeholder) | cortex-m3 | dma | 15228 | 384 | 0 | 3096 | 1024 | 256 | 28 | 15612 / 114688 | 4404 / 65472 | load 14 % |
| emu_m3 (placeholder) | cortex-m3 | dma250 | 9620 | 168 | 0 | 2268 | 1024 | 256 | 28 | 9788 / 114688 | 3576 / 65472 | load 9 % |
| emu_m3 (placeholder) | cortex-m3 | dma250_all | 9812 | 168 | 0 | 2664 | 1024 | 256 | 28 | 9980 / 114688 | 3972 / 65472 | load 9 % |
| emu_m3 (placeholder) | cortex-m3 | dma_options | 16124 | 384 | 0 | 4164 | 1024 | 256 | 28 | 16508 / 114688 | 5472 / 65472 | load 14 % |
| emu_m3 (placeholder) | cortex-m3 | drv_1 | 29560 | 1688 | 32 | 4128 | 1024 | 128 | 0 | 31280 / 114688 | 5312 / 65472 | load 27 % |
| emu_m3 (placeholder) | cortex-m3 | drv_2 | 32988 | 1688 | 32 | 4528 | 2048 | 256 | 28 | 34708 / 114688 | 6892 / 65472 | load 30 % |
| emu_m3 (placeholder) | cortex-m3 | drvmod_1 | 21560 | 1392 | 48 | 2496 | 1024 | 128 | 0 | 23000 / 114688 | 3696 / 65472 | load 20 % |
| emu_m3 (placeholder) | cortex-m3 | drvmod_2 | 25024 | 1392 | 48 | 2900 | 2048 | 256 | 28 | 26464 / 114688 | 5280 / 65472 | load 23 % |
| emu_m3 (placeholder) | cortex-m3 | emmc_dw_1 | 16152 | 372 | 0 | 10408 | 1024 | 128 | 0 | 16524 / 114688 | 11560 / 65472 | ram 18 % |
| emu_m3 (placeholder) | cortex-m3 | emmc_dw_dma_2 | 20252 | 396 | 0 | 10944 | 2048 | 256 | 28 | 20648 / 114688 | 13276 / 65472 | ram 20 % |
| emu_m3 (placeholder) | cortex-m3 | emmc_sdhci_1 | 16176 | 372 | 0 | 10408 | 1024 | 128 | 0 | 16548 / 114688 | 11560 / 65472 | ram 18 % |
| emu_m3 (placeholder) | cortex-m3 | emmc_sdhci_dma_2 | 20132 | 396 | 0 | 10848 | 2048 | 256 | 28 | 20528 / 114688 | 13180 / 65472 | ram 20 % |
| emu_m3 (placeholder) | cortex-m3 | i2ct_1 | 20316 | 1128 | 4 | 15832 | 1024 | 128 | 0 | 21448 / 114688 | 16988 / 65472 | ram 26 % |
| emu_m3 (placeholder) | cortex-m3 | i2ct_2 | 23752 | 1128 | 4 | 16236 | 2048 | 256 | 28 | 24884 / 114688 | 18572 / 65472 | ram 28 % |
| emu_m3 (placeholder) | cortex-m3 | layout | 6164 | 12 | 4 | 816 | 1024 | 264 | 32 | 6180 / 114688 | 2140 / 65472 | load 5 % |
| emu_m3 (placeholder) | cortex-m3 | layout_lto | 5304 | 12 | 4 | 688 | 1024 | 264 | 32 | 5320 / 114688 | 2012 / 65472 | load 5 % |
| emu_m3 (placeholder) | cortex-m3 | modhost | 40448 | 4144 | 224 | 11236 | 512 | 128 | 0 | 44816 / 114688 | 12100 / 65472 | load 39 % |
| emu_m3 (placeholder) | cortex-m3 | native | 7852 | 468 | 0 | 3152 | 1024 | 256 | 28 | 8320 / 114688 | 4460 / 65472 | load 74 % |
| emu_m3 (placeholder) | cortex-m3 | paths | 43788 | 3648 | 64 | 16116 | 1024 | 8456 | 28 | 47500 / 114688 | 25688 / 65472 | load 41 % |
| emu_m3 (placeholder) | cortex-m3 | port_conf | 18680 | 1288 | 48 | 4948 | 2048 | 352 | 28 | 20016 / 114688 | 7424 / 65472 | load 17 % |
| emu_m3 (placeholder) | cortex-m3 | port_drv | 10764 | 632 | 32 | 3044 | 1024 | 352 | 28 | 11428 / 114688 | 4480 / 65472 | load 10 % |
| emu_m3 (placeholder) | cortex-m3 | smp_demo | 9812 | 36 | 0 | 17060 | 1024 | 256 | 28 | 9848 / 114688 | 18368 / 65472 | load 80 % |
| emu_m3 (placeholder) | cortex-m3 | smp_demo_lto | 8396 | 36 | 0 | 16968 | 1024 | 256 | 28 | 8432 / 114688 | 18276 / 65472 | ram 78 % |
| emu_m3 (placeholder) | cortex-m3 | trig_jobs_1 | 9156 | 80 | 0 | 2716 | 512 | 128 | 0 | 9236 / 114688 | 3356 / 65472 | load 8 % |
| emu_m3 (placeholder) | cortex-m3 | trig_jobs_2 | 12924 | 80 | 0 | 3116 | 1024 | 256 | 28 | 13004 / 114688 | 4424 / 65472 | load 11 % |
| emu_m3 (placeholder) | cortex-m3 | trig_list_1 | 8440 | 160 | 0 | 3988 | 512 | 128 | 0 | 8600 / 114688 | 4628 / 65472 | load 7 % |
| emu_m3 (placeholder) | cortex-m3 | trig_list_2 | 12204 | 160 | 0 | 4388 | 1024 | 256 | 28 | 12364 / 114688 | 5696 / 65472 | load 11 % |
| emu_m3 (placeholder) | cortex-m3 | trig_soft_1 | 11756 | 260 | 0 | 4548 | 1024 | 128 | 0 | 12016 / 114688 | 5700 / 65472 | load 10 % |
| emu_m3 (placeholder) | cortex-m3 | trig_soft_2 | 15988 | 276 | 0 | 4948 | 2048 | 256 | 28 | 16264 / 114688 | 7280 / 65472 | load 14 % |
| emu_m3 (placeholder) | cortex-m3 | trig_soft_any_1 | 9912 | 92 | 0 | 1984 | 1024 | 128 | 0 | 10004 / 114688 | 3136 / 65472 | load 9 % |
| emu_m3 (placeholder) | cortex-m3 | trig_soft_any_2 | 13636 | 92 | 0 | 2384 | 2048 | 256 | 28 | 13728 / 114688 | 4716 / 65472 | load 12 % |
| emu_m3 (placeholder) | cortex-m3 | trigmod_1 | 22536 | 1148 | 0 | 2636 | 1024 | 128 | 0 | 23684 / 114688 | 3788 / 65472 | load 21 % |
| emu_m3 (placeholder) | cortex-m3 | trigmod_2 | 26112 | 1148 | 0 | 3040 | 2048 | 256 | 28 | 27260 / 114688 | 5372 / 65472 | load 24 % |
| emu_m3 (placeholder) | cortex-m3 | two_users_1 | 26368 | 1740 | 32 | 3516 | 1024 | 128 | 0 | 28140 / 114688 | 4700 / 65472 | load 25 % |
| emu_m3 (placeholder) | cortex-m3 | two_users_2 | 29664 | 1740 | 32 | 3916 | 2048 | 256 | 28 | 31436 / 114688 | 6280 / 65472 | load 27 % |
| emu_m3 (placeholder) | cortex-m3 | upd_app | 33552 | 3468 | 64 | 6852 | 2048 | 256 | 28 | 37084 / 114688 | 9248 / 65472 | load 32 % |
| emu_m3 (placeholder) | cortex-m3 | upd_diag | 35480 | 3720 | 128 | 6860 | 2048 | 256 | 28 | 39328 / 114688 | 9320 / 65472 | load 34 % |
| emu_m3_s (placeholder) | cortex-m3 | crash | 45028 | 3856 | 352 | 16220 | 512 | 384 | 0 | 49236 / 81920 | 17468 / 49104 | load 60 % |
| emu_m3_s (placeholder) | cortex-m3 | diag_log | 15176 | 1852 | 96 | 4672 | 512 | 1376 | 0 | 17124 / 81920 | 6656 / 49104 | load 21 % |
| emu_m3_s (placeholder) | cortex-m3 | diag_shell | 17620 | 2028 | 192 | 3796 | 512 | 600 | 0 | 19840 / 81920 | 5100 / 49104 | load 24 % |
| emu_m3_s (placeholder) | cortex-m3 | dma250 | 7188 | 168 | 0 | 1932 | 512 | 128 | 0 | 7356 / 81920 | 2572 / 49104 | load 9 % |
| emu_m3_s (placeholder) | cortex-m3 | dma250_all | 7376 | 168 | 0 | 2328 | 512 | 128 | 0 | 7544 / 81920 | 2968 / 49104 | load 9 % |
| emu_m3_s (placeholder) | cortex-m3 | drvmod_1 | 21488 | 1392 | 48 | 2496 | 1024 | 128 | 0 | 22928 / 81920 | 3696 / 49104 | load 28 % |
| emu_m3_s (placeholder) | cortex-m3 | i2ct_1 | 20244 | 1128 | 4 | 15832 | 1024 | 128 | 0 | 21376 / 81920 | 16988 / 49104 | ram 35 % |
| emu_m3_s (placeholder) | cortex-m3 | layout | 3864 | 12 | 4 | 480 | 512 | 136 | 4 | 3880 / 81920 | 1136 / 49104 | load 5 % |
| emu_m3_s (placeholder) | cortex-m3 | layout_lto | 3116 | 12 | 4 | 392 | 512 | 136 | 4 | 3132 / 81920 | 1048 / 49104 | load 4 % |
| emu_m3_s (placeholder) | cortex-m3 | modhost | 40376 | 4144 | 224 | 11236 | 512 | 128 | 0 | 44744 / 81920 | 12100 / 49104 | load 55 % |
| emu_m3_s (placeholder) | cortex-m3 | native | 5188 | 468 | 0 | 2816 | 512 | 128 | 0 | 5656 / 81920 | 3456 / 49104 | load 79 % |
| emu_m3_s (placeholder) | cortex-m3 | paths | 39780 | 3648 | 64 | 15700 | 512 | 8328 | 0 | 43492 / 81920 | 24604 / 49104 | load 53 % |
| emu_m3_s (placeholder) | cortex-m3 | port_conf | 14036 | 1260 | 48 | 4508 | 1024 | 224 | 0 | 15344 / 81920 | 5804 / 49104 | load 19 % |
| emu_m3_s (placeholder) | cortex-m3 | port_drv | 7928 | 636 | 32 | 2700 | 512 | 224 | 0 | 8596 / 81920 | 3468 / 49104 | load 10 % |
| emu_m3_s (placeholder) | cortex-m3 | smp_demo | 7048 | 36 | 0 | 16720 | 512 | 128 | 0 | 7084 / 81920 | 17360 / 49104 | ram 77 % |
| emu_m3_s (placeholder) | cortex-m3 | smp_demo_lto | 5640 | 36 | 0 | 16628 | 512 | 128 | 0 | 5676 / 81920 | 17268 / 49104 | load 79 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_cost | 11588 | 652 | 0 | 13508 | 1024 | 128 | 0 | 12240 / 81920 | 14660 / 49104 | ram 30 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_jobs_1 | 9084 | 80 | 0 | 2716 | 512 | 128 | 0 | 9164 / 81920 | 3356 / 49104 | load 11 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_list_1 | 8368 | 160 | 0 | 3988 | 512 | 128 | 0 | 8528 / 81920 | 4628 / 49104 | load 10 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_rate | 10924 | 228 | 0 | 6480 | 1024 | 128 | 0 | 11152 / 81920 | 7632 / 49104 | ram 16 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_soft_1 | 11684 | 260 | 0 | 4548 | 1024 | 128 | 0 | 11944 / 81920 | 5700 / 49104 | load 15 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_soft_any_1 | 9840 | 92 | 0 | 1984 | 1024 | 128 | 0 | 9932 / 81920 | 3136 / 49104 | load 12 % |
| emu_m3_s (placeholder) | cortex-m3 | trig_torn | 8260 | 76 | 0 | 1752 | 1024 | 128 | 0 | 8336 / 81920 | 2904 / 49104 | load 10 % |
| emu_m3_s (placeholder) | cortex-m3 | trigmod_1 | 22464 | 1148 | 0 | 2636 | 1024 | 128 | 0 | 23612 / 81920 | 3788 / 49104 | load 29 % |
| qemu_m3 | cortex-m3 | dma | 13248 | 472 | 32 | 2804 | 512 | 128 | 0 | 13752 / 4177920 | 3476 / 4194256 | load 12 % |
| qemu_m3 | cortex-m3 | dma250 | 9308 | 264 | 32 | 1976 | 512 | 128 | 0 | 9604 / 4177920 | 2648 / 4194256 | load 8 % |
| qemu_m3 | cortex-m3 | dma250_all | 9576 | 264 | 32 | 2372 | 512 | 128 | 0 | 9872 / 4177920 | 3044 / 4194256 | load 9 % |
| qemu_m3 | cortex-m3 | dma_options | 14220 | 472 | 32 | 3872 | 512 | 128 | 0 | 14724 / 4177920 | 4544 / 4194256 | load 13 % |
| qemu_m3 | cortex-m3 | layout | 6412 | 132 | 36 | 532 | 512 | 136 | 4 | 6580 / 4177920 | 1220 / 4194256 | load 6 % |
| qemu_m3 | cortex-m3 | layout_lto | 5028 | 128 | 4 | 440 | 512 | 136 | 4 | 5160 / 4177920 | 1096 / 4194256 | load 4 % |
| qemu_m3 | cortex-m3 | modhost | 43952 | 4412 | 256 | 11384 | 512 | 128 | 0 | 48620 / 4177920 | 12280 / 4194256 | load 42 % |
| qemu_m3 | cortex-m3 | native | 10312 | 1296 | 32 | 2868 | 512 | 128 | 0 | 11640 / 4177920 | 3540 / 4194256 | load 76 % |
| qemu_m3 | cortex-m3 | native_builtin | 11120 | 800 | 32 | 6556 | 1024 | 128 | 0 | 11952 / 4177920 | 7740 / 4194256 | ram 12 % |
| qemu_m3 | cortex-m3 | native_cost | 10272 | 272 | 32 | 2972 | 1024 | 128 | 0 | 10576 / 4177920 | 4156 / 4194256 | load 9 % |
| qemu_m3 | cortex-m3 | native_loader | 37436 | 1788 | 64 | 39340 | 512 | 128 | 0 | 39288 / 4177920 | 40044 / 4194256 | ram 61 % |
| qemu_m3 | cortex-m3 | native_mod | 24796 | 3692 | 80 | 21188 | 512 | 128 | 0 | 28568 / 4177920 | 21908 / 4194256 | ram 33 % |
| qemu_m3 | cortex-m3 | port_conf | 14092 | 1084 | 48 | 4432 | 512 | 224 | 0 | 15224 / 4177920 | 5216 / 4194256 | load 13 % |
| qemu_m3 | cortex-m3 | port_drv | 9264 | 640 | 32 | 2716 | 512 | 224 | 0 | 9936 / 4177920 | 3484 / 4194256 | load 9 % |
| qemu_m3 | cortex-m3 | smp_demo | 10228 | 876 | 32 | 16772 | 512 | 128 | 0 | 11136 / 4177920 | 17444 / 4194256 | load 78 % |
| qemu_m3 | cortex-m3 | smp_demo_lto | 8808 | 872 | 32 | 16676 | 512 | 128 | 0 | 9712 / 4177920 | 17348 / 4194256 | ram 77 % |
| qemu_m3 | cortex-m3 | trig_vsync | 15848 | 852 | 32 | 4864 | 1024 | 128 | 0 | 16732 / 4177920 | 6048 / 4194256 | load 80 % |
| qemu_m4f | cortex-m4f | dma | 13360 | 472 | 32 | 2804 | 512 | 256 | 0 | 13864 / 4177920 | 3604 / 4194256 | load 12 % |
| qemu_m4f | cortex-m4f | dma250 | 9420 | 264 | 32 | 1976 | 512 | 256 | 0 | 9716 / 4177920 | 2776 / 4194256 | load 8 % |
| qemu_m4f | cortex-m4f | dma250_all | 9680 | 264 | 32 | 2372 | 512 | 256 | 0 | 9976 / 4177920 | 3172 / 4194256 | load 9 % |
| qemu_m4f | cortex-m4f | dma_options | 14324 | 472 | 32 | 3872 | 512 | 256 | 0 | 14828 / 4177920 | 4672 / 4194256 | load 13 % |
| qemu_m4f | cortex-m4f | layout | 6516 | 132 | 36 | 532 | 512 | 264 | 4 | 6684 / 4177920 | 1348 / 4194256 | load 6 % |
| qemu_m4f | cortex-m4f | layout_lto | 5116 | 128 | 4 | 440 | 512 | 264 | 4 | 5248 / 4177920 | 1224 / 4194256 | load 5 % |
| qemu_m4f | cortex-m4f | modhost | 44080 | 4412 | 256 | 11384 | 512 | 256 | 0 | 48748 / 4177920 | 12408 / 4194256 | load 43 % |
| qemu_m4f | cortex-m4f | native | 10436 | 1296 | 32 | 2868 | 512 | 256 | 0 | 11764 / 4177920 | 3668 / 4194256 | load 77 % |
| qemu_m4f | cortex-m4f | native_builtin | 11244 | 800 | 32 | 6556 | 1024 | 256 | 0 | 12076 / 4177920 | 7868 / 4194256 | ram 12 % |
| qemu_m4f | cortex-m4f | native_cost | 10384 | 272 | 32 | 2972 | 1024 | 256 | 0 | 10688 / 4177920 | 4284 / 4194256 | load 9 % |
| qemu_m4f | cortex-m4f | native_loader | 37564 | 1788 | 64 | 39340 | 512 | 256 | 0 | 39416 / 4177920 | 40172 / 4194256 | ram 61 % |
| qemu_m4f | cortex-m4f | native_mod | 24920 | 3692 | 80 | 21188 | 512 | 256 | 0 | 28692 / 4177920 | 22036 / 4194256 | ram 34 % |
| qemu_m4f | cortex-m4f | port_conf | 14308 | 1084 | 48 | 4432 | 512 | 352 | 0 | 15440 / 4177920 | 5344 / 4194256 | load 13 % |
| qemu_m4f | cortex-m4f | port_drv | 9380 | 640 | 32 | 2716 | 512 | 352 | 0 | 10052 / 4177920 | 3612 / 4194256 | load 9 % |
| qemu_m4f | cortex-m4f | smp_demo | 10344 | 876 | 32 | 16772 | 512 | 256 | 0 | 11252 / 4177920 | 17572 / 4194256 | load 78 % |
| qemu_m4f | cortex-m4f | smp_demo_lto | 8936 | 872 | 32 | 16676 | 512 | 256 | 0 | 9840 / 4177920 | 17476 / 4194256 | ram 78 % |
| qemu_m4f | cortex-m4f | trig_vsync | 15968 | 852 | 32 | 4864 | 1024 | 256 | 0 | 16852 / 4177920 | 6176 / 4194256 | ram 80 % |
| qemu_m7f | cortex-m7f | dma | 13700 | 472 | 32 | 3036 | 512 | 256 | 0 | 14204 / 4177920 | 3836 / 4194256 | load 12 % |
| qemu_m7f | cortex-m7f | dma250 | 9700 | 264 | 32 | 1976 | 512 | 256 | 0 | 9996 / 4177920 | 2776 / 4194256 | load 9 % |
| qemu_m7f | cortex-m7f | dma250_all | 9972 | 264 | 32 | 2372 | 512 | 256 | 0 | 10268 / 4177920 | 3172 / 4194256 | load 9 % |
| qemu_m7f | cortex-m7f | dma_options | 14696 | 472 | 32 | 4124 | 512 | 256 | 0 | 15200 / 4177920 | 4924 / 4194256 | load 13 % |
| qemu_m7f | cortex-m7f | layout | 6664 | 132 | 36 | 532 | 512 | 264 | 4 | 6832 / 4177920 | 1348 / 4194256 | load 6 % |
| qemu_m7f | cortex-m7f | layout_lto | 5232 | 128 | 4 | 440 | 512 | 264 | 4 | 5364 / 4177920 | 1224 / 4194256 | load 5 % |
| qemu_m7f | cortex-m7f | modhost | 44392 | 4436 | 256 | 11384 | 512 | 256 | 0 | 49084 / 4177920 | 12408 / 4194256 | load 43 % |
| qemu_m7f | cortex-m7f | native | 10584 | 1296 | 32 | 2868 | 512 | 256 | 0 | 11912 / 4177920 | 3668 / 4194256 | load 78 % |
| qemu_m7f | cortex-m7f | native_builtin | 11396 | 800 | 32 | 6556 | 1024 | 256 | 0 | 12228 / 4177920 | 7868 / 4194256 | ram 12 % |
| qemu_m7f | cortex-m7f | native_cost | 10536 | 272 | 32 | 2972 | 1024 | 256 | 0 | 10840 / 4177920 | 4284 / 4194256 | load 9 % |
| qemu_m7f | cortex-m7f | native_loader | 37776 | 1788 | 64 | 39340 | 512 | 256 | 0 | 39628 / 4177920 | 40172 / 4194256 | ram 61 % |
| qemu_m7f | cortex-m7f | native_mod | 25152 | 3692 | 80 | 21188 | 512 | 256 | 0 | 28924 / 4177920 | 22036 / 4194256 | ram 34 % |
| qemu_m7f | cortex-m7f | port_conf | 14592 | 1084 | 48 | 4624 | 512 | 352 | 0 | 15724 / 4177920 | 5536 / 4194256 | load 14 % |
| qemu_m7f | cortex-m7f | port_drv | 9612 | 640 | 32 | 2716 | 512 | 352 | 0 | 10284 / 4177920 | 3612 / 4194256 | load 9 % |
| qemu_m7f | cortex-m7f | smp_demo | 10488 | 876 | 32 | 16772 | 512 | 256 | 0 | 11396 / 4177920 | 17572 / 4194256 | load 79 % |
| qemu_m7f | cortex-m7f | smp_demo_lto | 9056 | 872 | 32 | 16676 | 512 | 256 | 0 | 9960 / 4177920 | 17476 / 4194256 | ram 78 % |
| qemu_m7f | cortex-m7f | trig_vsync | 16112 | 852 | 32 | 4864 | 1024 | 256 | 0 | 16996 / 4177920 | 6176 / 4194256 | load 81 % |
| ref_m0 (placeholder) | cortex-m0 | modhost | 62280 | 6152 | 256 | 11548 | 512 | 128 | 0 | 68688 / 114688 | 12444 / 65448 | load 60 % |
| ref_m0 (placeholder) | cortex-m0 | native | 29480 | 2204 | 32 | 3384 | 1024 | 256 | 28 | 31716 / 114688 | 4724 / 65448 | load 88 % |
| ref_m0 (placeholder) | cortex-m0 | native_mod | 44596 | 4632 | 80 | 21712 | 1024 | 256 | 28 | 49308 / 114688 | 23100 / 65448 | load 43 % |
| ref_m0 (placeholder) | cortex-m0 | port_conf | 34568 | 2412 | 48 | 5052 | 1024 | 352 | 28 | 37028 / 114688 | 6504 / 65448 | load 32 % |
| ref_m0 (placeholder) | cortex-m0 | port_drv | 29236 | 1952 | 32 | 3280 | 1024 | 352 | 28 | 31220 / 114688 | 4716 / 65448 | load 27 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo | 16168 | 884 | 32 | 17152 | 1024 | 256 | 28 | 17084 / 114688 | 18492 / 65448 | load 79 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo_lto | 14636 | 884 | 32 | 17056 | 1024 | 256 | 28 | 15552 / 114688 | 18396 / 65448 | load 80 % |
| ref_m3 (placeholder) | cortex-m3 | boot_shell | 46148 | 4108 | 96 | 7808 | 1024 | 256 | 28 | 50352 / 114688 | 9212 / 65472 | load 44 % |
| ref_m3 (placeholder) | cortex-m3 | emmc_fs | 56924 | 2348 | 64 | 5836 | 1024 | 256 | 28 | 59336 / 114688 | 7208 / 65472 | load 52 % |
| ref_m3 (placeholder) | cortex-m3 | i2c_target | 47092 | 2760 | 36 | 10616 | 1024 | 256 | 28 | 49888 / 114688 | 11960 / 65472 | load 43 % |
| ref_m3 (placeholder) | cortex-m3 | modhost | 76388 | 7228 | 256 | 13452 | 512 | 128 | 0 | 83872 / 114688 | 14348 / 65472 | load 73 % |
| ref_m3 (placeholder) | cortex-m3 | native | 42000 | 3224 | 32 | 3944 | 1024 | 256 | 28 | 45256 / 114688 | 5284 / 65472 | load 88 % |
| ref_m3 (placeholder) | cortex-m3 | native_mod | 57332 | 5700 | 80 | 22272 | 1024 | 256 | 28 | 63112 / 114688 | 23660 / 65472 | load 55 % |
| ref_m3 (placeholder) | cortex-m3 | port_conf | 47396 | 3036 | 48 | 5616 | 1024 | 352 | 28 | 50480 / 114688 | 7068 / 65472 | load 44 % |
| ref_m3 (placeholder) | cortex-m3 | port_drv | 43444 | 2576 | 32 | 4392 | 1024 | 352 | 28 | 46052 / 114688 | 5828 / 65472 | load 40 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo | 15604 | 1284 | 32 | 17152 | 1024 | 256 | 28 | 16920 / 114688 | 18492 / 65472 | load 81 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo_lto | 14124 | 1284 | 32 | 17056 | 1024 | 256 | 28 | 15440 / 114688 | 18396 / 65472 | load 79 % |
| ref_m3 (placeholder) | cortex-m3 | two_users | 43936 | 2228 | 32 | 3996 | 1024 | 256 | 28 | 46196 / 114688 | 5336 / 65472 | load 40 % |
| ref_m3_b (placeholder) | cortex-m3 | emmc_fs | 58512 | 2372 | 64 | 6984 | 2048 | 512 | 44 | 60948 / 114688 | 9652 / 65448 | load 53 % |
| ref_m3_b (placeholder) | cortex-m3 | i2c_target | 48680 | 2788 | 36 | 11760 | 2048 | 512 | 44 | 51504 / 114688 | 14400 / 65448 | load 45 % |
| ref_m3_b (placeholder) | cortex-m3 | modhost | 78040 | 7256 | 256 | 14044 | 512 | 128 | 0 | 85552 / 114688 | 14940 / 65448 | load 75 % |
| ref_m3_b (placeholder) | cortex-m3 | native | 43588 | 3248 | 32 | 5092 | 2048 | 512 | 44 | 46868 / 114688 | 7728 / 65448 | load 92 % |
| ref_m3_b (placeholder) | cortex-m3 | native_mod | 58920 | 5728 | 80 | 23420 | 2048 | 512 | 44 | 64728 / 114688 | 26104 / 65448 | load 56 % |
| ref_m3_b (placeholder) | cortex-m3 | port_conf | 48976 | 3064 | 48 | 8644 | 2048 | 608 | 44 | 52088 / 114688 | 11392 / 65448 | load 45 % |
| ref_m3_b (placeholder) | cortex-m3 | port_drv | 45020 | 2608 | 32 | 5876 | 2048 | 608 | 44 | 47660 / 114688 | 8608 / 65448 | load 42 % |
| ref_m3_b (placeholder) | cortex-m3 | smp_demo | 15584 | 1284 | 32 | 17712 | 2048 | 512 | 44 | 16900 / 114688 | 20348 / 65448 | load 81 % |
| ref_m3_b (placeholder) | cortex-m3 | smp_demo_lto | 14172 | 1284 | 32 | 17616 | 2048 | 512 | 44 | 15488 / 114688 | 20252 / 65448 | load 80 % |
| ref_m3_b (placeholder) | cortex-m3 | two_users | 45524 | 2256 | 32 | 5144 | 2048 | 512 | 44 | 47812 / 114688 | 7780 / 65448 | load 42 % |
| ref_m3_n (placeholder) | cortex-m3 | boot_shell | 38600 | 3904 | 96 | 7640 | 1024 | 256 | 28 | 42600 / 114688 | 9044 / 65472 | load 37 % |
| ref_m3_n (placeholder) | cortex-m3 | i2c_target | 41904 | 2600 | 36 | 10456 | 1024 | 256 | 28 | 44540 / 114688 | 11800 / 65472 | load 39 % |
| ref_m3_n (placeholder) | cortex-m3 | modhost | 69392 | 7004 | 256 | 13292 | 512 | 128 | 0 | 76652 / 114688 | 14188 / 65472 | load 67 % |
| ref_m3_n (placeholder) | cortex-m3 | native | 36816 | 3060 | 32 | 3784 | 1024 | 256 | 28 | 39908 / 114688 | 5124 / 65472 | load 78 % |
| ref_m3_n (placeholder) | cortex-m3 | native_mod | 52144 | 5524 | 80 | 22112 | 1024 | 256 | 28 | 57748 / 114688 | 23500 / 65472 | load 50 % |
| ref_m3_n (placeholder) | cortex-m3 | port_conf | 42212 | 2876 | 48 | 5456 | 1024 | 352 | 28 | 45136 / 114688 | 6908 / 65472 | load 39 % |
| ref_m3_n (placeholder) | cortex-m3 | port_drv | 38260 | 2416 | 32 | 4232 | 1024 | 352 | 28 | 40708 / 114688 | 5668 / 65472 | load 35 % |
| ref_m3_n (placeholder) | cortex-m3 | smp_demo | 15604 | 1284 | 32 | 17152 | 1024 | 256 | 28 | 16920 / 114688 | 18492 / 65472 | load 81 % |
| ref_m3_n (placeholder) | cortex-m3 | smp_demo_lto | 14124 | 1284 | 32 | 17056 | 1024 | 256 | 28 | 15440 / 114688 | 18396 / 65472 | load 79 % |
| ref_m3_n (placeholder) | cortex-m3 | two_users | 36924 | 2048 | 32 | 3836 | 1024 | 256 | 28 | 39004 / 114688 | 5176 / 65472 | load 34 % |
| ref_m3_pio (placeholder) | cortex-m3 | boot_shell | 46148 | 4108 | 96 | 7808 | 1024 | 256 | 28 | 50352 / 114688 | 9212 / 65472 | load 44 % |
| ref_m3_pio (placeholder) | cortex-m3 | emmc_fs | 54920 | 2320 | 64 | 5812 | 1024 | 256 | 28 | 57304 / 114688 | 7184 / 65472 | load 50 % |
| ref_m3_pio (placeholder) | cortex-m3 | i2c_target | 45176 | 2736 | 36 | 10592 | 1024 | 256 | 28 | 47948 / 114688 | 11936 / 65472 | load 42 % |
| ref_m3_pio (placeholder) | cortex-m3 | modhost | 75532 | 7228 | 256 | 13428 | 512 | 128 | 0 | 83016 / 114688 | 14324 / 65472 | load 72 % |
| ref_m3_pio (placeholder) | cortex-m3 | native | 40088 | 3196 | 32 | 3920 | 1024 | 256 | 28 | 43316 / 114688 | 5260 / 65472 | load 85 % |
| ref_m3_pio (placeholder) | cortex-m3 | native_mod | 55452 | 5676 | 80 | 22248 | 1024 | 256 | 28 | 61208 / 114688 | 23636 / 65472 | load 53 % |
| ref_m3_pio (placeholder) | cortex-m3 | port_conf | 45392 | 3012 | 48 | 5592 | 1024 | 352 | 28 | 48452 / 114688 | 7044 / 65472 | load 42 % |
| ref_m3_pio (placeholder) | cortex-m3 | port_drv | 42588 | 2580 | 32 | 4368 | 1024 | 352 | 28 | 45200 / 114688 | 5804 / 65472 | load 39 % |
| ref_m3_pio (placeholder) | cortex-m3 | smp_demo | 15604 | 1284 | 32 | 17152 | 1024 | 256 | 28 | 16920 / 114688 | 18492 / 65472 | load 81 % |
| ref_m3_pio (placeholder) | cortex-m3 | smp_demo_lto | 14124 | 1284 | 32 | 17056 | 1024 | 256 | 28 | 15440 / 114688 | 18396 / 65472 | load 79 % |
| ref_m3_pio (placeholder) | cortex-m3 | two_users | 41932 | 2204 | 32 | 3972 | 1024 | 256 | 28 | 44168 / 114688 | 5312 / 65472 | load 39 % |
| ref_m3_q (placeholder) | cortex-m3 | boot_shell | 47204 | 4292 | 96 | 7932 | 1024 | 256 | 28 | 51592 / 114688 | 9336 / 65472 | load 45 % |
| ref_m3_q (placeholder) | cortex-m3 | emmc_fs | 58336 | 2504 | 64 | 5984 | 1024 | 256 | 28 | 60904 / 114688 | 7356 / 65472 | load 53 % |
| ref_m3_q (placeholder) | cortex-m3 | i2c_target | 48500 | 2920 | 36 | 10764 | 1024 | 256 | 28 | 51456 / 114688 | 12108 / 65472 | load 45 % |
| ref_m3_q (placeholder) | cortex-m3 | modhost | 77752 | 7404 | 256 | 13600 | 512 | 128 | 0 | 85412 / 114688 | 14496 / 65472 | load 74 % |
| ref_m3_q (placeholder) | cortex-m3 | native | 43412 | 3380 | 32 | 4092 | 1024 | 256 | 28 | 46824 / 114688 | 5432 / 65472 | load 91 % |
| ref_m3_q (placeholder) | cortex-m3 | native_mod | 58740 | 5876 | 80 | 22424 | 1024 | 256 | 28 | 64696 / 114688 | 23812 / 65472 | load 56 % |
| ref_m3_q (placeholder) | cortex-m3 | port_conf | 48808 | 3196 | 48 | 5764 | 1024 | 352 | 28 | 52052 / 114688 | 7216 / 65472 | load 45 % |
| ref_m3_q (placeholder) | cortex-m3 | port_drv | 44856 | 2740 | 32 | 4540 | 1024 | 352 | 28 | 47628 / 114688 | 5976 / 65472 | load 42 % |
| ref_m3_q (placeholder) | cortex-m3 | smp_demo | 15604 | 1284 | 32 | 17152 | 1024 | 256 | 28 | 16920 / 114688 | 18492 / 65472 | load 81 % |
| ref_m3_q (placeholder) | cortex-m3 | smp_demo_lto | 14124 | 1284 | 32 | 17056 | 1024 | 256 | 28 | 15440 / 114688 | 18396 / 65472 | load 79 % |
| ref_m3_q (placeholder) | cortex-m3 | two_users | 45348 | 2384 | 32 | 4144 | 1024 | 256 | 28 | 47764 / 114688 | 5484 / 65472 | load 42 % |
| ref_m3_r2 (placeholder) | cortex-m3 | emmc_fs | 56924 | 2348 | 64 | 6388 | 2048 | 512 | 44 | 59336 / 114688 | 9056 / 65448 | load 52 % |
| ref_m3_r2 (placeholder) | cortex-m3 | i2c_target | 47088 | 2760 | 36 | 11168 | 2048 | 512 | 44 | 49884 / 114688 | 13808 / 65448 | load 43 % |
| ref_m3_r2 (placeholder) | cortex-m3 | modhost | 76388 | 7228 | 256 | 13452 | 512 | 128 | 0 | 83872 / 114688 | 14348 / 65448 | load 73 % |
| ref_m3_r2 (placeholder) | cortex-m3 | native | 42000 | 3224 | 32 | 4496 | 2048 | 512 | 44 | 45256 / 114688 | 7132 / 65448 | load 88 % |
| ref_m3_r2 (placeholder) | cortex-m3 | native_mod | 57328 | 5700 | 80 | 22824 | 2048 | 512 | 44 | 63108 / 114688 | 25508 / 65448 | load 55 % |
| ref_m3_r2 (placeholder) | cortex-m3 | port_conf | 47400 | 3036 | 48 | 8048 | 2048 | 608 | 44 | 50484 / 114688 | 10796 / 65448 | load 44 % |
| ref_m3_r2 (placeholder) | cortex-m3 | port_drv | 43432 | 2580 | 32 | 5280 | 2048 | 608 | 44 | 46044 / 114688 | 8012 / 65448 | load 40 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo | 15600 | 1284 | 32 | 17712 | 2048 | 512 | 44 | 16916 / 114688 | 20348 / 65448 | load 81 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo_lto | 14184 | 1284 | 32 | 17616 | 2048 | 512 | 44 | 15500 / 114688 | 20252 / 65448 | load 80 % |
| ref_m3_r2 (placeholder) | cortex-m3 | two_users | 43936 | 2228 | 32 | 4548 | 2048 | 512 | 44 | 46196 / 114688 | 7184 / 65448 | load 40 % |
| ref_m3_s (placeholder) | cortex-m3 | emmc_fs | 53144 | 2140 | 64 | 5688 | 1024 | 256 | 28 | 55348 / 114688 | 7060 / 32704 | load 48 % |
| ref_m3_s (placeholder) | cortex-m3 | i2c_target | 43404 | 2556 | 36 | 10468 | 1024 | 256 | 28 | 45996 / 114688 | 11812 / 32704 | load 40 % |
| ref_m3_s (placeholder) | cortex-m3 | modhost | 72476 | 6864 | 256 | 13304 | 512 | 128 | 0 | 79596 / 114688 | 14200 / 32704 | load 69 % |
| ref_m3_s (placeholder) | cortex-m3 | native | 38312 | 3016 | 32 | 3796 | 1024 | 256 | 28 | 41360 / 114688 | 5136 / 32704 | load 36 % |
| ref_m3_s (placeholder) | cortex-m3 | native_mod | 53412 | 5480 | 80 | 22124 | 1024 | 256 | 28 | 58972 / 114688 | 23512 / 32704 | ram 72 % |
| ref_m3_s (placeholder) | cortex-m3 | port_conf | 43628 | 2832 | 48 | 5468 | 1024 | 352 | 28 | 46508 / 114688 | 6920 / 32704 | load 41 % |
| ref_m3_s (placeholder) | cortex-m3 | port_drv | 38940 | 2372 | 32 | 3684 | 1024 | 352 | 28 | 41344 / 114688 | 5120 / 32704 | load 36 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo | 14884 | 1192 | 32 | 17140 | 1024 | 256 | 28 | 16108 / 114688 | 18480 / 32704 | ram 57 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo_lto | 13420 | 1188 | 32 | 17044 | 1024 | 256 | 28 | 14640 / 114688 | 18384 / 32704 | ram 56 % |
| ref_m3_s (placeholder) | cortex-m3 | two_users | 40156 | 2024 | 32 | 3848 | 1024 | 256 | 28 | 42212 / 114688 | 5188 / 32704 | load 37 % |
| ref_m4f (placeholder) | cortex-m4f | emmc_fs | 39384 | 1128 | 64 | 5488 | 1024 | 512 | 28 | 40576 / 114688 | 7116 / 65448 | load 35 % |
| ref_m4f (placeholder) | cortex-m4f | i2c_target | 28152 | 1424 | 36 | 10232 | 1024 | 512 | 28 | 29612 / 114688 | 11832 / 65448 | load 26 % |
| ref_m4f (placeholder) | cortex-m4f | modhost | 55804 | 5432 | 256 | 13088 | 512 | 256 | 0 | 61492 / 114688 | 14112 / 65448 | load 54 % |
| ref_m4f (placeholder) | cortex-m4f | native | 23056 | 1884 | 32 | 3560 | 1024 | 512 | 28 | 24972 / 114688 | 5156 / 65448 | load 79 % |
| ref_m4f (placeholder) | cortex-m4f | native_mod | 38012 | 4316 | 80 | 21888 | 1024 | 512 | 28 | 42408 / 114688 | 23532 / 65448 | load 37 % |
| ref_m4f (placeholder) | cortex-m4f | port_conf | 28484 | 1696 | 48 | 5232 | 1024 | 608 | 28 | 30228 / 114688 | 6940 / 65448 | load 26 % |
| ref_m4f (placeholder) | cortex-m4f | port_drv | 22876 | 1236 | 32 | 3412 | 1024 | 608 | 28 | 24144 / 114688 | 5104 / 65448 | load 21 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo | 15008 | 1192 | 32 | 17140 | 1024 | 512 | 28 | 16232 / 114688 | 18736 / 65448 | load 79 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo_lto | 13560 | 1188 | 32 | 17044 | 1024 | 512 | 28 | 14780 / 114688 | 18640 / 65448 | load 80 % |
| ref_m7f (placeholder) | cortex-m7f | emmc_fs | 52200 | 2148 | 64 | 5604 | 1024 | 512 | 28 | 54412 / 114688 | 7232 / 65448 | load 47 % |
| ref_m7f (placeholder) | cortex-m7f | modhost | 69076 | 6672 | 256 | 13200 | 512 | 256 | 0 | 76004 / 114688 | 14224 / 65448 | load 66 % |
| ref_m7f (placeholder) | cortex-m7f | native | 36496 | 2960 | 32 | 3692 | 1024 | 512 | 28 | 39488 / 114688 | 5288 / 65448 | load 88 % |
| ref_m7f (placeholder) | cortex-m7f | native_mod | 51712 | 5408 | 80 | 22020 | 1024 | 512 | 28 | 57200 / 114688 | 23664 / 65448 | load 50 % |
| ref_m7f (placeholder) | cortex-m7f | port_conf | 42000 | 2776 | 48 | 5364 | 1024 | 608 | 28 | 44824 / 114688 | 7072 / 65448 | load 39 % |
| ref_m7f (placeholder) | cortex-m7f | port_drv | 37296 | 2316 | 32 | 4140 | 1024 | 608 | 28 | 39644 / 114688 | 5832 / 65448 | load 35 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo | 15760 | 1284 | 32 | 17152 | 1024 | 512 | 28 | 17076 / 114688 | 18748 / 65448 | load 79 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo_lto | 14288 | 1284 | 32 | 17056 | 1024 | 512 | 28 | 15604 / 114688 | 18652 / 65448 | load 80 % |

## Loadable modules

Bytes. file: the .kwm file. ram: image, bss and stack; the loader adds its entry of 40 bytes and the header of the block, and to a program the thread object.

| board | module | file | image | bss | stack | ram | tightest limit |
|---|---|---:|---:|---:|---:|---:|---:|
| emu_m0 (placeholder) | class_gate | 88 | 40 | 0 | 512 | 552 | ram 3 % |
| emu_m0 (placeholder) | class_user | 416 | 336 | 512 | 512 | 1360 | ram 8 % |
| emu_m0 (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m0 (placeholder) | crashing | 550 | 472 | 852 | 2048 | 3372 | ram 21 % |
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
| emu_m0_s (placeholder) | crashing | 550 | 472 | 852 | 2048 | 3372 | ram 21 % |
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
| emu_m0p (placeholder) | crashing | 550 | 472 | 852 | 2048 | 3372 | ram 21 % |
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
| emu_m3 (placeholder) | crashing | 552 | 476 | 860 | 2048 | 3384 | ram 21 % |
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
| emu_m3_s (placeholder) | crashing | 552 | 476 | 860 | 2048 | 3384 | ram 21 % |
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
| ref_m3_n (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| ref_m3_n (placeholder) | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| ref_m3_n (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| ref_m3_n (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| ref_m3_n (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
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

- 346 images kern_* are not listed: programs of the tests
- 226 images doc_* are not listed: programs of the tests
