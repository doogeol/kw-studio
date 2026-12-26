<!-- Generated: tests/emu/paths/test_paths.py --doc (target doc-paths). Do not edit. -->
# Cost of the most frequent calls

Measured on the simulator `scripts/kwemu`: zero wait states, nobody else active, `-Os`, arm-none-eabi-gcc (Arm GNU Toolchain 13.3.Rel1 (Build arm-13.24)) 13.3.1 20240614. No chip was used.
A path is everything from the set-up of the arguments in the caller to the instruction behind the return.

- **Cycles**, **Masked** (the longest stretch with interrupts masked, in cycles), **Bytes** (all functions on the way).
- **Jumps** through a pointer, **Locks** (outermost lock sections) and **State reads** (of the state object of the device)
  are exact numbers: the test `emu.paths` fails when one of them changes.

The rows of the device classes contain the work of the drivers (`xuart`, `xspi`, `xqspi`, `spi_nor`, `xwdt`, `xtimer`, `pl080`), but no
time of the hardware: the FIFO of the UART has room, and a byte on the wires of SPI takes less than one look at the status.
The rows of `kw_emmc_*` are the work of the subsystem and its guards (`subsys/emmc`, `drivers/mmc/mmc_core.c`) on a host that does nothing.
A row `frame` is one frame of a trigger (`kw/kw_trig.h`), from software that raises the line of its source to the return of the
handler; the functions of its list and of its jobs are empty.

The cycles of the Cortex-M3 are those of its manual. Where that gives a range they are nearly always its upper end, and
the refill after a taken branch is an estimate: a chip may be a little faster.

## Cycles on all boards

| Path | cortex-m3, one core | cortex-m3, 2 cores, software lock | cortex-m0, one core | cortex-m0, 2 cores, software lock |
|---|---|---|---|---|
| kw_irq_lock+unlock | 9 | 21 | 13 | 27 |
| kw_spin_lock+unlock | 9 | 148 | 13 | 201 |
| kw_thread_self | 4 | 36 | 4 | 44 |
| kw_atomic_inc | 16 | 134 | 20 | 188 |
| kw_sem_give | 37 | 181 | 47 | 240 |
| kw_sem_take | 37 | 183 | 50 | 248 |
| kw_mutex_lock+unlock | 114 | 421 | 140 | 561 |
| kw_msgq_send+recv 16 B | 289 | 568 | 319 | 697 |
| wake and back | 1190 | 3227 | 1666 | 4461 |
| one-jump class call | 21 | 21 | 21 | 21 |
| line to handler | 38 | 38 | 62 | 62 |
| kw_clkdev_enable+disable | 513 | 792 | 611 | 978 |
| kw_serial_write 1 B | 116 | 266 | 137 | 330 |
| kw_serial_write 16 B | 356 | 506 | 377 | 570 |
| kw_serial_write_atomic 16 B | 578 | 1251 | 657 | 1552 |
| byte to its reader and back | 1882 | 4327 | 2520 | 5906 |
| kw_spi_transfer 4 B | 728 | 1085 | 919 | 1398 |
| kw_spi_transfer_held 4 B | 583 | 667 | 738 | 836 |
| kw_flash_read 16 B | 1878 | 2331 | 2356 | 2957 |
| kw_flash_read 256 B | 6918 | 7371 | 8492 | 9093 |
| kw_flash_read 256 B, quad | 3580 | 4039 | 4423 | 5020 |
| kw_part_read 16 B | 1988 | 2442 | 2475 | 3080 |
| kw_emmc_read 1 block | 1508 | 2237 | 1772 | 2706 |
| kw_emmc_write 1 block | 1807 | 2542 | 2244 | 3202 |
| kw_emmc_read 64 blocks | 1940 | 2771 | 2278 | 3326 |
| kw_wdt_feed | 40 | 190 | 42 | 242 |
| kw_hwtimer_read | 21 | 21 | 21 | 21 |
| kw_dma_start 64 B | 880 | 1153 | 1160 | 1496 |
| kw_trig_post, last | 305 | 443 | 386 | 569 |
| kw_trig_post, last but one of 64 | 1808 | 1946 | 2321 | 2504 |
| kw_trig_post, last but one of 255 | 6392 | 6530 | 8242 | 8425 |
| kw_trig_cancel | 153 | 447 | 185 | 586 |
| frame, nothing due | 308 | 605 | 350 | 750 |
| frame, 3 ISR and 10 jobs | 3634 | 5580 | 4527 | 7135 |
| kw_spin_lock+unlock, module | 30 | 152 | 34 | 203 |
| kw_sem_give, module | 39 | 183 | 48 | 241 |
| kw_mutex_lock+unlock, module | 118 | 425 | 142 | 563 |
| one-jump class call, module | 25 | 25 | 37 | 37 |
| kw_serial_write 1 B, module | 117 | 267 | 143 | 336 |
| kw_serial_write 16 B, module | 357 | 507 | 383 | 576 |
| kw_flash_read 16 B, module | 1889 | 2342 | 2372 | 2973 |
| kw_wdt_feed, module | 44 | 194 | 58 | 258 |
| import of a module, extra | 2 | 2 | 1 | 1 |

## emu_m3_s: cortex-m3, one core

| Path | Cycles | Masked | Bytes | Jumps | Locks | State reads |
|---|---|---|---|---|---|---|
| kw_irq_lock+unlock | 9 | 2 | 16 | 0 | 1 | 0 |
| kw_spin_lock+unlock | 9 | 2 | 16 | 0 | 1 | 0 |
| kw_thread_self | 4 | 0 | 12 | 0 | 0 | 0 |
| kw_atomic_inc | 16 | 9 | 28 | 0 | 1 | 0 |
| kw_sem_give | 37 | 17 | 74 | 0 | 1 | 0 |
| kw_sem_take | 37 | 14 | 76 | 0 | 1 | 0 |
| kw_mutex_lock+unlock | 114 | 31 | 252 | 0 | 2 | 0 |
| kw_msgq_send+recv 16 B | 289 | 107 | 624 | 0 | 2 | 0 |
| wake and back | 1190 | 293 | 1434 | 0 | 7 | 0 |
| one-jump class call | 21 | 0 | 28 | 1 | 0 | 0 |
| line to handler | 38 | 0 | 104 | 2 | 0 | 0 |
| kw_clkdev_enable+disable | 513 | 114 | 520 | 2 | 2 | 2 |
| kw_serial_write 1 B | 116 | 54 | 172 | 1 | 1 | 1 |
| kw_serial_write 16 B | 356 | 294 | 172 | 1 | 1 | 1 |
| kw_serial_write_atomic 16 B | 578 | 294 | 568 | 1 | 4 | 1 |
| byte to its reader and back | 1882 | 293 | 2494 | 3 | 10 | 2 |
| kw_spi_transfer 4 B | 728 | 31 | 1068 | 1 | 2 | 2 |
| kw_spi_transfer_held 4 B | 583 | 0 | 798 | 1 | 0 | 0 |
| kw_flash_read 16 B | 1878 | 31 | 4736 | 2 | 2 | 4 |
| kw_flash_read 256 B | 6918 | 31 | 4740 | 2 | 2 | 4 |
| kw_flash_read 256 B, quad | 3580 | 31 | 4398 | 2 | 2 | 4 |
| kw_part_read 16 B | 1988 | 31 | 4924 | 2 | 2 | 4 |
| kw_emmc_read 1 block | 1508 | 39 | 2652 | 2 | 3 | 2 |
| kw_emmc_write 1 block | 1807 | 39 | 2884 | 3 | 3 | 2 |
| kw_emmc_read 64 blocks | 1940 | 39 | 2652 | 3 | 3 | 2 |
| kw_wdt_feed | 40 | 18 | 56 | 1 | 1 | 1 |
| kw_hwtimer_read | 21 | 0 | 24 | 1 | 0 | 0 |
| kw_dma_start 64 B | 880 | 314 | 1472 | 3 | 2 | 1 |
| kw_trig_post, last | 305 | 190 | 726 | 0 | 1 | 0 |
| kw_trig_post, last but one of 64 | 1808 | 1693 | 726 | 0 | 1 | 0 |
| kw_trig_post, last but one of 255 | 6392 | 6277 | 726 | 0 | 1 | 0 |
| kw_trig_cancel | 153 | 109 | 296 | 0 | 1 | 0 |
| frame, nothing due | 308 | 50 | 626 | 2 | 2 | 0 |
| frame, 3 ISR and 10 jobs | 3634 | 611 | 1330 | 15 | 14 | 0 |
| kw_spin_lock+unlock, module | 30 | 12 | 50 | 2 | 1 | 0 |
| kw_sem_give, module | 39 | 17 | 78 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 118 | 31 | 260 | 2 | 2 | 0 |
| one-jump class call, module | 25 | 0 | 38 | 2 | 0 | 0 |
| kw_serial_write 1 B, module | 117 | 54 | 176 | 2 | 1 | 1 |
| kw_serial_write 16 B, module | 357 | 294 | 176 | 2 | 1 | 1 |
| kw_flash_read 16 B, module | 1889 | 31 | 4748 | 3 | 2 | 4 |
| kw_wdt_feed, module | 44 | 18 | 66 | 2 | 1 | 1 |
| import of a module, extra | 2 | 0 | 4 | 1 | 0 | 0 |

## emu_m3: cortex-m3, 2 cores, software lock

| Path | Cycles | Masked | Bytes | Jumps | Locks | State reads |
|---|---|---|---|---|---|---|
| kw_irq_lock+unlock | 21 | 8 | 30 | 0 | 0 | 0 |
| kw_spin_lock+unlock | 148 | 129 | 282 | 0 | 1 | 0 |
| kw_thread_self | 36 | 18 | 30 | 0 | 0 | 0 |
| kw_atomic_inc | 134 | 94 | 264 | 0 | 0 | 0 |
| kw_sem_give | 181 | 144 | 338 | 0 | 1 | 0 |
| kw_sem_take | 183 | 141 | 346 | 0 | 1 | 0 |
| kw_mutex_lock+unlock | 421 | 171 | 516 | 0 | 2 | 0 |
| kw_msgq_send+recv 16 B | 568 | 236 | 886 | 0 | 2 | 0 |
| wake and back | 3227 | 857 | 2752 | 0 | 4 | 0 |
| one-jump class call | 21 | 0 | 28 | 1 | 0 | 0 |
| line to handler | 38 | 0 | 104 | 2 | 0 | 0 |
| kw_clkdev_enable+disable | 792 | 247 | 788 | 2 | 2 | 2 |
| kw_serial_write 1 B | 266 | 185 | 446 | 1 | 1 | 1 |
| kw_serial_write 16 B | 506 | 425 | 446 | 1 | 1 | 1 |
| kw_serial_write_atomic 16 B | 1251 | 425 | 1056 | 1 | 4 | 1 |
| byte to its reader and back | 4327 | 857 | 3858 | 3 | 7 | 2 |
| kw_spi_transfer 4 B | 1085 | 171 | 1380 | 1 | 2 | 2 |
| kw_spi_transfer_held 4 B | 667 | 18 | 846 | 1 | 0 | 0 |
| kw_flash_read 16 B | 2331 | 171 | 5094 | 2 | 2 | 4 |
| kw_flash_read 256 B | 7371 | 171 | 5098 | 2 | 2 | 4 |
| kw_flash_read 256 B, quad | 4039 | 171 | 4772 | 2 | 2 | 4 |
| kw_part_read 16 B | 2442 | 171 | 5286 | 2 | 2 | 4 |
| kw_emmc_read 1 block | 2237 | 251 | 3150 | 2 | 3 | 2 |
| kw_emmc_write 1 block | 2542 | 251 | 3394 | 3 | 3 | 2 |
| kw_emmc_read 64 blocks | 2771 | 251 | 3150 | 3 | 3 | 2 |
| kw_wdt_feed | 190 | 145 | 322 | 1 | 1 | 1 |
| kw_hwtimer_read | 21 | 0 | 24 | 1 | 0 | 0 |
| kw_dma_start 64 B | 1153 | 439 | 1750 | 3 | 2 | 1 |
| kw_trig_post, last | 443 | 318 | 986 | 0 | 1 | 0 |
| kw_trig_post, last but one of 64 | 1946 | 1821 | 986 | 0 | 1 | 0 |
| kw_trig_post, last but one of 255 | 6530 | 6405 | 986 | 0 | 1 | 0 |
| kw_trig_cancel | 447 | 387 | 716 | 0 | 1 | 0 |
| frame, nothing due | 605 | 178 | 954 | 2 | 2 | 0 |
| frame, 3 ISR and 10 jobs | 5580 | 739 | 1678 | 15 | 14 | 0 |
| kw_spin_lock+unlock, module | 152 | 131 | 290 | 2 | 1 | 0 |
| kw_sem_give, module | 183 | 144 | 342 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 425 | 171 | 524 | 2 | 2 | 0 |
| one-jump class call, module | 25 | 0 | 38 | 2 | 0 | 0 |
| kw_serial_write 1 B, module | 267 | 185 | 450 | 2 | 1 | 1 |
| kw_serial_write 16 B, module | 507 | 425 | 450 | 2 | 1 | 1 |
| kw_flash_read 16 B, module | 2342 | 171 | 5106 | 3 | 2 | 4 |
| kw_wdt_feed, module | 194 | 145 | 332 | 2 | 1 | 1 |
| import of a module, extra | 2 | 0 | 4 | 1 | 0 | 0 |

## emu_m0_s: cortex-m0, one core

| Path | Cycles | Masked | Bytes | Jumps | Locks | State reads |
|---|---|---|---|---|---|---|
| kw_irq_lock+unlock | 13 | 4 | 16 | 0 | 1 | 0 |
| kw_spin_lock+unlock | 13 | 4 | 16 | 0 | 1 | 0 |
| kw_thread_self | 4 | 0 | 12 | 0 | 0 | 0 |
| kw_atomic_inc | 20 | 11 | 28 | 0 | 1 | 0 |
| kw_sem_give | 47 | 20 | 74 | 0 | 1 | 0 |
| kw_sem_take | 50 | 18 | 80 | 0 | 1 | 0 |
| kw_mutex_lock+unlock | 140 | 37 | 256 | 0 | 2 | 0 |
| kw_msgq_send+recv 16 B | 319 | 118 | 644 | 0 | 2 | 0 |
| wake and back | 1666 | 433 | 1580 | 2 | 7 | 0 |
| one-jump class call | 21 | 0 | 28 | 1 | 0 | 0 |
| line to handler | 62 | 0 | 104 | 3 | 0 | 0 |
| kw_clkdev_enable+disable | 611 | 139 | 522 | 2 | 2 | 2 |
| kw_serial_write 1 B | 137 | 67 | 178 | 1 | 1 | 1 |
| kw_serial_write 16 B | 377 | 307 | 178 | 1 | 1 | 1 |
| kw_serial_write_atomic 16 B | 657 | 307 | 580 | 1 | 4 | 1 |
| byte to its reader and back | 2520 | 433 | 2648 | 6 | 10 | 2 |
| kw_spi_transfer 4 B | 919 | 37 | 1090 | 1 | 2 | 2 |
| kw_spi_transfer_held 4 B | 738 | 0 | 818 | 1 | 0 | 0 |
| kw_flash_read 16 B | 2356 | 37 | 4928 | 2 | 2 | 4 |
| kw_flash_read 256 B | 8492 | 37 | 4932 | 2 | 2 | 4 |
| kw_flash_read 256 B, quad | 4423 | 37 | 4614 | 2 | 2 | 4 |
| kw_part_read 16 B | 2475 | 37 | 5124 | 2 | 2 | 4 |
| kw_emmc_read 1 block | 1772 | 54 | 2624 | 2 | 3 | 2 |
| kw_emmc_write 1 block | 2244 | 54 | 3156 | 3 | 3 | 2 |
| kw_emmc_read 64 blocks | 2278 | 54 | 2624 | 3 | 3 | 2 |
| kw_wdt_feed | 42 | 18 | 56 | 1 | 1 | 1 |
| kw_hwtimer_read | 21 | 0 | 24 | 1 | 0 | 0 |
| kw_dma_start 64 B | 1160 | 428 | 1500 | 4 | 2 | 1 |
| kw_trig_post, last | 386 | 266 | 786 | 0 | 1 | 0 |
| kw_trig_post, last but one of 64 | 2321 | 2201 | 786 | 0 | 1 | 0 |
| kw_trig_post, last but one of 255 | 8242 | 8122 | 786 | 0 | 1 | 0 |
| kw_trig_cancel | 185 | 134 | 306 | 0 | 1 | 0 |
| frame, nothing due | 350 | 65 | 630 | 3 | 2 | 0 |
| frame, 3 ISR and 10 jobs | 4527 | 792 | 1366 | 16 | 14 | 0 |
| kw_spin_lock+unlock, module | 34 | 14 | 50 | 2 | 1 | 0 |
| kw_sem_give, module | 48 | 20 | 78 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 142 | 37 | 264 | 2 | 2 | 0 |
| one-jump class call, module | 37 | 0 | 42 | 2 | 0 | 0 |
| kw_serial_write 1 B, module | 143 | 67 | 182 | 2 | 1 | 1 |
| kw_serial_write 16 B, module | 383 | 307 | 182 | 2 | 1 | 1 |
| kw_flash_read 16 B, module | 2372 | 37 | 4942 | 3 | 2 | 4 |
| kw_wdt_feed, module | 58 | 18 | 70 | 2 | 1 | 1 |
| import of a module, extra | 1 | 0 | 4 | 1 | 0 | 0 |

## emu_m0: cortex-m0, 2 cores, software lock

| Path | Cycles | Masked | Bytes | Jumps | Locks | State reads |
|---|---|---|---|---|---|---|
| kw_irq_lock+unlock | 27 | 11 | 30 | 0 | 0 | 0 |
| kw_spin_lock+unlock | 201 | 179 | 282 | 0 | 1 | 0 |
| kw_thread_self | 44 | 22 | 30 | 0 | 0 | 0 |
| kw_atomic_inc | 188 | 141 | 264 | 0 | 0 | 0 |
| kw_sem_give | 240 | 194 | 340 | 0 | 1 | 0 |
| kw_sem_take | 248 | 192 | 350 | 0 | 1 | 0 |
| kw_mutex_lock+unlock | 561 | 228 | 534 | 0 | 2 | 0 |
| kw_msgq_send+recv 16 B | 697 | 296 | 904 | 0 | 2 | 0 |
| wake and back | 4461 | 1238 | 2978 | 2 | 4 | 0 |
| one-jump class call | 21 | 0 | 28 | 1 | 0 | 0 |
| line to handler | 62 | 0 | 104 | 3 | 0 | 0 |
| kw_clkdev_enable+disable | 978 | 316 | 780 | 2 | 2 | 2 |
| kw_serial_write 1 B | 330 | 247 | 452 | 1 | 1 | 1 |
| kw_serial_write 16 B | 570 | 487 | 452 | 1 | 1 | 1 |
| kw_serial_write_atomic 16 B | 1552 | 487 | 1082 | 1 | 4 | 1 |
| byte to its reader and back | 5906 | 1238 | 4078 | 6 | 7 | 2 |
| kw_spi_transfer 4 B | 1398 | 228 | 1410 | 1 | 2 | 2 |
| kw_spi_transfer_held 4 B | 836 | 22 | 854 | 1 | 0 | 0 |
| kw_flash_read 16 B | 2957 | 228 | 5300 | 2 | 2 | 4 |
| kw_flash_read 256 B | 9093 | 228 | 5304 | 2 | 2 | 4 |
| kw_flash_read 256 B, quad | 5020 | 228 | 4974 | 2 | 2 | 4 |
| kw_part_read 16 B | 3080 | 228 | 5500 | 2 | 2 | 4 |
| kw_emmc_read 1 block | 2706 | 333 | 3136 | 2 | 3 | 2 |
| kw_emmc_write 1 block | 3202 | 333 | 3680 | 3 | 3 | 2 |
| kw_emmc_read 64 blocks | 3326 | 333 | 3136 | 3 | 3 | 2 |
| kw_wdt_feed | 242 | 193 | 322 | 1 | 1 | 1 |
| kw_hwtimer_read | 21 | 0 | 24 | 1 | 0 | 0 |
| kw_dma_start 64 B | 1496 | 602 | 1762 | 4 | 2 | 1 |
| kw_trig_post, last | 569 | 438 | 1040 | 0 | 1 | 0 |
| kw_trig_post, last but one of 64 | 2504 | 2373 | 1040 | 0 | 1 | 0 |
| kw_trig_post, last but one of 255 | 8425 | 8294 | 1040 | 0 | 1 | 0 |
| kw_trig_cancel | 586 | 520 | 714 | 0 | 1 | 0 |
| frame, nothing due | 750 | 239 | 956 | 3 | 2 | 0 |
| frame, 3 ISR and 10 jobs | 7135 | 966 | 1722 | 16 | 14 | 0 |
| kw_spin_lock+unlock, module | 203 | 180 | 290 | 2 | 1 | 0 |
| kw_sem_give, module | 241 | 194 | 344 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 563 | 228 | 542 | 2 | 2 | 0 |
| one-jump class call, module | 37 | 0 | 42 | 2 | 0 | 0 |
| kw_serial_write 1 B, module | 336 | 247 | 456 | 2 | 1 | 1 |
| kw_serial_write 16 B, module | 576 | 487 | 456 | 2 | 1 | 1 |
| kw_flash_read 16 B, module | 2973 | 228 | 5314 | 3 | 2 | 4 |
| kw_wdt_feed, module | 258 | 193 | 336 | 2 | 1 | 1 |
| import of a module, extra | 1 | 0 | 4 | 1 | 0 | 0 |
