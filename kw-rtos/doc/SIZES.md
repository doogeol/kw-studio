<!-- Generated: scripts/kwsize.py report --md (target doc-sizes). Do not edit. -->
# Image sizes

Bytes. load: stored image against its region. ram: data RAM against the part behind the boot share block.

| board | cpu | image | kind | code | rodata | data | bss | stacks | noinit | shared | load | ram | tightest limit |
|---|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| emu_m0 | cortex-m0 | layout_bl0 | bl0 | 688 | 12 | 4 | 64 | 2048 | 8 | 4 | 704 / 16384 | 2128 / 65472 | ram 52 % |
| emu_m0 | cortex-m0 | start_bl0 | bl0 | 612 | 12 | 4 | 64 | 2048 | 8 | 4 | 628 / 16384 | 2128 / 65472 | ram 52 % |
| emu_m0 | cortex-m0 | layout_bl1 | bl1 | 688 | 12 | 4 | 64 | 2048 | 8 | 4 | 704 / 16384 | 2128 / 65472 | ram 26 % |
| emu_m0 | cortex-m0 | start_bl1 | bl1 | 612 | 12 | 4 | 64 | 2048 | 8 | 4 | 628 / 16384 | 2128 / 65472 | ram 26 % |
| emu_m0 | cortex-m0 | layout_firmware | firmware | 676 | 12 | 4 | 64 | 1024 | 8 | 4 | 692 / 114688 | 1104 / 65472 | ram 2 % |
| emu_m0 | cortex-m0 | start_firmware | firmware | 652 | 12 | 4 | 64 | 1024 | 8 | 4 | 668 / 114688 | 1104 / 65472 | ram 2 % |
| emu_m0_s | cortex-m0 | layout_bl0 | bl0 | 688 | 12 | 4 | 64 | 2048 | 8 | 4 | 704 / 16384 | 2128 / 49104 | ram 52 % |
| emu_m0_s | cortex-m0 | start_bl0 | bl0 | 612 | 12 | 4 | 64 | 2048 | 8 | 4 | 628 / 16384 | 2128 / 49104 | ram 52 % |
| emu_m0_s | cortex-m0 | layout_bl1 | bl1 | 688 | 12 | 4 | 64 | 2048 | 8 | 4 | 704 / 16384 | 2128 / 49104 | ram 26 % |
| emu_m0_s | cortex-m0 | start_bl1 | bl1 | 612 | 12 | 4 | 64 | 2048 | 8 | 4 | 628 / 16384 | 2128 / 49104 | ram 26 % |
| emu_m0_s | cortex-m0 | layout_firmware | firmware | 676 | 12 | 4 | 64 | 512 | 8 | 4 | 692 / 81920 | 592 / 49104 | ram 1 % |
| emu_m0_s | cortex-m0 | start_firmware | firmware | 644 | 12 | 4 | 64 | 512 | 8 | 4 | 660 / 81920 | 592 / 49104 | ram 1 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo | firmware | 7864 | 36 | 0 | 17832 | 2048 | 0 | 0 | 7900 / 114688 | 19880 / 65448 | ram 30 % |
| ref_m3 (placeholder) | cortex-m3 | smp_demo_lto | firmware | 6540 | 36 | 0 | 17760 | 2048 | 0 | 0 | 6576 / 114688 | 19808 / 65448 | ram 30 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo | firmware | 7872 | 36 | 0 | 17832 | 2048 | 0 | 0 | 7908 / 114688 | 19880 / 65448 | ram 30 % |
| ref_m3_r2 (placeholder) | cortex-m3 | smp_demo_lto | firmware | 6548 | 36 | 0 | 17760 | 2048 | 0 | 0 | 6584 / 114688 | 19808 / 65448 | ram 30 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo | firmware | 7868 | 36 | 0 | 17304 | 1024 | 0 | 0 | 7904 / 114688 | 18328 / 65472 | ram 28 % |
| ref_m4f (placeholder) | cortex-m4f | smp_demo_lto | firmware | 6548 | 36 | 0 | 17232 | 1024 | 0 | 0 | 6584 / 114688 | 18256 / 65472 | ram 28 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo | firmware | 7864 | 36 | 0 | 17304 | 1024 | 0 | 0 | 7900 / 114688 | 18328 / 65472 | ram 28 % |
| ref_m7f (placeholder) | cortex-m7f | smp_demo_lto | firmware | 6544 | 36 | 0 | 17232 | 1024 | 0 | 0 | 6580 / 114688 | 18256 / 65472 | ram 28 % |

- ref_rv32: FRONT END ONLY 60 sources parsed; no RISC-V GCC
