<!-- Generated: scripts/kwsize.py report --md (target doc-sizes). Do not edit. -->
# Image sizes

Bytes. load: stored image against its region. ram: data RAM against the part behind the boot share block.

| board | cpu | image | code | rodata | data | bss | stacks | noinit | shared | load | ram | tightest limit |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| emu_m0 (placeholder) | cortex-m0 | dma250 | 8672 | 144 | 0 | 2204 | 1024 | 256 | 28 | 8816 / 114688 | 3512 / 65472 | load 8 % |
| emu_m0 (placeholder) | cortex-m0 | dma250_all | 8860 | 144 | 0 | 2600 | 1024 | 256 | 28 | 9004 / 114688 | 3908 / 65472 | load 8 % |
| emu_m0 (placeholder) | cortex-m0 | i2ct_1 | 18644 | 6900 | 4 | 13060 | 1024 | 128 | 0 | 25548 / 114688 | 14216 / 65472 | load 22 % |
| emu_m0 (placeholder) | cortex-m0 | i2ct_2 | 21664 | 6900 | 4 | 13444 | 2048 | 256 | 28 | 28568 / 114688 | 15780 / 65472 | load 25 % |
| emu_m0 (placeholder) | cortex-m0 | layout | 5640 | 12 | 4 | 748 | 1024 | 264 | 32 | 5656 / 114688 | 2072 / 65472 | load 5 % |
| emu_m0 (placeholder) | cortex-m0 | layout_lto | 4716 | 12 | 4 | 652 | 1024 | 264 | 32 | 4732 / 114688 | 1976 / 65472 | load 4 % |
| emu_m0 (placeholder) | cortex-m0 | modhost | 41044 | 4076 | 224 | 11176 | 512 | 128 | 0 | 45344 / 114688 | 12040 / 65472 | load 40 % |
| emu_m0 (placeholder) | cortex-m0 | native | 7240 | 432 | 0 | 3100 | 1024 | 256 | 28 | 7672 / 114688 | 4408 / 65472 | ram 7 % |
| emu_m0 (placeholder) | cortex-m0 | paths | 16008 | 840 | 16 | 3068 | 1024 | 8456 | 28 | 16864 / 114688 | 12592 / 65472 | ram 19 % |
| emu_m0 (placeholder) | cortex-m0 | smp_demo | 9320 | 36 | 0 | 16848 | 1024 | 256 | 28 | 9356 / 114688 | 18156 / 65472 | ram 28 % |
| emu_m0 (placeholder) | cortex-m0 | smp_demo_lto | 8072 | 36 | 0 | 16756 | 1024 | 256 | 28 | 8108 / 114688 | 18064 / 65472 | ram 28 % |
| emu_m0_s (placeholder) | cortex-m0 | dma250 | 6680 | 144 | 0 | 1888 | 512 | 128 | 0 | 6824 / 81920 | 2528 / 49104 | load 8 % |
| emu_m0_s (placeholder) | cortex-m0 | dma250_all | 6876 | 144 | 0 | 2284 | 512 | 128 | 0 | 7020 / 81920 | 2924 / 49104 | load 9 % |
| emu_m0_s (placeholder) | cortex-m0 | i2ct_1 | 18576 | 6900 | 4 | 13060 | 1024 | 128 | 0 | 25480 / 81920 | 14216 / 49104 | load 31 % |
| emu_m0_s (placeholder) | cortex-m0 | layout | 3748 | 12 | 4 | 464 | 512 | 136 | 4 | 3764 / 81920 | 1120 / 49104 | load 5 % |
| emu_m0_s (placeholder) | cortex-m0 | layout_lto | 2916 | 12 | 4 | 376 | 512 | 136 | 4 | 2932 / 81920 | 1032 / 49104 | load 4 % |
| emu_m0_s (placeholder) | cortex-m0 | modhost | 40976 | 4076 | 224 | 11176 | 512 | 128 | 0 | 45276 / 81920 | 12040 / 49104 | load 55 % |
| emu_m0_s (placeholder) | cortex-m0 | native | 5056 | 432 | 0 | 2784 | 512 | 128 | 0 | 5488 / 81920 | 3424 / 49104 | ram 7 % |
| emu_m0_s (placeholder) | cortex-m0 | paths | 13132 | 840 | 16 | 2676 | 512 | 8328 | 0 | 13988 / 81920 | 11532 / 49104 | ram 23 % |
| emu_m0_s (placeholder) | cortex-m0 | smp_demo | 6992 | 36 | 0 | 16528 | 512 | 128 | 0 | 7028 / 81920 | 17168 / 49104 | ram 35 % |
| emu_m0_s (placeholder) | cortex-m0 | smp_demo_lto | 5724 | 36 | 0 | 16436 | 512 | 128 | 0 | 5760 / 81920 | 17076 / 49104 | ram 35 % |
| emu_m0p (placeholder) | cortex-m0plus | dma250 | 8876 | 144 | 0 | 2204 | 1024 | 384 | 28 | 9020 / 114688 | 3640 / 65472 | load 8 % |
| emu_m0p (placeholder) | cortex-m0plus | dma250_all | 9064 | 144 | 0 | 2600 | 1024 | 384 | 28 | 9208 / 114688 | 4036 / 65472 | load 8 % |
| emu_m0p (placeholder) | cortex-m0plus | i2ct_1 | 18840 | 6900 | 4 | 13060 | 1024 | 192 | 0 | 25744 / 114688 | 14280 / 65472 | load 22 % |
| emu_m0p (placeholder) | cortex-m0plus | layout | 5820 | 12 | 4 | 748 | 1024 | 392 | 32 | 5836 / 114688 | 2200 / 65472 | load 5 % |
| emu_m0p (placeholder) | cortex-m0plus | layout_lto | 4884 | 12 | 4 | 652 | 1024 | 392 | 32 | 4900 / 114688 | 2104 / 65472 | load 4 % |
| emu_m0p (placeholder) | cortex-m0plus | modhost | 41236 | 4076 | 224 | 11176 | 512 | 192 | 0 | 45536 / 114688 | 12104 / 65472 | load 40 % |
| emu_m0p (placeholder) | cortex-m0plus | native | 7460 | 432 | 0 | 3100 | 1024 | 384 | 28 | 7892 / 114688 | 4536 / 65472 | ram 7 % |
| emu_m0p (placeholder) | cortex-m0plus | smp_demo | 9540 | 36 | 0 | 16848 | 1024 | 384 | 28 | 9576 / 114688 | 18284 / 65472 | ram 28 % |
| emu_m0p (placeholder) | cortex-m0plus | smp_demo_lto | 8280 | 36 | 0 | 16756 | 1024 | 384 | 28 | 8316 / 114688 | 18192 / 65472 | ram 28 % |
| emu_m3 (placeholder) | cortex-m3 | dma250 | 8312 | 144 | 0 | 2204 | 1024 | 256 | 28 | 8456 / 114688 | 3512 / 65472 | load 7 % |
| emu_m3 (placeholder) | cortex-m3 | dma250_all | 8476 | 144 | 0 | 2600 | 1024 | 256 | 28 | 8620 / 114688 | 3908 / 65472 | load 8 % |
| emu_m3 (placeholder) | cortex-m3 | i2ct_1 | 17720 | 6900 | 4 | 13060 | 1024 | 128 | 0 | 24624 / 114688 | 14216 / 65472 | ram 22 % |
| emu_m3 (placeholder) | cortex-m3 | i2ct_2 | 20732 | 6900 | 4 | 13444 | 2048 | 256 | 28 | 27636 / 114688 | 15780 / 65472 | ram 24 % |
| emu_m3 (placeholder) | cortex-m3 | layout | 5396 | 12 | 4 | 748 | 1024 | 264 | 32 | 5412 / 114688 | 2072 / 65472 | load 5 % |
| emu_m3 (placeholder) | cortex-m3 | layout_lto | 4512 | 12 | 4 | 652 | 1024 | 264 | 32 | 4528 / 114688 | 1976 / 65472 | load 4 % |
| emu_m3 (placeholder) | cortex-m3 | modhost | 38800 | 3996 | 224 | 11176 | 512 | 128 | 0 | 43020 / 114688 | 12040 / 65472 | load 38 % |
| emu_m3 (placeholder) | cortex-m3 | native | 7092 | 432 | 0 | 3100 | 1024 | 256 | 28 | 7524 / 114688 | 4408 / 65472 | ram 7 % |
| emu_m3 (placeholder) | cortex-m3 | paths | 15620 | 840 | 16 | 3068 | 1024 | 8456 | 28 | 16476 / 114688 | 12592 / 65472 | ram 19 % |
| emu_m3 (placeholder) | cortex-m3 | smp_demo | 9024 | 36 | 0 | 16848 | 1024 | 256 | 28 | 9060 / 114688 | 18156 / 65472 | ram 28 % |
| emu_m3 (placeholder) | cortex-m3 | smp_demo_lto | 7764 | 36 | 0 | 16756 | 1024 | 256 | 28 | 7800 / 114688 | 18064 / 65472 | ram 28 % |
| emu_m3_s (placeholder) | cortex-m3 | dma250 | 6304 | 144 | 0 | 1888 | 512 | 128 | 0 | 6448 / 81920 | 2528 / 49104 | load 8 % |
| emu_m3_s (placeholder) | cortex-m3 | dma250_all | 6468 | 144 | 0 | 2284 | 512 | 128 | 0 | 6612 / 81920 | 2924 / 49104 | load 8 % |
| emu_m3_s (placeholder) | cortex-m3 | i2ct_1 | 17648 | 6900 | 4 | 13060 | 1024 | 128 | 0 | 24552 / 81920 | 14216 / 49104 | load 30 % |
| emu_m3_s (placeholder) | cortex-m3 | layout | 3556 | 12 | 4 | 464 | 512 | 136 | 4 | 3572 / 81920 | 1120 / 49104 | load 4 % |
| emu_m3_s (placeholder) | cortex-m3 | layout_lto | 2752 | 12 | 4 | 376 | 512 | 136 | 4 | 2768 / 81920 | 1032 / 49104 | load 3 % |
| emu_m3_s (placeholder) | cortex-m3 | modhost | 38728 | 3996 | 224 | 11176 | 512 | 128 | 0 | 42948 / 81920 | 12040 / 49104 | load 52 % |
| emu_m3_s (placeholder) | cortex-m3 | native | 4892 | 432 | 0 | 2784 | 512 | 128 | 0 | 5324 / 81920 | 3424 / 49104 | ram 7 % |
| emu_m3_s (placeholder) | cortex-m3 | paths | 12784 | 840 | 16 | 2676 | 512 | 8328 | 0 | 13640 / 81920 | 11532 / 49104 | ram 23 % |
| emu_m3_s (placeholder) | cortex-m3 | smp_demo | 6656 | 36 | 0 | 16528 | 512 | 128 | 0 | 6692 / 81920 | 17168 / 49104 | ram 35 % |
| emu_m3_s (placeholder) | cortex-m3 | smp_demo_lto | 5404 | 36 | 0 | 16436 | 512 | 128 | 0 | 5440 / 81920 | 17076 / 49104 | ram 35 % |
| qemu_m3 | cortex-m3 | dma250 | 8080 | 240 | 0 | 1932 | 512 | 128 | 0 | 8320 / 4177920 | 2572 / 4194256 | load 7 % |
| qemu_m3 | cortex-m3 | dma250_all | 8324 | 240 | 0 | 2328 | 512 | 128 | 0 | 8564 / 4177920 | 2968 / 4194256 | load 7 % |
| qemu_m3 | cortex-m3 | layout | 5752 | 132 | 4 | 516 | 512 | 136 | 4 | 5888 / 4177920 | 1172 / 4194256 | load 5 % |
| qemu_m3 | cortex-m3 | layout_lto | 4492 | 128 | 4 | 424 | 512 | 136 | 4 | 4624 / 4177920 | 1080 / 4194256 | load 4 % |
| qemu_m3 | cortex-m3 | modhost | 41920 | 4256 | 224 | 11292 | 512 | 128 | 0 | 46400 / 4177920 | 12156 / 4194256 | load 40 % |
| qemu_m3 | cortex-m3 | native | 9724 | 1260 | 32 | 2836 | 512 | 128 | 0 | 11016 / 4177920 | 3508 / 4194256 | load 10 % |
| qemu_m3 | cortex-m3 | native_builtin | 10528 | 764 | 32 | 6492 | 1024 | 128 | 0 | 11324 / 4177920 | 7676 / 4194256 | ram 12 % |
| qemu_m3 | cortex-m3 | native_cost | 9672 | 272 | 32 | 2936 | 1024 | 128 | 0 | 9976 / 4177920 | 4120 / 4194256 | load 9 % |
| qemu_m3 | cortex-m3 | native_loader | 35548 | 1704 | 64 | 38064 | 512 | 128 | 0 | 37316 / 4177920 | 38768 / 4194256 | ram 59 % |
| qemu_m3 | cortex-m3 | native_mod | 23740 | 3656 | 80 | 21124 | 512 | 128 | 0 | 27476 / 4177920 | 21844 / 4194256 | ram 33 % |
| qemu_m3 | cortex-m3 | smp_demo | 9628 | 876 | 0 | 16580 | 512 | 128 | 0 | 10504 / 4177920 | 17220 / 4194256 | ram 26 % |
| qemu_m3 | cortex-m3 | smp_demo_lto | 8380 | 872 | 0 | 16484 | 512 | 128 | 0 | 9252 / 4177920 | 17124 / 4194256 | ram 26 % |
| qemu_m4f | cortex-m4f | dma250 | 8184 | 240 | 0 | 1932 | 512 | 256 | 0 | 8424 / 4177920 | 2700 / 4194256 | load 7 % |
| qemu_m4f | cortex-m4f | dma250_all | 8440 | 240 | 0 | 2328 | 512 | 256 | 0 | 8680 / 4177920 | 3096 / 4194256 | load 8 % |
| qemu_m4f | cortex-m4f | layout | 5848 | 132 | 4 | 516 | 512 | 264 | 4 | 5984 / 4177920 | 1300 / 4194256 | load 5 % |
| qemu_m4f | cortex-m4f | layout_lto | 4572 | 128 | 4 | 424 | 512 | 264 | 4 | 4704 / 4177920 | 1208 / 4194256 | load 4 % |
| qemu_m4f | cortex-m4f | modhost | 42064 | 4256 | 224 | 11292 | 512 | 256 | 0 | 46544 / 4177920 | 12284 / 4194256 | load 41 % |
| qemu_m4f | cortex-m4f | native | 9844 | 1260 | 32 | 2836 | 512 | 256 | 0 | 11136 / 4177920 | 3636 / 4194256 | load 10 % |
| qemu_m4f | cortex-m4f | native_builtin | 10652 | 764 | 32 | 6492 | 1024 | 256 | 0 | 11448 / 4177920 | 7804 / 4194256 | ram 12 % |
| qemu_m4f | cortex-m4f | native_cost | 9788 | 272 | 32 | 2936 | 1024 | 256 | 0 | 10092 / 4177920 | 4248 / 4194256 | load 9 % |
| qemu_m4f | cortex-m4f | native_loader | 35688 | 1704 | 64 | 38064 | 512 | 256 | 0 | 37456 / 4177920 | 38896 / 4194256 | ram 59 % |
| qemu_m4f | cortex-m4f | native_mod | 23880 | 3656 | 80 | 21124 | 512 | 256 | 0 | 27616 / 4177920 | 21972 / 4194256 | ram 34 % |
| qemu_m4f | cortex-m4f | smp_demo | 9740 | 876 | 0 | 16580 | 512 | 256 | 0 | 10616 / 4177920 | 17348 / 4194256 | ram 26 % |
| qemu_m4f | cortex-m4f | smp_demo_lto | 8500 | 872 | 0 | 16484 | 512 | 256 | 0 | 9372 / 4177920 | 17252 / 4194256 | ram 26 % |
| qemu_m7f | cortex-m7f | dma250 | 8520 | 240 | 0 | 1932 | 512 | 256 | 0 | 8760 / 4177920 | 2700 / 4194256 | load 8 % |
| qemu_m7f | cortex-m7f | dma250_all | 8772 | 240 | 0 | 2328 | 512 | 256 | 0 | 9012 / 4177920 | 3096 / 4194256 | load 8 % |
| qemu_m7f | cortex-m7f | layout | 6000 | 132 | 4 | 516 | 512 | 264 | 4 | 6136 / 4177920 | 1300 / 4194256 | load 5 % |
| qemu_m7f | cortex-m7f | layout_lto | 4700 | 128 | 4 | 424 | 512 | 264 | 4 | 4832 / 4177920 | 1208 / 4194256 | load 4 % |
| qemu_m7f | cortex-m7f | modhost | 42400 | 4288 | 224 | 11292 | 512 | 256 | 0 | 46912 / 4177920 | 12284 / 4194256 | load 41 % |
| qemu_m7f | cortex-m7f | native | 9996 | 1260 | 32 | 2836 | 512 | 256 | 0 | 11288 / 4177920 | 3636 / 4194256 | load 10 % |
| qemu_m7f | cortex-m7f | native_builtin | 10800 | 764 | 32 | 6492 | 1024 | 256 | 0 | 11596 / 4177920 | 7804 / 4194256 | ram 12 % |
| qemu_m7f | cortex-m7f | native_cost | 9936 | 272 | 32 | 2936 | 1024 | 256 | 0 | 10240 / 4177920 | 4248 / 4194256 | load 9 % |
| qemu_m7f | cortex-m7f | native_loader | 35900 | 1704 | 64 | 38064 | 512 | 256 | 0 | 37668 / 4177920 | 38896 / 4194256 | ram 59 % |
| qemu_m7f | cortex-m7f | native_mod | 24108 | 3656 | 80 | 21124 | 512 | 256 | 0 | 27844 / 4177920 | 21972 / 4194256 | ram 34 % |
| qemu_m7f | cortex-m7f | smp_demo | 9888 | 876 | 0 | 16580 | 512 | 256 | 0 | 10764 / 4177920 | 17348 / 4194256 | ram 26 % |
| qemu_m7f | cortex-m7f | smp_demo_lto | 8616 | 872 | 0 | 16484 | 512 | 256 | 0 | 9488 / 4177920 | 17252 / 4194256 | ram 26 % |
| ref_m0 (placeholder) | cortex-m0 | modhost | 56060 | 5732 | 224 | 11408 | 512 | 128 | 0 | 62016 / 114688 | 12272 / 65448 | load 54 % |
| ref_m0 (placeholder) | cortex-m0 | native | 24380 | 1984 | 32 | 3268 | 1024 | 256 | 28 | 26396 / 114688 | 4608 / 65448 | load 23 % |
| ref_m0 (placeholder) | cortex-m0 | native_mod | 39068 | 4416 | 80 | 21564 | 1024 | 256 | 28 | 43564 / 114688 | 22952 / 65448 | load 38 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo | 24380 | 1600 | 0 | 17016 | 1024 | 256 | 28 | 25980 / 114688 | 18324 / 65448 | ram 28 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo_lto | 22952 | 1600 | 0 | 16920 | 1024 | 256 | 28 | 24552 / 114688 | 18228 / 65448 | ram 28 % |
| ref_m3 (placeholder) | cortex-m3 | i2c_target | 33756 | 2116 | 4 | 8192 | 2048 | 512 | 44 | 35876 / 114688 | 10800 / 65448 | load 31 % |
| ref_m3 (placeholder) | cortex-m3 | modhost | 62052 | 6688 | 224 | 13236 | 512 | 128 | 0 | 68964 / 114688 | 14100 / 65448 | load 60 % |
| ref_m3 (placeholder) | cortex-m3 | native | 30384 | 2864 | 32 | 4272 | 2048 | 512 | 44 | 33280 / 114688 | 6908 / 65448 | load 29 % |
| ref_m3 (placeholder) | cortex-m3 | native_mod | 45264 | 5344 | 80 | 22568 | 2048 | 512 | 44 | 50688 / 114688 | 25252 / 65448 | load 44 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo | 31028 | 2484 | 0 | 18028 | 2048 | 512 | 44 | 33512 / 114688 | 20632 / 65448 | ram 32 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo_lto | 29204 | 2484 | 0 | 17936 | 2048 | 512 | 44 | 31688 / 114688 | 20540 / 65448 | ram 31 % |
| ref_m3_r2 (placeholder) | cortex-m3 | i2c_target | 33772 | 2116 | 4 | 8192 | 2048 | 512 | 44 | 35892 / 114688 | 10800 / 65448 | load 31 % |
| ref_m3_r2 (placeholder) | cortex-m3 | modhost | 62052 | 6688 | 224 | 13236 | 512 | 128 | 0 | 68964 / 114688 | 14100 / 65448 | load 60 % |
| ref_m3_r2 (placeholder) | cortex-m3 | native | 30400 | 2864 | 32 | 4272 | 2048 | 512 | 44 | 33296 / 114688 | 6908 / 65448 | load 29 % |
| ref_m3_r2 (placeholder) | cortex-m3 | native_mod | 45280 | 5344 | 80 | 22568 | 2048 | 512 | 44 | 50704 / 114688 | 25252 / 65448 | load 44 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo | 31044 | 2484 | 0 | 18028 | 2048 | 512 | 44 | 33528 / 114688 | 20632 / 65448 | ram 32 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo_lto | 29220 | 2484 | 0 | 17936 | 2048 | 512 | 44 | 31704 / 114688 | 20540 / 65448 | ram 31 % |
| ref_m3_s (placeholder) | cortex-m3 | i2c_target | 31328 | 1960 | 4 | 7536 | 1024 | 256 | 28 | 33292 / 114688 | 8848 / 32704 | load 29 % |
| ref_m3_s (placeholder) | cortex-m3 | modhost | 59316 | 6420 | 224 | 13100 | 512 | 128 | 0 | 65960 / 114688 | 13964 / 32704 | load 58 % |
| ref_m3_s (placeholder) | cortex-m3 | native | 27956 | 2708 | 32 | 3616 | 1024 | 256 | 28 | 30696 / 114688 | 4956 / 32704 | load 27 % |
| ref_m3_s (placeholder) | cortex-m3 | native_mod | 42584 | 5172 | 80 | 21912 | 1024 | 256 | 28 | 47836 / 114688 | 23300 / 32704 | ram 71 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo | 28508 | 2324 | 0 | 17364 | 1024 | 256 | 28 | 30832 / 114688 | 18672 / 32704 | ram 57 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo_lto | 26736 | 2324 | 0 | 17272 | 1024 | 256 | 28 | 29060 / 114688 | 18580 / 32704 | ram 57 % |
| ref_m4f (placeholder) | cortex-m4f | i2c_target | 21304 | 1072 | 4 | 7376 | 1024 | 512 | 28 | 22380 / 114688 | 8944 / 65448 | load 20 % |
| ref_m4f (placeholder) | cortex-m4f | modhost | 47864 | 5180 | 224 | 12940 | 512 | 256 | 0 | 53268 / 114688 | 13932 / 65448 | load 46 % |
| ref_m4f (placeholder) | cortex-m4f | native | 17884 | 1824 | 32 | 3456 | 1024 | 512 | 28 | 19740 / 114688 | 5052 / 65448 | load 17 % |
| ref_m4f (placeholder) | cortex-m4f | native_mod | 32444 | 4252 | 80 | 21752 | 1024 | 512 | 28 | 36776 / 114688 | 23396 / 65448 | ram 36 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo | 18436 | 1440 | 0 | 17204 | 1024 | 512 | 28 | 19876 / 114688 | 18768 / 65448 | ram 29 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo_lto | 16740 | 1440 | 0 | 17112 | 1024 | 512 | 28 | 18180 / 114688 | 18676 / 65448 | ram 29 % |
| ref_m7f (placeholder) | cortex-m7f | modhost | 56716 | 6156 | 224 | 13004 | 512 | 256 | 0 | 63096 / 114688 | 13996 / 65448 | load 55 % |
| ref_m7f (placeholder) | cortex-m7f | native | 26788 | 2680 | 32 | 3520 | 1024 | 512 | 28 | 29500 / 114688 | 5116 / 65448 | load 26 % |
| ref_m7f (placeholder) | cortex-m7f | native_mod | 41536 | 5128 | 80 | 21816 | 1024 | 512 | 28 | 46744 / 114688 | 23460 / 65448 | load 41 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo | 26784 | 2296 | 0 | 17268 | 1024 | 512 | 28 | 29080 / 114688 | 18832 / 65448 | ram 29 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo_lto | 25224 | 2296 | 0 | 17176 | 1024 | 512 | 28 | 27520 / 114688 | 18740 / 65448 | ram 29 % |

## Loadable modules

Bytes. file: the .kwm file. ram: image, bss and stack; the loader adds its entry of 40 bytes and the header of the block, and to a program the thread object.

| board | module | file | image | bss | stack | ram | tightest limit |
|---|---|---:|---:|---:|---:|---:|---:|
| emu_m0 (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m0 (placeholder) | hello_drv | 422 | 324 | 64 | 0 | 388 | file 3 % |
| emu_m0 (placeholder) | paths_module | 494 | 396 | 104 | 512 | 1012 | ram 6 % |
| emu_m0 (placeholder) | shellcmd_drv | 250 | 184 | 4 | 0 | 188 | file 2 % |
| emu_m0 (placeholder) | twofile_drv | 166 | 104 | 0 | 0 | 104 | file 1 % |
| emu_m0_s (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m0_s (placeholder) | hello_drv | 422 | 324 | 64 | 0 | 388 | file 3 % |
| emu_m0_s (placeholder) | paths_module | 494 | 396 | 104 | 512 | 1012 | ram 6 % |
| emu_m0_s (placeholder) | shellcmd_drv | 250 | 184 | 4 | 0 | 188 | file 2 % |
| emu_m0_s (placeholder) | twofile_drv | 166 | 104 | 0 | 0 | 104 | file 1 % |
| emu_m0p (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m0p (placeholder) | hello_drv | 422 | 324 | 64 | 0 | 388 | file 3 % |
| emu_m0p (placeholder) | shellcmd_drv | 250 | 184 | 4 | 0 | 188 | file 2 % |
| emu_m0p (placeholder) | twofile_drv | 166 | 104 | 0 | 0 | 104 | file 1 % |
| emu_m3 (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m3 (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| emu_m3 (placeholder) | paths_module | 488 | 392 | 104 | 512 | 1008 | ram 6 % |
| emu_m3 (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| emu_m3 (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| emu_m3_s (placeholder) | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| emu_m3_s (placeholder) | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| emu_m3_s (placeholder) | paths_module | 488 | 392 | 104 | 512 | 1008 | ram 6 % |
| emu_m3_s (placeholder) | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| emu_m3_s (placeholder) | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| qemu_m3 | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| qemu_m3 | heap_app_list | 276 | 224 | 0 | 768 | 992 | ram 6 % |
| qemu_m3 | heap_app_tlsf | 276 | 224 | 0 | 768 | 992 | ram 6 % |
| qemu_m3 | heap_drv_list | 444 | 376 | 4 | 0 | 380 | file 3 % |
| qemu_m3 | heap_drv_tlsf | 444 | 376 | 4 | 0 | 380 | file 3 % |
| qemu_m3 | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| qemu_m3 | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| qemu_m3 | native_hello | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| qemu_m3 | native_holder | 218 | 148 | 228 | 1536 | 1912 | ram 12 % |
| qemu_m3 | native_quitter | 178 | 120 | 488 | 512 | 1120 | ram 7 % |
| qemu_m3 | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| qemu_m3 | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| qemu_m4f | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| qemu_m4f | heap_app_list | 276 | 224 | 0 | 768 | 992 | ram 6 % |
| qemu_m4f | heap_app_tlsf | 276 | 224 | 0 | 768 | 992 | ram 6 % |
| qemu_m4f | heap_drv_list | 444 | 376 | 4 | 0 | 380 | file 3 % |
| qemu_m4f | heap_drv_tlsf | 444 | 376 | 4 | 0 | 380 | file 3 % |
| qemu_m4f | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| qemu_m4f | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| qemu_m4f | native_hello | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| qemu_m4f | native_holder | 218 | 148 | 228 | 1536 | 1912 | ram 12 % |
| qemu_m4f | native_quitter | 178 | 120 | 488 | 512 | 1120 | ram 7 % |
| qemu_m4f | shellcmd_drv | 242 | 176 | 4 | 0 | 180 | file 1 % |
| qemu_m4f | twofile_drv | 154 | 92 | 0 | 0 | 92 | file 1 % |
| qemu_m7f | counter_app | 132 | 84 | 4 | 1024 | 1112 | ram 7 % |
| qemu_m7f | heap_app_list | 276 | 224 | 0 | 768 | 992 | ram 6 % |
| qemu_m7f | heap_app_tlsf | 276 | 224 | 0 | 768 | 992 | ram 6 % |
| qemu_m7f | heap_drv_list | 444 | 376 | 4 | 0 | 380 | file 3 % |
| qemu_m7f | heap_drv_tlsf | 444 | 376 | 4 | 0 | 380 | file 3 % |
| qemu_m7f | hello_app | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| qemu_m7f | hello_drv | 408 | 312 | 64 | 0 | 376 | file 2 % |
| qemu_m7f | native_hello | 178 | 120 | 0 | 1024 | 1144 | ram 7 % |
| qemu_m7f | native_holder | 218 | 148 | 228 | 1536 | 1912 | ram 12 % |
| qemu_m7f | native_quitter | 178 | 120 | 488 | 512 | 1120 | ram 7 % |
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

- 274 images kern_* are not listed: programs of the tests
