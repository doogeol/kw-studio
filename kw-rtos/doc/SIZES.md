<!-- Generated: scripts/kwsize.py report --md (target doc-sizes). Do not edit. -->
# Image sizes

Bytes. load: stored image against its region. ram: data RAM against the part behind the boot share block.

| board | cpu | image | code | rodata | data | bss | stacks | noinit | shared | load | ram | tightest limit |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| emu_m0 | cortex-m0 | layout | 5492 | 12 | 4 | 748 | 1024 | 264 | 32 | 5508 / 114688 | 2072 / 65472 | load 5 % |
| emu_m0 | cortex-m0 | layout_lto | 4652 | 12 | 4 | 648 | 1024 | 264 | 32 | 4668 / 114688 | 1972 / 65472 | load 4 % |
| emu_m0 | cortex-m0 | smp_demo | 9212 | 36 | 0 | 16848 | 1024 | 256 | 28 | 9248 / 114688 | 18156 / 65472 | ram 28 % |
| emu_m0 | cortex-m0 | smp_demo_lto | 7992 | 36 | 0 | 16752 | 1024 | 256 | 28 | 8028 / 114688 | 18060 / 65472 | ram 28 % |
| emu_m0_s | cortex-m0 | layout | 3596 | 12 | 4 | 464 | 512 | 136 | 4 | 3612 / 81920 | 1120 / 49104 | load 4 % |
| emu_m0_s | cortex-m0 | layout_lto | 2832 | 12 | 4 | 376 | 512 | 136 | 4 | 2848 / 81920 | 1032 / 49104 | load 3 % |
| emu_m0_s | cortex-m0 | smp_demo | 6952 | 36 | 0 | 16528 | 512 | 128 | 0 | 6988 / 81920 | 17168 / 49104 | ram 35 % |
| emu_m0_s | cortex-m0 | smp_demo_lto | 5632 | 36 | 0 | 16436 | 512 | 128 | 0 | 5668 / 81920 | 17076 / 49104 | ram 35 % |
| emu_m0p | cortex-m0plus | layout | 5672 | 12 | 4 | 748 | 1024 | 392 | 32 | 5688 / 114688 | 2200 / 65472 | load 5 % |
| emu_m0p | cortex-m0plus | layout_lto | 4816 | 12 | 4 | 648 | 1024 | 392 | 32 | 4832 / 114688 | 2100 / 65472 | load 4 % |
| emu_m0p | cortex-m0plus | smp_demo | 9432 | 36 | 0 | 16848 | 1024 | 384 | 28 | 9468 / 114688 | 18284 / 65472 | ram 28 % |
| emu_m0p | cortex-m0plus | smp_demo_lto | 8196 | 36 | 0 | 16752 | 1024 | 384 | 28 | 8232 / 114688 | 18188 / 65472 | ram 28 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo | 10988 | 468 | 0 | 16896 | 1024 | 256 | 28 | 11456 / 114688 | 18204 / 65448 | ram 28 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo_lto | 9764 | 468 | 0 | 16804 | 1024 | 256 | 28 | 10232 / 114688 | 18112 / 65448 | ram 28 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo | 10500 | 832 | 0 | 17572 | 2048 | 512 | 44 | 11332 / 114688 | 20176 / 65448 | ram 31 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo_lto | 9280 | 832 | 0 | 17476 | 2048 | 512 | 44 | 10112 / 114688 | 20080 / 65448 | ram 31 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo | 10516 | 832 | 0 | 17572 | 2048 | 512 | 44 | 11348 / 114688 | 20176 / 65448 | ram 31 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo_lto | 9296 | 832 | 0 | 17476 | 2048 | 512 | 44 | 10128 / 114688 | 20080 / 65448 | ram 31 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo | 10480 | 744 | 0 | 16936 | 1024 | 256 | 28 | 11224 / 114688 | 18244 / 32704 | ram 56 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo_lto | 9212 | 744 | 0 | 16840 | 1024 | 256 | 28 | 9956 / 114688 | 18148 / 32704 | ram 55 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo | 10532 | 548 | 0 | 16912 | 1024 | 512 | 28 | 11080 / 114688 | 18476 / 65448 | ram 28 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo_lto | 9252 | 548 | 0 | 16816 | 1024 | 512 | 28 | 9800 / 114688 | 18380 / 65448 | ram 28 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo | 10584 | 708 | 0 | 17028 | 1024 | 512 | 28 | 11292 / 114688 | 18592 / 65448 | ram 28 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo_lto | 9280 | 708 | 0 | 16932 | 1024 | 512 | 28 | 9988 / 114688 | 18496 / 65448 | ram 28 % |

- 45 images kern_* are not listed: programs of the tests
