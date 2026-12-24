<!-- Generated: scripts/kwsize.py report --md (target doc-sizes). Do not edit. -->
# Image sizes

Bytes. load: stored image against its region. ram: data RAM against the part behind the boot share block.

| board | cpu | image | code | rodata | data | bss | stacks | noinit | shared | load | ram | tightest limit |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| emu_m0 | cortex-m0 | layout | 5560 | 12 | 4 | 752 | 1024 | 264 | 32 | 5576 / 114688 | 2076 / 65472 | load 5 % |
| emu_m0 | cortex-m0 | layout_lto | 4960 | 12 | 4 | 652 | 1024 | 264 | 32 | 4976 / 114688 | 1976 / 65472 | load 4 % |
| emu_m0 | cortex-m0 | smp_demo | 9352 | 36 | 0 | 16852 | 1024 | 256 | 28 | 9388 / 114688 | 18160 / 65472 | ram 28 % |
| emu_m0 | cortex-m0 | smp_demo_lto | 8204 | 36 | 0 | 16756 | 1024 | 256 | 28 | 8240 / 114688 | 18064 / 65472 | ram 28 % |
| emu_m0_s | cortex-m0 | layout | 3640 | 12 | 4 | 464 | 512 | 136 | 4 | 3656 / 81920 | 1120 / 49104 | load 4 % |
| emu_m0_s | cortex-m0 | layout_lto | 3116 | 12 | 4 | 376 | 512 | 136 | 4 | 3132 / 81920 | 1032 / 49104 | load 4 % |
| emu_m0_s | cortex-m0 | smp_demo | 7060 | 36 | 0 | 16528 | 512 | 128 | 0 | 7096 / 81920 | 17168 / 49104 | ram 35 % |
| emu_m0_s | cortex-m0 | smp_demo_lto | 5820 | 36 | 0 | 16436 | 512 | 128 | 0 | 5856 / 81920 | 17076 / 49104 | ram 35 % |
| emu_m0p | cortex-m0plus | layout | 5740 | 12 | 4 | 752 | 1024 | 392 | 32 | 5756 / 114688 | 2204 / 65472 | load 5 % |
| emu_m0p | cortex-m0plus | layout_lto | 5128 | 12 | 4 | 652 | 1024 | 392 | 32 | 5144 / 114688 | 2104 / 65472 | load 4 % |
| emu_m0p | cortex-m0plus | smp_demo | 9572 | 36 | 0 | 16852 | 1024 | 384 | 28 | 9608 / 114688 | 18288 / 65472 | ram 28 % |
| emu_m0p | cortex-m0plus | smp_demo_lto | 8412 | 36 | 0 | 16756 | 1024 | 384 | 28 | 8448 / 114688 | 18192 / 65472 | ram 28 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo | 9604 | 244 | 0 | 16884 | 1024 | 256 | 28 | 9848 / 114688 | 18192 / 65448 | ram 28 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo_lto | 8456 | 244 | 0 | 16792 | 1024 | 256 | 28 | 8700 / 114688 | 18100 / 65448 | ram 28 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo | 9360 | 600 | 0 | 17464 | 2048 | 512 | 44 | 9960 / 114688 | 20068 / 65448 | ram 31 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo_lto | 8220 | 600 | 0 | 17368 | 2048 | 512 | 44 | 8820 / 114688 | 19972 / 65448 | ram 31 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo | 9376 | 600 | 0 | 17464 | 2048 | 512 | 44 | 9976 / 114688 | 20068 / 65448 | ram 31 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo_lto | 8236 | 600 | 0 | 17368 | 2048 | 512 | 44 | 8836 / 114688 | 19972 / 65448 | ram 31 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo | 9356 | 520 | 0 | 16924 | 1024 | 256 | 28 | 9876 / 114688 | 18232 / 32704 | ram 56 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo_lto | 8168 | 520 | 0 | 16828 | 1024 | 256 | 28 | 8688 / 114688 | 18136 / 32704 | ram 55 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo | 9404 | 324 | 0 | 16900 | 1024 | 512 | 28 | 9728 / 114688 | 18464 / 65448 | ram 28 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo_lto | 8204 | 324 | 0 | 16804 | 1024 | 512 | 28 | 8528 / 114688 | 18368 / 65448 | ram 28 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo | 9440 | 476 | 0 | 16920 | 1024 | 512 | 28 | 9916 / 114688 | 18484 / 65448 | ram 28 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo_lto | 8220 | 476 | 0 | 16824 | 1024 | 512 | 28 | 8696 / 114688 | 18388 / 65448 | ram 28 % |

- 45 images kern_* are not listed: programs of the tests
