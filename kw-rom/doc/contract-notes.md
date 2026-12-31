# The boot contract in this project

Which code implements which clause of the boot contract, version 1.0. The ROM is written from the text of the contract
alone. After a tape-out neither the clause nor the code can change for the chips that carry the ROM.

The table describes standard KIMG boot. A board that opts into a [product policy](custom-boot.ko.md)
owns its separate storage format and search order. The provided recovery stream still uses KIMG. A [board entry](board-main.ko.md) chooses whether to invoke it and when to prepare the shared block.

## Clause by clause

| Contract | What the ROM does | Where |
|---|---|---|
| 1 CRC-32 | `kw_crc32()` | `lib/utils/kw_crc.c` |
| 1 chip table | this project's copy of the numbers | `soc/*/soc.dtsi`, `boards/*/board.dts` |
| 2.1 slot | header block = block 0, state block = block 1, payload from block 8 | `examine()`, `load()` in `subsys/boot/rom_image.c` |
| 2.2 header | `struct kw_img_hdr` | `include/kw/boot_share.h` |
| 2.3 checks 0x10 to 0x1B | in the order of the table, the state block after 0x1B, no reject if it cannot be read (see below); no field is used before the header CRC matched. 0x10 also for a NOR that shows the header twice (see below) | `examine()`, `hdr_check()`, `medium_repeats()` |
| 2.3 checks 0x20 to 0x22 | after loading | `load()` |
| 2.3 codes 0x00, 0x01, 0x02 | not examined, started, passed but not loaded | `rom_boot_pair()`, `start()` |
| 2.4 signature block | the call of a hook, if the chip names `rom_sig_check`; without one the block is loaded and ignored | `load()`, `start()` |
| 2.5 state record | reads word 0 (confirm) only | `examine()` |
| 2.3 check 0x18 | twice: in `hdr_check()`, and by itself in `load()` just before RAM is written | `subsys/boot/rom_image.c` |
| 3 slot sizes | no read leaves its slot, and no address outside of the slots is sent: guards R2 and R3 of `README.md` | `medium_read()`; `kw_mmc_read()`, `kw_flash_read()` |
| 3 places | `slot_blk[]`; boot areas: slots 1 and 3 in area 1, 2 and 4 in area 2 | `medium_read()` in `subsys/storage/rom_medium.c` |
| 3.1 eMMC | identification (twice for a byte-addressed device, with a test of its addresses between, see below), area switch, single block read, one recovery for every error, CMD0 at the end, also of an identification that gave up | `subsys/emmc/mmc_core.c`; hosts `drivers/mmc/dw_mshc.c`, `drivers/mmc/dwcmshc.c` |
| 3.2 SPI NOR | wake, reset, status, read | `drivers/flash/spi_nor.c` |
| 3.3 stream | `?` for each block, `E` and code, `K`, which has left the line before the jump | `subsys/stream/stream.c`, `rom_main()`, `medium_close()` |
| 4.1 classes and order | rank 3 requested, 2 confirmed, 1 unconfirmed; two passes per medium | `default_order()` in `rom_main.c`, `rom_boot_pair()` in `rom_image.c` |
| 4.2 who writes | the ROM never does | `scripts/check_insn.py` |
| 4.6 anti-rollback | only if the chip names `rom_floor` | `hdr_check()` |
| 5 relay word 0 at reset | core 0 only | `rom_reset` in `arch/arm/kw_arm_start.S` |
| 5.2 information block | all fields, then the CRC just before the jump | `rom_main()`, `scan()`, `start()` |
| 5.3 request | read once; bits 7:0 cleared before a medium is touched; 10 rounds for recovery | `request_take()`, `rom_main()` |
| 5.3 seconds | the watchdog is started for a requested, unconfirmed image | `start()`, class `watchdog`, `kw_wdt_arm()` |
| 5.4 parked cores | registers only; writes `ack`, nothing else | `rom_park` in `arch/arm/kw_arm_start.S` |
| 5.5 relay | all vectors but reset; a 0 there is a reset request | `rom_relay`, `rom_fault()` |
| 6 memory | shared block, last 4096 bytes of data RAM, the place of the image | `arch/arm/rom.ld.in`; test S1 |
| 7 state at the jump | r0, r1, MSP; interrupts still masked from the first instruction on | `rom_jump`; test S1 |
| 8, 9 versions, numbers | `KW_DT_CHIP_ID`, `KW_DT_ROM_VERSION`, `KW_DT_CPU_ACCEPT` | `soc/*/soc.dtsi` |

## Where the contract leaves the choice to the ROM

- **Recovery over a payload.** The payload of a refused image stays in RAM. Nothing of it was executed.
- **Reject codes** describe one storage medium only: `scan()` sets all four to 0x00 (not examined) when it has opened a medium.
  After a start from storage that is the medium named in the block, and a slot the ROM did not need to look at stays 0x00. After a
  start from the stream it is the last storage medium that could be opened. A slot examined in both passes has the later code.
- **The state block is read last**, when the header has passed 0x11 to 0x1B. Else the stream would ask for a second block of a file
  that is refused already, and each empty slot would cost a read more. In a storage slot one that cannot be read is no reject: the
  image is there, and without a confirmed one in its pair it is the only one the device has. It counts as unconfirmed, and no byte of
  the buffer is looked at, which may hold a part of the block or the header. In the stream it is 0x10: the sender is out of step.
- **What a device says about its addresses is tested.** Bit 30 of the answer to CMD1 decides what every address means, and that
  answer has no CRC. "Byte addressing" taken for the truth on a sector-addressed device reads wrong blocks without any error. So
  such a device gets a CMD17 at block 1 of slot 1, whose number is no multiple of 512: data means that it counts sectors, and it is
  not used. Else everything is done once more from the controller reset, and the device has to say it again. The opposite mistake
  shows itself at any other address; before a block whose number is a multiple of 512 the second
  block behind it is therefore read, too. Not the next one: behind the header of slot 1 or 2 that is the state block.
- **A NOR that is smaller than the slots** repeats its contents. After a valid header the block 0x80000 further on is read. The same
  magic and header CRC there: code 0x10.

The contract describes these last two since the revision of its text of 2026-12-26: 2.3 (code 0x10), 3.1 (the reads, and what a device
with byte addressing must do) and 3.2 (the repeat check, and the least size of the part). They add reads and no other command, inside
the slots as the ROM addresses them.

More choices:

- **Reset reason** is 0 (unknown) as long as the chip names no hook. Contract 5.2 allows that.
- **UART receiver.** `kw_uart_init()` drops what is waiting, so that the rest of a broken transfer is not taken for the next one.
- **Test chips** have ROM versions from 0x7F71: the register of contract 9.2 gives numbers to masks only.

## End record

The last 16 bytes of every ROM, four little-endian words. It is no part of the contract: no later stage may read it. It
serves the comparison of a mask with the release and the test in production.

| Offset from the end | Word |
|---|---|
| -16 | 0x4D4F524B (the bytes "KROM") |
| -12 | chip id << 16 \| ROM version |
| -8 | size of the ROM in bytes |
| -4 | CRC-32 (as in the contract) of all bytes before this word |

`rom_end` in `subsys/boot/rom_main.c` holds the first three words, `scripts/romfix.py` checks them and writes the CRC into `rom.bin`.
In `rom.elf` the CRC word is 0. Unused bytes between code and end record are 0xFF.
