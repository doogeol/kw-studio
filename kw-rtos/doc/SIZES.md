<!-- Generated: scripts/kwsize.py report --md (target doc-sizes). Do not edit. -->
# Image sizes

Bytes. load: stored image against its region. ram: data RAM against the part behind the boot share block.

| board | cpu | image | code | rodata | data | bss | stacks | noinit | shared | load | ram | tightest limit |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| emu_m0 | cortex-m0 | layout | 5208 | 12 | 4 | 712 | 1024 | 264 | 32 | 5224 / 114688 | 2036 / 65472 | load 5 % |
| emu_m0 | cortex-m0 | layout_lto | 4444 | 12 | 4 | 616 | 1024 | 264 | 32 | 4460 / 114688 | 1940 / 65472 | load 4 % |
| emu_m0 | cortex-m0 | smp_demo | 8800 | 36 | 0 | 16812 | 1024 | 256 | 28 | 8836 / 114688 | 18120 / 65472 | ram 28 % |
| emu_m0 | cortex-m0 | smp_demo_lto | 7692 | 36 | 0 | 16720 | 1024 | 256 | 28 | 7728 / 114688 | 18028 / 65472 | ram 28 % |
| emu_m0_s | cortex-m0 | layout | 3316 | 12 | 4 | 428 | 512 | 136 | 4 | 3332 / 81920 | 1084 / 49104 | load 4 % |
| emu_m0_s | cortex-m0 | layout_lto | 2620 | 12 | 4 | 344 | 512 | 136 | 4 | 2636 / 81920 | 1000 / 49104 | load 3 % |
| emu_m0_s | cortex-m0 | smp_demo | 6620 | 36 | 0 | 16492 | 512 | 128 | 0 | 6656 / 81920 | 17132 / 49104 | ram 35 % |
| emu_m0_s | cortex-m0 | smp_demo_lto | 5352 | 36 | 0 | 16404 | 512 | 128 | 0 | 5388 / 81920 | 17044 / 49104 | ram 35 % |
| emu_m0p | cortex-m0plus | layout | 5388 | 12 | 4 | 712 | 1024 | 392 | 32 | 5404 / 114688 | 2164 / 65472 | load 5 % |
| emu_m0p | cortex-m0plus | layout_lto | 4608 | 12 | 4 | 616 | 1024 | 392 | 32 | 4624 / 114688 | 2068 / 65472 | load 4 % |
| emu_m0p | cortex-m0plus | smp_demo | 9020 | 36 | 0 | 16812 | 1024 | 384 | 28 | 9056 / 114688 | 18248 / 65472 | ram 28 % |
| emu_m0p | cortex-m0plus | smp_demo_lto | 7896 | 36 | 0 | 16720 | 1024 | 384 | 28 | 7932 / 114688 | 18156 / 65472 | ram 28 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo | 9096 | 472 | 0 | 16860 | 1024 | 256 | 28 | 9568 / 114688 | 18168 / 65448 | ram 28 % |
| ref_m0 (placeholder) | cortex-m0 | smp_demo_lto | 7980 | 472 | 0 | 16772 | 1024 | 256 | 28 | 8452 / 114688 | 18080 / 65448 | ram 28 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo | 8904 | 1012 | 0 | 17444 | 2048 | 512 | 44 | 9916 / 114688 | 20048 / 65448 | ram 31 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo_lto | 7756 | 1012 | 0 | 17352 | 2048 | 512 | 44 | 8768 / 114688 | 19956 / 65448 | ram 30 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo | 8920 | 1012 | 0 | 17444 | 2048 | 512 | 44 | 9932 / 114688 | 20048 / 65448 | ram 31 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo_lto | 7772 | 1012 | 0 | 17352 | 2048 | 512 | 44 | 8784 / 114688 | 19956 / 65448 | ram 30 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo | 8856 | 820 | 0 | 16900 | 1024 | 256 | 28 | 9676 / 114688 | 18208 / 32704 | ram 56 % |
| ref_m3_s (placeholder) | cortex-m3 | smp_demo_lto | 7700 | 820 | 0 | 16808 | 1024 | 256 | 28 | 8520 / 114688 | 18116 / 32704 | ram 55 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo | 8904 | 480 | 0 | 16864 | 1024 | 512 | 28 | 9384 / 114688 | 18428 / 65448 | ram 28 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo_lto | 7736 | 480 | 0 | 16772 | 1024 | 512 | 28 | 8216 / 114688 | 18336 / 65448 | ram 28 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo | 8948 | 760 | 0 | 16896 | 1024 | 512 | 28 | 9708 / 114688 | 18460 / 65448 | ram 28 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo_lto | 7756 | 760 | 0 | 16804 | 1024 | 512 | 28 | 8516 / 114688 | 18368 / 65448 | ram 28 % |

- 36 images kern_* are not listed: programs of the tests
