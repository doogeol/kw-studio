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
For `kw_flash_read 16 B` the unqualified row uses a fixed device pointer. `fixed` uses a compile-time handle.
`pointer` and `handle` reuse the device selected by name before the measurement. Lookup, get and put are excluded.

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
| wake and back | 1188 | 2793 | 1648 | 3829 |
| one-jump class call | 21 | 21 | 21 | 21 |
| line to handler | 38 | 38 | 62 | 62 |
| kw_clkdev_enable+disable | 502 | 781 | 597 | 964 |
| kw_serial_write 1 B | 120 | 270 | 137 | 327 |
| kw_serial_write 16 B | 360 | 510 | 377 | 567 |
| kw_serial_write_atomic 16 B | 582 | 1255 | 657 | 1549 |
| byte to its reader and back | 1889 | 3898 | 2507 | 5278 |
| kw_spi_transfer 4 B | 728 | 1085 | 892 | 1375 |
| kw_spi_transfer_held 4 B | 582 | 666 | 711 | 813 |
| kw_flash_read 16 B | 1890 | 2343 | 2363 | 2951 |
| kw_flash_read 16 B, fixed | 1890 | 2343 | 2363 | 2951 |
| kw_flash_read 16 B, pointer | 1898 | 2351 | 2371 | 2959 |
| kw_flash_read 16 B, handle | 1898 | 2351 | 2374 | 2962 |
| kw_flash_read 256 B | 6930 | 7383 | 8499 | 9087 |
| kw_flash_read 256 B, quad | 3596 | 4055 | 4451 | 5048 |
| kw_part_read 16 B | 2009 | 2463 | 2492 | 3084 |
| kw_emmc_read 1 block | 1513 | 2242 | 1787 | 2721 |
| kw_emmc_write 1 block | 1807 | 2542 | 2255 | 3213 |
| kw_emmc_read 64 blocks | 1943 | 2774 | 2293 | 3341 |
| kw_wdt_feed | 40 | 190 | 42 | 242 |
| kw_hwtimer_read | 21 | 21 | 21 | 21 |
| kw_dma_start 64 B | 875 | 1153 | 1162 | 1499 |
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
| kw_serial_write 1 B, module | 121 | 271 | 143 | 333 |
| kw_serial_write 16 B, module | 361 | 511 | 383 | 573 |
| kw_flash_read 16 B, module | 1907 | 2360 | 2385 | 2973 |
| kw_wdt_feed, module | 48 | 198 | 62 | 262 |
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
| wake and back | 1188 | 293 | 1430 | 0 | 7 | 0 |
| one-jump class call | 21 | 0 | 28 | 1 | 0 | 0 |
| line to handler | 38 | 0 | 104 | 2 | 0 | 0 |
| kw_clkdev_enable+disable | 502 | 114 | 528 | 2 | 2 | 2 |
| kw_serial_write 1 B | 120 | 54 | 180 | 1 | 1 | 1 |
| kw_serial_write 16 B | 360 | 294 | 180 | 1 | 1 | 1 |
| kw_serial_write_atomic 16 B | 582 | 294 | 576 | 1 | 4 | 1 |
| byte to its reader and back | 1889 | 293 | 2500 | 3 | 10 | 2 |
| kw_spi_transfer 4 B | 728 | 31 | 1078 | 1 | 2 | 2 |
| kw_spi_transfer_held 4 B | 582 | 0 | 808 | 1 | 0 | 0 |
| kw_flash_read 16 B | 1890 | 31 | 4790 | 2 | 2 | 4 |
| kw_flash_read 16 B, fixed | 1890 | 31 | 4790 | 2 | 2 | 4 |
| kw_flash_read 16 B, pointer | 1898 | 31 | 4814 | 2 | 2 | 4 |
| kw_flash_read 16 B, handle | 1898 | 31 | 4814 | 2 | 2 | 4 |
| kw_flash_read 256 B | 6930 | 31 | 4794 | 2 | 2 | 4 |
| kw_flash_read 256 B, quad | 3596 | 31 | 4452 | 2 | 2 | 4 |
| kw_part_read 16 B | 2009 | 31 | 5016 | 2 | 2 | 4 |
| kw_emmc_read 1 block | 1513 | 39 | 2686 | 2 | 3 | 2 |
| kw_emmc_write 1 block | 1807 | 39 | 2920 | 3 | 3 | 2 |
| kw_emmc_read 64 blocks | 1943 | 39 | 2686 | 3 | 3 | 2 |
| kw_wdt_feed | 40 | 18 | 56 | 1 | 1 | 1 |
| kw_hwtimer_read | 21 | 0 | 24 | 1 | 0 | 0 |
| kw_dma_start 64 B | 875 | 281 | 1436 | 3 | 2 | 1 |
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
| kw_serial_write 1 B, module | 121 | 54 | 184 | 2 | 1 | 1 |
| kw_serial_write 16 B, module | 361 | 294 | 184 | 2 | 1 | 1 |
| kw_flash_read 16 B, module | 1907 | 31 | 4830 | 3 | 2 | 4 |
| kw_wdt_feed, module | 48 | 18 | 84 | 2 | 1 | 1 |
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
| wake and back | 2793 | 536 | 2136 | 0 | 4 | 0 |
| one-jump class call | 21 | 0 | 28 | 1 | 0 | 0 |
| line to handler | 38 | 0 | 104 | 2 | 0 | 0 |
| kw_clkdev_enable+disable | 781 | 247 | 796 | 2 | 2 | 2 |
| kw_serial_write 1 B | 270 | 185 | 454 | 1 | 1 | 1 |
| kw_serial_write 16 B | 510 | 425 | 454 | 1 | 1 | 1 |
| kw_serial_write_atomic 16 B | 1255 | 425 | 1064 | 1 | 4 | 1 |
| byte to its reader and back | 3898 | 530 | 3250 | 3 | 7 | 2 |
| kw_spi_transfer 4 B | 1085 | 171 | 1390 | 1 | 2 | 2 |
| kw_spi_transfer_held 4 B | 666 | 18 | 856 | 1 | 0 | 0 |
| kw_flash_read 16 B | 2343 | 171 | 5148 | 2 | 2 | 4 |
| kw_flash_read 16 B, fixed | 2343 | 171 | 5148 | 2 | 2 | 4 |
| kw_flash_read 16 B, pointer | 2351 | 171 | 5172 | 2 | 2 | 4 |
| kw_flash_read 16 B, handle | 2351 | 171 | 5172 | 2 | 2 | 4 |
| kw_flash_read 256 B | 7383 | 171 | 5152 | 2 | 2 | 4 |
| kw_flash_read 256 B, quad | 4055 | 171 | 4826 | 2 | 2 | 4 |
| kw_part_read 16 B | 2463 | 171 | 5378 | 2 | 2 | 4 |
| kw_emmc_read 1 block | 2242 | 251 | 3184 | 2 | 3 | 2 |
| kw_emmc_write 1 block | 2542 | 251 | 3430 | 3 | 3 | 2 |
| kw_emmc_read 64 blocks | 2774 | 251 | 3184 | 3 | 3 | 2 |
| kw_wdt_feed | 190 | 145 | 322 | 1 | 1 | 1 |
| kw_hwtimer_read | 21 | 0 | 24 | 1 | 0 | 0 |
| kw_dma_start 64 B | 1153 | 403 | 1714 | 3 | 2 | 1 |
| kw_trig_post, last | 443 | 318 | 748 | 0 | 1 | 0 |
| kw_trig_post, last but one of 64 | 1946 | 1821 | 748 | 0 | 1 | 0 |
| kw_trig_post, last but one of 255 | 6530 | 6405 | 748 | 0 | 1 | 0 |
| kw_trig_cancel | 447 | 387 | 716 | 0 | 1 | 0 |
| frame, nothing due | 605 | 178 | 954 | 2 | 2 | 0 |
| frame, 3 ISR and 10 jobs | 5580 | 739 | 1440 | 15 | 14 | 0 |
| kw_spin_lock+unlock, module | 152 | 131 | 290 | 2 | 1 | 0 |
| kw_sem_give, module | 183 | 144 | 342 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 425 | 171 | 524 | 2 | 2 | 0 |
| one-jump class call, module | 25 | 0 | 38 | 2 | 0 | 0 |
| kw_serial_write 1 B, module | 271 | 185 | 458 | 2 | 1 | 1 |
| kw_serial_write 16 B, module | 511 | 425 | 458 | 2 | 1 | 1 |
| kw_flash_read 16 B, module | 2360 | 171 | 5188 | 3 | 2 | 4 |
| kw_wdt_feed, module | 198 | 145 | 350 | 2 | 1 | 1 |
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
| wake and back | 1648 | 416 | 1576 | 2 | 7 | 0 |
| one-jump class call | 21 | 0 | 28 | 1 | 0 | 0 |
| line to handler | 62 | 0 | 104 | 3 | 0 | 0 |
| kw_clkdev_enable+disable | 597 | 139 | 536 | 2 | 2 | 2 |
| kw_serial_write 1 B | 137 | 69 | 186 | 1 | 1 | 1 |
| kw_serial_write 16 B | 377 | 309 | 186 | 1 | 1 | 1 |
| kw_serial_write_atomic 16 B | 657 | 309 | 588 | 1 | 4 | 1 |
| byte to its reader and back | 2507 | 416 | 2648 | 6 | 10 | 2 |
| kw_spi_transfer 4 B | 892 | 37 | 1074 | 1 | 2 | 2 |
| kw_spi_transfer_held 4 B | 711 | 0 | 802 | 1 | 0 | 0 |
| kw_flash_read 16 B | 2363 | 37 | 4978 | 2 | 2 | 4 |
| kw_flash_read 16 B, fixed | 2363 | 37 | 4978 | 2 | 2 | 4 |
| kw_flash_read 16 B, pointer | 2371 | 37 | 5002 | 2 | 2 | 4 |
| kw_flash_read 16 B, handle | 2374 | 37 | 5002 | 2 | 2 | 4 |
| kw_flash_read 256 B | 8499 | 37 | 4982 | 2 | 2 | 4 |
| kw_flash_read 256 B, quad | 4451 | 37 | 4666 | 2 | 2 | 4 |
| kw_part_read 16 B | 2492 | 37 | 5204 | 2 | 2 | 4 |
| kw_emmc_read 1 block | 1787 | 54 | 2678 | 2 | 3 | 2 |
| kw_emmc_write 1 block | 2255 | 54 | 3210 | 3 | 3 | 2 |
| kw_emmc_read 64 blocks | 2293 | 54 | 2678 | 3 | 3 | 2 |
| kw_wdt_feed | 42 | 18 | 56 | 1 | 1 | 1 |
| kw_hwtimer_read | 21 | 0 | 24 | 1 | 0 | 0 |
| kw_dma_start 64 B | 1162 | 409 | 1482 | 4 | 2 | 1 |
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
| kw_serial_write 1 B, module | 143 | 69 | 190 | 2 | 1 | 1 |
| kw_serial_write 16 B, module | 383 | 309 | 190 | 2 | 1 | 1 |
| kw_flash_read 16 B, module | 2385 | 37 | 5018 | 3 | 2 | 4 |
| kw_wdt_feed, module | 62 | 18 | 88 | 2 | 1 | 1 |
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
| wake and back | 3829 | 752 | 2302 | 2 | 4 | 0 |
| one-jump class call | 21 | 0 | 28 | 1 | 0 | 0 |
| line to handler | 62 | 0 | 104 | 3 | 0 | 0 |
| kw_clkdev_enable+disable | 964 | 316 | 796 | 2 | 2 | 2 |
| kw_serial_write 1 B | 327 | 246 | 452 | 1 | 1 | 1 |
| kw_serial_write 16 B | 567 | 486 | 452 | 1 | 1 | 1 |
| kw_serial_write_atomic 16 B | 1549 | 486 | 1086 | 1 | 4 | 1 |
| byte to its reader and back | 5278 | 752 | 3406 | 6 | 7 | 2 |
| kw_spi_transfer 4 B | 1375 | 228 | 1394 | 1 | 2 | 2 |
| kw_spi_transfer_held 4 B | 813 | 22 | 838 | 1 | 0 | 0 |
| kw_flash_read 16 B | 2951 | 228 | 5338 | 2 | 2 | 4 |
| kw_flash_read 16 B, fixed | 2951 | 228 | 5338 | 2 | 2 | 4 |
| kw_flash_read 16 B, pointer | 2959 | 228 | 5362 | 2 | 2 | 4 |
| kw_flash_read 16 B, handle | 2962 | 228 | 5362 | 2 | 2 | 4 |
| kw_flash_read 256 B | 9087 | 228 | 5342 | 2 | 2 | 4 |
| kw_flash_read 256 B, quad | 5048 | 228 | 5026 | 2 | 2 | 4 |
| kw_part_read 16 B | 3084 | 228 | 5568 | 2 | 2 | 4 |
| kw_emmc_read 1 block | 2721 | 333 | 3194 | 2 | 3 | 2 |
| kw_emmc_write 1 block | 3213 | 333 | 3738 | 3 | 3 | 2 |
| kw_emmc_read 64 blocks | 3341 | 333 | 3194 | 3 | 3 | 2 |
| kw_wdt_feed | 242 | 193 | 322 | 1 | 1 | 1 |
| kw_hwtimer_read | 21 | 0 | 24 | 1 | 0 | 0 |
| kw_dma_start 64 B | 1499 | 582 | 1736 | 4 | 2 | 1 |
| kw_trig_post, last | 569 | 438 | 766 | 0 | 1 | 0 |
| kw_trig_post, last but one of 64 | 2504 | 2373 | 766 | 0 | 1 | 0 |
| kw_trig_post, last but one of 255 | 8425 | 8294 | 766 | 0 | 1 | 0 |
| kw_trig_cancel | 586 | 520 | 714 | 0 | 1 | 0 |
| frame, nothing due | 750 | 239 | 956 | 3 | 2 | 0 |
| frame, 3 ISR and 10 jobs | 7135 | 966 | 1448 | 16 | 14 | 0 |
| kw_spin_lock+unlock, module | 203 | 180 | 290 | 2 | 1 | 0 |
| kw_sem_give, module | 241 | 194 | 344 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 563 | 228 | 542 | 2 | 2 | 0 |
| one-jump class call, module | 37 | 0 | 42 | 2 | 0 | 0 |
| kw_serial_write 1 B, module | 333 | 246 | 456 | 2 | 1 | 1 |
| kw_serial_write 16 B, module | 573 | 486 | 456 | 2 | 1 | 1 |
| kw_flash_read 16 B, module | 2973 | 228 | 5378 | 3 | 2 | 4 |
| kw_wdt_feed, module | 262 | 193 | 354 | 2 | 1 | 1 |
| import of a module, extra | 1 | 0 | 4 | 1 | 0 | 0 |
