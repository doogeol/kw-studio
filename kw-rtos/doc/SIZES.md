<!-- Generated: scripts/kwsize.py report --md (target doc-sizes). Do not edit. -->
# Image sizes

Bytes. load: stored image against its region. ram: data RAM against the part behind the boot share block.

| board | cpu | image | code | rodata | data | bss | stacks | noinit | shared | load | ram | tightest limit |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| emu_m0 | cortex-m0 | layout | 5640 | 12 | 4 | 748 | 1024 | 264 | 32 | 5656 / 114688 | 2072 / 65472 | load 5 % |
| emu_m0 | cortex-m0 | layout_lto | 4716 | 12 | 4 | 652 | 1024 | 264 | 32 | 4732 / 114688 | 1976 / 65472 | load 4 % |
| emu_m0 | cortex-m0 | paths | 15708 | 840 | 16 | 3060 | 1024 | 8456 | 28 | 16564 / 114688 | 12584 / 65472 | ram 19 % |
| emu_m0 | cortex-m0 | smp_demo | 9312 | 36 | 0 | 16848 | 1024 | 256 | 28 | 9348 / 114688 | 18156 / 65472 | ram 28 % |
| emu_m0 | cortex-m0 | smp_demo_lto | 8072 | 36 | 0 | 16756 | 1024 | 256 | 28 | 8108 / 114688 | 18064 / 65472 | ram 28 % |
| emu_m0_s | cortex-m0 | layout | 3748 | 12 | 4 | 464 | 512 | 136 | 4 | 3764 / 81920 | 1120 / 49104 | load 5 % |
| emu_m0_s | cortex-m0 | layout_lto | 2916 | 12 | 4 | 376 | 512 | 136 | 4 | 2932 / 81920 | 1032 / 49104 | load 4 % |
| emu_m0_s | cortex-m0 | paths | 12884 | 840 | 16 | 2672 | 512 | 8328 | 0 | 13740 / 81920 | 11528 / 49104 | ram 23 % |
| emu_m0_s | cortex-m0 | smp_demo | 6984 | 36 | 0 | 16528 | 512 | 128 | 0 | 7020 / 81920 | 17168 / 49104 | ram 35 % |
| emu_m0_s | cortex-m0 | smp_demo_lto | 5724 | 36 | 0 | 16436 | 512 | 128 | 0 | 5760 / 81920 | 17076 / 49104 | ram 35 % |
| emu_m0p | cortex-m0plus | layout | 5820 | 12 | 4 | 748 | 1024 | 392 | 32 | 5836 / 114688 | 2200 / 65472 | load 5 % |
| emu_m0p | cortex-m0plus | layout_lto | 4884 | 12 | 4 | 652 | 1024 | 392 | 32 | 4900 / 114688 | 2104 / 65472 | load 4 % |
| emu_m0p | cortex-m0plus | smp_demo | 9532 | 36 | 0 | 16848 | 1024 | 384 | 28 | 9568 / 114688 | 18284 / 65472 | ram 28 % |
| emu_m0p | cortex-m0plus | smp_demo_lto | 8280 | 36 | 0 | 16756 | 1024 | 384 | 28 | 8316 / 114688 | 18192 / 65472 | ram 28 % |
| emu_m3 | cortex-m3 | layout | 5396 | 12 | 4 | 748 | 1024 | 264 | 32 | 5412 / 114688 | 2072 / 65472 | load 5 % |
| emu_m3 | cortex-m3 | layout_lto | 4512 | 12 | 4 | 652 | 1024 | 264 | 32 | 4528 / 114688 | 1976 / 65472 | load 4 % |
| emu_m3 | cortex-m3 | paths | 15616 | 840 | 16 | 3068 | 1024 | 8456 | 28 | 16472 / 114688 | 12592 / 65472 | ram 19 % |
| emu_m3 | cortex-m3 | smp_demo | 9024 | 36 | 0 | 16848 | 1024 | 256 | 28 | 9060 / 114688 | 18156 / 65472 | ram 28 % |
| emu_m3 | cortex-m3 | smp_demo_lto | 7764 | 36 | 0 | 16756 | 1024 | 256 | 28 | 7800 / 114688 | 18064 / 65472 | ram 28 % |
| emu_m3_s | cortex-m3 | layout | 3556 | 12 | 4 | 464 | 512 | 136 | 4 | 3572 / 81920 | 1120 / 49104 | load 4 % |
| emu_m3_s | cortex-m3 | layout_lto | 2752 | 12 | 4 | 376 | 512 | 136 | 4 | 2768 / 81920 | 1032 / 49104 | load 3 % |
| emu_m3_s | cortex-m3 | paths | 12780 | 840 | 16 | 2676 | 512 | 8328 | 0 | 13636 / 81920 | 11532 / 49104 | ram 23 % |
| emu_m3_s | cortex-m3 | smp_demo | 6656 | 36 | 0 | 16528 | 512 | 128 | 0 | 6692 / 81920 | 17168 / 49104 | ram 35 % |
| emu_m3_s | cortex-m3 | smp_demo_lto | 5404 | 36 | 0 | 16436 | 512 | 128 | 0 | 5440 / 81920 | 17076 / 49104 | ram 35 % |
| qemu_m3 | cortex-m3 | layout | 5752 | 132 | 4 | 516 | 512 | 136 | 4 | 5888 / 4177920 | 1172 / 4194256 | load 5 % |
| qemu_m3 | cortex-m3 | layout_lto | 4492 | 128 | 4 | 424 | 512 | 136 | 4 | 4624 / 4177920 | 1080 / 4194256 | load 4 % |
| qemu_m3 | cortex-m3 | smp_demo | 9628 | 876 | 0 | 16580 | 512 | 128 | 0 | 10504 / 4177920 | 17220 / 4194256 | ram 26 % |
| qemu_m3 | cortex-m3 | smp_demo_lto | 8380 | 872 | 0 | 16484 | 512 | 128 | 0 | 9252 / 4177920 | 17124 / 4194256 | ram 26 % |
| qemu_m4f | cortex-m4f | layout | 5848 | 132 | 4 | 516 | 512 | 264 | 4 | 5984 / 4177920 | 1300 / 4194256 | load 5 % |
| qemu_m4f | cortex-m4f | layout_lto | 4572 | 128 | 4 | 424 | 512 | 264 | 4 | 4704 / 4177920 | 1208 / 4194256 | load 4 % |
| qemu_m4f | cortex-m4f | smp_demo | 9740 | 876 | 0 | 16580 | 512 | 256 | 0 | 10616 / 4177920 | 17348 / 4194256 | ram 26 % |
| qemu_m4f | cortex-m4f | smp_demo_lto | 8500 | 872 | 0 | 16484 | 512 | 256 | 0 | 9372 / 4177920 | 17252 / 4194256 | ram 26 % |
| qemu_m7f | cortex-m7f | layout | 6000 | 132 | 4 | 516 | 512 | 264 | 4 | 6136 / 4177920 | 1300 / 4194256 | load 5 % |
| qemu_m7f | cortex-m7f | layout_lto | 4700 | 128 | 4 | 424 | 512 | 264 | 4 | 4832 / 4177920 | 1208 / 4194256 | load 4 % |
| qemu_m7f | cortex-m7f | smp_demo | 9888 | 876 | 0 | 16580 | 512 | 256 | 0 | 10764 / 4177920 | 17348 / 4194256 | ram 26 % |
| qemu_m7f | cortex-m7f | smp_demo_lto | 8616 | 872 | 0 | 16484 | 512 | 256 | 0 | 9488 / 4177920 | 17252 / 4194256 | ram 26 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo | 11096 | 468 | 0 | 16896 | 1024 | 256 | 28 | 11564 / 114688 | 18204 / 65448 | ram 28 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo_lto | 9844 | 468 | 0 | 16804 | 1024 | 256 | 28 | 10312 / 114688 | 18112 / 65448 | ram 28 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo | 13260 | 856 | 0 | 17640 | 2048 | 512 | 44 | 14116 / 114688 | 20244 / 65448 | ram 31 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo_lto | 11744 | 856 | 0 | 17544 | 2048 | 512 | 44 | 12600 / 114688 | 20148 / 65448 | ram 31 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo | 13276 | 856 | 0 | 17640 | 2048 | 512 | 44 | 14132 / 114688 | 20244 / 65448 | ram 31 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo_lto | 11760 | 856 | 0 | 17544 | 2048 | 512 | 44 | 12616 / 114688 | 20148 / 65448 | ram 31 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo | 12232 | 760 | 0 | 17004 | 1024 | 256 | 28 | 12992 / 114688 | 18312 / 32704 | ram 56 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo_lto | 10704 | 760 | 0 | 16908 | 1024 | 256 | 28 | 11464 / 114688 | 18216 / 32704 | ram 56 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo | 12324 | 564 | 0 | 16980 | 1024 | 512 | 28 | 12888 / 114688 | 18544 / 65448 | ram 28 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo_lto | 10788 | 564 | 0 | 16884 | 1024 | 512 | 28 | 11352 / 114688 | 18448 / 65448 | ram 28 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo | 11776 | 716 | 0 | 17028 | 1024 | 512 | 28 | 12492 / 114688 | 18592 / 65448 | ram 28 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo_lto | 10384 | 716 | 0 | 16932 | 1024 | 512 | 28 | 11100 / 114688 | 18496 / 65448 | ram 28 % |

- 159 images kern_* are not listed: programs of the tests
