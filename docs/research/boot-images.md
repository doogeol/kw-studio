# Boot chain and image formats: prior art and a minimal design for BL0 (16 KB ROM), BL1 and raw A/B images

Phase "Research", topic "boot-images". Written 2026-12-23.

Scope: what a first stage that is immutable ROM (16 KB including its storage driver) needs
in order to load either a second stage (BL1) or the firmware from raw partitions with A/B
slots, and what should be left to the updatable stage. The notes end with a concrete
recommendation and a ROM byte budget that is partly measured.

Reading guide: section 2 is prior art with sources, section 3 is the recommendation,
section 4 lists what could not be confirmed. Byte counts marked [P] were measured for this
note with the project's cross compiler; the scratch sources are kept in
`boot-images-probe/` next to this file.

## 0. Tags used in this note

| Tag | Meaning |
|---|---|
| [V Sn] | I read this in source Sn during this session (see section 1 for how each source was read). |
| [V* Sn] | Same, but the document was fetched and converted to text by another agent of this workflow run; I read the extracted text myself. |
| [N] | Taken from a sibling note of this run (`emmc-jedec.md`, `../understand/footprint.md`); not re-read by me in the original document. |
| [P] | Measured by me: `arm-none-eabi-gcc` 13.3.1, `-Os -mthumb`, object-file section sizes. Compiled only, never run on a target. |
| [A] | My own analysis, estimate or design proposal. Not a fact from a source. |
| [M] | From memory. NOT confirmed in a source this session. |

Caveat on [V] for HTML pages and raw source files: the fetch tool returns a
machine-made extraction of the page, not the raw bytes. Numbers quoted from such sources
were requested literally, and the important ones were cross-checked against a second
source where one existed (noted in the text). PDF sources were converted to text locally
and read directly.

## 1. Sources actually fetched

All fetched on 2026-12-23. "PDF text" = PDF downloaded by the fetch tool, converted to text
with a pure-Python extractor, read directly. "tool" = fetch-tool extraction of an HTML page
or raw file (branch head at the fetch date; no commit id is known).

### 1.1 Boot loaders and update frameworks

| Id | Document | Version / date seen | URL | Read as |
|---|---|---|---|---|
| S1 | MCUboot design document | docs site, current | https://docs.mcuboot.com/design.html | tool (3 passes) |
| S2 | MCUboot `boot/bootutil/include/bootutil/image.h` (Apache-2.0) | main | https://raw.githubusercontent.com/mcu-tools/mcuboot/main/boot/bootutil/include/bootutil/image.h | tool |
| S3 | MCUboot `bootutil/security_cnt.h` (Apache-2.0) | main | https://raw.githubusercontent.com/mcu-tools/mcuboot/main/boot/bootutil/include/bootutil/security_cnt.h | tool |
| S4 | Trusted Firmware-A, Firmware Design | latest | https://tf-a.docs.trustedfirmware.org/en/latest/design/firmware-design.html | tool (first 100,000 of 120,116 characters) |
| S5 | Trusted Firmware-A, Firmware Update (PSA FWU and TBBR FWU) | latest | https://tf-a.docs.trustedfirmware.org/en/latest/components/firmware-update.html | tool |
| S6 | Trusted Firmware-A, Trusted Board Boot | latest | https://tf-a.docs.trustedfirmware.org/en/latest/design/trusted-board-boot.html | tool |
| S7 | TF-A `include/drivers/fwu/fwu_metadata.h` (BSD-3-Clause; cites Arm DEN0118) | master | https://raw.githubusercontent.com/ARM-software/arm-trusted-firmware/master/include/drivers/fwu/fwu_metadata.h | tool |
| S8 | TF-A `plat/st/common/bl2_io_storage.c` (BSD-3-Clause) | master | https://raw.githubusercontent.com/ARM-software/arm-trusted-firmware/master/plat/st/common/bl2_io_storage.c | tool |
| S9 | TF-A `plat/st/stm32mp1/include/boot_api.h` (BSD-3-Clause, (c) STMicroelectronics 2017-2023): STM32MP1 ROM boot context and STM32 image header | master | https://raw.githubusercontent.com/ARM-software/arm-trusted-firmware/master/plat/st/stm32mp1/include/boot_api.h | tool |
| S10 | TF-A platform document STM32MP1 | latest | https://tf-a.docs.trustedfirmware.org/en/latest/plat/st/stm32mp1.html | tool |
| S11 | Trusted Firmware-M, BL1 immutable bootloader design | latest | https://trustedfirmware-m.readthedocs.io/en/latest/design_docs/booting/bl1.html | tool |
| S12 | Android Open Source Project, "A/B (seamless) system updates" | current | https://source.android.com/docs/core/ota/ab | tool |
| S13 | AOSP `boot_control_definition.h` (Apache-2.0): `bootloader_control`, `slot_metadata` | main | https://android.googlesource.com/platform/hardware/interfaces/+/refs/heads/main/boot/1.1/default/boot_control/include/private/boot_control_definition.h | tool |
| S14 | AOSP `bootloader_message.h` (Apache-2.0): layout of the misc partition | main | https://android.googlesource.com/platform/bootable/recovery/+/refs/heads/main/bootloader_message/include/bootloader_message/bootloader_message.h | tool |
| S15 | AOSP Android Verified Boot `libavb_ab/avb_ab_flow.h` (MIT-style) | main | https://android.googlesource.com/platform/external/avb/+/refs/heads/main/libavb_ab/avb_ab_flow.h | tool |
| S16 | U-Boot, Boot Count Limit | latest | https://docs.u-boot.org/en/latest/api/bootcount.html | tool |
| S17 | U-Boot `drivers/bootcount/Kconfig` (option names and defaults only) | master | https://raw.githubusercontent.com/u-boot/u-boot/master/drivers/bootcount/Kconfig | tool |
| S18 | U-Boot, Android A/B updates | latest | https://docs.u-boot.org/en/latest/android/ab.html | tool |
| S19 | U-Boot, FWU Multi Bank Updates | latest | https://docs.u-boot.org/en/latest/develop/uefi/fwu_updates.html | tool |
| S20 | U-Boot, `mmc` command | latest | https://docs.u-boot.org/en/latest/usage/cmd/mmc.html | tool |
| S21 | U-Boot, board document STM32MP1 | latest | https://docs.u-boot.org/en/latest/board/st/stm32mp1.html | tool |
| S27 | ESP-IDF, Over The Air Updates (ESP32) | stable | https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/ota.html | tool |
| S28 | ESP-IDF, App Image Format | stable | https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/app_image_format.html | tool |
| S29 | ESP-IDF, Bootloader | stable | https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/bootloader.html | tool |
| S30 | ESP-IDF `esp_flash_partitions.h` (Apache-2.0) | master | https://raw.githubusercontent.com/espressif/esp-idf/master/components/bootloader_support/include/esp_flash_partitions.h | tool |
| S31 | ESP-IDF `bootloader_common_loader.c` (Apache-2.0) | master | https://raw.githubusercontent.com/espressif/esp-idf/master/components/bootloader_support/src/bootloader_common_loader.c | tool |
| S32 | esptool, Firmware Image Format (ESP32) | latest | https://docs.espressif.com/projects/esptool/en/latest/esp32/advanced-topics/firmware-image-format.html | tool |
| S33 | nRF Connect SDK, nRF Secure Immutable Bootloader (NSIB) sample README | main / SDK 3.4.99 docs | https://raw.githubusercontent.com/nrfconnect/sdk-nrf/main/samples/bootloader/README.rst and https://nrfconnectdocs.nordicsemi.com/ncs/latest/nrf/samples/bootloader/README.html (from character 98,000) | tool |
| S34 | nRF Connect SDK `samples/bootloader/src/main.c` (LicenseRef-Nordic-5-Clause; logic described, nothing copied) | main | https://raw.githubusercontent.com/nrfconnect/sdk-nrf/main/samples/bootloader/src/main.c | tool |
| S35 | nRF Connect SDK `include/fw_info_bare.h` (same license) | main | https://raw.githubusercontent.com/nrfconnect/sdk-nrf/main/include/fw_info_bare.h | tool |
| S36 | OpenTitan, ROM overview and Mask ROM specification | current book | https://opentitan.org/book/sw/device/silicon_creator/rom/index.html and .../rom/doc/rom_overview_specification.html | tool |
| S37 | OpenTitan, Manifest Format | current book | https://opentitan.org/book/sw/device/silicon_creator/rom_ext/doc/manifest.html | tool |
| S38 | OpenTitan `sw/device/silicon_creator/rom/boot_policy.c` (Apache-2.0) | master | https://raw.githubusercontent.com/lowRISC/opentitan/master/sw/device/silicon_creator/rom/boot_policy.c | tool |
| S39 | OpenTitan `sw/device/silicon_creator/lib/boot_data.h` (Apache-2.0) | master | https://raw.githubusercontent.com/lowRISC/opentitan/master/sw/device/silicon_creator/lib/boot_data.h | tool |
| S47 | Zephyr `arch/arm/core/cortex_m/irq_relay.S` (Apache-2.0) | main | https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/main/arch/arm/core/cortex_m/irq_relay.S | tool |
| S52 | NXP SPSDK documentation, Master Boot Image (MBI) and MBI format summary | latest | https://spsdk.readthedocs.io/en/latest/images/mbi.html and https://spsdk.readthedocs.io/en/latest/examples/_knowledge_base/mbi_summary.html | tool |
| S53 | OpenOCD User's Guide, Flash Commands (`lpc2000` driver, `calc_checksum`) | current | https://openocd.org/doc/html/Flash-Commands.html | tool (first 100,000 characters) |
| S54 | MCUboot `boot/zephyr/main.c` (Apache-2.0): `main()` only (recovery entry, failure handling) | main | https://raw.githubusercontent.com/mcu-tools/mcuboot/main/boot/zephyr/main.c | tool |

### 1.2 Chip vendor documents

| Id | Document | Version / date seen | URL | Read as |
|---|---|---|---|---|
| S22 | Raspberry Pi, RP2040 Datasheet | Release 14, build date 17/12/2026, build version 23a2d62c06e7 | https://datasheets.raspberrypi.com/rp2040/rp2040-datasheet.pdf (redirects to pip-assets.raspberrypi.com/.../RP-008371-DS-3-rp2040-datasheet.pdf) | PDF text, 615 pages |
| S23 | Raspberry Pi `pico-bootrom-rp2350` README | master | https://raw.githubusercontent.com/raspberrypi/pico-bootrom-rp2350/master/README.md | tool |
| S24 | Raspberry Pi pico-sdk `boot/picobin.h` (BSD-3-Clause) | master | https://raw.githubusercontent.com/raspberrypi/pico-sdk/master/src/common/boot_picobin_headers/include/boot/picobin.h | tool |
| S25 | Raspberry Pi pico-sdk `pico/bootrom.h` (BSD-3-Clause), documentation comments | master | https://raw.githubusercontent.com/raspberrypi/pico-sdk/master/src/rp2_common/pico_bootrom/include/pico/bootrom.h | tool |
| S26 | Raspberry Pi pico-sdk `boot/bootrom_constants.h` (BSD-3-Clause) | master | https://raw.githubusercontent.com/raspberrypi/pico-sdk/master/src/rp2_common/boot_bootrom_headers/include/boot/bootrom_constants.h | tool |
| S40 | STMicroelectronics AN2606, "Introduction to system memory boot mode on STM32 MCUs" | Rev 71 | https://www.st.com/resource/en/application_note/an2606-stm32-microcontroller-system-memory-boot-mode-stmicroelectronics.pdf | PDF text, 584 pages |
| S41 | STMicroelectronics AN3155, "How to use the USART protocol in the bootloader on STM32 MCUs" | Rev 22, September 2026 | https://www.st.com/resource/en/application_note/an3155-usart-protocol-used-in-the-stm32-bootloader-stmicroelectronics.pdf | PDF text, 51 pages |
| S42 | STMicroelectronics AN4065, "STM32F0xx in-application programming using the USART" | Doc ID 022905 Rev 1, May 2012 | https://www.st.com/resource/en/application_note/an4065-stm32f0xx-inapplication-programming-using-the-usart-stmicroelectronics.pdf | PDF text, 13 pages |
| S43 | Arm, Cortex-M0 Technical Reference Manual, r0p0 | ARM DDI 0432C (ID113009) | https://documentation-service.arm.com/static/5e8e294afd977155116a6a5b | PDF text, 68 pages |
| S44a | Arm, Cortex-M0 Devices Generic User Guide | ARM DUI 0497A (ID112109) | text extracted by a sibling agent (`scratchpad/cm-arch/txt/m0gug.txt`) | [V*] |
| S44b | Arm, Cortex-M0+ Devices Generic User Guide | ARM DUI 0662B (ID011713) | sibling extract `m0pgug.txt` | [V*] |
| S44c | Arm, Cortex-M3 / M4 / M7 Devices Generic User Guides | ARM DUI 0552A, DUI 0553A, DUI 0646B | sibling extracts `m3gug.txt`, `m4gug.txt`, `m7gug.txt` | [V*] |
| S44d | Arm, ARMv6-M Architecture Reference Manual | ARM DDI 0419E (ID070218) | sibling extract `v6m.txt` | [V*] |
| S44e | Arm, Armv7-M Architecture Reference Manual | ARM DDI 0403E.e (ID021621) | sibling extract `v7m.txt` | [V*] |
| S45 | RISC-V International, Privileged Architecture, machine-level chapter (AsciiDoc source `machine.adoc` of riscv-isa-manual) | snapshot fetched by a sibling agent on 2026-12-23 | sibling copy `scratchpad/rv/isa/priv/machine.adoc` | [V*] |
| S46 | SiFive FU540-C000 Manual | v1p0, (c) 2018 | sibling extract `scratchpad/rv/sifive-txt/FU540-C000-v1.0.txt` | [V*] |

### 1.3 Other

| Id | Document | Version / date seen | URL | Read as |
|---|---|---|---|---|
| S48 | Linux kernel documentation, "SD and MMC Device Partitions" | latest | https://www.kernel.org/doc/html/latest/driver-api/mmc/mmc-dev-parts.html | tool |
| S49 | Linux kernel devicetree binding `jedec,spi-nor.yaml` (property descriptions only) | latest | https://www.kernel.org/doc/Documentation/devicetree/bindings/mtd/jedec,spi-nor.yaml | tool |
| S50 | p256-m README (ECDSA/ECDH P-256 library) | master | https://raw.githubusercontent.com/mpg/p256-m/master/README.md | tool |
| S51 | micro-ecc README (BSD-2-Clause) | master | https://raw.githubusercontent.com/kmackay/micro-ecc/master/README.md | tool |
| L1 | This repository: `kw-rtos/mod/kw_module.c:37-46` (CRC-32, zlib polynomial, bitwise), `kw-rtos/tools/kwmod.py` (uses `zlib.crc32`), `kw-rtos/third_party/littlefs/lfs_util.c` (16-entry table, same polynomial) | commit b9f68d3 | local | read (grep) |
| L2 | Sibling notes `research/emmc-jedec.md`, `understand/footprint.md`, `design/FRAME.md` | this run | local | read |

Local paths in this note are those of the baseline commit b9f68d3. While this note was being
written other agents had already started moving files in the work tree (`examples/` -> `samples/`,
`port/` -> `arch/`), so use `git show b9f68d3:<path>` to see the cited lines.

### 1.4 Sources that could NOT be read (do not assume their content)

| Wanted | What happened | Effect |
|---|---|---|
| ST wiki "STM32 MPU ROM code overview", "STM32 header for binary files", "STM32 MPU Flash mapping" (wiki.st.com) | six attempts on four pages, no answer within 30 s each | STM32MP1 ROM facts below come only from S9, S10, S21. Anything else about that ROM is [M]. |
| Raspberry Pi RP2350 Datasheet (PDF) | larger than the fetch tool's 10 MB limit | RP2350 facts come only from S23-S26 (SDK headers and the boot ROM README). Datasheet-only details (time limits, OTP key layout, UART boot) are [M] or omitted. |
| NXP UM10398 (LPC111x user manual), Kinetis Bootloader v2.0.0 Reference Manual | HTTP 404 on the URLs tried | NXP ROM details are limited to S52 and S53; the rest is [M]. |
| AOSP AVB README (rollback section) | page too long for the tool; the relevant part was not reached | "stored rollback index is raised only from slots marked successful" stays [M]. |
| Nordic rendered documentation of `fw_info` and of partition sizes | only navigation text returned | NSIB size and default partition sizes are UNKNOWN here. |
| MCUboot Cortex-M `do_boot()` (it lives in another file than S54) | not fetched | MCUboot's exact clean-up sequence before the jump is not quoted. |
| Zephyr Kconfig help for `SW_VECTOR_RELAY` | symbols not in the fetched file | Only the assembly file S47 is used. |

## 2. Findings

### 2.1 Boot chains in real systems: who is immutable, what is loaded first

| System (CPU) | Immutable first stage | First thing it loads | How the next image is chosen | Integrity / authenticity in the first stage | Fallback when nothing boots |
|---|---|---|---|---|---|
| RP2040 (2x Cortex-M0+) | Mask ROM whose size is capped at 16 kB [V S22 §2.8] | 256 bytes ("flash second stage", boot2) from the start of the SPI flash into SRAM [V S22 §2.8.1] | Fixed location, one copy. Order of checks: watchdog scratch registers (pre-loaded RAM code), CS strap ("skip flash"), flash [V S22 §2.8.1] | CRC-32 over the first 252 bytes, value in the last 4 [V S22 §2.8.1.3.1] | USB mass storage (UF2) and PICOBOOT after about 0.5 s (128 tries of about 4 ms) [V S22 §2.8.1.3.1] |
| RP2350 (Cortex-M33 or RISC-V cores) | Mask ROM, 32 K, described by its authors as very short on space [V S23] | An image found through "blocks" (IMAGE_DEF) in flash, OTP or RAM; partition table with up to 16 partitions [V S24, S26] | A/B partitions; the "better" IMAGE_DEF wins (version item); a one-shot "flash update" boot type can prefer a given partition; "try before you buy" flag [V S24, S25] | Hash (SHA-256) and signature (secp256k1) items, rollback version in OTP on secured chips [V S24, S25] | USB and UART boot loaders inside the ROM (can be disabled by OTP) [V S23] |
| ESP32 (Xtensa) | Mask ROM | Second-stage boot loader at flash offset 0x1000 (ESP32); it must end below the partition table, which sits at 0x8000 by default [V S29] | ROM: fixed offset. Second stage: partition table + `otadata` (two copies) pick the app slot [V S27, S29] | ROM reads the image header and segments; app images carry an XOR checksum byte and optionally SHA-256 [V S28, S32] | Second stage: factory app when `otadata` is blank [V S27]; ROM serial download [M] |
| STM32MP15 (Cortex-A7) | Mask ROM (address range 0x0000_0000-0x0002_0000 in the TF-A memory map [V S10]) | FSBL with a 256-byte "STM32 header"; two copies FSBL1 / FSBL2 [V S9, S21] | Boot pins select the medium [V S21]; the boot context reports which copy was used (1 = FSBL1, 2 = FSBL2) [V S9]. Exact retry order: [M] (ST wiki unreachable) | ECDSA (P-256 NIST or Brainpool 256) with the public key in the header and its SHA-256 in OTP; image version against a monotonic counter in OTP; plain 32-bit byte sum when unsigned [V S9] | UART / USB "recovery" boot: code is loaded to RAM and that code programs the storage [V S21] |
| STM32 MCUs (Cortex-M) | System-memory boot loader in ROM [V S40] | Nothing from storage: it jumps to user flash or stays in the serial loader | Boot pins, option bits, "main flash empty" checks; on dual-bank parts: whether the first word of a bank lies in the internal SRAM range (a plausible initial stack pointer) decides which bank is booted [V S40 Table 2, Fig. 51] | None for the user image beyond that plausibility test [V S40 Fig. 51] | The serial loader itself (USART/USB/I2C/SPI/CAN) [V S40 §4.2] |
| SiFive FU540 (RV64) | Gate ROM at 0x1004 (MSEL-dependent jump) + mask ROM "ZSBL" at 0x1_0000 [V* S46 §6.1-6.2] | FSBL: the whole content of the GPT partition whose type GUID is 5B193300-FC78-40CD-8002-E86C45580B47, copied to 0x0800_0000 [V* S46 §6.2] | MSEL pins select medium and method; no A/B [V* S46 Table 7, 10] | None described [V* S46] | MSEL 0000 = wait for debugger [V* S46 Table 7] |
| Trusted Firmware-A (Cortex-A) | BL1, normally in trusted ROM at the reset vector; its read-write data is copied to trusted SRAM [V S4] | BL2 (raw binary), then BL2 loads BL31/BL32/BL33, typically from a FIP container [V S4] | Normal boot or firmware-update flow decided by a platform hook [V S4]; with PSA FWU, BL2 picks the bank named by `active_index` [V S5, S7] | Optional Trusted Board Boot: BL1 verifies BL2's content certificate; trust anchor = hash of the root public key in "trusted root-key storage registers" [V S6] | TBBR firmware update through BL1 SMCs [V S5] |
| Trusted Firmware-M (Cortex-M) | BL1_1 in ROM, deliberately minimal [V S11] | BL1_2 from flash or OTP, copied to RAM [V S11] | BL1_2 has two BL2 slots: primary first, secondary if verification fails; BL1_2 has no upgrade logic [V S11] | BL1_1 compares BL1_2 with a hash stored in OTP (no signature). BL1_2 verifies BL2 with LMS hash-based signatures; rollback counter in OTP [V S11] | not covered |
| Nordic NSIB "B0" (Cortex-M) | Flash boot loader made immutable by flash write protection of its own partition [V S33, S34] | Second-stage boot loader (MCUboot) or application in slot s0 or s1 [V S33] | Both slots have a firmware-info struct; higher `version` first, tie -> s0; if validation fails the image is invalidated and the other slot is tried [V S34] | Digest + ECDSA-P256 signature; public key in image metadata checked against key hashes provisioned in OTP/UICR; optional monotonic counter [V S33, S34] | Prints "no bootable image" and returns [V S34] |
| OpenTitan Earl Grey (RV32 Ibex) | Mask ROM (192 KiB region, last 8 KiB reserved) [V S36] | ROM_EXT, a mutable extension of the ROM, slot A or B [V S36] | Order by manifest `security_version`, then `version_major`, then `version_minor`; full tie -> slot A [V S38]; minimum security version from "boot data" [V S38, S39] | Signature over everything after the signature field (RSA-3072 in manifest v1, ECDSA P-256 in v2) [V S36, S37] | Strap-selected "bootstrap" (can be disabled by OTP); otherwise shutdown [V S36] |
| MCUboot (any MCU) | Not ROM: an ordinary boot loader in flash | Application image(s) | Per-mode: swap, overwrite, direct-XIP, RAM-load (section 2.4.1) | SHA-256 TLV mandatory, signature TLV optional [V S1] | Optional serial recovery [V S54] |

Patterns that matter for kw-rtos [A]:

1. Every mask ROM above that is small loads a small, fixed-format next stage and does as little as
   possible. RP2040's ROM does not even configure the flash for fast access: it reads 256 bytes with
   the slowest universally supported command and lets that code do the rest [V S22 §2.8.1.2-3].
2. A/B selection inside an immutable first stage exists (RP2350, OpenTitan, STM32MP1 copies,
   NSIB), but only where that stage is 32 KB or larger or where the rule is trivial (compare one
   version word).
3. Where a ROM bug would be fatal, designs add an updatable stage right after the ROM and say so
   explicitly: TF-M's BL1_2 exists because ROM bugs cannot be fixed after tape-out [V S11];
   OpenTitan calls ROM_EXT an extension of the ROM [V S36]; TF-A offers `RESET_TO_BL2` for chips
   whose own boot ROM already did BL1's job [V S4].

### 2.2 Image header formats

#### 2.2.1 MCUboot image header (32 bytes, little endian) [V S1, S2]

| Offset | Size | Field | Meaning |
|---|---|---|---|
| 0 | 4 | `ih_magic` | 0x96f3b83d (`IMAGE_MAGIC`; `IMAGE_MAGIC_V1` 0x96f3b83c, `IMAGE_MAGIC_NONE` 0xffffffff) |
| 4 | 4 | `ih_load_addr` | RAM address when `IMAGE_F_RAM_LOAD` is set |
| 8 | 2 | `ih_hdr_size` | header size = offset of the payload |
| 10 | 2 | `ih_protect_tlv_size` | size of the protected TLV area, 0 if none |
| 12 | 4 | `ih_img_size` | payload size, header excluded |
| 16 | 4 | `ih_flags` | `IMAGE_F_PIC` 0x1 (unsupported), `ENCRYPTED_AES128` 0x4, `ENCRYPTED_AES256` 0x8, `NON_BOOTABLE` 0x10, `RAM_LOAD` 0x20, `ROM_FIXED` 0x100, compression flags 0x200 / 0x400 / 0x800 |
| 20 | 8 | `ih_ver` | `iv_major` u8, `iv_minor` u8, `iv_revision` u16, `iv_build_num` u32 |
| 28 | 4 | `_pad1` | padding |

Offsets are computed from the packed field order [A]; the header asserts a total of 32 bytes [V S2].

After the payload: a TLV area. Info header = `it_magic` u16 (0x6907 unprotected, 0x6908 protected) +
`it_tlv_tot` u16 (size including this header); each entry = `it_type` u16 + `it_len` u16 + data.
Types [V S2]: KEYHASH 0x01, PUBKEY 0x02, SHA256 0x10, SHA384 0x11, SHA512 0x12, RSA2048_PSS 0x20,
ECDSA_SIG 0x22, RSA3072_PSS 0x23, ED25519 0x24, SIG_PURE 0x25, ENC_* 0x30-0x34, DEPENDENCY 0x40,
SEC_CNT 0x50 (security counter), BOOT_RECORD 0x60, decompression 0x70-0x73, UUID 0x74/0x75,
vendor range xxA0-xxFF.
The hash covers header + payload + protected TLVs; a signature is over the hash output [V S1, S2].
The header itself has NO checksum of its own: a damaged header is caught only by the hash.

Design lessons [A]: `ih_hdr_size` lets the format grow; version is 8 bytes and compared by the
boot loader in the direct-XIP and RAM-load modes; type-length-value records cost a parser
(MCUboot's TLV iterator) that a 16 KB ROM can avoid by using fixed offsets.

#### 2.2.2 STM32 header for the STM32MP15 ROM (256 bytes) [V S9]

| Offset | Size | Field | Meaning |
|---|---|---|---|
| 0 | 4 | `magic` | 0x324D5453 = 'S','T','M',0x32 |
| 4 | 64 | `image_signature` | ECDSA signature |
| 68 | 4 | `payload_checksum` | 32-bit sum of all payload bytes; used for integrity on UART/USB when there is no signature |
| 72 | 4 | `header_version` | 0x00010000 (STM32MP15), 0x00020000 (STM32MP13) |
| 76 | 4 | `image_length` | payload length in bytes |
| 80 | 4 | `image_entry_point` | must lie in SYSRAM |
| 84 | 4 | `reserved1` | |
| 88 | 4 | `load_address` | present, but the ROM does not use it |
| 92 | 4 | `reserved2` | |
| 96 | 4 | `image_version` | compared with the monotonic counter in OTP_CFG4 |
| 100 | 4 | `option_flags` | bit 0 = skip signature check (never allowed on a secured chip) |
| 104 | 4 | `ecc_algo_type` | 1 = P-256 NIST, 2 = Brainpool 256 |
| 108 | 64 | `ecc_pubk` | public key; its SHA-256 must match the value in OTP |
| 172 | 83 | `pad` | padding to 256 bytes |
| 255 | 1 | `binary_type` | |

Offsets computed from the packed field order [A]. The MP13 variant shrinks the fixed part to 128
bytes and adds extension headers [V S9].
Lessons [A]: signature, public key and key-hash-in-OTP all have their place reserved in the header
from day one; an "unsigned" option flag exists but is refused on secured chips; a cheap byte sum is
the only integrity check for unsigned images (weak: it does not detect reordered bytes).

#### 2.2.3 ESP32 application image [V S28, S32]

| Part | Size | Content |
|---|---|---|
| File header | 8 | magic 0xE9, segment count, SPI flash mode, flash size/frequency nibbles, entry address (4) |
| Extended header | 16 | WP pin, pin drive settings (3), chip id (2), min chip revision, min/max chip revision (2+2), reserved (4), hash-appended flag |
| Segment x N | 8 + data | load address (4), length (4), data |
| Footer | pad + 1 | zero padding so that the file ends one byte before a multiple of 16, then one checksum byte: XOR of all segment data bytes and 0xEF |
| Optional | 32 | SHA-256 of the whole image up to this point (corruption detection only, separate from secure boot) |

The application description (`esp_app_desc_t`: magic word, `secure_version`, version string, project
name, build time, ...) sits at a fixed offset at the start of the first data segment [V S28].
Lessons [A]: several load segments per image (code and data to different RAM regions) is something
kw-rtos might want later (code RAM and read-write RAM are separate memories); one-byte XOR is very
weak and Espressif added the SHA-256 for exactly that reason.

#### 2.2.4 Nordic firmware information `struct fw_info` [V S35]

Fields in order (packed): `magic[]` (length set by configuration), `total_size`, `size` (image
code size), `version` (monotonic), `address` (image start), `boot_address` (vector table),
`valid` (a word that can be overwritten to invalidate the image), `reserved[4]`, `ext_api_num`,
`ext_api_request_num`, `ext_apis[]`.
The struct is not at offset 0 of the image: the loader searches the offsets 0x0, 0x200, 0x400,
0x600, 0x800, 0xe00, 0x1000 and accepts the first place where the magic matches [V S35].
Lessons [A]: (a) the `valid` word is deliberately outside any signature so that the ROM-like stage
can kill a bad image with one flash word write and no erase; (b) the "EXT_API" lists let a later
image call functions that live in the immutable stage, which is a way to give ROM code back to
the next stage; (c) searching several offsets costs code that a fixed offset avoids.

#### 2.2.5 OpenTitan manifest (1024 bytes) [V S37]

| Offset | Size | Field |
|---|---|---|
| 0 | 384 | `signature` (RSA-3072, or ECDSA P-256 in the first 64 bytes) |
| 384 | 4 | `selector_bits` (which usage constraints apply) |
| 388 | 32+4+4+4 | `device_id`, `manuf_state_creator`, `manuf_state_owner`, `life_cycle_state` (usage constraints) |
| 432 | 384 | `public_key` |
| 816 | 4 | `address_translation` (hardened boolean 0x739 / 0x1d4) |
| 820 | 4 | `identifier`: 0x4552544f "OTRE" (ROM_EXT), 0x3042544f "OTB0" (first owner stage) |
| 824 | 4 | `manifest_version` |
| 828 | 4 | `signed_region_end` |
| 832 | 4 | `length` (whole image including the manifest) |
| 836 / 840 | 4 / 4 | `version_major`, `version_minor` |
| 844 | 4 | `security_version` (anti-rollback, must only grow) |
| 848 | 8 | `timestamp` |
| 856 | 32 | `binding_value` |
| 888 | 4 | `max_key_version` |
| 892 / 896 / 900 | 4 each | `code_start`, `code_end`, `entry_point` (offsets from the manifest start) |
| 904 | 120 | `extensions` |

The ROM checks identifier, length bounds, the manifest itself and `security_version >=
min_security_version_rom_ext` BEFORE it verifies the signature [V S36, S38].
Lessons [A]: fixed offsets, no parser; an image-type identifier per stage; a separate
`security_version` (rollback floor) next to an ordinary version (preference between slots).

#### 2.2.6 Smaller formats

| Format | Layout | Source |
|---|---|---|
| RP2040 boot2 | exactly 256 bytes: 252 bytes of code/data + CRC-32 (polynomial 0x04c11db7, no input/output reflection, initial value 0xffffffff, final XOR 0, stored little endian). No magic, no length, no version: the checksum is the only validity test | [V S22 §2.8.1.3.1] |
| RP2350 "picobin" block | start marker 0xffffded3, items, end marker 0xab123579; item types include IMAGE_TYPE 0x42, VECTOR_TABLE 0x03, ENTRY_POINT 0x44, ROLLING_WINDOW_DELTA 0x05, LOAD_MAP 0x06, HASH_DEF 0x47, VERSION 0x48, SIGNATURE 0x09, PARTITION_TABLE 0x0a, HASH_VALUE 0x4b, SALT 0x0c; image-type word has fields for exe/data, security, CPU (Arm 0, RISC-V 1), chip, and a "try before you buy" bit 0x8000; maximum IMAGE_DEF block 0x180 bytes; hash id 0x01 = SHA-256, signature id 0x01 = secp256k1 | [V S24] |
| NXP Master Boot Image | no separate header: unused Cortex-M vector slots are reused: offset 0x20 total image size, 0x24 image type, 0x28 CRC or offset of the certificate block, 0x34 load address. Types: plain, CRC, signed, encrypted, XIP variants. For load-to-RAM images the length field is authenticated (HMAC) before the copy | [V S52] |
| TF-A FIP | table of contents: header {`name`, `serial_number`, `flags`}, entries {`uuid`, `offset_address`, `size`, `flags`}, an end-marker entry, then the payloads | [V S4] |
| NXP LPC "valid user code" | the ROM expects a checksum inside the exception vector table, otherwise the ROM is likely to ignore the image | [V S53]; which vector and the exact rule: [M] (word 7 at offset 0x1C = two's complement of the sum of words 0-6) |
| STM32 dual-bank ROM | no header: an image is "valid" when its first word (initial stack pointer) points into internal SRAM | [V S40 Fig. 51] |

#### 2.2.7 Field-by-field comparison [A, built from the tables above]

| Field | MCUboot | STM32MP15 | ESP32 | NSIB | OpenTitan | RP2040 boot2 | Needed by a 16 KB ROM? |
|---|---|---|---|---|---|---|---|
| Magic | yes | yes | 1 byte | yes | identifier | no | yes: cheapest early reject of blank media |
| Header version / size | size | version | no | `total_size` | version | no | yes: one byte each; lets BL1-era tools evolve |
| Image type | flags only | `binary_type` | chip id | no | identifier | no | yes: BL1 vs firmware, and "which stage may load me" |
| CPU / chip kind | no | no | chip id + revisions | no | usage constraints | no | yes: M0/M3/M4/M7/RISC-V images must not cross-boot |
| Load address | optional | present, unused by ROM | per segment | `address` | implicit | implicit | yes (RAM load) |
| Entry point | via vector table | yes | yes | `boot_address` | yes | start of block | yes or "vector table at load address" |
| Payload size | yes | yes | per segment | yes | `length` | fixed 252 | yes |
| Version for slot choice | yes (8 bytes) | no | separate `otadata` | yes (32 bit) | major/minor | no | yes |
| Rollback counter | TLV 0x50 | `image_version` | `secure_version` | same `version` | `security_version` | no | field yes; enforcement needs monotonic storage |
| Header self-check | no | signature only | no | no | signature | no | yes: CRC so that a torn header is rejected before any length is trusted |
| Payload integrity | SHA-256 TLV | byte sum or ECDSA | XOR byte, optional SHA-256 | digest | signature | CRC-32 | CRC-32 minimum |
| Signature / key | TLVs at the end | fixed fields in header | appended block | appended metadata | fixed fields at the start | none | reserve fixed space; do not implement by default |
| Mutable state in the image | trailer at slot end | none | separate `otadata` | `valid` word | separate boot data | none | keep it OUT of the checked header (section 3.4) |

### 2.3 Integrity and authenticity: what it costs on Cortex-M0

#### 2.3.1 Measured code size [P]

Compiler flags: `-std=c11 -Os -mthumb -ffreestanding -ffunction-sections -fdata-sections
-fno-tree-loop-distribute-patterns`. Sizes are text + read-only data of the object file.
Sources are in `boot-images-probe/`; full table in `boot-images-probe/results.txt`.
CRC and SHA-256 outputs were checked on the host against the standard check values and against
Python `zlib.crc32` / `hashlib.sha256` for 560 random inputs.

| Function | Cortex-M0 / M0+ | Cortex-M3 / M4 | Cortex-M7 | Cycles per byte on Cortex-M0 |
|---|---|---|---|---|
| Byte sum, 32 bit | 16 | 16 | 16 | about 9 [A] |
| Fletcher-32 (16-bit words) | 80 | 72 | 72 | not counted |
| CRC-32, bit by bit (zlib polynomial, reflected) | 44 | 40 | 44 | 90 [A, counted] |
| CRC-32, bit by bit (0x04c11db7, not reflected: the RP2040 form) | 44 | 40 | 40 | about 90 [A] |
| CRC-32, 16-entry table (64 bytes of table) | 112 | 112 | 112 | 23 [A, counted] |
| CRC-32, 256-entry table (1024 bytes of table) | 1060 | 1060 | 1060 | 17 [A, counted] |
| SHA-256, smallest variant (byte-wise update) | 856 | 834 | 834 | roughly 250-300 [A, rough static count] |
| SHA-256, circular-buffer variant | 952 | 954 | 954 | lower; not counted |

How the cycle numbers were obtained: instruction counts of the compiled Cortex-M0 loops multiplied
by the cycle counts of the Cortex-M0 TRM: data processing 1, load/store 2, branch 3 taken / 1 not
taken, `MRS`/`MSR` 4, `BX` 3, `MULS` 1 or 32 depending on the multiplier option [V S43 Table 3-1].
Zero wait states assumed, as in that table.

What the numbers mean for a 256 KB image [A]:

| Check | Cycles | At 48 MHz | At 8 MHz |
|---|---|---|---|
| CRC-32 bitwise | 23.6 million | 0.49 s | 2.9 s |
| CRC-32 16-entry table | 6.0 million | 0.13 s | 0.75 s |
| CRC-32 256-entry table | 4.5 million | 0.09 s | 0.56 s |
| SHA-256 smallest variant | about 70 million | about 1.5 s | about 9 s |

Conclusions [A]:

- The task statement's "CRC-32 bitwise about 50-100 bytes" is confirmed (44 bytes); "table 1 KB" is
  the 256-entry form, which is the wrong trade on Cortex-M0: the 16-entry table costs 68 bytes more
  than bitwise and is 4 times faster, while the 256-entry table costs 950 bytes more for another
  26 %. Use the 16-entry table. littlefs in this repository already uses that form with the same
  polynomial, and the module loader uses the bitwise form [L1], so one shared routine is possible.
- SHA-256 is smaller than the usual guess: 0.85-0.95 KB [P], not 1-2 KB. Its real cost in a ROM
  is time at the ROM's clock, not bytes.
- The ROM clock matters. RP2040's ROM runs from a ring oscillator of typically 6.5 MHz [V S22
  §2.7]; FU540's from a 33.3 MHz external clock with SPI limited to 10 MHz [V* S46 §6.2, §6.5].
  The boot-time figures above scale directly with that clock.

#### 2.3.2 Signature verification in software [V S50, S51, S11]

| Library | What it contains | Code size | Stack | Time for one ECDSA verify | Source |
|---|---|---|---|---|---|
| p256-m | ECDH + ECDSA (keygen, sign, verify) on P-256; no hash included | 2960 bytes on Cortex-M0, 2916 on M4 (Arm GNU Toolchain 13.2, `-Os`) | 744 bytes (M0, verify) | 1976 ms on an STM32F091 at 48 MHz (Cortex-M0); 309 ms on an STM32F411 at 100 MHz (Cortex-M4). Benchmarks dated 2020; without the inline assembly about 2x slower | [V S50] |
| TinyCrypt (as measured by the p256-m author, 2020, GCC 9) | ECC part | 6134 bytes on Cortex-M0 | 824 bytes (verify) | 1130 ms on the same Cortex-M0 board | [V S50] |
| micro-ecc, secp256r1 only | ECDH + ECDSA | 5.4 KB at optimisation level 1, 5.9 KB at level 2 on Cortex-M0+; 7.9 KB / 10.6 KB on RV32IMAC | 924-1504 bytes peak | not given in the README | [V S51] |
| LMS (hash-based) as used in TF-M BL1_2 | verify only | about 3 KiB (the same document puts RSA at 6.5 KiB or more) | not given | not given; signatures are 1912 bytes, public key 32 bytes | [V S11] |
| Ed25519 on Cortex-M0 | | UNKNOWN: no primary source with a Cortex-M0 byte count was found. It also needs SHA-512, which is 64-bit arithmetic on a 32-bit core | | | |

This corrects the premise "ECDSA-P256 is tens of KB in software": a size-optimised verifier is
about 3 KB (p256-m) to 6 KB (micro-ecc, TinyCrypt) plus SHA-256 (0.9 KB [P]). General-purpose
libraries are far larger, but they are not the right comparison for a ROM.
What actually argues against putting it into a 16 KB BL0 by default [A]:

1. Time: about 2 s per verified image on the 48 MHz Cortex-M0 board its author used [V S50].
   A Cortex-M0 can be built with a 1-cycle or a 32-cycle multiplier [V S43 Table 3-1, footnote
   a]; which one that board has was not checked, and with the slow one, or at a slow ROM clock,
   the time grows accordingly. A ROM cannot be re-tuned later.
2. It still takes about 25-45 % of the ROM (3.9 KB with p256-m, 7 KB with TinyCrypt, each
   including SHA-256) next to an eMMC driver.
3. It is useless without a trust anchor that software cannot change (key hash in OTP, or keys in
   the ROM itself) and without closing every other entry (debug port, UART recovery). The SoC's OTP
   and debug story are unknown, so a signature check today would be decoration.
4. No RISC-V size is known for the small libraries except micro-ecc (7.9 KB at its smallest
   setting on RV32IMAC [V S51]).

#### 2.3.3 Where the trust anchor sits in real ROMs

| Pattern | Who | What the ROM must contain | What OTP must contain |
|---|---|---|---|
| A. Public key travels with the image, ROM checks its hash | STM32MP15 (`ecc_pubk` in the header, SHA-256 of it in OTP) [V S9]; Nordic NSIB (key in image metadata, several key hashes provisioned, a matching hash invalidates all lower-indexed ones = revocation) [V S33]; TF-A (hash of the root-of-trust public key in root-key storage registers) [V S6] | hash + signature verification | 32 bytes per key hash, "authentication required" bits, rollback counter |
| B. ROM checks the next stage against a hash stored in OTP ("hash lock"); no asymmetric crypto in ROM | TF-M BL1_1 -> BL1_2 [V S11] | hash only (0.9 KB [P]) | 32 bytes digest + lock bit. The next stage becomes immutable once locked; it then carries the signature code for everything after it |
| C. Public keys inside the ROM | OpenTitan (key validity depends on the life-cycle state) [V S36] | hash + signature + keys | key-enable / life-cycle state |

An "unsigned allowed" switch may sit in the image, but it is honoured only when the chip's own
state allows it: STM32MP15's header flag "no signature check" is refused on a secured chip [V S9].
The first stage reports the outcome to the next stage (STM32MP15 boot context `auth_status`:
none / failed / success) [V S9].
STM32MP15's ROM also exports its ECDSA verification routine to the next stage through a function
pointer in the boot context [V S9]: code that is in ROM anyway is reused instead of duplicated.

When to authenticate in a RAM-loading design: MCUboot's RAM-load mode copies first and validates
the copy in RAM [V S1]; TF-M BL1 copies BL1_2 and BL2 to RAM and verifies there [V S11]. NXP's
tools authenticate the header length before the copy for load-to-RAM images, because an
unauthenticated length would otherwise direct the copy [V S52]. A ROM without authentication gets
the same protection by bounds-checking every header field against constants that are in the ROM.

### 2.4 A/B slot selection, trial boots and fallback

#### 2.4.1 MCUboot [V S1]

Slots: primary and secondary per image, optional scratch area. Modes:

| Mode | How it works | Remarks |
|---|---|---|
| Overwrite-only (`MCUBOOT_OVERWRITE_ONLY`) | new image is copied over the primary slot | simplest; the only mode with version-based downgrade prevention (`MCUBOOT_DOWNGRADE_PREVENTION`); no way back |
| Swap using scratch | sectors are exchanged through a scratch area | wears the scratch area; documented as possibly going away |
| Swap using move / offset (`MCUBOOT_SWAP_USING_MOVE` / `_OFFSET`) | no scratch; one spare sector in a slot | every swap erases each slot once or twice |
| Direct-XIP | both slots equal; the image with the highest version is run in place | revert with `MCUBOOT_DIRECT_XIP_REVERT` |
| RAM loading | both slots equal; the newest image is copied to RAM (`ih_load_addr`, flag `IMAGE_F_RAM_LOAD`), validated there and run; on failure it is deleted from flash and RAM and the other slot is tried | needs `IMAGE_EXECUTABLE_RAM_START/SIZE`; revert with `MCUBOOT_RAM_LOAD_REVERT` |

RAM loading is the mode that matches kw-rtos (code runs from RAM, storage is not memory mapped).

Image trailer at the END of each slot (fields padded to the flash write alignment): swap status
records, two 16-byte encryption-key fields, swap size (4), swap info (1: bits 0-3 swap type with
TEST = 2, PERM = 3, REVERT = 4; bits 4-7 image number), `copy_done` (1: 0x01 done, 0xff not),
`image_ok` (1: 0x01 confirmed, 0xff not), 16-byte magic
(77 c2 95 f3 60 d2 ef 7f 35 52 50 0f 2c b6 79 80 for the 8-byte alignment case) [V S1].
Both flags can go from "erased" to "set" by programming without an erase.

Decision table for swap modes [V S1], first match wins:

| Secondary slot trailer | Primary slot trailer | Result |
|---|---|---|
| magic good, `image_ok` unset | | TEST: swap, run once, revert on the next boot unless confirmed |
| magic good, `image_ok` = 0x01 | | PERM: swap for good |
| | magic good, `image_ok` = 0xff, `copy_done` = 0x01 | REVERT: the test image was not confirmed: swap back |
| anything else | | NONE (boot primary), or FAIL / PANIC |

Who writes what: the boot loader writes `copy_done` (and `image_ok` for permanent swaps and
reverts); the running application writes `image_ok` to confirm itself [V S1]. With the revert
options of direct-XIP / RAM-load, the boot loader marks the newest image "selected" by setting
`copy_done` the first time it picks it; if it finds it selected but not confirmed on a later
boot, it erases that image and picks again [V S1].
So MCUboot's trial counter is one bit per image, stored in the trailer, written by the boot
loader: "tried once". An interrupted swap is resumed from the swap status records [V S1].
Rollback protection: security counter TLV in the protected area, compared with a counter in
trusted non-volatile storage (equal is accepted) [V S1]; the storage must survive power cuts
during an increment and never go down [V S3].

#### 2.4.2 Android: one control block, priority + tries + successful [V S12, S13, S14, S15]

`struct bootloader_control` (32 bytes, kept in the `misc` partition; the legacy structure places
the A/B area after the 2048-byte bootloader message, and the misc layout reserves 2K-16K for the
vendor boot loader) [V S13, S14]:

| Field | Size | Meaning |
|---|---|---|
| `slot_suffix` | 4 bytes | active slot suffix, NUL terminated |
| `magic` | 4 | 0x42414342 |
| `version` | 1 | 1 |
| `nb_slot` / `recovery_tries_remaining` / `merge_status` | 3 bits each | number of slots; tries left for recovery; snapshot merge state |
| `reserved0` | 1 | |
| `slot_info[4]` | 4 x 2 bytes | per slot: `priority` 4 bits (15 highest, 0 = unbootable), `tries_remaining` 3 bits, `successful_boot` 1 bit, `verity_corrupted` 1 bit, 7 reserved bits |
| `reserved1` | 8 | |
| `crc32_le` | 4 | CRC-32 of the preceding 28 bytes |

Android Verified Boot's variant `AvbABData` is also 32 bytes: magic "\0AB0", version 1.0, two
slots of {`priority` 0-15, `tries_remaining` 0-7, `successful_boot`, reserved}, 12 reserved bytes,
CRC-32 of the first 28 bytes, stored big endian [V S15].

Boot loader algorithm (AVB reference flow) [V S15]: load the block (re-initialise it if invalid);
verify each bootable slot and mark a slot unbootable when verification fails; choose the bootable
slot with the highest priority; if that slot is not yet marked successful, decrement
`tries_remaining` and WRITE THE BLOCK BACK before booting.
Update flow [V S12]: mark the target slot unbootable -> write it -> verify by reading back ->
mark it active (in the reference code: highest priority and a fresh try count [M]) -> reboot -> user space marks it successful after
its checks; a slot that never becomes successful runs out of tries and the boot loader switches
back.
Properties [A]: the boot loader writes storage on every unconfirmed boot attempt (at most 7
writes per update); a single copy of the block is a single point of failure, which is why U-Boot
offers a backup copy (`CONFIG_ANDROID_AB_BACKUP_OFFSET=0x1000`) [V S18] and why the reference
flow re-initialises a corrupt block instead of refusing to boot [V S15].
The stored rollback index is raised only from slots that are marked successful: [M] (AVB README
section not reached).

#### 2.4.3 ESP-IDF: two copies of a tiny record, highest valid sequence wins [V S27, S30, S31]

`otadata` partition = two flash sectors (0x2000 bytes); each sector holds one
`esp_ota_select_entry_t` (32 bytes): `ota_seq` u32, `seq_label[20]`, `ota_state` u32, `crc` u32.
The CRC covers ONLY the 4 bytes of `ota_seq` (initial value 0xFFFFFFFF) [V S30, S31], so the
state word can be changed without recomputing it.
An entry is invalid when `ota_seq` is 0xFFFFFFFF, or the state is INVALID or ABORTED, or the CRC
is wrong. Both valid -> the larger `ota_seq` wins (tie -> copy 0); one valid -> that one; none ->
factory app, or the first OTA slot [V S27, S31]. Mapping from `ota_seq` to a slot number:
`(ota_seq - 1) mod number_of_slots` [M].
Each sector is erased and written independently, so a power cut damages at most the copy being
written [V S27].

States (`esp_ota_img_states_t`) [V S27, S30]:

| State | Value | Boot loader behaviour |
|---|---|---|
| NEW | 0x0 | selected once; changed to PENDING_VERIFY at that boot |
| PENDING_VERIFY | 0x1 | if still in this state at the next boot: changed to ABORTED, not selected |
| VALID | 0x2 | selected |
| INVALID | 0x3 | never selected (the app declared itself bad) |
| ABORTED | 0x4 | never selected (no verdict arrived) |
| UNDEFINED | 0xFFFFFFFF | selected (rollback feature not in use) |

The application confirms with `esp_ota_mark_app_valid_cancel_rollback()` or rejects with
`esp_ota_mark_app_invalid_rollback_and_reboot()` [V S27]. One trial boot, one boot-loader write
(NEW -> PENDING_VERIFY). The second-stage boot loader also arms a watchdog (RTC watchdog, default
9 s, `CONFIG_BOOTLOADER_WDT_TIME_MS`) so that an application that never starts leads to a reset
[V S29]. Anti-rollback: `secure_version` in the application description against a unary counter in
eFuse (at most 32 steps on ESP32), raised only after the new application was confirmed [V S27].
The boot loader itself and the partition table are NOT covered by the safe update path [V S27, S29].

#### 2.4.4 Arm PSA firmware update metadata as used by TF-A and U-Boot [V S5, S7, S8, S19]

`struct fwu_metadata` [V S7]: `crc_32`, `version`, `active_index` (bank to boot),
`previous_active_index` (last bank that booted successfully), `metadata_size`, `desc_offset`,
`bank_state[4]`, then optionally a firmware store descriptor with, per image, a type GUID, a
location GUID and per bank an image GUID plus an `accepted` word (bit 0).
Two copies of the metadata are kept on two partitions (primary and backup) [V S8, S19].
Boot [V S5, S8]: read the metadata, boot `active_index`. Bank state ACCEPTED: normal boot and the
trial counter is re-armed. Bank state VALID = trial: a counter is decremented at each boot; when
it runs out the other bank is used. INVALID: other bank.
The counter lives in a register that survives reset (the ST code calls them backup registers and
notes that a tamper event clears them), not in flash [V S8]. A failing trial is retried after a
watchdog reset until the limit; the platform's anti-rollback counter is not raised until the
update is accepted [V S5].
Lesson [A]: this is the cleanest precedent for "try counter in a reset-surviving register, state
in two CRC-protected copies, acceptance by the running system".

#### 2.4.5 U-Boot boot counter [V S16, S17]

Variables: `bootcount` (incremented at each boot, reset by the operating system after a good
start), `bootlimit`, `altbootcmd` (run when the count exceeds the limit), `upgrade_available`
(counting and saving happen only while it is 1, so that nothing is written in normal operation).
Where the counter can live: a register or memory location (`BOOTCOUNT_GENERIC`, `BOOTCOUNT_MEM`,
SoC-specific RTC registers), RAM, RTC or I2C device, I2C EEPROM, PMIC, SPI flash, the environment
(`BOOTCOUNT_ENV`), a file. Default magic that tags a valid counter: 0xB001C041 [V S17].
Lesson [A]: volatile-but-reset-surviving storage first; flash only as a last resort and then only
while an update is pending.

#### 2.4.6 Selection inside an immutable first stage

| System | Rule | Trial / confirm | Writes by the first stage |
|---|---|---|---|
| Nordic NSIB | higher `fw_info.version` first; tie -> s0 [V S34] | none; a slot that fails validation is permanently invalidated (`valid` word) and the other slot is tried [V S34] | invalidation word; monotonic counter raised BEFORE booting a higher version [V S34] |
| OpenTitan ROM | `security_version`, then major, then minor; tie -> A; must be >= minimum from boot data [V S38] | not in the ROM | none seen in the fetched files |
| OpenTitan boot data | 128-byte entries in two flash info pages; newest = highest `counter`; each entry carries a SHA-256 digest; the previous entry is invalidated by zeroing its `is_valid` word (erased flash = valid), which also breaks its digest [V S39] | carries `min_security_version_*` and the preferred slot of the stage after ROM_EXT [V S39] | who writes it is not stated in the fetched files |
| RP2350 ROM | the "better" IMAGE_DEF of an A/B pair; a "flash update" boot names a partition to prefer; an image flagged "try before you buy" becomes current only if it calls back (`rom_explicit_buy`) [V S25] | one-shot: the try is requested through the reboot call (boot type FLASH_UPDATE = 4), not stored by the ROM in flash; the buy clears the flag in flash (needs a 4 KiB work buffer), may erase the first sector of the other partition when the new image is a downgrade, may raise the OTP rollback version [V S25, S26] | only on the explicit buy, requested by the running image |
| STM32 dual bank | first word plausible as stack pointer [V S40 Fig. 51] | none | none |
| TF-M BL1_2 | primary slot first, secondary if verification fails [V S11] | none | rollback counter in OTP |

RP2350 also keeps a "boot diagnostic" word per boot: one 16-bit set of flags per slot/partition
(window searched, valid block loop, valid IMAGE_DEF, considered, chosen, key matched, hash
checked, verified, image launched, ...) that survives a watchdog reboot and can be read later
[V S25, S26]. That is cheap and very useful when a device does not boot in the field.

#### 2.4.7 Comparison [A]

| Scheme | Persistent state | Who writes during a trial | Survives power cut at any time? | Flash wear | Code in first stage |
|---|---|---|---|---|---|
| Per-slot header, highest valid version wins (NSIB, OpenTitan ROM, MCUboot direct-XIP/RAM-load without revert) | none besides the images | nobody | yes if the header is written last and has its own check | none | smallest |
| Same + per-slot verdict word outside the header (MCUboot trailer `image_ok`, NSIB `valid`, RP2350 TBYB flag) | one word per slot | the running image (confirm); first stage only if it must remember "already tried" | yes (program-only transitions; torn write = not confirmed) | 1 small write per update | small |
| Central control block, one copy (Android) | 32 bytes | boot loader at every unconfirmed attempt | only with a backup copy or re-initialisation | up to 7 writes per update | medium (needs write) |
| Central record, two copies with sequence number and CRC (ESP `otadata`, PSA FWU metadata, OpenTitan boot data) | 2 small records | boot loader once per update (ESP) or never (FWU with register counter) | yes: the copy being written may die, the other stays | 1-2 sector writes per update | medium |
| Try counter in a reset-surviving register (U-Boot generic bootcount, ST FWU) | none in flash | boot loader, register only | counter is lost on power loss, which only restarts the count | none | small, but needs such a register |
| One-shot try request passed through the reset (RP2350 flash-update boot, RP2040 watchdog scratch) | none in flash | the updater, before it resets | yes: after a power cut the request is gone and the old image boots | none | small |

Two facts decide between them for a ROM [A]:

- A first stage that writes storage needs erase/program code for every boot medium and makes a ROM
  bug able to destroy data. All the ROM-resident selectors above avoid storing trial state
  themselves or do it with a single word write.
- "Highest valid version wins" protects against torn or corrupted images only. It does NOT protect
  against an image that is intact but does not work. For that, something must distinguish
  "confirmed" from "new", and something must make the try happen at most a bounded number of times.

#### 2.4.8 Where slot selection lives [A, from the cases above]

| Place | Examples | Consequence |
|---|---|---|
| Only in the updatable second stage | ESP32, MCUboot systems, TF-A BL2 with FWU | the second stage itself has one copy and cannot be updated safely (ESP-IDF says so [V S27]) |
| Only in the immutable first stage | RP2350, STM32MP1 FSBL copies | everything, including trial logic, is frozen in ROM |
| In both, same rule | NSIB (B0 picks the MCUboot slot, MCUboot picks the application), OpenTitan (ROM picks ROM_EXT, ROM_EXT picks the owner stage using boot data), TF-M (BL1_2 picks BL2, BL2 picks the application) | the second stage becomes safely updatable; the first stage needs only the simplest rule |

### 2.5 How a first stage decides what to load, and how the next stage can correct it

| Mechanism | Examples | Notes |
|---|---|---|
| Type field inside the image | OpenTitan `identifier` ("OTRE" for the ROM extension, "OTB0" for the stage after it); the ROM accepts only the first [V S37, S38]. RP2350 image-type word: executable/data, CPU, chip, security [V S24]. STM32 header `binary_type` [V S9] | lets one loader refuse an image built for another stage or CPU |
| Fixed location per stage | RP2040: first 256 bytes of flash [V S22]; ESP32: offset 0x1000 [V S29]; STM32MP1: two FSBL places per medium [V S21]; FU540: GPT partition type GUID [V* S46] | the location is frozen with the ROM |
| Strap pins | STM32MP1 BOOT2..0 (000 and 110 recovery, 001 NOR, 010 eMMC, 011 NAND, 101 SD card, 111 SPI NAND) [V S21]; RP2040 flash chip-select pin held low = skip flash boot [V S22 §2.8.1]; FU540 MSEL[3:0] (16 combinations of medium, bus width, or "jump straight to a memory-mapped address") [V* S46 Table 7]; STM32 MCU BOOT0 patterns [V S40 Table 2]; OpenTitan bootstrap strap [V S36] | costs pins; cannot be changed by software, which is the point |
| OTP / option bits | OpenTitan: bootstrap can be disabled, watchdog threshold and alert configuration come from OTP [V S36]; RP2350: the USB/UART loader can be disabled [V S23]; STM32 option bits take part in most activation patterns, some of which also test "main flash empty" [V S40 Table 2]; STM32MP1: key hash and monotonic counter [V S9] | the only way to change ROM policy after tape-out |
| Request left by the previous run in reset-surviving storage | RP2040 "watchdog boot": scratch register 4 = 0xb007c0d3, scratch 5 = entry XOR -0xb007c0d3 (0x4ff83f2d), scratch 6 = stack pointer, scratch 7 = entry; both checks must match; the ROM clears scratch 4 before it jumps so the request is one-shot [V S22 §2.8.1.1]. RP2350 reboot types NORMAL 0, BOOTSEL 2, RAM_IMAGE 3, FLASH_UPDATE 4, PC_SP 0xd with two parameters [V S25, S26]. ESP-IDF "RTC retain memory" block with a CRC-32 (reboot counter, partition, factory-reset flag) [V S31] | needs no pins and no flash writes |
| Skip a stage that the ROM already replaced | TF-A `RESET_TO_BL2`: when the chip has its own boot ROM, BL1 would only waste memory, so BL2 becomes the first TF-A stage [V S4] | the kw-rtos equivalent: firmware loaded directly by BL0 |

How an updatable stage gets around ROM limitations, as documented:

- RP2040: when a flash chip does not leave continuous-read mode with the ROM's canned exit
  sequence, boot code may install its own exit sequence in SRAM and set up the watchdog scratch
  registers so that a warm boot jumps there first, bypassing the ROM's sequence
  [V S22 §2.8.1.2]. The ROM hook "run pre-loaded RAM code if asked" is what makes that possible.
- RP2040: everything except making the flash readable is left to later code; the datasheet
  names PLL and voltage-regulator set-up as examples [V S22 §2.8.1.3].
- TF-M: BL1_2 may call functions that live in the ROM ("code sharing"), but the OTP is sized so
  that BL1_2 can carry its own copy of any shared function in case the ROM copy has a bug
  [V S11].
- RP2040: ROM functions are found through a lookup table (two-character codes), not at fixed
  addresses, and a ROM version byte sits at address 0x13 [V S22 §2.8.3, Table 164]. Three ROM
  versions exist for three silicon revisions [V S22 §2.8].
- pico-sdk works around an RP2350 ROM bug in the reboot call by changing a delay of 0 to 1 ms in
  the wrapper [V S25]: a ROM bug fixed in the layer above.

### 2.6 Loading into RAM and transferring control

#### 2.6.1 Cortex-M facts

| Fact | Source |
|---|---|
| Reset loads the main stack pointer from vector-table word 0 (two low bits cleared) and the start address from word 1; all entries except word 0 must have bit 0 set (Thumb state) | [V* S44d §B1.5.3, §B1.5.5 `TakeReset()`] |
| Cortex-M0: the vector table is fixed at address 0 | [V* S44a §2.3.4] |
| ARMv6-M: a VTOR is optional; without it the register reads as zero and ignores writes; when present its bit count is implementation defined | [V* S44d §B1.5.3, §B3.2.5] |
| Cortex-M0+: VTOR is optional, at 0xE000ED08, TBLOFF = bits [31:7], bit 7 reads as zero, so the table can move in steps of 256 bytes; use DSB after changing it | [V* S44b §4.3.4 and the "VTOR programming" note of the memory-model chapter] |
| ARMv7-M (M3/M4/M7): VTOR always implemented, 0xE000ED08, TBLOFF = bits [31:7]; one or two top bits may be missing; resets to 0 unless the chip designer set another value | [V* S44e §B3.2.5] |
| Table alignment: at least 32 words; with more than 16 interrupts round the table size up to a power of two (example in the guides: 21 interrupts -> 64 words) | [V* S44c §4.3.4] |
| Cortex-M0 timing used below: `MRS` 4 cycles, load 2, `BX` 3, shift/add 1 | [V S43 Table 3-1] |

Without VTOR (Cortex-M0, or M0+ built without it) there are two known answers:

1. Vector relay in the first stage. Zephyr's `irq_relay.S`: the reset entry points at the real
   reset handler, every other entry of the fixed table (14 system entries and all interrupt
   entries) points at one handler of 7 instructions: read IPSR, multiply by 4, load a RAM variable
   that holds the address of the real vector table, add, load, branch [V S47]. A 6-instruction
   form of the same idea is 20 bytes including its literal [P]; a table for 32 interrupts is
   192 bytes [P]. Added interrupt latency on Cortex-M0: 14 cycles for the 6-instruction form
   [A from S43]. The RAM variable becomes part of the boot ABI: every later stage sets it instead
   of VTOR.
2. Remap by the SoC: the application reserves the start of RAM for a copy of its vector table.
   ST's note for STM32F0 tells the application to relocate its vector table to 0x20000000 and
   reserve 48 words there [V S42 §5]; that the chip is then switched to show RAM at address 0
   through a system-configuration register is [M]. Whether the kw-rtos SoCs can remap is UNKNOWN.

Hand-off sequences that vendors document:

- STM32 ROM "Go" command: put the peripherals used by the loader back to reset values, set the
  main stack pointer from the image, jump to the address stored at image + 4; the image must set
  its own vector table [V S41 §3.5]. The first ROM version (V2.0) did not set the stack pointer;
  V2.1 fixed it [V S41 Table 3].
- RP2040 launch of the second core: three values are handed over: vector table address (for
  VTOR), stack pointer, entry point with the Thumb bit set [V S22 §2.8.2].

Cortex-M7 [A]: if the first stage never enables the caches there is nothing to flush before the
jump. Keeping caches and MPU off in BL0 is the simplest contract.

#### 2.6.2 RISC-V facts

| Fact | Source |
|---|---|
| After reset: machine mode, `mstatus.MIE` = 0, `pc` = implementation-defined reset vector, `mcause` holds an implementation-specific reset cause (0 when causes are not distinguished) | [V* S45, section "Reset"] |
| `mtvec`: BASE in bits [XLEN-1:2] (4-byte aligned), MODE in bits [1:0]: 0 = direct (all traps to BASE), 1 = vectored (interrupts to BASE + 4 x cause); the register must exist but may be read-only | [V* S45, section "Machine Trap-Vector Base-Address Register"] |
| FU540: a 7-word gate ROM jumps according to MSEL; the mask ROM copies the next stage to RAM and branches to it on all harts | [V* S46 §6.1, §6.2] |

A RISC-V image sets its own `mtvec`, stack and global pointer in its entry code, so the first
stage only has to jump with interrupts disabled [A]. A read-only `mtvec` would force a relay
there too; whether that applies is UNKNOWN (core not chosen).

#### 2.6.3 What first stages tell the next stage

| System | Mechanism | Content |
|---|---|---|
| TF-A | up to 4 register arguments per stage; BL1 -> BL2: `arg1` = address of a memory-layout structure, `arg0` = firmware configuration | [V S4] |
| STM32MP15 ROM | "boot context" structure: boot interface (1 SD, 2 eMMC, 3 NAND, 4 SPI NOR, 5 UART, 6 USB, 7 SPI NAND) and instance, authentication status, which FSBL copy was used, SD/eMMC error counters and status, external clock value, pointer to the ROM's ECDSA routine | [V S9]; passed in r0: [M] |
| RP2350 ROM | queried through a ROM call: boot type, booted partition, try/update flags (buy pending 0x1, OTP version applied 0x2, other partition erased 0x4), diagnostic word, the two reboot parameters | [V S25, S26] |
| RP2040 ROM | fixed words in ROM: magic 'M','u',0x01 at 0x10, version at 0x13, 16-bit pointers to a function table, a data table and a lookup helper at 0x14 / 0x16 / 0x18 | [V S22 Table 164] |
| MCUboot | optional shared-data area at a fixed RAM address (`MCUBOOT_SHARED_DATA_BASE/SIZE`): a TLV list with a small header (magic, total length); the default "boot info" set = running slot, maximum application size, boot loader version, recovery mode, signature type | [V S1] |
| ESP-IDF second stage | CRC-protected block in RTC memory | [V S31] |

### 2.7 Raw partition layouts

#### 2.7.1 eMMC

| Fact | Source |
|---|---|
| Two boot partitions, each 128 KB x BOOT_SIZE_MULT, own address space starting at 0; no caching; reads need PARTITION_ACCESS switched with CMD6 | [N emmc-jedec.md §2.5, §5.9] |
| `PARTITION_CONFIG`: boot acknowledge bit, BOOT_PARTITION_ENABLE (0 = not boot enabled, 1 = boot partition 1, 2 = boot partition 2, 7 = user area), PARTITION_ACCESS | [V S20] for the enable values; [N §4.3] for the rest |
| BOOT_BUS_WIDTH 0 = 1 bit (4 in DDR), 1 = 4 bit, 2 = 8 bit; boot mode 0 = SDR legacy timing | [V S20] |
| RST_n function is a write-once field | [V S20] |
| Linux exposes them as `/dev/mmcblkXboot0` and `boot1`, read-only until `force_ro` is cleared; a power-on lock (`ro_lock_until_next_power_on`) exists when the card supports it; permanent lock is deliberately not exposed | [V S48] |
| A ROM that uses plain commands needs CMD0, CMD1, CMD2, CMD3, CMD7, CMD17, and CMD6 (+ busy wait) only to reach a boot partition | [N emmc-jedec.md §6] |
| Boot partitions always keep previously written data safe when a later write is interrupted; in the user area that depends on a one-time setting (WR_REL_SET) | [N emmc-jedec.md §5.14] |
| A single-sector reliable write is atomic (old or new content) | [N emmc-jedec.md §5.14] |

How others lay it out:

- STM32MP1: the first-stage loader goes to the first eMMC boot partition (U-Boot's instructions
  switch access with `mmc partconf 1 1 1 1`, write at block 0, switch back with
  `mmc partconf 1 1 1 0`); the larger second-stage container lives in a GPT partition of the user
  area [V S21]. On SD cards: GPT partitions `fsbl1` (sectors 34-545) and `fsbl2` (546-1057),
  256 KiB each, "fsbl2" being the fail-safe copy [V S21].
- TF-A on ST platforms with A/B: two metadata partitions (found by GUID or by name) and one
  container partition per bank, located through the metadata [V S8].
- Android: the control block is raw data at a fixed offset inside a small `misc` partition, no
  file system [V S14].
- FU540: no fixed offsets at all; the ROM walks the GPT one 512-byte block at a time looking for
  a partition type GUID [V* S46 §6.2]. That costs a GPT parser in ROM.

#### 2.7.2 SPI NOR

| Fact | Source |
|---|---|
| A ROM reads with command 0x03 and a 3-byte address because almost every device supports it; consequence: everything the ROM reads must lie in the first 16 MiB | [V S22 §2.8.1.2]; [V* S46 §6.5.1] |
| FU540's ROM sends reset-enable 0x66 and reset 0x99 before reading | [V* S46 §6.5] |
| A flash left in a stateful mode (32-bit addressing, continuous read) by the running system can make the next boot fail when the chip is not reset together with the SoC; there is no universal software way out | [V S49 `broken-flash-reset`]; [V S22 §2.8.1.2] |
| ESP32 layout: second-stage loader at 0x1000, partition table at 0x8000 (4 KB area, at most 0xC00 bytes of 32-byte entries: magic 0x50AA, type, subtype, offset, size, 16-byte label, flags; an entry with magic 0xEBEB carries an MD5), `otadata` = two 4 KB sectors | [V S29, S30] |
| ST platforms in TF-A: fixed build-time offsets for bank A, bank B and the two metadata copies | [V S8] |
| RP2040: the second stage is the first 256 bytes of the flash | [V S22] |

Observation [A]: ROMs use either a fixed offset (RP2040, ESP32, STM32MP1 raw) or a search for a
tag (FU540 GPT GUID, Nordic's `fw_info` offsets, RP2350 block loop). The partition TABLE is
always read by an updatable stage (ESP-IDF second stage, TF-A BL2), never by a tiny ROM.

### 2.8 Recovery over a serial line

| System | Protocol | Size-relevant details | Source |
|---|---|---|---|
| STM32 ROM (USART) | Host sends 0x7F; the ROM measures the frame with SysTick to find the baud rate (8 data bits, even parity, 1 stop bit; highest tested rate 115200) and answers ACK 0x79 (NACK = 0x1F). Commands are a byte plus its complement: Get 0x00, Get Version 0x01, Get ID 0x02, Read Memory 0x11, Go 0x21, Write Memory 0x31, Erase 0x43, Extended Erase 0x44, Special 0x50 / 0x51, Write Protect 0x63, Write Unprotect 0x73, Readout Protect 0x82, Readout Unprotect 0x92, Get Checksum 0xA1. Data blocks up to 256 bytes, XOR checksum | a complete memory programmer; far more than "download and run" | [V S41] |
| RP2040 ROM | USB mass storage accepting UF2 files (to flash or straight to RAM) + PICOBOOT | USB stack in ROM | [V S22 §2.8] |
| STM32MP1 ROM | UART or USB; the ROM loads a program into RAM, that program writes the storage | ROM itself does not program storage | [V S21] |
| OpenTitan ROM | "bootstrap" entered by strap pins if OTP allows | | [V S36] |
| MCUboot | optional serial recovery entered by a GPIO, a reset-pin pattern, a wait window, or when no application is bootable | runs in the updatable loader | [V S54] |
| XMODEM-CRC | 128-byte blocks, SOH 0x01, EOT 0x04, ACK 0x06, NAK 0x15, CAN 0x18, receiver starts with 'C', CRC-16 polynomial 0x1021 | | [M] |

Measured for kw-rtos [P] (Cortex-M0, without the UART driver itself):
an XMODEM-CRC receiver into RAM is 280 bytes; a raw-stream source that feeds the normal image
file through the normal boot core (no framing, the image's own CRCs catch errors) is 158 bytes.

### 2.9 Typical ROM pitfalls, with evidence

| Pitfall | Evidence | What it argues for |
|---|---|---|
| ROM bugs are permanent | STM32 USART loader history: V2.0 jumped without setting the stack pointer, V3.1 lists a missing NACK that desynchronises the protocol, fixed only in later ROM versions [V S41 Table 3]. STM32C051 ROM V11.0: start-up code resets a flash register and thereby clears the "empty check" flag, so a reset after entering the loader on an empty chip crashes into empty flash; remedy: power cycle or option-byte change [V S40 Table 16]. RP2040 errata E9 and E14 are closed by documentation or software only, for all three silicon revisions [V S22 App. B.1]. TF-M states the mask cost as the reason for BL1_2 [V S11] | smallest possible ROM; an updatable stage directly after it |
| Clock assumptions | RP2040 ROM runs from a ring oscillator, typically 6.5 MHz [V S22 §2.7]; FU540 ROM runs from the external 33.3 MHz clock and keeps SPI at or below 10 MHz, PLLs are set by the next stage [V* S46 §6.2-6.5]; ESP32's ROM runs at less than the configured clock speed and without all flash modes [V S29]; STM32 loaders have per-device start-up times and external-oscillator time-outs [V S40 Table 240] | no PLL in ROM; all delays and baud rates derived from the reset clock; budget boot time at that clock (section 2.3.1) |
| Storage compatibility | RP2040: the ROM is immutable, so it goes for compatibility, not speed: standard read command only [V S22 §2.8.1.2]; FU540 bit-bangs SPI in several modes [V* S46 §6.5] | 1-bit, slowest standard mode in ROM; speed-ups in BL1 |
| Supply and I/O voltage | RP2040's ROM leaves the voltage regulator to later code [V S22 §2.8.1.3]; the STM32 F2/F4/F7 ROM loaders program flash byte by byte by default because the allowed write width depends on the supply range, and the host has to tell the loader the range through a special memory location [V S40 §4.4] | the ROM must work at reset-default supply and pad settings; everything voltage dependent belongs to BL1 |
| Device state after a warm reset | flash stuck in continuous-read or 4-byte mode [V S22 §2.8.1.2; S49]; eMMC still selected / in a fast mode when only the SoC was reset [N emmc-jedec.md §5.1] | ROM sends the reset sequences first; boards should wire the storage reset pin; a ROM hook for "pre-boot code in RAM" as a last resort |
| Unbounded waits | RP2040 gives the flash about 0.5 s (128 x 4 ms) and then falls back to USB [V S22 §2.8.1.3.1]; eMMC initialisation may legally take 1 s [N emmc-jedec.md §3.8] | every loop bounded; a defined fallback after the bound |
| RAM used by the ROM | STM32 loaders occupy the first kilobytes of RAM and later versions refuse commands that touch them [V S41 Table 3; S40 per-device notes]; images loaded to RAM must be linked above that area [V S41 §3.5] | fixed, documented ROM RAM area; range check on load addresses |
| Peripherals left configured | STM32 "Go" resets the peripherals it used [V S41 §3.5]; the STM32C051 bug above is a de-initialisation that reset too much [V S40] | a written hand-off state; de-initialise only what was touched |
| Size pressure | RP2350's 32 K ROM needed compiler tricks and running Arm code under an emulator on RISC-V to fit [V S23] | features in ROM are never free; reserve space |
| Policy frozen in ROM | watchdog threshold, bootstrap enable and alert settings are read from OTP by OpenTitan's ROM [V S36]; ESP-IDF's 9 s watchdog is in the updatable second stage and configurable [V S29] | time-outs and policies from OTP or from the request/header, not constants |

## 3. Recommendations for kw-rtos

Everything in this section is [A] unless tagged otherwise. It follows `design/FRAME.md` §5 and
says where it adds to it. The prototype in `boot-images-probe/` (`kwimg.h`, `bootcore.c`)
implements sections 3.3-3.5 as far as BL0 needs them; its selection logic passed 20 host
scenarios (bad header, bad payload, unconfirmed image with and without request, revoked image,
rollback floor, authentication hook failure, unreadable slot, torn confirm word, RAM window
limits) and compiles to 660 bytes for Cortex-M0 [P].

### 3.1 Principles

1. BL0 does five things: minimal start-up, pick a stage-1 image, check it, copy it to RAM, jump.
   It never writes storage, has no file system, no partition-table parser, no PLL set-up, no fast
   bus modes. (RP2040 and FU540 ROMs work this way [V S22, V* S46].)
2. One image format and one selection routine, compiled into BL0, BL1, the firmware's update API
   and (as a model) the host tests. BL0 applies it to the BL1 pair, BL1 to the firmware pair.
3. BL1 is loaded whenever a usable BL1 exists. Firmware is loaded directly only when there is no
   usable BL1 AND the firmware image does not demand one.
4. Integrity = CRC-32 (header and payload). Authentication = one hook with reserved space in the
   format. The words "secure boot" are not used anywhere.
5. Policy is data, not ROM code: time-outs, watchdog use, "try this slot once" come from a request
   block, from the image header or from OTP.
6. Every wait in BL0 is bounded and ends in a defined fallback.

Things that become permanent the day the ROM is taped out, and therefore need the most review:

| Permanent item | Section |
|---|---|
| Header fields that BL0 interprets, the head-area layout, the CRC definition | 3.3, 3.4 |
| Slot verdict values and the one-shot request format and location | 3.4 |
| Locations of the four stage-1 slots on each boot medium | 3.8 |
| Hand-off register and memory contract, boot-info layout, relay pointer address (Cortex-M0) | 3.9 |
| RAM that BL0 uses and RAM it promises not to touch | 3.9 |
| UART recovery prompt and stream format; meaning of straps and OTP bits | 3.6, 3.7 |
| ROM version word and ROM service table location | 3.9 |
| Behaviour of the secondary cores between reset and their start | 3.9 |

### 3.2 Boot chain and decisions

```
reset
  BL0: start-up, read strap/OTP, take and clear the boot request
    recovery strap or request.recovery ............ UART recovery (3.6)
    for each boot medium in ROM order:
        BL1 pair  (slot A, slot B)  types accepted: BL1 ........ found -> jump to BL1
        firmware pair (A, B)        types accepted: FIRMWARE without NEEDS_BL1 ... found -> jump
    nothing found ................................. UART recovery if allowed, else halt with a
                                                    slow retry (re-scan every few seconds)
  BL1: full drivers, same selection on the firmware pair, trial bookkeeping, update helpers
  firmware
```

| Question | Answer | Prior art |
|---|---|---|
| How does BL0 tell BL1 from firmware? | `type` byte in the header; each slot pair accepts only its own type | OpenTitan identifier per stage [V S37, S38] |
| Why two pairs instead of one type-agnostic pair? | A product that ships without BL1 can add one later by writing only the (empty) BL1 slots; the firmware slots and their A/B state are untouched | TF-M and NSIB keep the stages in separate slots [V S11, S33] |
| What if both BL1 copies are damaged? | Firmware is loaded directly unless its header has `NEEDS_BL1` (a firmware that relies on BL1's clock/voltage/ROM fixes must not start without it); then recovery | STM32 "unsigned allowed" flag is likewise a property of the image checked against device state [V S9] |
| Can a strap or OTP bit force a path? | Strap: recovery. OTP (if the SoC has any): disable recovery, require authentication, select the boot medium order. No strap for "skip BL1": it would be a way around BL1's fixes | OpenTitan [V S36], RP2350 [V S23] |
| Where does slot selection live? | In both stages, same code. BL0's copy is read-only | 2.4.8 |

### 3.3 Slot layout (same on every medium)

| Offset in slot | Size | Content | Written when |
|---|---|---|---|
| 0x000 | 64 | image header (section 3.4.1) | LAST during an update (commit point) |
| 0x040 | 448 | authentication area: reserved, 0xFF when unused (digest, signature, public key) | with the header |
| 0x200 | 512 | slot state block (section 3.4.2): verdict words, try counter | by the updater (NEW), by the running firmware (CONFIRMED / REVOKED) |
| 0x400 | 3072 | reserved, 0xFF | |
| 0x1000 | payload size | payload, loaded as-is to `load_addr` | FIRST during an update |

Why this shape:

- Header and authentication data share the first 512-byte block: one eMMC block read gives BL0
  everything immutable about the image; writing that one block last makes the image appear
  atomically (single-block writes are the unit the eMMC note recommends for state [N]).
- The state block is a separate 512-byte block so that a torn confirm write cannot damage the
  header, and it is outside every CRC and every future signature so that it can change.
  Precedents: MCUboot's trailer, Nordic's `valid` word, ESP's `ota_state` outside the CRC
  [V S1, S35, S30].
- 4 KB head area = one NOR erase sector: the updater erases it first (image disappears), programs
  the payload sectors, programs the header last. Confirm and revoke only clear bits, so they
  never need an erase.
- The payload starts on a block boundary and is read straight into RAM at its load address: no
  bounce buffer in BL0. The range check must use the length rounded up to the block size (the
  prototype has a test for exactly that).
- `payload_off` is stored in the header (value 0x1000) so that tools are not tied to the constant,
  but BL0 only accepts values >= 0x1000 that are block multiples.

### 3.4 Data structures

#### 3.4.1 Image header v1 (64 bytes, little endian)

| Offset | Size | Field | BL0 uses it for |
|---|---|---|---|
| 0 | 4 | `magic` | reject blank or foreign data (proposed 0x474D494B, bytes "KIMG") |
| 4 | 1 | `hdr_version` = 1 | reject formats it does not know |
| 5 | 1 | `type`: 1 = BL1, 2 = firmware (0 and 0xFF invalid; 3-7 free) | match against the slot pair |
| 6 | 1 | `cpu`: CPU kind the payload was built for; use the SAME enumeration as the module format | refuse an image for another CPU kind |
| 7 | 1 | `flags`: bit 0 authentication data present, bit 1 `NEEDS_BL1`, others reserved (0) | direct-firmware rule; hook |
| 8 | 4 | `payload_size` in bytes | read length; CRC length |
| 12 | 4 | `load_addr` | must be word aligned and inside the RAM window compiled into the loader |
| 16 | 4 | `entry`: Cortex-M = address of the vector table (stack pointer and reset vector are taken from it); RISC-V = address of the first instruction | must lie inside the payload |
| 20 | 4 | `version`: higher = newer; one monotonic number per release | slot preference |
| 24 | 4 | `sec_version`: anti-rollback counter, changes only for security-relevant releases | compared with the hook's floor |
| 28 | 4 | `payload_crc`: CRC-32 of the payload | integrity |
| 32 | 2 | `payload_off`: 0x1000 | where the payload starts |
| 34 | 2 | `auth_size`: bytes used in the authentication area, 0 = none | hook |
| 36 | 24 | reserved, 0. Candidates: minimum version of the previous stage this image needs; product / board id; build id | ignored by BL0 v1 |
| 60 | 4 | `hdr_crc`: CRC-32 of bytes 0-59 | first check after the magic |

CRC-32 = the zlib one (reflected polynomial 0xEDB88320, initial value 0xFFFFFFFF, final
inversion; check value 0xCBF43926 for "123456789"). The repository already uses it in the
module loader and its Python tool uses `zlib.crc32` [L1], so the image tool needs only the
standard library.

Decisions behind the table:

- `version` belongs to the image (it is signed when signatures arrive) and is NOT an install
  counter. That is what MCUboot (direct-XIP / RAM-load), NSIB, OpenTitan and RP2350 do
  [V S1, S34, S38, S25]. Consequence: installing an older release on purpose needs the newer slot
  to be revoked (section 3.5), exactly like RP2350's "erase the other partition on a downgrade"
  and NSIB's invalidation [V S25, S34].
- Two version numbers, as in OpenTitan, ESP-IDF and MCUboot [V S37, S27, S1]: one for
  preference, one as the rollback floor. Merging them (STM32MP15, NSIB) makes every release burn
  monotonic storage.
- The header has its own CRC (most formats in 2.2.7 lack one): a ROM that has no signature to
  fall back on must not trust `payload_size` or `load_addr` from a torn header.
- Fixed offsets, no TLV parser. Growth path: `hdr_version`, the reserved words, and the
  authentication area whose inner format BL0 v1 does not interpret.
- One load region. Code RAM and read-write RAM are separate memories on the target, but an image
  can carry its initialised data inside the code image and copy it in its own start-up code, as
  the linker scripts and start-up code of the baseline commit b9f68d3 already do
  (`kw-rtos/examples/smp_demo/link.ld:24-31`: `.data` placed `> RAM AT > FLASH`;
  `kw-rtos/examples/smp_demo/board_stub.c:95` copies it, on core 0 only). A segment list (ESP
  style) would add a loop and more range checks to BL0 for no need.

#### 3.4.2 Slot state block (at slot offset 0x200)

| Offset | Size | Field | Values |
|---|---|---|---|
| 0 | 4 | `verdict` | 0xFFFFFFFF = NEW (not confirmed), 0x4B4F4B4F = CONFIRMED, 0x00000000 = REVOKED |
| 4 | 4 | `verdict2` | copy of `verdict`; written second |
| 8 | 4 | `tries` | unary counter for BL1: each attempt clears one more bit; 0xFFFFFFFF = none used |
| 12 | 500 | reserved | 0xFF |

Rules:

- Usable without conditions: both words CONFIRMED.
- Usable only when the one-shot request names this slot: both words NEW.
- Anything else (REVOKED, words differ, any other value) = not usable. A torn confirm therefore
  leaves the image "not usable until someone writes the verdict again", never "confirmed".
- All transitions only clear bits (NEW -> CONFIRMED -> REVOKED, NEW -> REVOKED), so on NOR they
  are plain program operations on already-erased words; on eMMC the block is rewritten.
- No CRC in this block, on purpose: a CRC cannot follow bit-clearing updates. The duplicate word
  plays the role of the check.
- BL0 never writes this block. `tries` is for BL1, which can.

#### 3.4.3 One-shot boot request (written by firmware or BL1 before a reset, consumed by BL0)

| Field | Size | Meaning |
|---|---|---|
| `magic` | 4 | marks a valid request |
| `try_slot` | 1 | global slot number to try once (0xFF = none): BL1 A / B, firmware A / B |
| `recovery` | 1 | non-zero: enter UART recovery |
| `wdt_s` | 1 | 0 = leave the watchdog alone; n = arm it for about n seconds before jumping into a trial image |
| reserved | 1 | |
| `check` | 4 | inverted combination of the fields above (or a CRC) |

Location: a SoC scratch register that survives a warm reset if one exists; otherwise a fixed
word group at the top of RAM that no linker script uses. Precedents: RP2040 watchdog scratch
registers with magic and inverted copy, cleared by the ROM before use [V S22 §2.8.1.1]; RP2350
reboot type + parameters [V S25]; ESP-IDF's CRC-protected RTC memory block [V S31]; TF-A/ST and
U-Boot boot counters in reset-surviving registers [V S8, S17].
BL0 copies the request into the boot information, CLEARS it, and only then acts on it. After a
power cycle the request is gone, which is the safe direction.
Whether RAM content survives a warm reset on the target SoCs, and whether a scratch register
exists, is UNKNOWN. Without either, trial boots of BL1 are not available (section 3.5, last rule).

#### 3.4.4 Boot information handed to the next stage (36 bytes, round up to 40)

| Field | Size | Content |
|---|---|---|
| `magic`, `version` | 4 + 1 | identifies the block and its layout |
| `source` | 1 | boot medium: eMMC, SPI NOR, UART recovery |
| `slot` | 1 | global slot number that was loaded |
| `reset_reason` | 1 | SoC-specific code from a hook (power-on, pin, watchdog, software); 0 = unknown |
| `flags` | 4 | bit 0 trial boot (request used), bit 1 direct firmware boot (no BL1), bits for authentication status: none / passed, fell back from a better slot |
| `diag[4]` | 4 x 2 | reject reasons per slot (BL1 A, BL1 B, firmware A, firmware B): read error, magic, header CRC, type, CPU, range, state, payload CRC, authentication, rollback, tried |
| `img_version` | 4 | version of the image being started |
| `rom_version` | 4 | BL0 build identifier |
| `request` | 4 | copy of the consumed request fields |
| `crc` | 4 | CRC-32 of the block |

BL1 passes the block on after filling in the firmware-pair entries and re-sealing it.
Precedents: STM32MP15 boot context [V S9], RP2350 boot info and diagnostic word [V S25, S26],
MCUboot shared data [V S1]. The prototype's block is 32 bytes (no request copy, two 32-bit
diagnostic words); sealing it with magic and CRC costs 40 bytes of code [P].

### 3.5 Selection rule (one routine for both stages)

```
for each of the two slots of the pair:
    read block 0; magic, hdr_version, hdr_crc, type in accepted set, cpu, ranges   -> else skip
    read state block; usable as defined in 3.4.2                                    -> else skip
order: the slot named by the request first; otherwise higher version first; tie -> slot A
for each usable slot in that order:
    read the payload into RAM at load_addr (whole blocks)
    payload CRC, rollback floor hook, authentication hook                           -> else next
    fill boot information; return this slot
return "nothing"
```

Read-only. Costs per boot: 2 block reads per slot + the payload. Record every rejection in
`diag`.

What happens at a power cut or failure, step by step, for an update of slot B while A is the
confirmed image (update order of section 3.6):

| Moment of the power cut / fault | State found at the next boot | Result |
|---|---|---|
| while B's head area is being erased / overwritten | B header invalid or absent | A boots |
| while B's payload is written | B has no header | A boots |
| while B's header block is written | header CRC fails, or header complete | A boots (B is NEW and no request exists) |
| after the header, before the request + reset | B valid, NEW, no request | A boots; the updater sees "trial not started" and asks again |
| reset with request: B's payload is corrupt after all | payload CRC fails | falls through to A in the same boot; `diag` says why |
| B starts but hangs before confirming | request already cleared | next reset (watchdog if `wdt_s` was set, else manual) boots A |
| B works, power fails before the confirm | B still NEW, no request | A boots; the updater may try again (bounded by its own policy or by `tries`) |
| during the confirm write | words differ or partial | B not usable; A boots; a later confirm or re-install repairs it |
| after confirm | B CONFIRMED and newer | B boots; A stays as the fallback if B's storage later decays |
| the newer confirmed image later becomes unreadable | header or payload CRC fails | the other slot boots automatically |

Limits of the rule, stated plainly:

- If the SoC offers no reset-surviving place for the request, NEW images can never be selected by
  BL0. BL1 updates then have to be written as CONFIRMED and are a leap of faith: an intact but
  non-working BL1 with the highest version stops the device until UART recovery. Mitigation in
  that case: BL1 changes must be rare and qualified; the recovery path must stay enabled.
- BL0 cannot count attempts in storage. Bounding repeated trials is the updater's job.
- A firmware trial is handled by BL1, which can do more: use `tries` in storage, arm the watchdog
  itself, and revoke an image after N failed attempts (Android / ESP behaviour [V S15, S27]).
- Only one stage may be on trial at a time (a request names one slot). RP2350 has the same kind
  of restriction [V S25].

### 3.6 Procedures on the firmware side (update API, BL1 helpers)

Install into the inactive slot:

1. Erase / overwrite the 4 KB head area (the old image in that slot disappears; on eMMC write
   zeros to block 0 first).
2. Write the payload from offset 0x1000; read it back and compare the CRC.
3. eMMC only: write the state block with NEW (all 0xFF). On NOR it is already erased.
4. Write block 0 (header + authentication area). This is the commit point.
5. Write the boot request (try this slot, optional watchdog seconds), then reset.
6. In the new image: check the boot information (trial flag, slot), run the product's self-test,
   then confirm: write `verdict`, then `verdict2`.
7. Optional: raise the rollback floor (only after confirm; TF-A, ESP-IDF and AVB all wait for
   acceptance before raising it [V S5, S27], AVB: [M]).

Other operations: revoke (write both verdict words to 0) for a known-bad image or to make an
intentional downgrade the preferred image; `recovery` request to enter the UART loader from
software.

eMMC notes [N emmc-jedec.md §5.14]: keep the cache off; one 512-byte block per logical state
change; boot partitions do not suffer from the "interrupted write damages earlier data" problem.
If power-on write protection of the boot partitions is used, apply it only after the BL1 slot
has been confirmed in that power cycle, otherwise the confirm write is refused.

Flash wear: BL0 none. Per update: one head-area erase, the payload, one header write, one or two
word programs for the confirm, at most N one-bit programs of `tries` in BL1. Nothing is written
on a normal boot (the U-Boot `upgrade_available` idea [V S16]).

UART recovery in BL0: on entry BL0 sends a one-byte prompt, then expects the normal image file
(head area + payload) as a raw byte stream, runs it through the SAME boot core with a
one-slot "stream" source and no state block, and jumps to it in RAM. Nothing is written to
storage by BL0; the downloaded program (normally BL1 or a service firmware) repairs the storage.
This is the STM32MP1 / RP2040 model [V S21, S22]. Cost 158 bytes plus the UART driver [P].
Fixed baud rate (no auto-baud: ST's measurement of a 0x7F frame needs a timer and more code
[V S41]). A full programmer protocol such as ST's 15-command set [V S41] does not belong in a
16 KB ROM.

### 3.7 Hooks (weak functions in BL0; real ones only where the SoC provides the hardware)

| Hook | Default in BL0 | Purpose |
|---|---|---|
| `auth(header, slot, payload_in_RAM)` | returns "ok" (8 bytes together with the next one [P]) | authentication after the copy, before the jump, on the RAM copy (as MCUboot RAM-load and TF-M do [V S1, S11]) |
| `min_sec_version(type)` | 0 | rollback floor from OTP or other monotonic storage |
| `reset_reason()` | 0 | boot information; optional trial policy |
| `boot_request_take()` | reads + clears the RAM/scratch request | 3.4.3 |
| `wdt_arm(seconds)` | nothing | only called when a request asks for it |
| `strap_recovery()`, `otp_policy()` | false / "everything allowed" | 3.2 |

How to leave room for authentication without claiming it:

1. Format: `flags` bit 0, `auth_size`, 448 reserved bytes right after the header (enough for a
   32-byte digest, a 64-byte signature and a 64-byte public key with identifiers). The signed
   message would be bytes 0-59 of the header plus the payload digest; the state block is never
   covered.
2. Code: exactly one call site in the selection routine (already in the prototype). A ROM build
   chooses one implementation: NONE; HASH LOCK (pattern B of 2.3.3: SHA-256 of header + payload
   compared with a digest in OTP, 856 + 80 bytes [P]); or SIGNATURE (pattern A: SHA-256 + P-256
   verification, about 0.9 KB [P] + 3 KB [V S50] + glue, about 2 s per image on a 48 MHz
   Cortex-M0 [V S50]).
3. Trust anchor: only OTP (or the ROM itself) can hold it. Reserve OTP words now if the SoC has
   OTP: mode bits (none / hash lock / signature), one digest or key hash, a rollback counter,
   "recovery disabled". A ROM built with NONE cannot be upgraded to anything else later:
   authentication added in BL1 protects the firmware against accidents and casual tampering but is
   not a root of trust, because BL1 itself is then unauthenticated.
4. Report: boot information says "authentication: none" or "passed".
5. With HASH LOCK the locked BL1 can no longer be updated (its digest is in OTP) unless the OTP
   holds several digest slots. That trades the "BL1 is the updatable buffer" property for
   authenticity, and is a per-product decision.

Recommendation: ROM build with NONE by default and the HASH LOCK code path available as a build
option, because it is small, needs no multiplier and no asymmetric keys. Do not put a signature
verifier into BL0 until the SoC's OTP, clock at reset and debug-port policy are known.

### 3.8 Media layout and the slot table

The four stage-1 slot locations are constants in the ROM, generated from the ROM's devicetree
(FRAME: partition offsets come from the devicetree). Example shapes, all numbers PLACEHOLDERS:

eMMC:

| Location | Content |
|---|---|
| boot partition 1, block 0 | BL1 slot A (head area = 8 blocks, payload from block 8) |
| boot partition 2, block 0 | BL1 slot B |
| user area, fixed block number A (suggest >= 2048 so that a protective MBR/GPT fits below, as on STM32MP1 cards [V S21]) | firmware slot A |
| user area, fixed block number B | firmware slot B |
| rest of the user area | described by BL1's / the firmware's own partition table (file system, data) |

Using the boot partitions costs BL0 a CMD6 with busy wait [N]. If that does not fit, all four
slots can live in the user area at fixed block numbers; the price is the weaker write-interruption
guarantee of the user area on devices with WR_REL_SET bit 0 = 0 [N] and no hardware write
protection for BL1.

SPI NOR (4 KB sectors), everything below 16 MiB because BL0 reads with command 0x03 and 3
address bytes [V S22, V* S46]:

| Offset | Content |
|---|---|
| 0x000000 | BL1 slot A (for example 64 KB) |
| 0x010000 | BL1 slot B |
| 0x020000 | firmware slot A (4 KB head + up to 256 KB payload, rounded up to the erase block) |
| next block boundary | firmware slot B |
| after | file system and data |

No partition table is read by BL0: every known tiny ROM uses fixed places or a tag search, and
tables are read by the updatable stage (2.7.2). BL1 and the firmware use the generated fixed
partition table of FRAME §3 for everything else. If the SoC has OTP, one word may override the
ROM's slot table; otherwise the table is final.

Slot spacing in the ROM table limits the maximum BL1 and firmware size forever; choose it from
the largest code RAM (256 KB) plus the head area, not from today's image size.

### 3.9 Hand-off contract

| Item | Cortex-M | RISC-V |
|---|---|---|
| Argument registers | r0 = address of the boot information, r1 = a magic value | a0 = address of the boot information, a1 = magic |
| Stack | MSP = word 0 of the image's vector table | undefined; the image sets its own |
| Entry | word 1 of the vector table (bit 0 set) | `entry` |
| Interrupts | PRIMASK set; SysTick stopped; all NVIC enables and pending bits cleared | `mstatus.MIE` = 0, `mie` = 0 |
| Vector table | ARMv7-M, or Cortex-M0+ with VTOR: VTOR = image table, then DSB/ISB. Cortex-M0: the ROM table relays through a RAM pointer set to the image table | untouched; the image writes `mtvec` |
| Mode | Thread mode, privileged, main stack | machine mode |
| Caches, MPU / PMP | off | off / reset state |
| Clocks | as after reset (BL0 does not start a PLL); the boot information does not describe clocks | same |
| Peripherals | everything BL0 touched is put back or left in a documented state; the storage device is left initialised and idle (document the state so BL1 can reuse or reset it) | same |

Measured for Cortex-M [P]: jump function 68 bytes (M0), 56 (M3/M7); relay handler 20 bytes;
vector table 192 bytes for 32 interrupt lines.

Further contract items:

- RAM map: BL0's stack, its 512-byte block buffer, the request block and the boot information
  occupy a small fixed area (suggest the top of read-write RAM). Images must not be linked there
  and must read the boot information before they clear memory. ST's loaders show what happens
  otherwise: later ROM versions had to refuse commands that touch the start of RAM, which the
  loader itself uses [V S41 Table 3].
- BL1 placement: BL1 and the firmware both run from code RAM, and BL1 is still executing while
  it loads the firmware. Link BL1 at the top of code RAM and the firmware at the bottom, and let
  the firmware reuse BL1's area afterwards (for example as the module arena). BL1's maximum size
  is then "code RAM minus largest firmware"; with 128 KB code RAM that is tight and must be
  budgeted. TF-A's BL1/BL2 layout does the same kind of split [V S4, S10].
- Cortex-M0 relay pointer: one RAM word at a fixed address holds the address of the active
  vector table. Every stage that takes over interrupts writes it (instead of VTOR). BL0 sets it
  to its own table as the very first action after reset.
- ROM identification and services: a version word and a small table at a fixed ROM address
  (RP2040: magic, version byte, table pointers at 0x10-0x18 [V S22]). BL1 keys workarounds on the
  version. Exporting a few ROM routines (CRC-32, block read, UART byte I/O) through the table
  can save RAM in BL1, but BL1 must be able to live without them (TF-M sizes its storage so that
  shared functions can be replaced [V S11]).
- Secondary cores: all cores leave reset together on the target SoCs. BL0 must send every core
  except one into a low-power wait loop inside the ROM until a later stage gives it a start
  address through an agreed mailbox word, as RP2040 does (core 1 sleeps in ROM; the start
  protocol hands over vector table, stack pointer and entry) [V S22 §2.8.1, §2.8.2]. How a core
  learns its number is SoC-specific and UNKNOWN; without it BL0 cannot be written.

### 3.10 Estimated ROM cost of BL0 (Cortex-M0, bytes)

| Block | Bytes | Basis |
|---|---|---|
| Vector table, 16 + 32 entries | 192 | [P] |
| Vector relay for cores without VTOR | 20 | [P] |
| Boot core: header check, state, choice, RAM load, diagnostics | 660 | [P] (720 on Cortex-M3/M7) |
| CRC-32, 16-entry table | 112 | [P] |
| Default hooks | 8 | [P] |
| Boot information sealing | 40 | [P] |
| Jump | 68 | [P] |
| UART recovery stream source | 158 | [P] |
| **Measured subtotal** | **1,258** | |
| Reset code, stack, data/bss set-up, byte-loop memcpy/memset (the boot core needs memcpy) | 170 | [A] from [N footprint.md §5.3]: 204 bytes measured on M3 for 17 vectors + reset + data/bss init; 22- and 16-byte copy loops |
| Top level: strap / OTP, request take-and-clear, two pairs, media order, failure loop | 250 | [A] |
| Secondary-core parking and mailbox | 60 | [A] |
| Clock / pin / minimal SoC set-up | 400 | [A]; SoC unknown ([N footprint.md] target 500) |
| UART polling driver | 130 | [A]; controller unknown |
| Watchdog arm on request | 50 | [A] |
| ROM version word and service table | 48 | [A] |
| SPI NOR: read path 392 [N, measured on M3] + reset sequence + SPI controller polling | 700 | mixed; controller unknown |
| eMMC: ONE Synopsys host in polling mode + CMD0/1/2/3/7/17 + CMD6 for boot partitions | 2,500 - 4,500 | [A]; [N footprint.md] target 4,500; the largest uncertainty |
| **Estimated subtotal** | **4,300 - 6,300** | |
| **BL0 without authentication** | **about 5.6 - 7.6 KB** | 34 - 46 % of 16,384 |
| + SHA-256 and hash-lock hook | 936 | [P] |
| + P-256 signature verification (p256-m) and glue | about 3,100 | [V S50] 2,960 + [A] |
| **BL0 with hash lock** | about 6.5 - 8.5 KB | |
| **BL0 with signature check** | about 9.6 - 11.6 KB | 59 - 71 % |

Reading the table:

- The boot logic itself (format, A/B, trial gate, recovery, hand-off) is about 1.3 KB measured.
  The ROM budget is decided by the storage drivers, above all the eMMC host.
- Both media plus UART fit with roughly half the ROM free, which is the reserve a ROM should
  keep. If the ROM clock is slow, spend 68 of those bytes on the table CRC (already assumed).
- Numbers are Cortex-M0. Cortex-M3/M4/M7 code is within about 10 % for these files [P]. RISC-V
  could not be compiled here (no compiler installed); FRAME requires the size check on the
  largest-code CPU, so the RISC-V build must be measured before the format is frozen.
- Nothing above was executed on a target. Cycle counts and boot times are estimates.

### 3.11 What BL1 owns (so that BL0 can stay small)

- Clock tree / PLL, supply and pad settings; fast storage modes (wide bus, high speed,
  multi-block reads); its own partition table.
- Re-initialising the storage device from scratch instead of trusting BL0's state.
- The firmware pair: same selection code plus what needs writes: `tries`, revoke after repeated
  failures, arming the watchdog for trials, clearing stale requests.
- Authentication of the firmware if wanted (BL1 has room for a 3-6 KB verifier), with the
  caveat of section 3.7 item 3.
- Workarounds keyed on the ROM version word; replacement of any ROM service that turned out
  wrong.
- Rich recovery / update transports (UART programmer, later others). BL0's recovery only has to
  be good enough to get a BL1 into RAM.
- BL1 must itself be boring: it is the stage whose failure BL0 can only survive through the
  second slot and the trial gate.

### 3.12 Verification ideas

- Host model of a two-slot device (as in `boot-images-probe/host_boot_test.c`) driving the real
  selection source; extend it to: every combination of {absent, torn header, bad payload, NEW,
  CONFIRMED, REVOKED, torn verdict} x {request none / A / B} x version order, for both pairs.
- Power-cut sweep: run the update procedure of 3.6 against the model and cut after every single
  block / word write; after each cut the next boot must select a confirmed, intact image.
- Fault injection in the read function (time-outs, short reads, bit flips) to prove that every
  path ends in "next slot", "recovery" or the bounded retry loop.
- The image tool (Python, standard library, `zlib.crc32`) and the C header must be tested
  against each other with fixed vectors; keep a static assert on the 64-byte size and on the
  offset of `hdr_crc` (the first prototype had the header 4 bytes short, and only the host test
  showed it).
- Size gate for BL0 on every CPU kind in the build, with the eMMC host included.

### 3.13 Relation to `design/FRAME.md` §5

Nothing above contradicts the frame. Additions, each with its cost:

| Addition | Why | Cost |
|---|---|---|
| Per-slot verdict words + one-shot request read by BL0 (BL0 stays read-only) | the frame's "highest valid version wins" cannot survive an intact but broken BL1; this adds a trial gate without storage writes in ROM | about 100 bytes inside the 660 [P]; one extra block read per slot; can be compiled out |
| `NEEDS_BL1` header flag | direct firmware boot must not bypass a BL1 that the product depends on | a few bytes |
| 4 KB head area per slot, state block outside all checks | atomic commit on both media; confirm without erase | 4 KB per slot on the medium |
| Boot information with per-slot reject reasons | field diagnosis; costs almost nothing | 40 bytes + 36-40 bytes of RAM |
| Secondary-core parking in BL0 | all cores start together; not mentioned in the frame | about 60 bytes [A] |
| Hash-lock build option for the authentication hook | the cheapest honest anchor if OTP exists | 936 bytes when enabled [P] |

## 4. Open questions / unverified items

### 4.1 Unknown facts about the target chips that block decisions

| Unknown | Decision that waits for it |
|---|---|
| Boot medium (eMMC, SPI NOR, both) and which Synopsys host is in the ROM | ROM size (2.5-4.5 KB swing), slot table |
| Does the SoC have OTP, how many bits, who may program it | authentication anchor, rollback floor, recovery disable, slot-table override |
| Is there a register, or RAM, that keeps its content through a warm reset; is there a reset-cause register | whether BL0 can offer trial boots of BL1 at all (3.5) |
| Clock at reset and its tolerance; UART controller; watchdog IP | UART recovery baud rate, time-outs, CRC/hash time, `wdt_s` |
| Cortex-M0 SoCs: can RAM be remapped to address 0; Cortex-M0+: is VTOR implemented | relay versus remap (2.6.1) |
| How a core reads its own number; how secondary cores are held and released | BL0 cannot be written without it (3.9) |
| RISC-V core: is `mtvec` writable, which extensions (compressed code), code size of BL0 | 16 KB check on the largest-code CPU; trap hand-off |
| Code RAM split between BL1 and firmware on the 128 KB parts | BL1's maximum size (3.9) |
| Cortex-M0 multiplier option (1 or 32 cycles [V S43]) | time of any future signature check |
| eMMC parts used: boot partition size, erased-memory value, whether RST_n is wired | BL1 slot placement, warm-reset handling |
| Debug-port lock policy | whether any authentication is meaningful |

### 4.2 Statements above that are from memory [M] and were NOT confirmed this session

- STM32MP15 ROM: passes the boot-context address in r0; tries FSBL1 before FSBL2; finds the
  copies on SD cards by GPT names starting with "fsbl" (only a search-result snippet of the ST
  wiki was seen; the wiki itself could not be fetched).
- ESP-IDF: slot index = `(ota_seq - 1) mod slots`; the ESP32 ROM's own serial download mode.
- AVB: stored rollback indexes are raised only from slots marked successful.
- NXP LPC ROM: checksum word at vector offset 0x1C = two's complement of the sum of the first
  seven words. NXP LPC55 / Kinetis header details were seen only in search-result snippets and
  are not used above.
- STM32F0: SRAM is mapped to address 0 through a system-configuration register after the vector
  table was copied to RAM.
- XMODEM control bytes and CRC polynomial.
- RP2350 details that are only in its datasheet (time limit for "buying" a trial image, UART
  boot protocol, layout of key hashes in OTP).

### 4.3 Facts read only through the fetch tool's extraction of a page or raw file

The tool hands back a machine-made extraction, so a transcription error is possible. Status of
the numbers that matter:

| Fact | Cross-check |
|---|---|
| MCUboot header layout, magic 0x96f3b83d, TLV magics 0x6907 / 0x6908, TLV types | two independent fetches (design page S1 and header S2) agree |
| ESP OTA state names and behaviour | documentation S27 and header S30 agree; numeric values only from S30 |
| `bootloader_control`, `AvbABData`, `fwu_metadata`, STM32 header, OpenTitan manifest and boot data, picobin constants, NSIB logic, `otadata` CRC rule | single fetch each; field sums were re-added by me and match the stated total sizes (32, 32, 256, 1024, 128, 32 bytes) |
| p256-m and micro-ecc sizes and timings | single fetch each of the projects' own README; self-reported by the authors, not reproduced here |
| TF-M: LMS about 3 KiB, RSA at least 6.5 KiB, BL1_2 at least 8 KiB | single fetch |

PDF sources (S22, S40, S41, S42, S43) and the sibling-extracted Arm, RISC-V and SiFive documents
were read as plain text and quoted from that text.

### 4.4 Not measured

- No code was executed on a target or in an instruction simulator. All cycle and boot-time
  figures are static estimates.
- No RISC-V build (no compiler on the machine).
- The eMMC host driver and the SPI controller driver do not exist yet; their sizes are the
  biggest part of the estimate and are guesses guided by `understand/footprint.md`.
- The SHA-256 probe is a compact implementation written for this note; its speed was not
  measured, only bounded roughly by counting instructions.
- The prototype in `boot-images-probe/` is a measuring aid: its boot-information struct differs
  from 3.4.4, it handles one slot pair per call, and its UART source has no time-out policy
  beyond a per-byte limit.

### 4.5 Questions for the design panel

1. Keep the trial gate (verdict words + request) in BL0, or ship BL0 with "highest valid version"
   only and accept that a bad BL1 needs UART recovery?
2. BL1 slots in the eMMC boot partitions (needs CMD6 in ROM) or in the user area?
3. Is a 4 KB head area per slot acceptable on the smallest SPI NOR in sight?
4. One 32-bit `version` or major/minor fields? (One number keeps the ROM comparison trivial.)
5. Ship the hash-lock option in the first ROM, or only the call site?
6. UART recovery: enabled by default with an OTP/strap way to disable it, or strap-only?
   Fixed baud rate value?
7. Should BL0 ever arm a watchdog? Proposed: only when the request asks for it.
8. Cortex-M0: vector relay in ROM (14 cycles of extra latency per interrupt [A]) or SoC remap?
9. Export ROM routines (CRC-32, block read, UART) to BL1 through a table, or keep the ROM closed?
10. Where is the CPU-kind enumeration defined so that image header and module format share it?
11. Does the firmware header need a "minimum BL1 version" word next to `NEEDS_BL1`?
