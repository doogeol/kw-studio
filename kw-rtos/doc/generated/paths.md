<!-- Generated: tests/emu/paths/test_paths.py --doc (target doc-paths). Do not edit. -->
# Cost of the most frequent calls

Measured on the simulator `scripts/kwemu`: zero wait states, nobody else active, `-Os`, arm-none-eabi-gcc (Arm GNU Toolchain 13.3.Rel1 (Build arm-13.24)) 13.3.1 20240614. No chip was used.
A path is everything from the set-up of the arguments in the caller to the instruction behind the return.

- **Cycles**, **Masked** (the longest stretch with interrupts masked, in cycles), **Bytes** (all functions on the way).
- **Jumps** through a pointer, **Locks** (outermost lock sections) and **State reads** (of the state object of the device)
  are exact numbers: the test `emu.paths` fails when one of them changes.

The rows of the device classes contain the work of the drivers (`xuart`, `xspi`, `xqspi`, `spi_nor`, `xwdt`, `xtimer`, `pl080`), but no
time of the hardware: the FIFO of the UART has room, and a byte on the wires of SPI takes less than one look at the status.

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
| byte to its reader and back | 1841 | 4288 | 2480 | 5862 |
| kw_spi_transfer 4 B | 677 | 984 | 861 | 1282 |
| kw_spi_transfer_held 4 B | 535 | 569 | 680 | 726 |
| kw_flash_read 16 B | 1506 | 1853 | 1859 | 2326 |
| kw_flash_read 256 B | 6546 | 6893 | 7995 | 8462 |
| kw_flash_read 256 B, quad | 3178 | 3525 | 3912 | 4379 |
| kw_part_read 16 B | 1540 | 1887 | 1896 | 2363 |
| kw_wdt_feed | 40 | 190 | 42 | 242 |
| kw_hwtimer_read | 21 | 21 | 21 | 21 |
| kw_dma_start 64 B | 644 | 929 | 824 | 1159 |
| kw_spin_lock+unlock, module | 30 | 152 | 34 | 203 |
| kw_sem_give, module | 39 | 183 | 48 | 241 |
| kw_mutex_lock+unlock, module | 118 | 425 | 142 | 563 |
| one-jump class call, module | 25 | 25 | 37 | 37 |
| kw_serial_write 1 B, module | 117 | 267 | 143 | 336 |
| kw_serial_write 16 B, module | 357 | 507 | 383 | 576 |
| kw_flash_read 16 B, module | 1517 | 1864 | 1875 | 2342 |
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
| byte to its reader and back | 1841 | 293 | 2436 | 3 | 10 | 2 |
| kw_spi_transfer 4 B | 677 | 31 | 1072 | 1 | 2 | 2 |
| kw_spi_transfer_held 4 B | 535 | 0 | 808 | 1 | 0 | 0 |
| kw_flash_read 16 B | 1506 | 31 | 3788 | 2 | 2 | 4 |
| kw_flash_read 256 B | 6546 | 31 | 3792 | 2 | 2 | 4 |
| kw_flash_read 256 B, quad | 3178 | 31 | 3430 | 2 | 2 | 4 |
| kw_part_read 16 B | 1540 | 31 | 3852 | 2 | 2 | 4 |
| kw_wdt_feed | 40 | 18 | 56 | 1 | 1 | 1 |
| kw_hwtimer_read | 21 | 0 | 24 | 1 | 0 | 0 |
| kw_dma_start 64 B | 644 | 236 | 936 | 3 | 2 | 1 |
| kw_spin_lock+unlock, module | 30 | 12 | 50 | 2 | 1 | 0 |
| kw_sem_give, module | 39 | 17 | 78 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 118 | 31 | 260 | 2 | 2 | 0 |
| one-jump class call, module | 25 | 0 | 38 | 2 | 0 | 0 |
| kw_serial_write 1 B, module | 117 | 54 | 176 | 2 | 1 | 1 |
| kw_serial_write 16 B, module | 357 | 294 | 176 | 2 | 1 | 1 |
| kw_flash_read 16 B, module | 1517 | 31 | 3800 | 3 | 2 | 4 |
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
| byte to its reader and back | 4288 | 857 | 3798 | 3 | 7 | 2 |
| kw_spi_transfer 4 B | 984 | 171 | 1336 | 1 | 2 | 2 |
| kw_spi_transfer_held 4 B | 569 | 18 | 828 | 1 | 0 | 0 |
| kw_flash_read 16 B | 1853 | 171 | 4074 | 2 | 2 | 4 |
| kw_flash_read 256 B | 6893 | 171 | 4078 | 2 | 2 | 4 |
| kw_flash_read 256 B, quad | 3525 | 171 | 3716 | 2 | 2 | 4 |
| kw_part_read 16 B | 1887 | 171 | 4138 | 2 | 2 | 4 |
| kw_wdt_feed | 190 | 145 | 322 | 1 | 1 | 1 |
| kw_hwtimer_read | 21 | 0 | 24 | 1 | 0 | 0 |
| kw_dma_start 64 B | 929 | 377 | 1232 | 3 | 2 | 1 |
| kw_spin_lock+unlock, module | 152 | 131 | 290 | 2 | 1 | 0 |
| kw_sem_give, module | 183 | 144 | 342 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 425 | 171 | 524 | 2 | 2 | 0 |
| one-jump class call, module | 25 | 0 | 38 | 2 | 0 | 0 |
| kw_serial_write 1 B, module | 267 | 185 | 450 | 2 | 1 | 1 |
| kw_serial_write 16 B, module | 507 | 425 | 450 | 2 | 1 | 1 |
| kw_flash_read 16 B, module | 1864 | 171 | 4086 | 3 | 2 | 4 |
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
| byte to its reader and back | 2480 | 433 | 2600 | 6 | 10 | 2 |
| kw_spi_transfer 4 B | 861 | 37 | 1106 | 1 | 2 | 2 |
| kw_spi_transfer_held 4 B | 680 | 0 | 830 | 1 | 0 | 0 |
| kw_flash_read 16 B | 1859 | 37 | 3922 | 2 | 2 | 4 |
| kw_flash_read 256 B | 7995 | 37 | 3926 | 2 | 2 | 4 |
| kw_flash_read 256 B, quad | 3912 | 37 | 3590 | 2 | 2 | 4 |
| kw_part_read 16 B | 1896 | 37 | 3982 | 2 | 2 | 4 |
| kw_wdt_feed | 42 | 18 | 56 | 1 | 1 | 1 |
| kw_hwtimer_read | 21 | 0 | 24 | 1 | 0 | 0 |
| kw_dma_start 64 B | 824 | 325 | 972 | 4 | 2 | 1 |
| kw_spin_lock+unlock, module | 34 | 14 | 50 | 2 | 1 | 0 |
| kw_sem_give, module | 48 | 20 | 78 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 142 | 37 | 264 | 2 | 2 | 0 |
| one-jump class call, module | 37 | 0 | 42 | 2 | 0 | 0 |
| kw_serial_write 1 B, module | 143 | 67 | 182 | 2 | 1 | 1 |
| kw_serial_write 16 B, module | 383 | 307 | 182 | 2 | 1 | 1 |
| kw_flash_read 16 B, module | 1875 | 37 | 3936 | 3 | 2 | 4 |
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
| byte to its reader and back | 5862 | 1238 | 4026 | 6 | 7 | 2 |
| kw_spi_transfer 4 B | 1282 | 228 | 1384 | 1 | 2 | 2 |
| kw_spi_transfer_held 4 B | 726 | 22 | 844 | 1 | 0 | 0 |
| kw_flash_read 16 B | 2326 | 228 | 4218 | 2 | 2 | 4 |
| kw_flash_read 256 B | 8462 | 228 | 4222 | 2 | 2 | 4 |
| kw_flash_read 256 B, quad | 4379 | 228 | 3886 | 2 | 2 | 4 |
| kw_part_read 16 B | 2363 | 228 | 4278 | 2 | 2 | 4 |
| kw_wdt_feed | 242 | 193 | 322 | 1 | 1 | 1 |
| kw_hwtimer_read | 21 | 0 | 24 | 1 | 0 | 0 |
| kw_dma_start 64 B | 1159 | 498 | 1234 | 4 | 2 | 1 |
| kw_spin_lock+unlock, module | 203 | 180 | 290 | 2 | 1 | 0 |
| kw_sem_give, module | 241 | 194 | 344 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 563 | 228 | 542 | 2 | 2 | 0 |
| one-jump class call, module | 37 | 0 | 42 | 2 | 0 | 0 |
| kw_serial_write 1 B, module | 336 | 247 | 456 | 2 | 1 | 1 |
| kw_serial_write 16 B, module | 576 | 487 | 456 | 2 | 1 | 1 |
| kw_flash_read 16 B, module | 2342 | 228 | 4232 | 3 | 2 | 4 |
| kw_wdt_feed, module | 258 | 193 | 336 | 2 | 1 | 1 |
| import of a module, extra | 1 | 0 | 4 | 1 | 0 | 0 |
