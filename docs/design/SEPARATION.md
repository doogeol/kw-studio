# Three separate projects: ROM code, BL1, firmware

[USER] 2026-12-24, 08:20 to 08:32, in the owner's words: "kw-rtos와 별도 폴더를 만들어서 각각 따로해둬", "코다 섞지마", "완전 서로는 별도야",
"rom bl1 firm 완전히 따로야", "코드도 섞지마", "서로 쉐어하면 안돼". (Put ROM code and BL1 into folders of their own beside kw-rtos; do not mix the code;
the three are completely separate; nothing may be shared.)

This file wins over every other document here, `decisions/shared.md` and `FRAME.md` included. Items marked [C] are the conductor's reading of the
order and may be improved by the designer of the boot area as long as the [USER] rule holds.

## 1. Rule

1. [USER] The ROM code (BL0), the BL1 and the firmware (kw-rtos) are three projects. [C] Folders at the top of the repository: `kw-rom/`, `kw-bl1/`, `kw-rtos/`.
2. [USER] They share nothing. No source file, header, driver, start code, linker script, build file, script, generator, test, test model or tool of one is
   included, compiled, linked, copied at build time, generated from or run by another one. No common folder, no symbolic link, no submodule, no path that
   leaves the project's own folder. [C] Each project has its own small drivers for what it needs. Similar code is written for each project and belongs to it
   from then on; a fix in one is made in the others by hand if they need it.
3. [C] Proof: each folder, copied alone into an empty directory, configures, builds and passes its tests. A test in each project refuses a path that leaves
   the folder.
4. [C] What has to fit together is DATA, not code: the boot contract (section 2), a written specification with a version. Each project implements it in its own
   header and tests it against the byte vectors printed in the specification. The specification is the document `docs/boot-contract.md` of the repository; it holds
   no source file.
5. [C] A chain test may run the three FINISHED binary files after each other in a simulator. It takes `.bin` files as arguments, belongs to none of the three
   projects (folder `chain-test/`, with its own copy of what it needs) and no project's build or test depends on it.

## 2. Boot contract (contents; the boot area writes it)

Image header and its check values; image types; identity of chip and board and the list of others an image may run on; places of the slots and copies in
the boot medium and the records for trial boots; the information block at the base of data RAM (frozen version word first, fields, who writes what); which
parts of code RAM and data RAM each stage owns while the next one is loaded; state of the chip at the jump (stack pointer, interrupts masked, clocks, watchdog);
where parked cores wait and how the firmware releases them; the handler table in RAM on a CPU without VTOR; rules for older and newer versions on each side.

## 3. What this changes in kw-rtos

- kw-rtos builds firmware images, modules and host tests only. Out: the image kinds `bl0` and `bl1` with their pins, linker script branches, budgets, deny lists and
  tests; the directory `boot/`; every "kernel-less" or "boot-safe" form of a driver or class (functions bound at link time without a table, `--model none` of the
  generator, `kw_dt_init_<root>()`, the binding key `boot-safe`, `ROOTS`, `/chosen/kw,boot-device`); samples and tests of boot images.
- `KW_CFG_DRIVER_MODEL` remains only as the switch that leaves the driver model out of a small firmware. Drivers and class headers have one form.
- Stays: the start of a firmware from the information block; `include/kw/boot_share.h` as the firmware's own view of the contract; release of parked cores and parking of
  surplus ones; the reserved area for the loader at the end of code RAM (it is a fact of the contract); the handler table in RAM for a CPU without VTOR; the update API
  that writes images into slots; the script that packs a FIRMWARE image (kw-bl1 has its own script for BL1 images).
- Where a test needs something that ran before the firmware, it uses a stub inside the tests of kw-rtos that writes the information block as the contract says. The stub is
  not a boot loader and is never called BL0 or BL1.
- Other areas (buses, DMA, eMMC, timers, watchdog): everything their documents say about BL0, BL1, kernel-less images, boot-safe drivers, minimal or read-only variants for a
  boot ROM is void. Polled operation before the kernel runs, in the FIRMWARE, stays where a class needs it (console output of a fault, early devices).

## 4. The two boot projects

- [USER] ROM 16 KB; BL0 loads the firmware directly or a BL1; BL1 is the buffer stage for bugs of the ROM, clock set-up and added functions; an update partition may be
  selected; images are raw data, no file system; CMake with Ninja; Cortex-M0, M3, M4, M7 and a comparable RISC-V; both Synopsys eMMC hosts and SPI NOR.
- [C] Each is a small plain C project: own `CMakeLists.txt`, presets, toolchain files, start code, linker script, register header, `chips/` and `boards/` with derivation (the
  derivative states its differences only; no `#ifdef` on a name), polling drivers, host tests with own models, own size and instruction checks, own `README.md` and guide. No
  devicetree generator unless the designer shows that it pays: a header per chip and per board is enough for a handful of facts.
- [C] The ROM can never be changed after tape-out: `kw-rom` keeps its dependencies at the minimum and can be built again bit for bit years later.
- Numbers of a chip (addresses, sizes) therefore exist in up to three projects. That is accepted. A mistake is found by the chain test and by the identity and the
  memory sizes in the contract, not by a shared file.

## 5. Same structure in all three (order of 2026-12-24, 14:15)

[USER] "그리고 rom bl1도 zephyr처럼 동일한 구조로 변경해줘": ROM code and BL1 get the same Zephyr-like structure as kw-rtos. [C] Same folders (`arch soc boards drivers dts include lib subsys scripts cmake
tests doc`), drivers with a device object and one operations table, a minimal devicetree with a small generator of the project's own, the same way to derive chips and boards. The rule of section 1 stays:
same structure, no shared file. This replaces the sentence "No devicetree generator ..." of section 4 and the folder names `src/`, `chips/`, `tools/`, `docs/` of the two projects. Design: `boot-structure.md`.

