# Synopsys DesignWare Mobile Storage Host Controller (DW MSHC, "dw_mmc") — implementation reference for a driver author

Research notes, phase "Research", hardware IP `dw-mshc`. Written 2026-12-23.
**Adversarially verified 2026-12-23 (phase "Verify"): every source was fetched again as raw text
and every offset, bit position, reset value and procedure step was compared. What was checked,
what was corrected and what is still open is in section 9 ("Verification log").**

**Bottom line.** The Synopsys databook is not public and was not obtained. Everything below comes
from public material that reproduces it: two Altera register headers generated from the IP's
register description (versions 2.40a and 2.70a, read as raw text), the Rockchip RK3308 TRM chapter
(version 2.70a, 71 pages read as raw text, including the Synopsys "application notes"), the
Cyclone V and Arria 10 HPS TRM chapters (read as raw HTML through the documentation portal's
API during verification; their paragraphs marked with a dagger are stated to be Synopsys text),
JEDEC JESD84-B51 for the device side of boot and reset, three open-source drivers (Linux, U-Boot,
TF-A), two vendor bare-metal drivers under BSD licences (Altera HWLIB, NXP SDIF) and the ESP-IDF
and NXP register headers for cross-checks. The register map, every bit field, the
clock/command/data/IDMAC procedures, RST_n reset and the version/FIFO-depth rules are confirmed
in at least two independent raw-text sources; **no wrong offset or bit position was found**.
The eMMC boot-mode *procedure* is now confirmed in raw text too, but it still contains two points
that contradict the register description (section 5.13); they need hardware or the databook to
settle, and Intel states that its own boot ROM never used this mode.

## Tag legend

| Tag | Meaning |
|---|---|
| [V] | Read as raw text in a fetched source (research session, and read again in the verification session unless the verification log says otherwise). The source ID (S1..S14) follows. |
| [V2] | Historical tag of the research phase: "read only through the summarising web-fetch tool" (S4). The verifier fetched the complete S4 chapter as raw HTML (section 9), so every former [V2] fact is now [V] and the tag is no longer used below. |
| [D] | Derived by me from [V] facts (arithmetic, combining statements, or inferred from what a driver relies on). Not stated literally in a source. |
| [A] | My assumption / design suggestion. Not from a source. |
| [M] | From memory, not confirmed in any source this session. |
| UNKNOWN | Not found in any source I could reach. |
| ERRATA? | Sources contradict each other or themselves; both readings are given. |

## Corrections to the task brief (read first)

| Brief said / implied | What the sources say | Src |
|---|---|---|
| FIFO depth can be found from "FIFOTH reset value / HCON" | HCON has **no** FIFO-depth field. Depth = power-on value of FIFOTH.RX_WMark + 1, and only until someone (an earlier boot stage!) rewrites FIFOTH. HCON gives the host bus **word width** (16/32/64), which drivers also use as the FIFO word size. Caution (verifier): two vendor documents list the FIFOTH reset value as 0 although their FIFO is 256 words deep (RK3308, S3) or of size 512 (ESP32-P4, S13; unit not stated there), so the "RX_WMark + 1" rule is confirmed only for the Altera parts (0x3ff, depth 1024) and by the Linux/U-Boot comments. Treat the board description as the primary source of the depth and the register as a fallback. | [V] S1, S2, S3, S5, S6, S13 |
| DES0 bit "FS" | Same bit (bit 3) is called FS in S3/S6/S7 and FD ("first descriptor") in S4/S5. | [V] |
| UHS_REG_EXT, EMMC_DDR_REG, ENABLE_SHIFT listed as if always present | Absent from the 2.40a map (S1). Present in the 2.70a Arria 10 map (S2). RK3308 (also 2.70a) lists only EMMC_DDR_REG. Treat as version/configuration dependent. GPIO (0x58) likewise. | [V] S1, S2, S3 |
| Intel HPS register-map pages as a source | The intel.com HPS pages (TRM and register map) now answer with a 404 redirect. The TRM moved to docs.altera.com; the register map there is a zip download (not downloaded). The same register text was read from Altera's BSD-licensed headers instead. The TRM chapters themselves are available as raw HTML through the portal's open API (`/api/khub/maps/<map>/toc` and `.../topics/<id>/content`); that is how the verifier read S4 and S4b. | research + verification session |
| "interrupt bits" are the same everywhere | Rockchip moves the SDIO interrupt to bit 24 and adds a "data no-busy" interrupt at bit 16 (with inverted mask polarity). Stock IP: SDIO = bits 31:16 (one per card). Bit 13 doubles as "busy clear" in newer versions. | [V] S3, S2, S8 |

---

## 1. Sources

| ID | Title | Number / revision | URL | Read how |
|---|---|---|---|---|
| S1 | Altera SoC abstraction layer header `alt_sdmmc.h` for Cyclone V / Arria V (`soc_cv_av`), "Copyright 2013-2015 Altera Corporation", BSD-3-Clause, generated from the HPS register map. Describes DW MSHC with VERID 0x5342240a (2.40a). | repo `altera-opensource/intel-socfpga-hwlib`, branch `master`, path `armv7a/hwlib/include/soc_cv_av/socal/alt_sdmmc.h` | https://raw.githubusercontent.com/altera-opensource/intel-socfpga-hwlib/master/armv7a/hwlib/include/soc_cv_av/socal/alt_sdmmc.h | **Raw text, complete** (all register and field comment blocks, all register offsets). |
| S2 | Same header for Arria 10 (`soc_a10`). VERID 0x5342270a (2.70a). Text is close to the Synopsys wording (says "DWC_mobile_storage"). | same repo, path `armv7a/hwlib/include/soc_a10/socal/alt_sdmmc.h` | https://raw.githubusercontent.com/altera-opensource/intel-socfpga-hwlib/master/armv7a/hwlib/include/soc_a10/socal/alt_sdmmc.h | **Raw text, complete.** |
| S3 | Rockchip RK3308 Technical Reference Manual Part 2, Chapter 3 "Mobile Storage Host Controller" (function description, register description, application notes). VERID 0x5342270a. | Revision 1.1, Aug 2018 (file `Rockchip RK3308TRM V1.1 Part2-20180810.pdf`), PDF pages 121-191 | https://dl2.radxa.com/rockpis/docs/hw/datasheets/Rockchip%20RK3308TRM%20V1.1%20Part2-20180810.pdf (board vendor's mirror of the Rockchip document) | **Raw text of pages 121-191, complete.** Figures (state machines, descriptor layout, timing diagrams) were NOT seen: text layer only. |
| S4 | Cyclone V Hard Processor System Technical Reference Manual, chapter 15 "SD/MMC Controller" (IP 2.40a). Paragraphs marked with a dagger are declared to be Synopsys-proprietary text used with permission (the declaration itself is printed in S4b). | document ID 683126, version 21.2, dated 2022.11.14 (portal map ID `ptYwFcdyhb16Qfx1Hko~Zw`, part number cv_5v4) | reader: https://docs.altera.com/r/docs/683126/21.2/cyclone-v-hard-processor-system-technical-reference-manual/<section-slug> ; raw HTML: `https://docs.altera.com/api/khub/maps/ptYwFcdyhb16Qfx1Hko~Zw/toc` and `.../topics/<contentId>/content` | Research phase: summarising tool only. **Verification phase: raw HTML of all 143 topics of chapter 15 fetched and converted to text.** Read completely: 15.1-15.3, 15.4.2 (BIU, IDMAC), 15.4.3 up to 15.4.3.1.3, 15.4.3.2 (data path, auto-stop), 15.4.3.3-15.4.3.4, 15.4.4-15.4.5, 15.5.1, 15.5.2.1, 15.5.2.3, 15.5.3-15.5.6, 15.5.7.1-15.5.7.5, 15.5.8.1, 15.5.9, 15.5.12-15.5.14. Not read (SD / SDIO / CE-ATA only): 15.4.3.1.4-9, 15.4.6, 15.5.2.2, 15.5.7.6-7, 15.5.8.2, 15.5.10, 15.5.11. |
| S4b | Arria 10 Hard Processor System Technical Reference Manual, chapter 15 "SD/MMC Controller" (IP 2.70a) | document ID 683711, version 25.3.1, dated 2026.01.16 (portal map ID `hbpTE7Z6sYjRtoc4Bu0Fog`) | same API, `https://docs.altera.com/api/khub/maps/hbpTE7Z6sYjRtoc4Bu0Fog/...` | Raw HTML of the 64 topics; compared with S4 by script. The Synopsys-marked text is the same as in S4 (including both boot procedures); no 2.70a-only behaviour is described in the prose. |
| S5 | Linux kernel `drivers/mmc/host/dw_mmc.h` and `dw_mmc.c` | torvalds/linux `master` on 2026-12-23, GPL-2.0 | https://raw.githubusercontent.com/torvalds/linux/master/drivers/mmc/host/dw_mmc.h , `.../dw_mmc.c` | Raw text; header definitions complete; these functions read: probe, reset, ctrl_reset, send_cmd (clock update), setup_bus, wait_while_busy, prepare_command, start_command, submit_data(_dma), adjust_fifoth, ctrl_thld, idmac init/reset/start/stop/prepare_desc, read/write PIO, interrupt, command_complete, data_complete, hw_reset, init_dma, set_data_timeout. **GPL: no code copied, facts only.** |
| S6 | U-Boot `drivers/mmc/dw_mmc.c`, `include/dwmmc.h`, `include/mmc.h` | u-boot `master` on 2026-12-23, GPL-2.0+ | https://raw.githubusercontent.com/u-boot/u-boot/master/drivers/mmc/dw_mmc.c | Raw text, most functions. **GPL: facts only.** |
| S7 | Trusted Firmware-A `drivers/synopsys/emmc/dw_mmc.c` | TF-A `master`, BSD-3-Clause, (c) 2016-2017 Arm | https://raw.githubusercontent.com/ARM-software/arm-trusted-firmware/master/drivers/synopsys/emmc/dw_mmc.c | Raw text, complete (432 lines). Polling + IDMAC, read-oriented (it builds write commands for CMD24/25 too, but its `write` hook returns at once without waiting for completion): the closest public analogue of a boot-loader driver. It never writes FIFOTH, PLDMND or IDSTS. |
| S8 | ESP-IDF `sdmmc_struct.h` (ESP32 SD/MMC host, 2 slots; its register layout is the DW MSHC layout field for field, [D]) | esp-idf `master`, Apache-2.0 OR MIT | https://raw.githubusercontent.com/espressif/esp-idf/master/components/soc/esp32/register/soc/sdmmc_struct.h | Raw text, complete. Bit-field structs for every register and the descriptor. |
| S9 | Linux `include/linux/mmc/mmc.h` (eMMC opcodes, EXT_CSD indexes) | torvalds/linux `master`, GPL-2.0 | https://raw.githubusercontent.com/torvalds/linux/master/include/linux/mmc/mmc.h | Raw text, grep for constants. Facts only. |
| S10 | Zephyr `drivers/sdhc/CMakeLists.txt`, `Kconfig.sdhc_dwcmshc`, `sdhc_dwcmshc.c`, `dts/bindings/sdhc/snps,dw-mshc.yaml`, `rockchip,rk3588-dwcmshc.yaml`, `alif,dwcmshc.yaml` | zephyr `main` on 2026-12-23, Apache-2.0 | https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/main/drivers/sdhc/CMakeLists.txt (and the same prefix for the other paths) | Raw text (verification phase). |
| S11 | Altera HWLIB bare-metal driver `alt_sdmmc.c` / `alt_sdmmc.h` for Cyclone V and Arria 10 | repo `altera-opensource/intel-socfpga-hwlib`, branch `master`, BSD-3-Clause, (c) Altera | https://raw.githubusercontent.com/altera-opensource/intel-socfpga-hwlib/master/armv7a/hwlib/src/hwmgr/alt_sdmmc.c | Raw text (verification phase): reset, clock, command, FIFO, IDMAC, card-reset functions read. Polling driver, PIO and IDMAC. |
| S12 | NXP MCUXpresso SDK: device header `LPC54628.h` (SDIF register layout and masks) and driver `fsl_sdif.c` / `fsl_sdif.h` | repo `nxp-mcuxpresso/mcux-sdk`, branch `main`, BSD-3-Clause | https://raw.githubusercontent.com/nxp-mcuxpresso/mcux-sdk/main/devices/LPC54628/LPC54628.h , `.../main/drivers/sdif/fsl_sdif.c` | Raw text (verification phase). The SDIF register layout is this IP register for register (CTRL .. BUFADDR, CARDTHRCTL 0x100, BACKENDPWR 0x104, FIFO 0x200): an independent fourth source for every offset and mask. |
| S13 | ESP-IDF `sdmmc_reg.h` for ESP32-P4 (register offsets with field descriptions, bit positions and defaults; wording close to the Synopsys text) | repo `espressif/esp-idf`, branch `master`, Apache-2.0 | https://raw.githubusercontent.com/espressif/esp-idf/master/components/soc/esp32p4/register/hw_ver3/soc/sdmmc_reg.h | Raw text (verification phase): offsets, RST_N, CARDTHRCTL, EMMCDDR, ENSHIFT, BUFFIFO. |
| S14 | JEDEC Standard JESD84-B51, "Embedded Multi-Media Card (e.MMC) Electrical Standard (5.1)" | February 2015, 352 PDF pages | https://archive.org/download/SD-specs/JESD84-B51.pdf (copy on archive.org; jedec.org needs a login) | Text layer extracted with PDFKit (verification phase); read: 6.3.1-6.3.4 (boot), 6.15.7 Table 71 (timing parameters), 6.15.10 Table 73 (H/W reset timing), 7.4.31, 7.4.41, 7.4.45, 7.4.56, 7.4.71, 7.4.83 (EXT_CSD fields). Figures are images and were not read. |

S4 sections fetched in the research phase through the summarising tool (the verifier fetched the
whole chapter again as raw HTML; which sections it read is listed in the S4 row above; no fact
in these notes rests on a section that was only summarised):
registers-locked-out-pending-command-acceptance, interrupt-controller-unit,
interrupt-setting-and-clearing, fifo-buffer, internal-dma-controller (+ -descriptors, -descriptor-address,
-descriptor-fields, -interrupts, -functional-state-machine, buffer-size-calculations),
abort-during-internal-dma-transfer, fatal-bus-error-scenarios, fifo-buffer-overflow-and-underflow,
pbl-and-watermark-levels, load-command-parameters, send-command-and-receive-response, send-response-to-biu,
data-transmit (two sections), single-block-data, multiple-block-data, data-receive (two sections),
multiple-block-data-read, auto-stop (+ MMC and SD tables), non-data-transfer-commands-that-use-data-path,
clock-control-block, response (error detection), voltage-switching, software-and-hardware-restrictions
(+ four sub-sections), power-on-reset-sequence, clock-setup, changing-the-card-clock-frequency,
controller/dma/fifo-buffer-reset-usage, non-data-transfer-commands (+ cmd settings), data-transfer-commands,
confirming-transfer-state, data-transfer-interrupts, single-block-or-multiple-block-read / -write
(+ cmd settings), stream-read-and-write, stop_transmission-cmd12, sending-the-abort-command,
internal-dma-controller-initialization / -transmission-sequences / -reception-sequences,
card-read-threshold (+ guidelines, programming sequence), interrupt-and-error-handling,
booting-operation-for-emmc-and-mmc, boot-operation-by-holding-down-the-cmd-line,
boot-operation-for-emmc-card-device (fetched twice), alternative-boot-operation-for-emmc-card-devices
(fetched twice).

How PDFs were read: the web-fetch tool cannot extract text from PDFs but stores the binary; no PDF
tool is installed, so S3's text layer was extracted with a small pure-Python extractor written for
this session (Flate streams, object streams, WinAnsi and ToUnicode fonts). Table cells come out in
draw order, which was unambiguous for the register tables used here. The verifier extracted S3
(PDF pages 121-191) and S14 again with macOS PDFKit and read the complete S3 chapter a second time.

**Not obtained (so nothing below is taken from them):**

- Synopsys "DesignWare Cores Mobile Storage Host Databook" (proprietary). S2/S3/S4 paraphrase or
  reproduce parts of it.
- JEDEC JESD84 eMMC standards: not fetched in the research phase; the verifier read S14
  (JESD84-B51). JEDEC facts below carry [V] S14 with the section number, or [M] where still unread.
- Intel/Altera HPS register-map HTML (intel.com now 404; docs.altera.com offers a zip, not downloaded).
- ESP32 Technical Reference Manual PDF, Cyclone V handbook PDFs, RK1808 TRM, RK3288/RK3399 TRMs
  (not fetched).

Citation style: "S3 §3.6.4-4" = S3, section 3.6.4 item 4; "S3 T3-1" = S3 Table 3-1; "S1 `cmd`" = the
comment block of that register in S1; "S5 `dw_mci_reset`" = that function in S5.

---

## 2. Overview

### 2.1 What it is, and what it is not

- IP name DWC_mobile_storage; drivers call it dw_mmc / dw-mshc / dwmmc / dwmci. Host for SD, SDIO,
  MMC/eMMC and CE-ATA. [V] S2
- It is **not** an SDHCI controller. Register layout, command model (one CMD register with a
  self-clearing start bit) and DMA (IDMAC descriptors) are its own. The newer Synopsys
  SDHCI-compatible IP is a different controller ("DWC_mshc"); FRAME calls for both drivers.
- Naming hazard: Linux binds this legacy IP to `snps,dw-mshc` (binding
  `synopsys-dw-mshc-common.yaml`, properties `fifo-depth`, `data-addr`, `clock-frequency`). In
  Zephyr the file `dts/bindings/sdhc/snps,dw-mshc.yaml` is something else: it has **no**
  `compatible:` line, its description reads "DWC MSHC", and it is included by
  `rockchip,rk3588-dwcmshc.yaml`, whose driver is `sdhc_dwcmshc*.c`, Kconfig "DWC MSHC SDHCI
  core" = the **SDHCI-compatible** IP. No file in `drivers/sdhc/CMakeLists.txt` is a generic
  driver for this legacy IP.
  Zephyr has two SoC-specific drivers for it: `sdhc_esp32.c` (compatible `espressif,esp32-sdhc-slot`, uses the
  ESP HAL; same register layout as this IP, S8/S13) and `mcux_sdif.c` (compatible
  `nxp,lpc-sdif`, uses NXP's `fsl_sdif` HAL; the SDIF register layout is this IP register for
  register, S12). [V] S10, S12, S13 (verification phase); the Linux binding text is [V] from
  `Documentation/devicetree/bindings/mmc/synopsys-dw-mshc-common.yaml`, torvalds/linux master.

### 2.2 Structure [V] S3 §3.2-3.3, S4

| Block | Clock | Contents |
|---|---|---|
| BIU (bus interface unit) | bus clock `clk` | all registers, interrupt controller, FIFO controller, DMA interface or internal DMAC (IDMAC, AHB master), power/card-detect logic |
| CIU (card interface unit) | `cclk_in` | command path (one-deep command queue), data path, clock divider/enable (`cclk_out` to the card), SDIO interrupt logic |
| FIFO | dual clock | ONE FIFO shared by transmit and receive; depth and width fixed at synthesis |

- Software writes BIU registers; setting CMD.start_cmd hands a snapshot of the "command" registers
  to the CIU. While start_cmd is still 1 those registers are locked (section 4.11). [V] S3 §3.3.1-2
- The CIU accepts one command while another is running (one-deep queue); a third gives HLE. [V] S3 §3.6.4-5
- When the FIFO is full on a read or empty on a write the controller **stops the card clock**
  instead of losing data, and starts a "data starvation" timer (HTO). [V] S3 T3-1, §3.3.2-5
- Handshake cost for accepting a command with the CIU idle: about 3 `clk` + 3 `cclk_in` cycles;
  after a command completes the command path waits 8 card clocks before loading the next. [V] S3 §3.3.1-2, §3.3.2-1

### 2.3 Clocks [V] S3 §3.3.2-5, §3.6.10; S4 clock-control-block

- `cclk_out = cclk_in / (2 * CLKDIV)`; CLKDIV = 0 bypasses the divider (`cclk_out = cclk_in`).
  Division factors 2..510.
- CLKDIV, CLKSRC, CLKENA live in the BIU and reach the CIU **only** through an "update clock
  registers" command (section 5.3).
- The phase-shifted drive and sample clocks (`cclk_in_drv`, `cclk_in_sample`) are generated
  **outside** the IP by SoC logic (Cyclone V: system-manager `drvsel`/`smplsel`, eight steps of
  45 degrees; RK3308: CRU `*_CON0/1` degree and delay-line fields). [V] S3 §3.6.10, S4 §15.4.4 and
  §15.5.2.3.1. For our SoC: UNKNOWN.
  UHS_REG_EXT has phase-control fields in 2.70a (section 4.24); [D] they too can only be outputs
  to SoC clock logic (S2 says so explicitly for the clock-mux field only).
- The SoC may put a fixed divider in front of `cclk_in`: Cyclone V feeds the CIU with
  `sdmmc_clk / 4` (S4 §15.4.4), RK3308 with `cclkin / 2` (S3 §3.6.10). The `cclk_in` rate used in
  the divider arithmetic of 5.3 is the rate **after** that divider. [V]
- The card clock must be disabled through CLKENA before CLKDIV or CLKSRC are changed. [V] S4 §15.4.3.3 (note)

### 2.4 Synthesis-time configuration and where software can see it

| Parameter | Seen through | Cyclone V (2.40a) | Arria 10 (2.70a) | RK3308 (2.70a) | Src |
|---|---|---|---|---|---|
| Version | VERID[15:0] | 0x240a | 0x270a | 0x270a | [V] S1, S2, S3 |
| FIFO depth (words) | power-on FIFOTH.RX_WMark + 1 only (and see the caution in "Corrections to the task brief") | 1024 (FIFOTH reset 0x03ff0000; S4: "4 KB" FIFO) | 1024 | 256 ("256x32" in the feature list; the register table lists FIFOTH reset as 0) | [V] S1, S2, S3 §3.1, S4 §15.1 |
| Host word width (used by drivers as the FIFO item size) | HCON[9:7]: 0 = 16, 1 = 32, 2 = 64 bit. The FIFO width F_DATA_WIDTH is a separate synthesis parameter that HCON does not show; the MSIZE rule in S2/S3 contains the ratio F_DATA_WIDTH / H_DATA_WIDTH, which is 1 on all parts seen. | 32 | 32 | 32 | [V] S1, S2, S3, S5 |
| Number of card slots | HCON[5:1] + 1 | 1 | 1 | 1 per instance | [V] |
| Slave bus | HCON[6]: 0 APB, 1 AHB | APB | APB | AHB (text) | [V] |
| DMA interface | HCON[17:16]: 0 none, 1 DW_DMA, 2 generic DMA, 3 non-DW DMA | 0 | 0 | IDMAC (text) | [V] S1, S3 |
| IDMAC address width | HCON[27]: 0 = 32-bit, 1 = 64-bit descriptors/registers | field undefined | 0 | not listed | [V] S2, S5 |
| Hold register implemented | HCON[22] | 1 | 1 | not stated | [V] |
| Clock dividers | HCON[25:24] + 1 | 1 | 1 | 1 | [V] |
| Area optimized | HCON[26] | 0 | 0 | not stated | [V] |

- HCON[17:16] = 0 literally means "no external DMA interface". Linux treats 0 as "internal DMAC
  present", 1 and 2 as external DMA, 3 as PIO only, and says the databook wording is ambiguous. [V] S5 `dw_mci_init_dma`
- Arria 10 HCON reset value 0x00c43081 decodes to: SD_MMC, 1 card, APB, 32-bit, 13-bit address,
  DMA "none", hold register, one divider. [V] S2 value, [D] decode
- **For the kw-rtos target chip all of these are UNKNOWN**: version, FIFO depth, word width, IDMAC
  presence, 32/64-bit addressing, hold register, base address, IRQ, `cclk_in` rate, where the
  phase controls live.

### 2.5 Versions

| Fact | Src |
|---|---|
| VERID is a hard-wired 32-bit value; drivers use the low 16 bits (0x240a = 2.40a, 0x270a, 0x280a). Cyclone V, Arria 10 and RK3308 read 0x5342xxxx. The ESP32-P4 header prints the default as decimal 1412572938 = 0x5432270a (upper half differs: either a typo there or a different upper half; do not test the upper 16 bits). | [V] S1, S2, S3, S5, S13 |
| Data FIFO is at offset 0x100 for versions below 2.40a and at 0x200 from 2.40a on. Linux allows a per-platform override. U-Boot hard-codes 0x200. | [V] S5 header + probe, S6 |
| CARDTHRCTL (0x100) does not exist before 2.40a (that offset is inside the old FIFO window). | [V] S5 `dw_mci_ctrl_thld` |
| Card *write* threshold (CARDTHRCTL bit 2): a Linux comment dates it to 2.80a, and Linux uses it only for HS400. The ESP32-P4 header lists the same bit (also tied to HS400) and EMMC_DDR_REG bit 31 (HS400) on a core whose VERID default ends in 270a, so do not key these bits on VERID alone. | [V] S5, S13 |
| Busy-clear interrupt enable (CARDTHRCTL bit 1) is in the 2.70a maps (S2, S3) and in the NXP LPC546xx map (S12, version not stated), absent in the 2.40a map (S1). | [V] S2, S3, S12 vs S1 |
| UHS_REG_EXT, EMMC_DDR_REG, ENABLE_SHIFT, GPIO, CTRL card_voltage/enable_od_pullup, STATUS dma_req/dma_ack, HCON[27]: in the 2.70a Arria 10 map, not in the 2.40a Cyclone V map. Whether that is version or Altera's trimming is UNKNOWN. | [V] S1, S2; cause UNKNOWN |
| A complete list of what changed between releases | UNKNOWN |

### 2.6 What the controller does not do (the driver must) [D]

- It does not wait for R1b busy: Command Done comes after the response; DTO comes at the end of the
  last data block even if the card then holds DAT0 low. Poll STATUS.data_busy. [V] S3 T3-1 (DTO row), S5
- It does not retry, does not track card state, does not time out a silent CIU (if `cclk_in` is
  missing, start_cmd never clears): every wait loop needs a software timeout. [D]
- It does not round partial words: FIFO traffic is always whole words (section 5.7).

---

## 3. Register map

All registers are 32 bits wide. Offsets, access and reset values below are [V] from S1 (2.40a) and
S2 (2.70a), cross-checked against S3 (summary table p.142-143), S5 (offset macros) and S8 (struct
order). "Reset" columns: CV = S1, A10 = S2 (`*_RESET` macros), RK = S3 summary.

### 3.1 Map with 32-bit IDMAC addressing (HCON[27] = 0)

| Offset | Name | Access | Reset CV / A10 | Reset RK | Present in | Purpose |
|---|---|---|---|---|---|---|
| 0x000 | CTRL | RW (reset bits self-clear) | 0 | 0 | all | resets, global interrupt enable, DMA select |
| 0x004 | PWREN | RW | 0 | 0 | all | card power enable output, 1 bit per slot |
| 0x008 | CLKDIV | RW, locked | 0 | 0 | all | clock divider(s) |
| 0x00c | CLKSRC | RW, locked | 0 | 0 | all | divider select per slot |
| 0x010 | CLKENA | RW, locked | 0 | 0 | all | card clock enable / low-power |
| 0x014 | TMOUT | RW, locked | 0xffffff40 | 0xffffff40 | all | response and data timeouts |
| 0x018 | CTYPE | RW, locked | 0 | 0 | all | bus width |
| 0x01c | BLKSIZ | RW, locked | 0x200 | 0x200 | all | block size in bytes |
| 0x020 | BYTCNT | RW, locked | 0x200 | 0x200 | all | total bytes of the transfer |
| 0x024 | INTMASK | RW | 0 | 0 | all | interrupt mask (1 = enabled) |
| 0x028 | CMDARG | RW, locked | 0 | 0 | all | command argument |
| 0x02c | CMD | RW, locked | 0x20000000 (use_hold_reg = 1) | 0 | all | command + flags + start |
| 0x030 | RESP0 | RO | 0 | 0 | all | response bits 31:0 |
| 0x034 | RESP1 | RO | 0 | 0 | all | response bits 63:32; also auto-stop response |
| 0x038 | RESP2 | RO | 0 | 0 | all | response bits 95:64 |
| 0x03c | RESP3 | RO | 0 | 0 | all | response bits 127:96 |
| 0x040 | MINTSTS | RO | 0 | 0 | all | RINTSTS and INTMASK |
| 0x044 | RINTSTS | RW, write 1 to clear | 0 | 0 | all | raw interrupt status |
| 0x048 | STATUS | RO | 0x106 (A10) | 0x406 | all | FIFO flags/count, busy, FSM |
| 0x04c | FIFOTH | RW | 0x03ff0000 | listed as 0 | all | watermarks, DMA burst size |
| 0x050 | CDETECT | RO | 1 | listed as 0 | all | card detect input (0 = present) |
| 0x054 | WRTPRT | RO | 1 | listed as 0 | all | write-protect input (1 = protected) |
| 0x058 | GPIO | RW | 0 (A10) | not listed | S2, S5, S8 | general-purpose in/out |
| 0x05c | TCBCNT | RO | 0 | 0 | all | bytes moved between CIU and card |
| 0x060 | TBBCNT | RO | 0 | 0 | all | bytes moved between host/DMA and FIFO |
| 0x064 | DEBNCE | RW | 0x00ffffff | 0x00ffffff | all | card-detect debounce, in `clk` cycles |
| 0x068 | USRID | RW | 0x07967797 | 0x07967797 | all | user ID / scratch |
| 0x06c | VERID | RO | 0x5342240a / 0x5342270a | 0x5342270a | all | version |
| 0x070 | HCON | RO | 0x00c43081 (A10; CV fields give the same [D]) | "configuration dependent" | all | hardware configuration |
| 0x074 | UHS_REG | RW | 0 | 0 | all | 1.8 V select, DDR mode |
| 0x078 | RST_n | RW | 1 | 1 (summary) | all | eMMC hardware reset output |
| 0x07c | reserved | | | | | |
| 0x080 | BMOD | RW | 0 | 0 | IDMAC configs | IDMAC bus mode |
| 0x084 | PLDMND | WO | 0 | 0 | IDMAC | poll demand (any write resumes the IDMAC) |
| 0x088 | DBADDR | RW | 0 | 0 | IDMAC | descriptor list base address |
| 0x08c | IDSTS | RW, write 1 to clear | 0 | 0 | IDMAC | IDMAC status |
| 0x090 | IDINTEN | RW | 0 | 0 | IDMAC | IDMAC interrupt enable |
| 0x094 | DSCADDR | RO | 0 | 0 | IDMAC | current descriptor address |
| 0x098 | BUFADDR | RO | 0 | 0 | IDMAC | current buffer address |
| 0x100 | CARDTHRCTL | RW | 0 | 0 | version >= 2.40a | card read (write) threshold, busy-clear enable |
| 0x104 | BACK_END_POWER | RW | 0 | 0 | S1, S2, S3 | back-end power output, 1 bit per slot |
| 0x108 | UHS_REG_EXT | RW | 0 (A10) | not listed | S2, S5, S8 | 1.2 V select, clock phase controls |
| 0x10c | EMMC_DDR_REG | RW | 0 (A10) | 0 | S2, S3, S5, S8 | eMMC 4.5 start-bit handling (HS400 bit per S5) |
| 0x110 | ENABLE_SHIFT | RW | 0 (A10) | not listed | S2, S5, S8 | phase of the internal enables |
| 0x100.. or 0x200.. | DATA (FIFO) | RW | - | - | all | FIFO window: 0x100 for version < 2.40a, 0x200 otherwise ([V] S5). 0x200 on CV, A10, RK3308 ([V] S1, S2, S3). Several consecutive addresses map to the FIFO so that bursts work ([V] S1 `data`). |

"locked" = cannot be rewritten while CMD.start_cmd is 1 (section 4.11).

### 3.2 Map differences with 64-bit IDMAC addressing (HCON[27] = 1) [V] S5 header, S6

| Offset | Name |
|---|---|
| 0x088 / 0x08c | DBADDRL / DBADDRU |
| 0x090 | IDSTS |
| 0x094 | IDINTEN |
| 0x098 / 0x09c | DSCADDRL / DSCADDRU |
| 0x0a0 / 0x0a4 | BUFADDRL / BUFADDRU |

Bit layouts of IDSTS/IDINTEN are unchanged ([D]: both drivers reuse the same masks). Descriptors
grow to 8 words (section 5.10.1). No vendor manual was read for this mode: driver sources only.

---

## 4. Bit fields

Unless a row says otherwise every field below is [V] in S1 and S2 (and agrees with S3 and S8).
"Multi-slot" fields are shown for slot 0; other slots use the neighbouring bits.

### 4.1 CTRL (0x000)

| Bits | Name | Meaning |
|---|---|---|
| 0 | controller_reset | Write 1: resets the BIU/CIU interface, the CIU and its state machines, CTRL bits abort_read_data / send_irq_response / read_wait, and CMD.start_cmd. Does **not** touch other registers, the DMA interface, the FIFO or pending interrupts. Self-clears after two bus-clock and two `cclk_in` cycles. |
| 1 | fifo_reset | Write 1: resets FIFO pointers and counters. Self-clears when done. |
| 2 | dma_reset | Write 1: resets the DMA interface control logic (ends a DMA transfer at once). Self-clears after two bus clocks. |
| 3 | - | reserved |
| 4 | int_enable | Global enable of the interrupt output. The output is 1 only when this bit is 1 and at least one unmasked RINTSTS bit is set. |
| 5 | dma_enable | Enable DMA transfer mode. Documented as valid for the external-DMA configuration only (S2); undefined in S1 and absent from the NXP map (S12). Linux, U-Boot and TF-A set it **together with bit 25** for IDMAC transfers, and Linux clears it for PIO ([V] S5, S6, S7). The two vendor drivers do **not**: Altera HWLIB and NXP `fsl_sdif` run the IDMAC with bit 25 + BMOD.DE only ([V] S11 `alt_sdmmc_dma_enable`, S12 `SDIF_InternalDMAConfig`). [D] So bit 5 is not needed by the IDMAC itself; setting it where the bit exists is harmless. |
| 6 | read_wait | SDIO read-wait. |
| 7 | send_irq_response | MMC CMD40 interrupt mode exit; self-clears. |
| 8 | abort_read_data | SDIO suspend; self-clears. |
| 9 | send_ccsd | CE-ATA; self-clears; sets Command Done. |
| 10 | send_auto_stop_ccsd | CE-ATA. |
| 11 | ceata_device_interrupt_status | CE-ATA. |
| 15:12 | - | reserved |
| 19:16 | card_voltage_a | Output to an optional regulator port; general-purpose otherwise. S2/S8 only. |
| 23:20 | card_voltage_b | Same. S2/S8 only. |
| 24 | enable_od_pullup | External open-drain pull-up control: the inverted bit drives the `ccmd_od_pullup_en_n` port, and when 1 the CMD output is always driven open-drain (0 or high impedance, never a hard 1). S2/S8; S3 §3.6.4-1 says to set it "for MMC mode" although RK3308's own CTRL table marks bits 24:12 reserved. ERRATA? None of the five drivers read (S5, S6, S7, S11, S12) ever sets this bit, with eMMC or otherwise ([V], verifier grep): leave it 0. |
| 25 | use_internal_dmac | 0 = host moves data through the FIFO window (slave interface); 1 = IDMAC moves data. With the IDMAC enabled the FIFO cannot be accessed through the slave interface ([V] S3 §3.3.3-1). |
| 31:26 | - | reserved |

### 4.2 PWREN (0x004)

| Bits | Name | Meaning |
|---|---|---|
| 0 | power_enable | 1 = power on (slot 0). Drives the `card_power_en` port; optional feature. Wait for the supply ramp before initialising the card. One bit per slot (up to 16). |

### 4.3 CLKDIV (0x008)

| Bits | Name | Meaning |
|---|---|---|
| 7:0 | clk_divider0 | Division = 2 x value; 0 = bypass; 0xff = divide by 510. |
| 15:8, 23:16, 31:24 | clk_divider1..3 | Only when more than one divider was configured (HCON[25:24]). Read-only zero on single-divider builds. |

### 4.4 CLKSRC (0x00c)

| Bits | Name | Meaning |
|---|---|---|
| 1:0 | clk_source (slot 0) | Which divider feeds the slot's clock: 0..3. Two bits per slot. Always 0 on single-divider builds (not implemented in MMC-only builds). |

### 4.5 CLKENA (0x010)

| Bits | Name | Meaning |
|---|---|---|
| 0 | cclk_enable (slot 0) | 1 = card clock on. Bits 15:0 = one per slot. |
| 16 | cclk_low_power (slot 0) | 1 = stop the clock when the card is idle (documented as "idle for at least 8 card clocks"; restarts when a command is loaded). Fine for memory cards, not for SDIO interrupts. Bits 31:16 = one per slot. |

### 4.6 TMOUT (0x014)

| Bits | Name | Reset | Meaning |
|---|---|---|---|
| 7:0 | response_timeout | 0x40 | Response timeout in card clock cycles. |
| 31:8 | data_timeout | 0xffffff | Data read timeout, also the data-starvation (HTO) timeout, in card clock cycles. S2 adds: the counter starts only after the card clock is stopped, and for timeouts around 100 ms or more a software timer should be used with the read-timeout interrupt disabled. |

### 4.7 CTYPE (0x018)

| Bits | Name | Meaning |
|---|---|---|
| 0 | card_width (4-bit) | 0 = 1-bit, 1 = 4-bit. Ignored when bit 16 is set. Bits 15:0 one per slot. |
| 16 | card_width_8 | 1 = 8-bit. Bits 31:16 one per slot. |

Values for slot 0: 1-bit = 0x0, 4-bit = 0x1, 8-bit = 0x10000. [V] S5, S6, S7

### 4.8 BLKSIZ (0x01c), BYTCNT (0x020)

| Register | Bits | Meaning |
|---|---|---|
| BLKSIZ | 15:0 block_size | Block size in bytes (1..65535 per S3 feature list). |
| BYTCNT | 31:0 byte_count | Total bytes; must be a multiple of BLKSIZ for block transfers. 0 = open-ended transfer: the host must end it with a stop/abort command. BYTCNT = BLKSIZ is treated as a single-block transfer. |

### 4.9 INTMASK (0x024), MINTSTS (0x040), RINTSTS (0x044)

Same bit positions in all three. INTMASK: 1 = interrupt enabled, 0 = masked. MINTSTS = RINTSTS
masked by INTMASK (read-only). RINTSTS: bits are latched regardless of the mask; write 1 clears,
write 0 leaves. [V] S1, S2, S3

| Bit | Name | Set when | Notes |
|---|---|---|---|
| 0 | CD (card detect) | a card was inserted or removed (after debounce) | read CDETECT for the state |
| 1 | RE (response error) | response transmission bit not 0, or command index mismatch, or end bit not 1 | index is not checked for long responses or when check_response_crc = 0 |
| 2 | CMD / "command done" (also abbreviated CD) | command sent and response received (or not expected), **also** with response error, CRC error or timeout | not set for update-clock commands |
| 3 | DTO (data transfer over) | data transfer finished or was terminated | also set on a data read timeout; set at the end of the last block even if the card then signals busy; **never** set if the command got a response timeout |
| 4 | TXDR | during a write: FIFO count <= TX_WMark | level-sensitive: fill the FIFO first, then clear |
| 5 | RXDR | during a read: FIFO count > RX_WMark | level-sensitive: drain first, then clear |
| 6 | RCRC | response CRC7 mismatch (only when check_response_crc = 1) | |
| 7 | DCRC | read block CRC16 mismatch, or negative CRC status after a written block | transfer continues to the end |
| 8 | RTO / BAR | normal: no response start bit within response_timeout (CMD done is set too, no data phase is attempted). Boot mode: boot acknowledge received | |
| 9 | DRTO / BDS | normal: no data start bit within data_timeout (DTO is set too). Boot mode: boot data started | |
| 10 | HTO / Volt_switch_int | FIFO stayed full (read) or empty (write) for data_timeout card clocks with the card clock stopped. Also the CMD11 voltage-switch event | the transfer is only stalled; servicing the FIFO restarts the clock |
| 11 | FRUN | host wrote a full FIFO or read an empty FIFO; with IDMAC: wrong MSIZE / watermark combination | software error |
| 12 | HLE | write to a locked register while start_cmd was pending, or a command could not be loaded (queue full) | reload the command |
| 13 | SBE / BCI | read: a data line lacked the start bit. Write, when CARDTHRCTL.BsyClrIntEn = 1 (2.70a): "busy clear" after the card releases DAT0 following the last block | BCI: [V] S3 T3-1, S8 names the bit `sbi_bci` |
| 14 | ACD (auto command done) | the controller's own stop command (auto-stop) finished; its response is in RESP1 | |
| 15 | EBE | read: end bit of a block not 1. Write: no CRC status start bit within two clocks after a block ("write no CRC") | transfer is terminated. Expected (not an error) for MMC CMD19 |
| 31:16 | SDIO | SDIO interrupt, one bit per slot (bit 16 = slot 0) | level-sensitive |

Vendor variant [V] S3: RK3308 puts the SDIO interrupt at bit 24 and a "data no-busy" interrupt at
bit 16 whose mask bit has inverted polarity (0 = not masked). Do not copy Rockchip masks to
another SoC.

Fine print found by the verifier (all [V], raw text):

- DTO after data errors: the 2.40a text (S4 Table 138) has DTO set also when a start-bit or CRC
  error occurred and on a read data timeout; the 2.70a text (S3 Table 3-1) says that after such
  errors DTO is not guaranteed and that the application must issue CMD12, which does guarantee
  it. Write the driver for the 2.70a wording (never wait for DTO without a software timeout;
  send CMD12 after a data error).
- After a start-bit error on a **read** the data path first lets the data timeout expire and
  only then signals transfer done (S3 §3.3.2-6 "Error Detection", S4 §15.4.3.4.3). For an
  end-bit error the same documents say both things: the "Error Detection" list has the transfer
  terminated and done signalled at once, the "Multiple-Block Data Read" paragraph has the state
  machine wait for the data timeout first (S3 §3.3.2-2, S4 §15.4.3.2.2.3). With
  TMOUT.data_timeout at its maximum that wait is up to 2^24 card clocks (42 s at 400 kHz): do not
  sit waiting for DTO; use a software timeout and the recovery of 5.12.
- "Write no CRC" (no CRC status start bit within two clocks after a written block) is reported
  in bit 15 (EBE) per the interrupt tables of S3 and S4 and per Linux (which treats EBE on a
  write as a missing CRC status). S4's single-block paragraph (§15.4.3.2.1.2) names the `sbe`
  bit for this case; that contradicts its own table and multi-block paragraph: treat it as an
  editing slip.
- RINTSTS bits 8 and 9 in boot mode (BAR, BDS) are cleared by writing 1 to them in RINTSTS, like
  every other bit; both interrupt tables say so explicitly (S3 Table 3-1, S4 Table 138).

### 4.10 CMDARG (0x028)

Bits 31:0 = argument sent with the command.

### 4.11 CMD (0x02c)

| Bit | Name | Mask | Meaning |
|---|---|---|---|
| 5:0 | cmd_index | 0x3f | Command index. |
| 6 | response_expect | 0x40 | 1 = a response is expected. |
| 7 | response_length | 0x80 | 0 = short (48-bit), 1 = long (136-bit). |
| 8 | check_response_crc | 0x100 | 1 = check the response CRC7 (and the echoed index). Clear for responses without a valid CRC (R3). |
| 9 | data_expected | 0x200 | 1 = command has a data phase. |
| 10 | read_write | 0x400 | 0 = read from card, 1 = write to card. |
| 11 | transfer_mode | 0x800 | 0 = block, 1 = stream. |
| 12 | send_auto_stop | 0x1000 | 1 = controller sends CMD12 itself at the end of the data (section 5.9). |
| 13 | wait_prvdata_complete | 0x2000 | 1 = send only after the running data transfer ended; 0 = send at once (status query, stop). |
| 14 | stop_abort_cmd | 0x4000 | 1 = this command stops/aborts the running data transfer (CMD12, SDIO abort, and CMD0/CMD15 issued during a transfer); lets the CIU state machines return to idle. Also used with disable_boot to abort boot mode. |
| 15 | send_initialization | 0x8000 | 1 = send 80 clocks before the command. Use on the first command after power-up. Never in boot modes. |
| 20:16 | card_number | 0x1f0000 | Slot number; 0 on single-slot builds. |
| 21 | update_clock_registers_only | 0x200000 | 1 = no command goes to the card; CLKDIV, CLKSRC, CLKENA are copied into the card clock domain. No Command Done is raised. With 0, the CIU takes CMD, CMDARG, TMOUT, CTYPE, BLKSIZ, BYTCNT. |
| 22 | read_ceata_device | 0x400000 | CE-ATA. |
| 23 | ccs_expected | 0x800000 | CE-ATA. |
| 24 | enable_boot | 0x1000000 | With start_cmd: start **mandatory** boot (controller pulls CMD low). Never together with disable_boot. |
| 25 | expect_boot_ack | 0x2000000 | With enable_boot: expect the boot acknowledge pattern 0-1-0. |
| 26 | disable_boot | 0x4000000 | With start_cmd: terminate boot. |
| 27 | boot_mode | 0x8000000 | 0 = mandatory boot, 1 = alternate boot. |
| 28 | volt_switch | 0x10000000 | Only for SD CMD11. |
| 29 | use_hold_reg | 0x20000000 | 1 = CMD and DATA go to the card through the hold register; 0 = bypass. Section 5.15. |
| 30 | - | | reserved |
| 31 | start_cmd | 0x80000000 | Write 1 to issue. Cleared by hardware when the CIU has taken the command. |

Registers locked while start_cmd = 1: CMD, CMDARG, BYTCNT, BLKSIZ, CLKDIV, CLKENA, CLKSRC, TMOUT,
CTYPE. A write to one of them is ignored and sets RINTSTS.HLE. [V] S3 §3.3.1-2, S4 §15.4.2.2.1

Notes on single fields (verifier):

- cmd_index is 6 bits wide in every register description (S1, S2, S3, S8, S12, S13). Linux's
  header macro `SDMMC_CMD_INDX(n)` masks with 0x1f; the driver does not use that macro (it ORs
  the opcode in directly). Do not copy the 5-bit mask.
- card_number: S1 requires 0, S3 says the single card is number 0, the boot procedures of S4
  say card_number = 0; only S4's three tables of cmd register settings (Tables 154, 156, 158)
  give the value 1 for a one-card system. Use 0.
- The boot procedures of S4 tell the software to clear all remaining CMD bits, which also clears
  use_hold_reg although its reset value is 1 on those parts. Whether a boot command should carry
  use_hold_reg is not discussed anywhere: UNKNOWN, see 5.13.

### 4.12 RESP0..RESP3 (0x030..0x03c)

- Short response: RESP0 = the 32 content bits. Long response: RESP3 bit 31 is the most significant
  bit, RESP0 bit 0 the least significant. [V] S3 §3.6.4-5
- Auto-stop response goes to RESP1; RESP0 keeps the response of the data command. [V] S1, S2
- The registers are documented as "bit[31:0] of response" (RESP0), "bit[63:32]", "bit[95:64]",
  "bit[127:96] of long response" (RESP1..3). [V] S1, S2, S3
- [D] The long response is presented as bits 127:0 **unshifted**: Linux, U-Boot, TF-A, the Altera
  driver and the NXP driver all copy RESP3..0 straight into the generic 128-bit layout (RESP3 =
  most significant word) with no shifting. So CID/CSD fields are at their standard bit numbers,
  with the CRC7/end-bit byte position in RESP0[7:0] (what the controller stores in those 8 bits
  is not documented; nobody uses them). This differs from SDHCI, which drops the low byte. Not
  stated in so many words in a manual: derived from S5 `dw_mci_command_complete`, S6, S7, S11
  `alt_sdmmc_read_long_response`, S12 `SDIF_ReadCommandResponse` (five independent drivers).

### 4.13 STATUS (0x048), read-only

| Bits | Name | Meaning |
|---|---|---|
| 0 | fifo_rx_watermark | FIFO level reached the receive watermark (not qualified by a transfer). |
| 1 | fifo_tx_watermark | FIFO level at or below the transmit watermark (not qualified). Reads 1 after reset. |
| 2 | fifo_empty | 1 = empty. Reads 1 after reset. |
| 3 | fifo_full | 1 = full. |
| 7:4 | command_fsm_states | 0 idle, 1 send init sequence, 2 tx start bit, 3 tx "tx bit", 4 tx index+arg, 5 tx CRC7, 6 tx end bit, 7 rx start bit, 8 rx IRQ response, 9 rx "tx bit", 10 rx index, 11 rx data, 12 rx CRC7, 13 rx end bit, 14 wait NCC, 15 wait command-to-response turnaround. Reads 0 also in "wait for CCS", "send CCSD" and **boot mode**. |
| 8 | data_3_status | Raw DAT3 level (1 = card present when DAT3 detection is used). |
| 9 | data_busy | Inverted raw DAT0: 1 = card holds DAT0 low = busy. |
| 10 | data_state_mc_busy | Data transmit/receive state machine busy. |
| 16:11 | response_index | Index of the last response, including auto-stop. |
| 29:17 | fifo_count | Number of filled FIFO locations (words). |
| 30 | dma_ack | External DMA acknowledge state (S2, S3, S8). |
| 31 | dma_req | External DMA request state (S2, S3, S8). Linux waits for it to drop after a reset when DMA is used. |

ERRATA? The Altera enumeration macros are inverted for some of these bits: S1 gives
`FIFO_FULL_E_FIFOFULL` = 0 and `FIFO_RX_WATERMARK_E_RXWATERMARK` = 0; S2 has corrected fifo_full
(1 = full) but still gives `FIFO_RX_WATERMARK_E_RXWATERMARK` = 0. (Corrected by the verifier:
the research text said S2 was right for both.) The field prose in S1/S2/S3 (bit set = level
reached / FIFO full), the reset values (rx_watermark = 0, full = 0, empty = 1, tx_watermark = 1
on an empty FIFO) and the drivers show 1 = condition true for all four bits: U-Boot waits while
bit 3 is set before pushing and while bit 2 is set before popping (S6 `dwmci_fifo_ready`), and
Altera's own driver compares fifo_full with a literal 1 and carries a to-do remark that the
header macro needs fixing (S11 `alt_sdmmc_fifo_is_full`). Ignore the enumeration names.

Reset value differences [V]: S1/S2 list data_3_status = 1 (0x106); S3 lists data_state_mc_busy = 1
instead (0x406) and notes that bits 8 and 9 follow the data input pins; S13 lists 8, 9 and 10 as
1. Do not test the reset value of STATUS.

### 4.14 FIFOTH (0x04c)

| Bits | Name | Meaning |
|---|---|---|
| 11:0 | TX_WMark | Write direction: request/interrupt when FIFO count <= value. Limit: >= 1. Recommended FIFO_DEPTH / 2. |
| 15:12 | - | reserved |
| 27:16 | RX_WMark | Read direction: request/interrupt when FIFO count > value. Limit: <= FIFO_DEPTH - 2. Recommended FIFO_DEPTH / 2 - 1. **Power-on value = FIFO_DEPTH - 1** ([V] S5, S6 comments; S1/S2 reset 0x3ff with depth 1024; but S3 and S13 list reset 0 for parts whose FIFO is 256 words / size 512, see the caution in 5.1). |
| 30:28 | MSIZE (dw_dma_multiple_transaction_size) | DMA burst size in bus words: 0 = 1, 1 = 4, 2 = 8, 3 = 16, 4 = 32, 5 = 64, 6 = 128, 7 = 256. Mirrored read-only in BMOD.PBL. |
| 31 | - | reserved |

- End-of-transfer behaviour: write direction, the request/interrupt is raised regardless of the
  threshold and the host must push exactly the remaining data; read direction (PIO), **no** RXDR
  for a tail smaller than the threshold: the host drains the rest when it sees DTO. In DMA modes
  the tail is flushed by single transfers before DTO. [V] S2 `fifoth`
- MSIZE must divide both (RX_WMark + 1) and (FIFO_DEPTH - TX_WMark) (word-width ratio 1). [V] S2, S3
- ERRATA (verifier): the enumeration macros that S1 and S2 attach to the MSIZE field
  (`..._TXMSIZE1` = 0, `_TXMSIZE4` = 1, `_TXMSIZEK8` = 2, `_TXMSIZEK16` = 3, `_RXMSIZEK1` = 5,
  `_RXMSIZEK4` = 6, `_RXMSIZE8` = 7, each described as a burst size paired with one watermark)
  are not a usable encoding: values 5..7 are labelled as bursts of 1/4/8 although the field
  encoding is 5 = 64, 6 = 128, 7 = 256 (S2 prose, S3, S5 `mszs[]`, BMOD.PBL table). Use the table
  above; ignore those macro names. The research text took them for the only combinations
  allowed on Cyclone V, which they are not.
- The 16-word example printed in S2/S3 (pairs listed as allowed for depth 16: MSIZE 1 with
  TX 1..15 / RX 0..14; MSIZE 4 with TX 4, 8, 12 / RX 3, 7, 11; MSIZE 8 with TX 4, 8 / RX 7;
  recommended MSIZE 8, TX 8, RX 7). [V] S2, S3. All of them satisfy the divisibility rule except
  "MSIZE 8, TX 4" (16 - 4 = 12 is not a multiple of 8), so either that entry or the rule as
  worded is inexact; [A] stay with pairs that satisfy the rule.

### 4.15 CDETECT (0x050), WRTPRT (0x054), GPIO (0x058)

| Register | Bits | Meaning |
|---|---|---|
| CDETECT | 0 (per slot) card_detect_n | Input level; 0 = card present. |
| WRTPRT | 0 (per slot) write_protect | Input level; 1 = write protected. |
| GPIO | 7:0 gpi (RO), 23:8 gpo (RW) | General-purpose pins; valid only when the core is not "area optimized". S2 only. |

### 4.16 TCBCNT (0x05c), TBBCNT (0x060), DEBNCE (0x064), USRID (0x068), VERID (0x06c)

| Register | Bits | Meaning |
|---|---|---|
| TCBCNT | 31:0 | Bytes transferred between CIU and card for the current transfer. On area-optimized builds read only after the transfer (reads 0 during it). |
| TBBCNT | 31:0 | Bytes transferred between host/DMA memory and the FIFO. |
| DEBNCE | 23:0 | Card-detect debounce in bus-clock cycles (typical 5-25 ms). |
| USRID | 31:0 | Reset 0x07967797 on all three SoCs; writable scratch. |
| VERID | 31:0 | Version; hard-wired. |

### 4.17 HCON (0x070), read-only

| Bits | Name | Encoding | Src |
|---|---|---|---|
| 0 | CARD_TYPE | 0 = MMC only, 1 = SD_MMC | [V] S3 |
| 5:1 | NUM_CARDS - 1 | | [V] |
| 6 | H_BUS_TYPE | 0 = APB, 1 = AHB | [V] S3 |
| 9:7 | H_DATA_WIDTH | 0 = 16, 1 = 32, 2 = 64 bits | [V] S3, S5 |
| 15:10 | H_ADDR_WIDTH - 1 | 8..31 = 9..32 bits | [V] S3 |
| 17:16 | DMA_INTERFACE | 0 = none, 1 = DW_DMA, 2 = GENERIC_DMA, 3 = NON-DW-DMA (see 2.4 for Linux's reading) | [V] S3, S5 |
| 20:18 | GE_DMA_DATA_WIDTH | 0 = 16, 1 = 32, 2 = 64 | [V] S3 |
| 21 | FIFO_RAM_INSIDE | 0 = outside, 1 = inside | [V] S3 |
| 22 | IMPLEMENT_HOLD_REG | 1 = hold register present | [V] |
| 23 | SET_CLK_FALSE_PATH | | [V] |
| 25:24 | NUM_CLK_DIVIDER - 1 | | [V] |
| 26 | AREA_OPTIMIZED | | [V] |
| 27 | ADDR_CONFIG | 0 = 32-bit, 1 = 64-bit IDMAC addressing | [V] S2, S5 |

### 4.18 UHS_REG (0x074)

| Bits | Name | Meaning |
|---|---|---|
| 0 (15:0 per slot) | volt_reg | 0 = 3.3 V, 1 = 1.8 V; an output for an external regulator/level shifter. |
| 16 (31:16 per slot) | ddr_reg | 1 = DDR data transfer mode. |

### 4.19 RST_n (0x078)

| Bits | Name | Meaning |
|---|---|---|
| 0 (15:0 per slot) | card_reset | **1 = active mode (reset released), 0 = reset asserted** (RST_n pin low). Reset value 1. [V] S2; consistent with S5 `dw_mci_hw_reset` (writes 0, waits, writes 1). |

ERRATA? S3's field table says the opposite (0 = active, 1 = reset) and lists reset 0x0 there while
its summary lists 0x1; S3's own procedure (§3.6.8) writes 0 to assert. S1's enumeration names are
also confusing (`CARD_RST_E_ASSERT` = 1 "Active Mode", `E_DEASSERT` = 0 "Not Active Mode").
Use the S2/S5 reading; on a new SoC verify the pad polarity once with a scope.

Evidence collected by the verifier (all [V], raw text):

| Source | What it says or does | Reading |
|---|---|---|
| S2 field text (Synopsys wording) | value 1 = active mode, value 0 = reset; the bit of a card is to be written 0 to reset that card; reset value 1 | 0 = reset asserted |
| S13 ESP32-P4 header | the same definition (1 = active mode, 0 = reset; write 0 to reset card 0); default 1 | 0 = reset asserted |
| S8 ESP32 struct comment | describes the bits as active-low card resets | 0 = reset asserted |
| S5 Linux `dw_mci_hw_reset` | clears bit 0, waits 1-2 us, sets bit 0, waits 200-300 us | 0 = reset asserted |
| S12 NXP `SDIF_AssertHardwareReset` | clears the bit to assert | 0 = reset asserted |
| S3 procedure §3.6.8 | writing 0 asserts RST_n and resets the card | 0 = reset asserted |
| S3 field table | 0 = active mode, 1 = reset; reset value 0 | opposite (contradicts its own summary and procedure) |
| S11 Altera `alt_sdmmc_card_reset` | sets the bit (commented as assert), waits, clears it (commented as deassert) and leaves it 0 | opposite; but Cyclone V routes `sdmmc_rstn_o` only into the FPGA fabric, not to an HPS pin (S4 §15.1 says the external card interface has no reset output; §15.3 lists the signal as FPGA-only), so this code is unlikely to have been observed on a card |

Six against two, and the two are internally inconsistent or hard to observe: 0 = RST_n driven low.

### 4.20 BMOD (0x080)

| Bits | Name | Meaning |
|---|---|---|
| 0 | SWR | Software reset of the IDMAC's internal state; self-clears after one clock. |
| 1 | FB | Fixed burst: 1 = AHB master uses SINGLE/INCR4/INCR8/INCR16; 0 = SINGLE and INCR. |
| 6:2 | DSL | Descriptor skip length: words to skip between two unchained descriptors (dual-buffer structure only). |
| 7 | DE | IDMAC enable. |
| 10:8 | PBL | Read-only mirror of FIFOTH.MSIZE (same encoding). Applies to data, not to descriptor fetches. |

### 4.21 PLDMND (0x084), DBADDR (0x088), DSCADDR (0x094), BUFADDR (0x098)

| Register | Meaning |
|---|---|
| PLDMND | Write-only. Any write makes a suspended IDMAC (it saw OWN = 0) fetch the descriptor again. |
| DBADDR | Address of the first descriptor. The low bits needed for bus-width alignment are ignored and read as 0 (S1 describes the field as bits 31:2). |
| DSCADDR | Read-only: start address of the descriptor currently in use. Cleared on reset. |
| BUFADDR | Read-only: current data buffer address. Cleared on reset. |

### 4.22 IDSTS (0x08c), IDINTEN (0x090)

| Bit | IDSTS (write 1 to clear unless noted) | IDINTEN |
|---|---|---|
| 0 | TI: data transmission finished for a descriptor | enable TI (needs NI) |
| 1 | RI: data reception finished for a descriptor | enable RI (needs NI) |
| 2 | FBE: fatal bus error (AHB error response); the IDMAC stops all bus accesses | enable FBE (needs AI) |
| 3 | reserved | reserved |
| 4 | DU: descriptor unavailable (OWN = 0) | enable DU (needs AI) |
| 5 | CES: card error summary = OR of RINTSTS EBE, RTO, RCRC, SBE, DRTO, DCRC, RE | enable CES. When enabled the IDMAC aborts on a response error; when disabled it does not (S2, S3). |
| 7:6 | reserved | reserved |
| 8 | NIS: normal summary = TI or RI (enabled ones). Sticky: clear it each time. | NI: enables bits 0, 1 |
| 9 | AIS: abnormal summary = FBE or DU (S2, S3; S1 and S4 also list CES). Sticky. | AI: enables bits 2, 4 (S1/S4: also 5) |
| 12:10 | EB (read-only): 1 = host abort during transmission, 2 = host abort during reception; valid with FBE | - |
| 16:13 | FSM (read-only): 0 DMA_IDLE, 1 DMA_SUSPEND, 2 DESC_RD, 3 DESC_CHK, 4 DMA_RD_REQ_WAIT, 5 DMA_WR_REQ_WAIT, 6 DMA_RD, 7 DMA_WR, 8 DESC_CLOSE | - |

- Mask that clears everything: 0x337. [D] (same set as S5 `IDMAC_INT_CLR`)
- The IDMAC interrupt output de-asserts when both summary bits are 0 ([V] S3 §3.3.3
  "Interrupts", S4 §15.4.2.5.7); the controller's final interrupt is the logical OR of the BIU
  interrupt and the IDMAC interrupt ([V] S4 §15.4.2.5.7, a sentence without dagger, i.e. Altera's
  own). IDMAC interrupts are not queued: one interrupt for simultaneous events; scan IDSTS.
- Whether CTRL.int_enable also gates the IDMAC interrupt: UNKNOWN (no source says; every driver
  that uses IDMAC interrupts sets int_enable anyway).
- BMOD.DE cleared in the middle of a DMA transfer has no effect; it takes effect at the next
  data command. BMOD.SWR terminates a transfer at once; do CTRL.dma_reset before SWR. [V] S4 §15.5.9.1

### 4.23 CARDTHRCTL (0x100), BACK_END_POWER (0x104)

| Register | Bits | Name | Meaning | Src |
|---|---|---|---|---|
| CARDTHRCTL | 0 | CardRdThrEn | 1 = start a read only when the FIFO has at least the threshold of free space, so the card clock is not stopped mid-block | [V] S1, S2, S3 |
| CARDTHRCTL | 1 | BsyClrIntEn | 1 = raise the busy-clear interrupt (RINTSTS bit 13) when the card releases busy. Default 0 = legacy polling | [V] S2, S3 |
| CARDTHRCTL | 2 | CardWrThrEn | card write threshold enable; meant for HS400 (S13); present from 2.80a according to a Linux comment (S5) | [V] S5, S8, S13 (vendor register header; no Synopsys-text manual) |
| CARDTHRCTL | 27:16 | CardRdThreshold | threshold in bytes (S8, S5 use the block size). Field width is configuration dependent: 27:16 in S1/S3/S8, 28:16 in S2 (which says the top bit position depends on the FIFO depth and that the largest programmable value is 512), 23:16 in the NXP map (S12), 31:16 in S13. Drivers write it with a 12-bit mask at bit 16. | [V] |
| BACK_END_POWER | 0 (15:0 per slot) | back_end_power | 1 = back-end power to an embedded device; output only | [V] |

### 4.24 UHS_REG_EXT (0x108), EMMC_DDR_REG (0x10c), ENABLE_SHIFT (0x110)

| Register | Bits | Name | Meaning | Src |
|---|---|---|---|---|
| UHS_REG_EXT | 15:0 | MMC_VOLT_REG | 1.2 V select per slot; decode together with UHS_REG.volt_reg | [V] S2 |
| UHS_REG_EXT | 22:16 | CLK_SMPL_PHASE_CTRL | phase/delay select for `cclk_in_sample` (output to SoC clock logic) | [V] S2 |
| UHS_REG_EXT | 29:23 | CLK_DRV_PHASE_CTRL | phase/delay select for `cclk_in_drv` | [V] S2 |
| UHS_REG_EXT | 31:30 | EXT_CLK_MUX_CTRL | selects the `cclk_in` source; the mux is outside the IP | [V] S2 |
| EMMC_DDR_REG | 0 (per slot) | HALF_START_BIT | 1 = start bit may be shorter than one full cycle (eMMC 4.5 and later); 0 for SD | [V] S2, S3 |
| EMMC_DDR_REG | 31 | HS400 | 1 = HS400 mode enabled (S13); Linux has a macro for it | [V] S5 (macro), S13 (field text) |
| ENABLE_SHIFT | 1:0 (per slot) | enable_shift_card | 0 = default phase, 1 = enables shifted to the next rising edge, 2 = next falling edge, 3 = reserved | [V] S2 |

### 4.25 DATA (FIFO window)

One bus-width word per access. Reading pops, writing pushes. Reading an empty FIFO or writing a
full one sets RINTSTS.FRUN. Words are transferred in the CPU's memory byte order: on a
little-endian CPU the first byte on the wire is the least significant byte of the first word.
[V] in driver code, not in a manual: S5 (the FIFO accessors are raw and deliberately leave the
byte order alone), S11 (`alt_sdmmc_fifo_read` / `_write` unpack a partial tail word least
significant byte first), S6/S12 (word buffers copied as they are). The FIFO window is more than
one address wide: every address from 0x200 upwards reaches the same FIFO so that bus bursts work
(S1/S2 `data` register text; S4 §15.5.5 allows writes at any address from 0x200 up to the FIFO
size). All drivers read here use the first address only.

---

## 5. Programming sequences

### 5.1 Identify the controller

1. Read VERID; `ver = VERID & 0xffff`. [V] S5
2. FIFO window offset: `ver < 0x240a ? 0x100 : 0x200`, unless the board description overrides it. [V] S5
3. Read HCON: word width (bits 9:7), DMA interface (17:16), 64-bit IDMAC addressing (27). [V] S5
4. FIFO depth: if this is the first code to touch the controller after power-on,
   `depth = ((FIFOTH >> 16) & 0xfff) + 1`. Otherwise take it from the board description; Linux and
   U-Boot have a `fifo-depth` property for exactly this reason. [V] S5 probe, S6 `dwmci_init_fifo`
   - Verifier's caution: the rule "power-on RX_WMark = FIFO_DEPTH - 1" is a comment in S5/S6 and
     matches the Altera reset value (0x3ff, depth 1024). The RK3308 and ESP32-P4 register tables
     list FIFOTH reset = 0 for FIFOs of 256 words and of size 512 ([V] S3, S13; whether those tables or the
     hardware are right is UNKNOWN), and the upstream RK3308 device tree states the depth
     explicitly (`fifo-depth = <0x100>` on all three controllers, [V] rk3308.dtsi) instead of
     relying on the probe. [A] Make the board description the primary source; accept
     the register value only as a fallback and only if it is plausible (non-zero, depth a power
     of two, depth <= 4096).
   - [D] The maximum depth is 4096 words: RX_WMark is 12 bits (depth - 1 <= 4095) and
     STATUS.fifo_count is 13 bits; S2/S3 point out themselves that the watermark fields are one
     bit narrower than the count field.
   - [D] Consequence for BL0 -> BL1 -> firmware: only BL0 can auto-detect. Either BL0 never changes
     FIFOTH.RX_WMark, or later stages get the depth from the devicetree.
   - [A] Untested idea for a run-time probe: after fifo_reset with no transfer running, push words
     until STATUS.fifo_full and count, then fifo_reset again. Not from any source. (S3 warns that
     write-then-read-back of the FIFO from the host port gives indeterminate data, so only the
     count may be used, never the data.)

### 5.2 Reset and initialisation

Reset bits [V] S1/S2 field text, S3 §3.6.3 and §3.6.4-14, S4 §15.5.1.4 and §15.5.3:

| Action | Do | Then |
|---|---|---|
| Controller reset | CTRL bit 0 = 1 | wait until it reads 0 (needs a running `cclk_in` [D]). CIU state machines restart; FIFO and registers untouched. |
| FIFO reset | CTRL bit 1 = 1 | wait until it reads 0. Required after any data command that did not end properly. |
| DMA reset | CTRL bit 2 = 1 | wait until it reads 0. Make sure the DMA is idle first where possible. |
| All three | CTRL = 0x7 (keeping other bits as wanted) | wait for (CTRL and 0x7) = 0, then clear RINTSTS (write ones) in a **separate** write. |
| IDMAC soft reset | BMOD bit 0 = 1 | self-clears after one clock. |

Notes:

- After a controller reset the CIU's clock settings must be loaded again: Linux always issues an
  update-clock command after a reset. [V] S5 `dw_mci_reset`
- With DMA in use Linux, after the reset bits clear, also waits for STATUS.dma_req = 0 and then
  resets the FIFO once more. [V] S5
- Linux polls each reset for up to 500 ms; U-Boot for 1000 register reads. [V]
- The update-clock command that Linux issues after a reset carries only start_cmd and
  update_clock_registers_only (0x80200000), not wait_prvdata_complete. [V] S5 `dw_mci_reset`
- If start_cmd of an update-clock command does not clear, the CIU is not taking commands; NXP's
  driver then does a controller reset (CTRL bit 0) and retries, three times. [V] S12 `SDIF_SyncClockCommand`
- S4 recommends setting the three reset bits first and then, in a second write, bringing
  RINTSTS back to zero; since RINTSTS is write-1-to-clear that means writing ones. [V] S4 §15.5.3,
  [D] interpretation; Linux writes 0xffffffff at this point.
- Ensure the DMA is idle before dma_reset; S4 warns that the bus interconnect can otherwise be
  left in an undefined state ([D] an AHB master cut off in mid-burst). [V] S4 §15.5.3

Initialisation after power-on (order merged from S3 §3.6.4-1, S4 power-on-reset-sequence, S5 probe,
S6 `dwmci_init`, S7 `dw_init`; every step is [V] in at least one of them):

1. SoC level: enable bus clock and `cclk_in`, release the block reset (at least two cycles of the
   slower clock). SoC-specific: UNKNOWN for our chip.
2. PWREN = 1 if the pin controls card power; wait for the supply ramp.
3. CTRL = 0x7; wait until the three bits clear.
4. RINTSTS = 0xffffffff; INTMASK = 0.
5. TMOUT = 0xffffffff (all three boot-loader-style drivers use the maximum) or a computed value
   (section 5.15).
6. FIFOTH: read depth if allowed (5.1), then write thresholds (5.4).
7. IDMAC builds only: BMOD = SWR (wait for it to clear); IDSTS = 0x337; IDINTEN as needed.
8. CLKENA = 0, CLKSRC = 0, then program the identification clock (<= 400 kHz) with 5.3.
9. CTYPE = 0 (1-bit).
10. Interrupt-driven drivers: INTMASK = wanted bits, then CTRL.int_enable = 1 (clear RINTSTS first).
    Polling drivers can leave INTMASK = 0 and read RINTSTS, which latches regardless of the mask.
11. First command (CMD0) with send_initialization = 1. (Linux sets the flag on the first command
    after power-up; TF-A on every CMD0; U-Boot never sets it. [V] S5, S7, S6)
12. Other one-time values from S3/S4: DEBNCE for 25 ms of bus clock (removable cards only).

The documented order differs slightly from the merged list: S4 §15.5.2.1 and S3 §3.6.4-1 go
power enable, interrupt masks, int_enable (after writing 0xffffffff to RINTSTS), enumerate at
400 kHz, clock setup, then timeouts / debounce / FIFO thresholds. They do not mention the CTRL
reset bits at all (the block comes out of the SoC reset clean); the three reset bits in step 3
are what S5/S6/S7 do ([D] because a previous boot stage may have left the controller in any
state; S11 pulses the SoC-level block reset instead). Typical values named by S4:
response_timeout 0x40, TX_WMark 512 and RX_WMark 511 for the 1024-word FIFO, debounce 25 ms. [V]

### 5.3 Card clock programming

Rules [V] S3 §3.6.3 and §3.6.4-4, S4 §15.5.1.1 and §15.5.2.3.1, S5 `dw_mci_setup_bus`,
S7 `dw_set_clk`, S12 `SDIF_SetCardClock`:

- CLKDIV/CLKSRC may change only while the card clock is disabled (glitch avoidance).
- Each of the three writes below takes effect only through an update-clock command.
- No Command Done is raised for update-clock commands. Completion = start_cmd reads 0.
- If RINTSTS.HLE appears (another command was queued), clear it and repeat the command.

Sequence:

1. Wait for STATUS.data_busy (bit 9) = 0.
2. CLKENA = 0. CMD = 0x80202000 (start_cmd + update_clock_registers_only + wait_prvdata_complete).
   Poll CMD until bit 31 = 0 (with timeout).
3. CLKDIV = div; CLKSRC = 0. CMD = 0x80202000; poll.
4. CLKENA = 0x1 (or 0x10001 to add low-power clock gating for a memory card). CMD = 0x80202000; poll.

Divider: `div = 0` when the target is >= `cclk_in`; otherwise `div = ceil(cclk_in / (2 * target))`,
maximum 255. Resulting rate `cclk_in / (2 * div)`. [V] S5, S6 (same arithmetic for targets below
the source; for a target *above* the source U-Boot's formula yields 1, i.e. half the source rate,
where Linux yields 0), S7 (linear search from 1)
Example: 50 MHz source, 400 kHz target: div = 63, 396.8 kHz. Largest source that can still reach
400 kHz: 204 MHz. [D]

Other observations:

- The value 0x80202000 is [D] from the bit positions; S5 uses exactly these three flags.
- Linux does not set use_hold_reg in update-clock commands. [V] S5
- U-Boot's current code waits for Command Done after an update-clock command inside a bounded
  loop (10000 reads of RINTSTS) and never looks at start_cmd; that contradicts S1/S2/S3/S4 and
  only "works" because the loop gives up. It also issues only two update commands (disable;
  then CLKDIV + CLKSRC + enable together), not the documented three. Do not imitate. [V] S6
  `dwmci_control_clken`, `dwmci_update_div`
- Who follows the documented three-step sequence: Linux, TF-A and NXP ([V] S5, S7, S12). TF-A
  never uses the bypass value 0 (it searches div = 1..255); NXP computes
  `div = (d + 1) / 2` with d = the smallest integer for which `src / d <= target`, which is the
  formula above up to integer rounding.
- S4's Cyclone V variant inserts the SoC steps between "disable" and "set divider": gate the
  source clock in the clock manager, set the drive/sample phase selects in the system manager,
  ungate, then CLKDIV, then enable. I.e. phase/delay controls are changed while both the card
  clock and the source clock are off. [V] S4 §15.5.2.3.1, S11 `alt_sdmmc_card_clk_div_set`
- RK3308 recommends keeping CLKDIV at 0 or 1 ([V] S3 §3.6.4-4); [D] i.e. dividing in the SoC
  clock unit instead.
- 8-bit DDR needs CLKDIV >= 1 and `cclk_in` at twice the card clock. [V] S3 §3.6.7-2

### 5.4 FIFO thresholds

| Use | TX_WMark | RX_WMark | MSIZE | Src |
|---|---|---|---|---|
| Default (PIO, and Linux/U-Boot initial value) | depth / 2 | depth / 2 - 1 | 2 (burst of 8) | [V] S5, S6; S1 gives 512 / 511 for depth 1024 |
| IDMAC, Linux per-transfer choice | depth / 2 | msize - 1 | largest of 256..4 that divides both the block size in words and (depth - TX_WMark); else MSIZE 0 with RX_WMark 1 | [V] S5 `dw_mci_adjust_fifoth` |
| IDMAC with card read threshold | - | burst - 1 | burst that divides the block size in words | [V] S4 §15.5.12.2 (Table 171: block 512 -> burst 1/4/8/16/32/64/128 with RX_WMark 0/3/7/15/31/63/127) |
| Legal pairs | TX/RX watermark >= burst size for every PBL | | | [V] S3 T3-15, S4 Table 144 |
| What other drivers program | NXP: TX 16, RX 15, MSIZE code 1 (burst 4) on LPC546xx (FIFO depth not stated in the files read; the header's FIFO window is 64 words). TF-A: never writes FIFOTH (runs on the reset value). | | | [V] S12, S7 |

FIFOTH for the default: depth 16 -> 0x20070008, 32 -> 0x200f0010, 64 -> 0x201f0020,
128 -> 0x203f0040, 256 -> 0x207f0080, 1024 -> 0x21ff0200. [D]

Do not change FIFOTH during a transfer. [V] S3 §3.6.3

PIO ISR rule from the databook text: on RXDR pop RX_WMark + 1 words; on TXDR push
min(pending, depth - TX_WMark) words. [V] S3 T3-1. Linux and U-Boot instead read STATUS.fifo_count
and move that many words (or depth - count for writes), which also handles the tail. [V] S5, S6

### 5.5 Command without data

[V] S3 §3.6.4-5, S4 §15.5.6.

1. (Data-related commands only) wait for STATUS.data_busy = 0. Linux waits up to 500 ms before
   every command that has wait_prvdata_complete set; U-Boot (500 ms) and TF-A (100000 polls)
   wait before **every** command. [V] S5, S6, S7
2. Clear stale status: RINTSTS = bits you will look at (a polling driver may write 0xffffffff
   when no transfer is active). [V] S6, S7
3. CMDARG = argument.
4. CMD = start_cmd | flags | index (section 5.6).
5. Poll CMD until start_cmd = 0. If RINTSTS.HLE is set instead, clear it and go back to 4.
6. Wait for RINTSTS bit 2 (command done), by polling or interrupt.
7. Read RINTSTS: RTO (bit 8) -> no response; RCRC (bit 6) -> bad CRC (only meaningful when
   requested); RE (bit 1) -> malformed response. None set: response valid.
8. Read RESP0 (short) or RESP3..RESP0 (long). Clear the handled RINTSTS bits.
9. R1b commands: poll STATUS.data_busy until 0 (section 5.11).

Do not change clock registers while a command is executing. [V] S3

How the drivers shorten this (all [V]): Linux polls start_cmd only for update-clock commands
(`mci_send_cmd`); for real commands it writes CMD and waits for the command-done interrupt.
U-Boot and TF-A write CMD and poll RINTSTS for command done without ever looking at start_cmd
or HLE (TF-A treats HLE as an error bit). A polling driver may do the same, but then HLE must be
in its error mask, because a command dropped with HLE never produces command done.

Restriction worth a strict-mode check: once a command has been issued, the only further
commands the CIU accepts are a status query and a stop of the transfer. [V] S4 §15.4.3

### 5.6 CMD register recipes for the eMMC command set

Flag choice follows the documented rules: response_expect unless the command has no response;
response_length for R2; check_response_crc except R3; wait_prvdata_complete = 1 except for
stop and for status queries during a transfer; stop_abort_cmd for CMD12; send_initialization on the
first CMD0. [V] S3 T3-12..T3-14, S4 Tables 154-158. Response types of the opcodes: [V] S9
comments for all rows (0, 1, 2, 3, 6, 7, 8, 9, 12, 13, 16 = R1, 17, 18, 23, 24, 25, 35 = R1,
36 = R1, 38 = R1b; the research text had 16/35/36/38 as [M], the verifier read them in S9).
Hex values are [D] (recomputed by the verifier, all correct) and assume use_hold_reg = 1 and
slot 0.

| Command | Response | Flags besides start_cmd and use_hold_reg | CMD value |
|---|---|---|---|
| CMD0 GO_IDLE (first after power-up) | none | wait, send_initialization | 0xa000a000 |
| CMD0 GO_IDLE (later) | none | wait (add stop_abort_cmd if a transfer is running) | 0xa0002000 |
| CMD1 SEND_OP_COND | R3 | wait, resp | 0xa0002041 |
| CMD2 ALL_SEND_CID | R2 | wait, resp, long, crc | 0xa00021c2 |
| CMD3 SET_RELATIVE_ADDR | R1 | wait, resp, crc | 0xa0002143 |
| CMD6 SWITCH | R1b | wait, resp, crc; then poll busy | 0xa0002146 |
| CMD7 SELECT_CARD | R1 | wait, resp, crc | 0xa0002147 |
| CMD8 SEND_EXT_CSD | R1 + 512 bytes read | wait, resp, crc, data | 0xa0002348 |
| CMD9 SEND_CSD | R2 | wait, resp, long, crc | 0xa00021c9 |
| CMD12 STOP_TRANSMISSION | R1b | resp, crc, stop_abort_cmd, **no** wait | 0xa000414c |
| CMD13 SEND_STATUS | R1 | resp, crc, no wait | 0xa000014d |
| CMD16 SET_BLOCKLEN | R1 | wait, resp, crc | 0xa0002150 |
| CMD17 READ_SINGLE_BLOCK | R1 + data | wait, resp, crc, data | 0xa0002351 |
| CMD18 READ_MULTIPLE_BLOCK | R1 + data | as CMD17; + send_auto_stop if no CMD23 was sent | 0xa0002352 / 0xa0003352 |
| CMD23 SET_BLOCK_COUNT | R1 | wait, resp, crc | 0xa0002157 |
| CMD24 WRITE_BLOCK | R1 + data | wait, resp, crc, data, write | 0xa0002758 |
| CMD25 WRITE_MULTIPLE_BLOCK | R1 + data | as CMD24; + send_auto_stop if no CMD23 was sent | 0xa0002759 / 0xa0003759 |
| CMD35 / CMD36 ERASE_GROUP_START / END | R1 | wait, resp, crc | 0xa0002163 / 0xa0002164 |
| CMD38 ERASE | R1b | wait, resp, crc; then poll busy | 0xa0002166 |

How real drivers set the "wait" flag differs: Linux only on data commands (never on CMD13);
U-Boot on everything except CMD12; TF-A on CMD8/13/17/18/24/25. [V] S5, S6, S7

Other flag habits of the drivers (verifier, [V]): Linux sets stop_abort_cmd on CMD12, CMD0,
CMD15 and the SDIO abort **always**, not only while a transfer runs, and never sets the wait
flag on those. U-Boot never sets send_initialization or send_auto_stop (the MMC layer above it
sends CMD12 itself); TF-A and Linux do not use send_auto_stop either (Linux sends its own stop
command with flags resp + crc + stop_abort_cmd). So auto-stop is exercised by none of the three
open drivers; NXP's driver sets it when its caller asks for "auto CMD12" on a transfer of more
than one block (S12 `SDIF_TransferConfig` path). The CMD18/CMD25 values with send_auto_stop in
the table follow the manuals (S3 T3-2, S4 Table 146). NXP also enables the card read threshold
(= block size) on every read whose block fits its FIFO constant, at any speed. [V] S12

### 5.7 Block read in PIO mode

Documented steps [V] S3 §3.6.4-6/7, S4 §15.5.7.3-15.5.7.4; loop details from S5/S6/S11.

1. Card must be in transfer state and not busy (CMD13 / STATUS.data_busy).
2. CTRL: use_internal_dmac = 0, dma_enable = 0. If the previous transfer ended badly: fifo_reset
   (U-Boot resets the FIFO before every PIO data command).
3. BYTCNT = total bytes; BLKSIZ = block size; (optional) CARDTHRCTL before CMD (5.15).
4. CMDARG = address; CMD = read command.
5. Wait for command done; check RTO/RCRC/RE. **On RTO there is no data phase and DTO never comes.**
6. Loop until all words are read:
   - RINTSTS data errors (DRTO, DCRC, SBE, EBE): see 5.12.
   - RXDR or DTO set: `n = STATUS.fifo_count`; pop min(n, words still expected) words from DATA;
     then clear RXDR (it is level-sensitive: clear after draining).
   - HTO set: the host was too slow; the card clock is stopped. Draining the FIFO resumes the
     transfer; the documentation treats this as recoverable (S4 §15.5.7.4: read
     STATUS.fifo_count and take that many words out of the FIFO).
     Linux and U-Boot treat HTO as a data error; TF-A and the Altera driver do not have it in
     their error masks. Pick one policy ([A]: a polling loop that never sleeps can simply clear
     HTO and go on).
     When the clock was stopped by a full FIFO, read at least two words to restart it. [V] S3 §3.3.2, S4 §15.4.3
7. DTO: read whatever is still in the FIFO (the tail below the threshold raises no RXDR).
8. Clear DTO and command done. If the transfer was open-ended (BYTCNT = 0) or CMD18 without
   auto-stop/CMD23, send CMD12 (5.9).

Word rule: the number of FIFO accesses is ceil(bytes / word size). Reading 15 bytes still means
popping 4 words of a 32-bit FIFO; BYTCNT may still be 15. [V] S3 §3.6.3

Small FIFOs: when the FIFO is smaller than a block (for example 32 words = 128 bytes) the card
clock is stopped mid-block every time the FIFO fills. That is the documented overflow protection
and works at low speed, but (a) every stall risks HTO, and (b) the card-read-threshold feature
cannot help because it needs block size <= FIFO size. [V] S4 §15.5.12.2 and S5 for (b), [D] for
the rest. S4 §15.5.7.4 adds: with the read threshold disabled it is the host's job to read the
FIFO faster than the card fills it, or an overflow may result; and S4 Table 170 has a column on
whether the card clock may be stopped at all, which says **no** whenever the round-trip delay
exceeds half a clock period. Which clock: S3 §3.6.4-15 names half a `cclk_in` period, S4
Table 170 half a period of sdmmc_clk/4 (which is `cclk_in` on that SoC), S4 §15.5.12.1
guideline 4 half a card clock period. With CLKDIV = 0 these are the same; with a divider they
are not, and two of the three
wordings name the CIU source clock, which a large CLKDIV does not slow down. ERRATA? / UNKNOWN
which one the hardware obeys; [A] design for the stricter one (`cclk_in`). [D] Consequence for a
BL0 whose FIFO is smaller than a block (so the threshold feature cannot be used): keep `cclk_in`
itself slow (divide in the SoC clock unit and use CLKDIV 0 or 1, which is also what S3 §3.6.4-4
recommends), or make sure the FIFO never fills (drain faster than the card delivers).
Round-trip delay = clock output delay + card output delay + input delay (S4 footnote 51); the
numbers are SoC and board data: UNKNOWN here.

Driver variants of the loop (verifier, [V]): Linux clears RXDR, drains `fifo_count` words, clears
RXDR again and repeats while RXDR is still set (or, at DTO, while fifo_count is not 0). U-Boot
clears RXDR and DTO *first*, then drains until the expected word count is reached, waiting up to
4 s (20000 x 200 us) each time the FIFO is empty. The Altera driver ignores RXDR entirely: it
waits for "not empty", reads `fifo_count` words, and repeats until all words are in.

### 5.8 Block write in PIO mode

[V] S3 §3.6.4-8, S4 §15.5.7.5.

1. Not busy, transfer state. CTRL as in 5.7; fifo_reset if in doubt.
2. BYTCNT, BLKSIZ, CMDARG.
3. Either pre-fill the FIFO now (the documented order: FIFO data first, then the command, ideally
   starting from a full FIFO), or issue the command first and fill on TXDR (what Linux does).
4. CMD = write command. Data starts two clocks after the response, even on a response error; not
   at all on a response timeout.
5. Loop until all words are pushed: on TXDR (or simply while STATUS.fifo_full = 0) push
   min(remaining, depth - STATUS.fifo_count) words; then clear TXDR. Push **exactly**
   ceil(BYTCNT / word size) words in total, never more.
6. Watch RINTSTS: DCRC (card answered a block with a negative CRC status; the controller keeps
   sending), EBE (no CRC status; transfer terminated), HTO (FIFO empty too long: push data).
7. Wait for DTO. Then wait for STATUS.data_busy = 0 (programming time), then CMD13 to read the
   card's verdict. With send_auto_stop: also wait for ACD (bit 14); stop response is in RESP1.

### 5.9 Stop, abort and auto-stop

When to set send_auto_stop [V] S3 T3-2, S4 Tables 146-148:

| Transfer | BYTCNT | send_auto_stop | Remark |
|---|---|---|---|
| single block read/write | = BLKSIZ | no | BYTCNT = 0 is illegal here |
| multiple block, open-ended | 0 | no | host sends CMD12 |
| multiple block, predefined | n x BLKSIZ | yes | unless CMD23 preceded it on MMC/eMMC: then **no** auto-stop |
| MMC stream | 0 / > 0 | no / yes | 1-bit bus only |
| SDIO multiple block | any | no | |

- While an auto-stop is pending do not issue another command until the stop has gone out and the
  data has finished. To end early send an explicit CMD12; then no auto-stop is generated. [V] S3
- Explicit stop: CMD12 with stop_abort_cmd = 1 and wait_prvdata_complete = 0; it is a non-data
  command. Without stop_abort_cmd the controller does not know the transfer was stopped. [V] S3 §3.6.4-12
- After data errors DTO may or may not appear by itself; sending CMD12 guarantees DTO. [V] S3 T3-1 (DTO row)
- If the card clock is stopped (FIFO empty on write / full on read) the stop command cannot go out
  until the FIFO is serviced. [V] S3 T3-1 (HTO row), §3.3.2

### 5.10 Internal DMA controller (IDMAC)

#### 5.10.1 Descriptor format (32-bit addressing): 4 words, 16 bytes, word-aligned

[V] S3 T3-4, T3-5, T3-7, S4 Tables 139-143, S5, S7, S8, S12. (S3's Table 3-6, which should
describe DES2, is a printing error: it repeats the DES1 table. DES2 = buffer address pointer 1
is [V] from S4 Table 142, S5, S6, S7, S8, S11, S12.)

| Word | Bits | Name | Meaning |
|---|---|---|---|
| DES0 | 31 | OWN | 1 = owned by the IDMAC. Software sets it; the IDMAC clears it when the descriptor is done. |
| DES0 | 30 | CES | Card error summary copied from RINTSTS (EBE, RTO, RCRC, SBE, DRTO, DCRC, RE). |
| DES0 | 5 | ER | End of ring: after this descriptor go back to DBADDR. Dual-buffer structure only. |
| DES0 | 4 | CH | Second address chained: DES3 is the next descriptor's address, not a buffer. BS2 must be 0. |
| DES0 | 3 | FS / FD | First descriptor of the data. |
| DES0 | 2 | LD | Last descriptor: after it the remaining byte count is 0. |
| DES0 | 1 | DIC | Disable interrupt on completion: no TI/RI for data ending here. |
| DES0 | 29:6, 0 | - | reserved, write 0 |
| DES1 | 12:0 | BS1 | Buffer 1 size in bytes; must be a multiple of the bus word (4), behaviour is undefined otherwise. S3 (2.70a): must not be zero. S4 (2.40a): with 0 the DMA skips the buffer and goes on to the next descriptor (chain) or next buffer (dual). Do not use 0. |
| DES1 | 25:13 | BS2 | Buffer 2 size; only in dual-buffer structure; must be 0 when CH = 1. |
| DES1 | 31:26 | - | reserved, write 0 |
| DES2 | 31:0 | BAP1 | Physical address of buffer 1. Bits 1:0 are ignored (32-bit bus): the buffer must be word-aligned. |
| DES3 | 31:0 | BAP2 / next | Buffer 2 address, or next descriptor address when CH = 1 (bits 1:0 ignored; descriptors must be word-aligned). |

Descriptors are read by the IDMAC as four 32-bit words in bus byte order; Linux declares them
little-endian (`__le32`). S4 §15.4.2.5 lists the endianness of the internal DMA controller as a
configurable property; on a little-endian CPU with a little-endian build no swapping is needed.
[V] S5, S4; target configuration UNKNOWN.

Typical DES0 values [D]: first of a chain 0x8000001a (OWN, CH, FS, DIC); middle 0x80000012; last
0x80000004 (OWN, LD); single descriptor 0x8000000c (OWN, FS, LD).

Structures:

- **Chain** (what Linux, U-Boot and TF-A use): every descriptor has CH = 1 and points to the
  next. Up to 4 KB per descriptor (S3 feature list; Linux, U-Boot and TF-A put at most 4096 bytes
  in one descriptor, and S8 defines the same limit).
- **Dual buffer**: descriptors are consecutive in memory (plus DSL skip words), each with two
  buffers, up to 8 KB per descriptor; ER marks the wrap. No driver read here uses it for data.
- Last descriptor in practice: Linux and TF-A clear CH and DIC and set LD; TF-A also writes
  DES3 = 0; U-Boot keeps CH and sets LD; U-Boot does not use DIC at all. [V] S5, S6, S7
- Descriptor byte counts must be word multiples: for BYTCNT = 13 program 16. [V] S3 §3.6.9-1
- 64-bit addressing (HCON[27] = 1): 8 words: DES0 control (same bits), DES1 reserved, DES2 sizes
  (same fields as DES1 above), DES3 reserved, DES4/DES5 buffer address low/high, DES6/DES7 next
  descriptor low/high. [V] S5, S6 (drivers only)

#### 5.10.2 One-time setup [V] S3 §3.3.3-3, S4 §15.5.9.1

1. BMOD: SWR (after CTRL.dma_reset, see 4.22), then FB and DE as wanted. PBL cannot be written;
   set FIFOTH.MSIZE.
2. IDINTEN: unmask what is needed. S4 advises always enabling the abnormal group, because that
   is how transfer errors reach the software. Linux enables only NI + RI + TI;
   U-Boot RI + TI without NI (it polls IDSTS.RI/TI and takes no interrupt); TF-A writes all
   ones; the Altera driver enables all. [V] S5, S6, S7, S11
   - The manuals make the setting of TI/RI in IDSTS at the end of the data conditional on the
     bit being enabled (S3 §3.3.3 Transmission/Reception step 10, S4 §15.5.9.2-3) and on the
     last descriptor not having DIC.
     [D] So a polling driver that watches IDSTS.RI/TI must still set IDINTEN.RI/TI (as U-Boot
     does); a polling driver that watches RINTSTS.DTO (as TF-A does) needs no IDINTEN bit.
3. Build the list; write DBADDR.

#### 5.10.3 One transfer (polling or interrupt)

Order as used by S5/S6/S7 (all [V]); the databook list is S3 §3.3.3 "Transmission"/"Reception".

1. Wait for not busy. Build descriptors (writing the DES0 word with OWN last is good practice,
   [A]). Flush the data cache over descriptors and (for writes) data on CPUs with a cache (TF-A
   and U-Boot do).
2. Linux: CTRL.dma_reset, then BMOD.SWR, before every DMA transfer (in case PIO ran before).
   U-Boot: fifo_reset before every transfer. [D] SWR does not clear DBADDR or IDINTEN (Linux does
   not rewrite them afterwards); a small driver can simply rewrite DBADDR every time like U-Boot/TF-A.
3. IDSTS = 0x337 (clear). DBADDR = first descriptor.
4. CTRL |= use_internal_dmac (bit 25); Linux/U-Boot/TF-A also set dma_enable (bit 5), the Altera
   and NXP drivers do not (see 4.1). BMOD |= DE (| FB).
5. FIFOTH per 5.4. INTMASK: RXDR and TXDR **masked** in DMA mode. [V] S3 T3-1, S5
6. Linux writes PLDMND = 1 here, **before** the command (`dw_mci_idmac_start_dma` runs from
   `dw_mci_submit_data`, which `dw_mci_start_request` calls before `dw_mci_start_command`). NXP
   writes PLDMND only in a helper that re-arms descriptors (sets OWN) after a
   descriptor-unavailable stop (`SDIF_ReleaseDMADescriptor`); Altera's driver likewise writes it
   when it sees IDSTS.DU. TF-A and U-Boot never write PLDMND.
   [D] PLDMND matters only when the IDMAC is suspended after finding OWN = 0. (Corrected by the
   verifier: the research text had Linux writing PLDMND after the command.)
7. BLKSIZ, BYTCNT, CMDARG, CMD (data command). (Linux writes BYTCNT/BLKSIZ before step 2; U-Boot
   after step 4; the order among these registers does not matter as long as CMD is last.)
8. What the hardware does: fetches the descriptor (four word reads), checks OWN (0 -> suspend +
   DU), on the first descriptor **issues a FIFO reset** and waits for it, waits for command done
   without errors, then moves data in bursts on FIFO-threshold requests (single transfers for a
   tail smaller than the burst), clears OWN in each finished descriptor, follows the chain, and
   at the end sets RI or TI (if enabled and unless DIC) and goes idle. [V] S3 §3.3.3, S4
   §15.4.2.5.8 (functional state machine) and §15.5.9.2-3
9. Completion: command done (check response errors), then DTO in RINTSTS (TF-A polls only this)
   and/or RI/TI in IDSTS (U-Boot polls this for up to 1 s). Errors: RINTSTS error bits, IDSTS FBE /
   DU / CES. For reads DTO is raised only after the IDMAC emptied the FIFO. [V] S3 T3-1, S4 §15.4.2.6
10. Clear IDSTS (TI/RI **and** NIS, which is sticky) and RINTSTS. U-Boot clears only TI/RI here
    (and writes all ones to IDSTS before the next transfer) and clears CTRL.dma_enable; Linux's
    stop path clears bit 25, sets dma_reset, clears BMOD DE/FB and sets SWR. Invalidate the cache
    over read buffers.

Stopping a DMA transfer with CMD12: the IDMAC keeps going with single transfers until DTO; on a
write it keeps feeding the FIFO so the clock runs and the stop gets out; only the descriptor in
use is closed, later ones keep OWN = 1 (clear them yourself before reuse). [V] S4 §15.4.2.6.
Linux additionally waits up to 100 ms for OWN = 0 before reusing a descriptor. [V] S5

Fatal bus error (FBE): the IDMAC stops; the only recoveries are a block reset or CTRL.controller_reset. [V] S3 §3.6.9

### 5.11 Card busy

- STATUS bit 9 (data_busy) = 1 while the card holds DAT0 low. [V] S1, S2, S3
- Check it (a) before every data command and before changing the clock, (b) after R1b commands
  (CMD6, CMD12, CMD38), (c) after a write's DTO. [V] S3 §3.6.3, S5, S6, S7
- Timeouts used by drivers: Linux 500 ms, then it sends the command regardless; U-Boot 500 ms,
  same; TF-A 100000 polls, then panic. [V]. eMMC SWITCH and ERASE can legitimately take longer:
  the device publishes its own limits (EXT_CSD[248] GENERIC_CMD6_TIME in units of 10 ms,
  EXT_CSD[199] PARTITION_SWITCH_TIME, erase timeout = 300 ms x EXT_CSD[223] ERASE_TIMEOUT_MULT;
  [V] S14 §7.4.31, §7.4.56, §7.4.45). The eMMC layer should own the timeout value.
- Linux's `card_busy` hook reads the same bit; its comment says the bit reflects DAT[3:0] all
  low, while the register descriptions say inverted DAT0 only ([V] S5 vs S1/S2/S3; use the
  register description).
- Version >= 2.70a: CARDTHRCTL.BsyClrIntEn = 1 gives an interrupt (RINTSTS bit 13) at the end of
  the busy period after a write. [V] S2, S3. Not needed for a polling driver.

### 5.12 Errors and recovery

[V] S3 §3.3.2-6, §3.6.4-16, T3-1; S4 §15.4.3.4 and §15.5.13; driver behaviour S5/S6/S7/S11/S12.

| RINTSTS bit | Controller behaviour | Recovery |
|---|---|---|
| RTO (8) | command done is also set; no data phase; no DTO | retry the command (expected for some probing commands) |
| RCRC (6), RE (1) | command done set; a data phase, if any, still runs | response is invalid; stop the transfer (CMD12) if data was requested; retry |
| DRTO (9) | data path gives up; DTO also set | retry whole or from the failed block; TCBCNT tells how many bytes moved |
| DCRC (7) on read | transfer continues to the end | data invalid; after DTO retry |
| DCRC (7) on write | controller keeps sending all bytes | after DTO send CMD12 if needed, check card status, retry |
| SBE (13) | waits for the data timeout, then signals done | CMD12, FIFO reset, retry; do not wait for DTO without a software timeout |
| EBE (15) | read: transfer terminated (one paragraph adds: after waiting for the data timeout, see 4.9); write: no CRC status, terminated | CMD12, FIFO reset, retry. On a write Linux reports this as a timeout with 0 bytes transferred |
| HTO (10) | clock stopped, state machines wait | service the FIFO (see 5.7) or abort |
| FRUN (11) | host over/under-ran the FIFO | driver bug: FIFO reset, fix the loop or the MSIZE/watermarks |
| HLE (12) | the write or command was dropped | clear, issue the command again |
| IDSTS.FBE | IDMAC halted | controller reset (or block reset) |
| IDSTS.DU | IDMAC suspended on OWN = 0 | set OWN, write PLDMND |

Generic recovery after any data error ([V] pieces: S3 T3-1 for CMD12 -> DTO, S3 §3.6.3 for FIFO
reset, S5 `dw_mci_data_complete` + `dw_mci_reset`):

1. CMD12 with stop_abort_cmd (ignore its own response timeout); wait for DTO.
2. CTRL: fifo_reset (+ dma_reset, + controller_reset as Linux does); wait for self-clear.
3. RINTSTS = 0xffffffff (separate write). IDMAC: IDSTS = 0x337, descriptors' OWN = 0.
4. Update-clock command (needed after controller_reset).
5. CMD13 to see the card state; retry at a lower level decision.

Error bit groups used by drivers [D from V]: Linux data errors = DRTO, DCRC, HTO, SBE, EBE, HLE
(0xb680); Linux command errors = RTO, RCRC, RE, HLE (0x1142); Linux interrupt mask in PIO =
0xb7fe (those plus command done, DTO, TXDR, RXDR); TF-A polls for 0xb3c2.

Linux maps: DRTO -> timeout; DCRC -> CRC error; EBE on write -> timeout (the card returned no CRC
status) with zero bytes counted as transferred; EBE on read and SBE -> CRC error. [V] S5

What Linux actually does after a data error (verifier, [V] S5 `dw_mci_work_func`,
`dw_mci_data_complete`, `dw_mci_reset`): it sends the stop/abort command **unless** the error
was DRTO or EBE (then no stop is sent), stops the DMA, waits for the data-over event (or, on
reads, for its own watchdog, armed with the time that TMOUT.data_timeout represents at the
current divider plus 10 ms), and then always does
controller_reset + fifo_reset (+ dma_reset with DMA), RINTSTS = all ones, with DMA: wait for
STATUS.dma_req = 0, a second fifo_reset and a fresh IDMAC init, and finally an update-clock
command. After a response error on a **read** data command (RCRC/RE, not RTO) it lets the data
phase run to its end before sending the stop, because the controller enters the data phase
anyway after such an error (as 5.8 step 4 and S3 §3.3.2-2 say).

Other error masks (verifier, [V]): U-Boot data errors = EBE, SBE, HLE, FRUN, DCRC (0xb880) plus
timeouts HTO, DRTO (0x600); Altera = RE, RCRC, DCRC, RTO, DRTO, FRUN, HLE, SBE, EBE (0xbbc2).
NXP additionally watches IDSTS: FBE -> "need reset"; CES -> data transfer failed.

Hardware timeouts are not trusted alone: Linux keeps a software watchdog for command and data
completion. [V] S5 (comment block on the watchdog)

### 5.13 eMMC boot mode (for a ROM loader)

Status of this section after verification: the two procedures below were read as raw text in S4
§15.5.14.2 and §15.5.14.5 and have the same steps and values in S4b (Arria 10, IP 2.70a). All their
steps carry the dagger, i.e. they are Synopsys text. But S4 §15.5.14 opens with Altera's own
note that its boot ROM and initial software do not use the card's boot partitions and that the
SoC therefore has no boot-partition support for this controller. So the
vendor that printed the procedure never ran it in its ROM, and none of the five drivers read
(S5, S6, S7, S11, S12) contains boot-mode code (S11 and S12 only define the flags). **No source
shows this mode working on silicon.** Treat 5.13 as documentation to be proven on hardware.

Background, device side ([V] S14 JESD84-B51 §6.3.1-6.3.4, Table 73, §7.4.41, §7.4.71; EXT_CSD
indexes also [V] S9/S6): in boot mode the device streams the enabled boot partition right after
power-up/reset without any command exchange.

| Device-side fact | Value | Src |
|---|---|---|
| Original ("mandatory") boot | host holds CMD low for 74 clock cycles or more after power-up or reset, before any command; host must use push-pull and keep CMD low to read all the data | S14 §6.3.3 |
| Boot acknowledge | pattern "010" within tBA = 50 ms after CMD goes low (or after CMD0 with 0xFFFFFFFA is received), only if EXT_CSD[179] bit 6 = 1. Same 3-bit token format as the positive CRC status (S14 Figure 10 caption). On which line it travels is only in the timing figures of S14 §6.15.5-6.15.6, which are images: DAT0 is [M] | S14 §6.3.3, §6.3.4, Table 71 |
| First boot data | within tBD = 1 s after CMD goes low (or after the CMD0 is issued) | S14 §6.3.3, §6.3.4, Table 71 |
| Clocks before boot initiation | NCP = 74 clock cycles minimum | S14 Table 71, Table 73 note |
| End of original boot | host drives CMD high (the device stops within NST clocks); or the device has sent all of the enabled boot data | S14 §6.3.3 |
| Gap before the next command | at least 8 + 48 = 56 clocks from CMD high to the next command | S14 §6.3.3 |
| Alternative boot | after power-up or reset and 74 clock cycles, CMD0 with argument 0xFFFFFFFA before CMD1; ends with CMD0 (reset); after all data was read the host is still required to send CMD0 with argument 0 | S14 §6.3.4, Figure 21 note |
| Alternative boot support flag | EXT_CSD[228] BOOT_INFO bit 0 (must read 1 from v4.4); bit 1 = DDR boot, bit 2 = high-speed boot | S14 §7.4.41; S4 §15.5.14.4 |
| What gets streamed | EXT_CSD[179] PARTITION_CONFIG bits 5:3 BOOT_PARTITION_ENABLE (7 = user area), bit 6 BOOT_ACK | S14 §6.3.2-3; S6 macros |
| Size | 128 KB x EXT_CSD[226] BOOT_SIZE_MULT | S14 §6.3.2 |
| Bus width / timing in boot | EXT_CSD[177] BOOT_BUS_CONDITIONS: bits 1:0 width (0 = 1-bit SDR or 4-bit DDR, 1 = 4-bit, 2 = 8-bit), bit 2 keep after boot, bits 4:3 timing (0 = SDR legacy, 1 = SDR high-speed, 2 = DDR). HS200/HS400 not allowed in boot | S14 §7.4.71 |
| Wrong start | CMD low for fewer than 74 clocks, or any normal command first: the device is locked out of boot mode until the next power cycle or hardware reset and enters idle | S14 §6.3.3 |
| Getting back to pre-idle | power cycle; hardware reset (if enabled in EXT_CSD[162]); CMD0 with argument 0xF0F0F0F0 (GO_PRE_IDLE_STATE) | S14 §6.3.1 |

The 0.95 s in the controller procedure is 1 s minus the 50 ms acknowledge window ([D]).

Controller resources [V] S1, S2, S3: CMD bits 24..27; RINTSTS bit 8 = boot ack received (BAR),
bit 9 = boot data start (BDS); STATUS command FSM reads 0 in boot mode; IDSTS.CES flags boot
ack/data timeouts in IDMAC mode ("RTO: Response Timeout/Boot Ack Timeout", "DRTO: Data Read
Timeout/BDS timeout" in the CES description).

**Mandatory boot** ([V] S4 §15.5.14.2 "Boot Operation for eMMC Card Device", raw text; same text
in S4b):

1. Preconditions known to the software: boot enabled in the device (BOOT_PARTITION_ENABLE),
   BOOT_BUS_WIDTH, BOOT_SIZE_MULT.
2. INTMASK as wanted; CTRL = int_enable only (the procedure requires every other CTRL bit to be
   0), after writing 0xffffffff to RINTSTS and IDSTS. IDMAC: descriptors ready, IDINTEN
   unmasked, CTRL.use_internal_dmac = 1.
3. Card clock 400 kHz through CLKDIV (5.3). (CTYPE must match the device's boot bus width: [D],
   the procedure does not mention CTYPE.)
4. TMOUT.data_timeout = card access time NAC; BLKSIZ = 0x200; BYTCNT = a multiple of 128 KB
   according to BOOT_SIZE_MULT; FIFOTH.RX_WMark (S4 suggests half the FIFO depth, 512 on that
   SoC).
5. CMD: start_cmd = 1, enable_boot = 1, expect_boot_ack = 0 or 1, card_number = 0,
   data_expected = 1, all remaining CMD bits 0 -> 0x81000200 without ack, 0x83000200 with ack
   ([D] values). send_initialization must be 0 (field text, 4.11).
6. With ack: BAR must arrive within 50 ms of the command; clear it; then BDS within 0.95 s of
   BAR. Without ack: BDS within 1 s of the command.
7. After BDS: PIO: read the FIFO as RXDR indicates; IDMAC: the DMA engine moves data to memory
   as soon as the RX_WMark level is reached.
8. Success: when the boot data transfer has ended well, command done and DTO are set in
   RINTSTS, and RI in IDSTS in IDMAC mode.
9. Timeouts in step 6: write CMD with start_cmd = 1, disable_boot = 1, card_number = 0, all other
   fields 0 (0x84000000 [D]); command done is raised once the controller has released the CMD
   pin; with IDMAC the descriptor is closed and IDSTS.CES is set, RI is not.
10. Error in the boot ack pattern (0b010) or EBE: the controller aborts the boot by itself
    (drives CMD high), raises command done, raises no BAR; the application abandons the boot
    transfer. NAC violated between blocks gives DRTO; start/end bit errors give SBE/EBE.
11. IDMAC: descriptors beyond the data are not closed (OWN stays 1) and cannot be reused until
    closed; too few descriptors -> DU and no further data reaches memory.

**Alternative boot** ([V] S4 §15.5.14.4-15.5.14.5, raw text; same in S4b). Allowed only if
EXT_CSD[228] bit 0 = 1. Steps as above, with these differences:

- After setting 400 kHz make sure the card clock is actually running, and wait for at least
  74 card clock cycles before the command.
- CMDARG = 0xfffffffa.
- CMD: start_cmd = 1, **enable_boot = 1**, expect_boot_ack = 0 or 1, card_number = 0,
  data_expected = 1, cmd_index = 0, remainder 0 (see the first open point).
- Wait for command done (the CMD0 has been sent), then the same 50 ms / 0.95 s / 1 s windows.
- On an ack or data-start timeout: give up boot mode and fall back to normal card discovery
  (no disable_boot command is listed here, unlike mandatory boot).
- If the ack pattern is wrong or EBE occurs: no BAR; the controller still detects the start of
  boot data, raises BDS and keeps receiving; the application must abort after BDS. (Different
  from mandatory boot, where the controller aborts by itself.)
- End: the driver must end boot mode by having the controller send GO_IDLE_STATE:
  CMDARG = 0, CMD = start_cmd only (0x80000000 [D]). Success = command done + DTO in RINTSTS
  (and RI with IDMAC).

Closing notes printed after the removable-card variant (S4 §15.5.14.6.2, [V], paraphrased): an
EBE raised while aborting is to be ignored; after a boot-acknowledge error the BAR interrupt
simply never comes (the software sees a timeout); in IDMAC mode the application has to rely on
the descriptor-close indication (RI / the cleared OWN bit), not on DTO.

Open points (do not resolve by guessing):

- ERRATA? S4's (and S4b's) alternative-boot step lists enable_boot = 1 and does not mention
  boot_mode. The register description in S1/S2/S3/S8/S12 reserves enable_boot for mandatory
  boot and gives boot_mode = 1 the meaning "alternate boot". Both texts are Synopsys's.
  Candidate CMD values (index 0, CMDARG 0xfffffffa, without / with ack):
  0x81000200 / 0x83000200 (per the procedure), 0x88000200 / 0x8a000200 (boot_mode only, per the
  field text), 0x89000200 / 0x8b000200 (both bits; [A] the reading "enable_boot starts a boot
  sequence, boot_mode chooses CMD-low or CMD0" would make sense of both texts). UNKNOWN which one
  the hardware needs; nothing public exercises it. A BL0 should prefer mandatory boot, whose
  encoding is undisputed.
- ERRATA? S4's mandatory procedure says to clear "Boot ACK Received" by writing 1 to IDSTS.CES; the
  alternative procedure says to write 1 to the interrupt itself. BAR is RINTSTS bit 8, and the
  interrupt tables of S3 and S4 state for both BAR and BDS that writing 1 to the RINTSTS bit
  clears it. So write 0x100 to RINTSTS ([V] table text), and also clear IDSTS.CES if it is set
  ([A]).
- The stop_abort_cmd field text says: to abort boot mode set it together with disable_boot
  (0x84004000 [D]). S4's timeout step lists disable_boot only, with every other field 0. [A] Use
  stop_abort_cmd when a boot data transfer is already running; test on hardware.
- use_hold_reg in the boot command: the procedure clears it with the other bits, the general
  rule (5.15) says 1 at low speed. UNKNOWN; [A] try the procedure's value first.
- Whether the controller ends mandatory boot by itself after BYTCNT bytes (S4 implies it: the
  success step lists only command done + DTO, and in the abort case command done is tied to the
  release of the CMD pin) is not stated explicitly. UNKNOWN. S14 says the device itself stops
  after the last byte of the enabled boot area and that the host may stop earlier by raising
  CMD.
- S3 references a "Boot Operation" section but its public chapter does not contain one. Its
  feature list claims boot in 1-, 4- and 8-bit SDR modes only ([V] S3 §3.1): DDR boot is not
  claimed.

Why this matters for BL0 [D]/[A]: boot mode needs no CMD1/2/3/7/8 exchange and no card state
machine, so a ROM can load the next stage with reset + clock + one CMD write + a FIFO drain loop.
Costs: the device must be provisioned (PARTITION_CONFIG, BOOT_BUS_CONDITIONS) at manufacture; the
ROM cannot read BOOT_SIZE_MULT without the normal protocol, so it must work from a fixed layout or
a header at the start of the boot partition; boot data always starts at the beginning of the
partition, so "read header, then decide" means aborting and re-entering boot mode (which needs a
device reset to pre-idle: power cycle, RST_n if enabled in the device, or CMD0 with argument
0xf0f0f0f0; [V] S14 §6.3.1, §6.3.3). Two more device-side traps ([V] S14 §6.3.3): if the ROM
sends any ordinary command (or holds CMD low for fewer than 74 clocks) before starting boot
mode, the device refuses boot mode until the next power cycle or hardware reset; and at least
56 clocks must pass between releasing CMD and the first normal command (CMD1) afterwards.
The controller side of "74 clocks with CMD low" is not something software times: per the
enable_boot field text the CIU itself pulls CMD low when the boot command is accepted, so the
card clock must already be running at that moment ([D]; the mandatory procedure sets 400 kHz
first but, unlike the alternative one, does not say how long to wait).

### 5.14 eMMC hardware reset through RST_n

[V] S3 §3.6.8 (procedure), S5 `dw_mci_hw_reset` (same timing), S2 (bit meaning), S14 §6.15.10
Table 73 (device timing).

1. Only if a transfer is running: CMD12; wait for DTO (even without a response); then CTRL
   dma_reset and fifo_reset. (Linux always does BMOD.SWR + dma_reset + fifo_reset first.)
2. RST_n = 0 for the slot: the pin goes low; the card enters the pre-idle state.
3. Wait at least 1 us or one `cclk_in` period, whichever is longer. (Device: tRSTW, RST_n pulse
   width, minimum 1 us.)
4. RST_n = 1: release. (S3 prints "0" here: a typo, see 4.19.) The device starts its internal
   reset on the **rising** edge of RST_n. [V] S14 Table 73 note
5. Wait at least 200 us before the first command (device: tRSCA, RST_n to command, minimum
   200 us), and supply 74 clock cycles before CMD1 or the boot-initiation CMD0. [V] S14 Table 73
6. Re-initialise the card from CMD0/CMD1 (it lost its state) or enter boot mode.

Device timing summary [V] S14 Table 73: tRSTW >= 1 us (low pulse), tRSCA >= 200 us (release to
first command), tRSTH >= 1 us (high time between two pulses). Pulses of 5 ns or less must be
ignored by the device, pulses of 1 us or more must be detected (S14 §6.15.11).

Precondition: the card ignores the pin unless EXT_CSD[162] RST_n_FUNCTION bits 1:0
(RST_n_ENABLE) = 1. Values: 0 = temporarily disabled (the default), 1 = permanently enabled,
2 = permanently disabled; the field can be written **once** (after 1 or 2 it cannot be changed
again). [V] S14 §7.4.83 (index and the value 1 also in S9). A ROM cannot assume it is set. The
device has no pull resistor on RST_n: the host or board must define the level. [V] S14 §7.4.83

### 5.15 Remaining knobs

| Topic | Rule | Src |
|---|---|---|
| Bus width | CTYPE must match the width programmed into the card (after the eMMC SWITCH of BUS_WIDTH). | [V] S3 §3.6.4-6 |
| use_hold_reg | SDR12/SDR25-class speeds: 1 (with a non-zero drive-clock phase shift; zero shift is not allowed there). SDR50/SDR104/DDR50: 0 with zero phase shift, 1 with non-zero. Same value for every command; never change it during a command or transfer. | [V] S1, S3 T3-11 |
| use_hold_reg for eMMC legacy / high-speed (<= 52 MHz) | treated like SDR12/25: 1. Linux, U-Boot, TF-A set it by default (Linux has a per-card opt-out flag; a TF-A comment says 0 is for the SDR50/100-class modes); the reset value of the bit is 1 on Cyclone V, Arria 10 and ESP32-P4 and 0 on RK3308. S4 §15.5.1 gives the rule for SDR12/SDR25 only and points to the databook for the rest. | [D] + [V] S5, S6, S7, S1, S2, S3, S13 |
| DDR | UHS_REG bit 16 = 1; 8-bit DDR needs CLKDIV >= 1; eMMC 4.5+: EMMC_DDR_REG.HALF_START_BIT = 1. | [V] S3 §3.6.7 |
| Card read threshold | Needed when the round-trip delay exceeds half a clock period: half a **`cclk_in`** period per S3 §3.6.4-15 and S4 Table 170, half a card clock period per S4 §15.5.12.1 (see 5.7; corrected by the verifier, the research text said "card clock period" only). Program CARDTHRCTL before CMD, never during a transfer; threshold = block size in bytes (the guideline says "at least the block size"; the inequalities in S4's programming sequence mix words and bytes, but its worked example and all drivers use exactly the block size); block size a multiple of 4; only possible when a block fits in the FIFO; RX_WMark = MSIZE burst - 1 with a burst that divides the block. Linux enables it only for HS200 / SDR104 / HS400; NXP on every read. Wrong CARDTHRCTL / RX_WMark / MSIZE settings can stop the card clock forever with no interrupt. | [V] S4 §15.5.12, S3 §3.6.4-15, S5, S12 |
| Response timeout | TMOUT[7:0] = 0x40 (S4 "typical value", also the reset value) or 0x64 (S3) card clocks. Linux writes 0xff. The eMMC limit behind 0x40: a response must start within NCR = 2..64 clock cycles after the command ([V] S14 Table 71), so any value >= 64 is correct. | [V] S4 §15.5.2.1, S3 §3.6.4-1, S5, S14 |
| Data timeout | TMOUT[31:8] = max(10 x NAC, FIFO service latency) in card clocks; NAC = TAAC x f + 100 x NSAC. Maximum 0xffffff clocks = 41.9 s at 400 kHz, 0.65 s at 26 MHz, 0.32 s at 52 MHz ([D]), which is why S2 says to use a software timer for long timeouts. | [V] S3 §3.6.4-1, S2 |
| Low-power clock | CLKENA bit 16: clock stops after 8 idle clocks. Linux enables it unless SDIO interrupts are needed. | [V] S3, S5 |
| Open-ended write with an empty FIFO | the clock is stopped; refill first, and after that only a stop/abort may be issued. | [V] S3 §3.3.2 |
| Card reset commands during a transfer (CMD0, CMD15) | set stop_abort_cmd. | [V] S3 §3.3.2 |
| One data command at a time | always. | [V] S3 §3.3.2 |
| Tuning (HS200 etc.) | SoC phase/delay controls + CMD21; CMD12 after each attempt. Out of scope here. | [V] S3 §3.6.11 |

---

## 6. What a tiny polling / interrupt driver needs, and what it can ignore

Scope per FRAME: eMMC only (no SD, no SDIO, no CE-ATA), one slot.

### 6.1 Register use by configuration

| Register | BL0 read-only PIO (polling) | Firmware PIO (read/write) | Firmware IDMAC | Notes |
|---|---|---|---|---|
| CTRL | reset bits | + int_enable | + bit 25, dma_reset (bit 5 optional, see 4.1) | |
| PWREN | if the pin is wired | same | same | SoC-specific |
| CLKDIV, CLKSRC (=0), CLKENA | yes | yes | yes | always via update-clock command |
| TMOUT | write max once | computed or max + software timer | same | |
| CTYPE | yes | yes | yes | |
| BLKSIZ, BYTCNT | yes | yes | yes | |
| INTMASK, MINTSTS | no (leave 0) | interrupt-driven only | same | polling reads RINTSTS |
| CMDARG, CMD, RESP0..3 | yes (RESP1..3 only for CID/CSD) | yes | yes | |
| RINTSTS | yes | yes | yes | |
| STATUS | fifo_count, data_busy | + fifo_full | data_busy | |
| FIFOTH | depth probe + one write | yes | per-transfer MSIZE | |
| VERID | yes (FIFO offset) unless fixed by devicetree | same | same | |
| HCON | optional sanity check | optional | bit 27, bits 17:16 | |
| RST_n | optional | optional | optional | needs card provisioning |
| DATA | read | read/write | - | |
| BMOD, DBADDR, IDSTS, IDINTEN | - | - | yes | |
| PLDMND | - | - | only for DU recovery | |
| CARDTHRCTL | - | - | only above ~52 MHz class speeds | |

Can be ignored for eMMC-only at <= 52 MHz: CDETECT, WRTPRT, DEBNCE, GPIO, USRID, TCBCNT/TBBCNT
(diagnostics only), UHS_REG (unless DDR), DSCADDR/BUFADDR (debug only), BACK_END_POWER,
UHS_REG_EXT, EMMC_DDR_REG, ENABLE_SHIFT; CTRL bits 6..11, 16..24; CMD bits 11 (stream), 22, 23, 28;
INTMASK/RINTSTS bits 0 and 16+; SDIO, CE-ATA, voltage switching, read-wait, suspend/resume.

### 6.2 Smallest correct feature set [A], built from the [V] rules above

- BL0: init (5.2 steps 3-9), clock (5.3), command (5.5), PIO read (5.7) with a software timeout on
  every loop; either the normal eMMC bring-up from the eMMC layer or boot mode (5.13). No writes,
  no interrupts, no IDMAC, no descriptors. Roughly: 3 wait loops (start_cmd, command done, data),
  about 15 register offsets.
- Firmware: add write (5.8), busy wait (5.11), error recovery (5.12), optional interrupt mode
  (command done, DTO, RXDR/TXDR, error bits), optional IDMAC with a single 16-byte descriptor per
  4 KB (a 512-byte sector read needs exactly one descriptor: 0x8000000c).
- PIO versus IDMAC on small cores: PIO needs no DMA-capable memory and no cache handling, but the
  CPU must keep up with the FIFO. A full FIFO stops the card clock; the manuals present that as
  loss-free, **but** their card-read-threshold guidance says the clock must not be stopped when
  the round-trip delay exceeds half a clock period (5.7, 5.15), so "HTO only costs time, not
  data" holds only with a slow enough source clock (verifier's correction of the research text).
  IDMAC needs word-aligned buffers, descriptor memory and, on Cortex-M7, cache maintenance.
- Always: software timeouts; data_busy check before data commands; whole-word FIFO access;
  RINTSTS clear discipline (clear only what was handled, level bits after servicing).
- A polling driver must include HLE (bit 12) in the bits it treats as "command failed", or poll
  start_cmd first: a command dropped with HLE never raises command done (5.5).
- After a data error never wait for DTO without a timeout (4.9), and after any controller reset
  send an update-clock command before the next command (5.2).

### 6.3 Things that differ per SoC and must come from the board description [D]

Base address, IRQ, `cclk_in` rate (after any fixed SoC divider, 2.3), FIFO offset override, FIFO
depth (primary source; the register probe is only a fallback, 5.1), whether PWREN/RST_n/UHS pins
are wired, where drive/sample phase is set, use_hold_reg policy, interrupt bit layout variants
(Rockchip), bus width. Linux's binding for this IP shows the minimum set that real boards needed:
`fifo-depth`, `data-addr` (FIFO offset override), `clock-frequency`, `card-detect-delay`,
`fifo-watermark-aligned`. [V] `synopsys-dw-mshc-common.yaml`

---

## 7. Behavioural model for host tests

Goal: a C model behind the simulated register bus so that the unmodified driver (PIO and IDMAC,
polling and interrupt-driven) and the eMMC layer above it run on a PC. Everything in this section
is a design proposal ([A]) except where a rule cites the behaviour it must reproduce.

### 7.1 Model parameters (fixed per test)

| Parameter | Suggested default | Why variable |
|---|---|---|
| VERID | 0x5342270a | test the 0x100 / 0x200 FIFO-offset rule with 0x5342210a too |
| FIFO depth (words) | 32 | test small (16) and large (1024) FIFOs; small ones force mid-block draining |
| HCON | built from the parameters (32-bit, 1 slot, DMA field 0, hold reg 1) | driver probing |
| IDMAC present | yes | PIO-only builds |
| Latencies in "steps" | start_cmd 1, command 2, block 2, busy 3 | catch drivers that assume instant completion; 0 = immediate |
| Strict mode | on | protocol violations fail the test instead of being tolerated |

### 7.2 State

- Host-written registers: CTRL, PWREN, CLKDIV, CLKSRC, CLKENA, TMOUT, CTYPE, BLKSIZ, BYTCNT,
  INTMASK, CMDARG, CMD, FIFOTH, DEBNCE, USRID, UHS_REG, RST_n, BMOD, DBADDR, IDINTEN, CARDTHRCTL,
  BACK_END_POWER (+ GPIO, UHS_REG_EXT, EMMC_DDR_REG, ENABLE_SHIFT as plain storage).
- Status: RINTSTS, IDSTS, RESP0..3, TCBCNT, TBBCNT, DSCADDR, BUFADDR; STATUS and MINTSTS are
  computed on read.
- CIU shadow copies (what the card side really uses): clkdiv, clksrc, clkena; and the snapshot of
  CMD, CMDARG, TMOUT, CTYPE, BLKSIZ, BYTCNT taken when a command is accepted. The shadows are the
  point of the model: a driver that forgets the update-clock command leaves the *shadow* clock off
  and its next command times out.
- Command engine: pending start (not yet taken), running command, one queued command.
- Data engine: direction, bytes left on the card side, words left on the host side, FIFO ring
  (depth words) with count, auto-stop pending, stall counter (for HTO), busy counter.
- IDMAC engine: FSM state (same numbering as IDSTS.FSM), current descriptor address, bytes left in
  the current buffer.
- Boot engine: idle / waiting ack / streaming.
- Interrupt output level.
- Attached card model + fault-injection settings + violation log.

### 7.3 Register behaviour

| Register | On write | On read |
|---|---|---|
| CTRL | store bits 4..11, 16..25. Bit 0: reset command/data/boot engines, clear CMD.start_cmd and CTRL bits 6..8; keep FIFO, RINTSTS and all other registers. Bit 1: empty the FIFO. Bit 2: IDMAC interface to idle. | reset bits read 1 for the configured number of steps, then 0 |
| CLKDIV, CLKSRC, CLKENA, TMOUT, CTYPE, BLKSIZ, BYTCNT, CMDARG | if a start is pending: ignore and set HLE; else store. Strict: CLKDIV/CLKSRC changed while the shadow clock is enabled = violation | stored value |
| CMD | if a start is pending: ignore, set HLE. Else store; if bit 31 is set, the command becomes pending (7.4) | stored value; bit 31 reads 1 until taken |
| INTMASK | store; recompute interrupt | stored |
| MINTSTS | - | RINTSTS and INTMASK |
| RINTSTS | clear the written 1 bits, then immediately re-raise level bits whose condition still holds (RXDR, TXDR) | latched bits |
| STATUS | - | bit 0: count > RX_WMark; bit 1: count <= TX_WMark; bit 2: count == 0; bit 3: count == depth; 7:4: 0 when idle or in boot mode; bit 8: 1; bit 9: card busy; bit 10: data engine active; 16:11: last response index; 29:17: count |
| FIFOTH | store; BMOD.PBL mirrors bits 30:28 | stored; after reset RX_WMark = depth - 1 |
| DATA (PIO) | full: set FRUN, drop. Else push; TBBCNT += 4. Strict: more words than the transfer needs = violation | empty: set FRUN, return 0. Else pop; TBBCNT += 4 |
| RESP0..3, TCBCNT, TBBCNT, VERID, HCON, CDETECT, WRTPRT, DSCADDR, BUFADDR | ignored | current values (CDETECT 0 = card present) |
| RST_n | bit 0: 1 -> 0 puts the card model in reset; 0 -> 1 releases it into pre-idle. Strict: command sooner than the configured "200 us" after release = violation | stored |
| PWREN | card power on/off for the card model | stored |
| BMOD | store bits 1..7; bit 0 resets the IDMAC engine and reads back 0 | stored, PBL = FIFOTH MSIZE |
| PLDMND | if the IDMAC is suspended: re-fetch the descriptor | 0 |
| DBADDR | store (low two bits forced 0) | stored |
| IDSTS | write 1 clears bits 0, 1, 2, 4, 5, 8, 9; recompute interrupt | bits + EB + FSM |
| IDINTEN | store; recompute interrupt | stored |
| others | plain storage | stored |

### 7.4 Command engine

When a pending command is taken (after the start latency):

1. Clear CMD.start_cmd (the command is now in the CIU, possibly only in its one-deep queue).
   The sources do not say exactly when start_cmd clears for a command that has to wait in the
   queue (UNKNOWN); the model clears it on acceptance and counts the queued command as the one
   allowed buffer entry.
2. wait_prvdata_complete = 1 and a predefined-length transfer running: keep the command queued
   until that transfer ends (DTO). A further start while one is queued sets HLE and is dropped.
   wait = 0, or no transfer, or an open-ended transfer: go on at once.
3. update_clock_registers_only = 1: copy CLKDIV/CLKSRC/CLKENA to the shadows. No RINTSTS bit. Done.
4. Otherwise snapshot CMD, CMDARG, TMOUT, CTYPE, BLKSIZ, BYTCNT.
5. disable_boot: end the boot stream, raise command done. enable_boot / boot_mode: 7.8.
6. Shadow clock disabled, card unpowered or held in reset: no response is possible: raise RTO +
   command done when response_expect = 1, else command done only (strict mode: violation, since
   the real behaviour with a stopped clock is UNKNOWN).
7. send_initialization: tell the card model that the 80 clocks were sent.
8. Hand index and argument to the card model. No response expected: command done. Response
   expected but none given (or injected timeout): RTO + command done, **no data phase, no DTO**.
   Response: fill RESP0 (short) or RESP0..RESP3 (long, unshifted 127:0); RCRC if a CRC fault is
   injected and check_response_crc = 1; RE if the echoed index mismatches and check_response_crc = 1
   and the response is short; command done; STATUS.response_index = index.
9. data_expected: start the data engine (also after RCRC/RE, as the hardware does).
10. stop_abort_cmd: terminate a running transfer: data engine idle, DTO raised.

### 7.5 Data engine

Read:

- Each step, while bytes remain on the card side and the FIFO is not full, move data from the card
  model into the FIFO (whole words; the last word is zero-padded); TCBCNT counts bytes.
- FIFO full with bytes remaining: the clock is "stopped"; count stalled steps; after the configured
  limit raise HTO once; resume when the host pops (at least two words).
- RXDR is raised while a read is active and count > RX_WMark.
- When the card side is finished: raise DTO at once (data may still sit in the FIFO). With
  send_auto_stop: give CMD12 to the card model, put its response in RESP1, raise ACD.
- In IDMAC mode DTO is raised only after the IDMAC emptied the FIFO.
- Injected faults: DRTO (also raises DTO), DCRC (transfer continues), SBE (then DTO after the
  timeout), EBE (terminate, DTO).

Write:

- Starts after the response. Each step pops whole blocks' worth of words from the FIFO to the card
  model. TXDR is raised while a write is active, the host still owes words, and count <= TX_WMark.
- FIFO empty with bytes remaining: stall counter, then HTO.
- After each block the card model returns a CRC status: negative -> DCRC, continue; none -> EBE,
  terminate, DTO.
- After the last block: DTO immediately; the card model then reports busy for the configured
  number of steps (STATUS bit 9). With BsyClrIntEn = 1 raise bit 13 when busy ends.
- Auto-stop as for reads.

BYTCNT = 0: open-ended; run until a command with stop_abort_cmd arrives.

Model options added by the verifier (they encode the two documented variants of 4.9, so that a
driver is tested against the less friendly one): (a) "pessimistic DTO": after an injected
DCRC/SBE/EBE on a read, do **not** raise DTO until the driver has sent CMD12 with
stop_abort_cmd (the 2.70a wording); default on. (b) "SBE/EBE wait": DTO after SBE or read EBE
arrives only after the configured data-timeout latency. (c) "clock-stop corruption": when the
FIFO fills in mid-block, optionally corrupt the next word, to model a round-trip delay above
half a clock period with the read threshold disabled (5.7); default off.

### 7.6 Interrupt output

`irq = (CTRL.int_enable and (RINTSTS and INTMASK) != 0) or IDSTS.NIS or IDSTS.AIS`.
NIS is set (sticky) when TI or RI is set while enabled (IDINTEN bit and NI); AIS likewise for FBE,
DU (and CES) with AI. Level-sensitive: the simulated IRQ stays asserted until the driver clears the
causes. Whether int_enable gates the IDMAC term is UNKNOWN: make it a model option, default "not gated".

### 7.7 IDMAC engine

Active when CTRL bit 25 = 1 and BMOD.DE = 1 and a data command was accepted. Needs a memory
access hook (descriptor and buffer addresses are "bus addresses": on the host they go through the
same translation that `kw_dma_map()` uses).

1. Fetch four words at the current descriptor address (first one from DBADDR); DSCADDR = address.
   Unmapped address: FBE, EB = 1 (write) or 2 (read), stop.
2. OWN = 0: set DU, FSM = suspend; wait for PLDMND.
3. First descriptor: empty the FIFO. Wait for command done without response error (with
   IDINTEN.CES set, a response error aborts).
4. Move BS1 bytes between buffer 1 and the FIFO/card path (then BS2 / buffer 2 when CH = 0);
   BUFADDR follows. Strict: BS1 not a word multiple, CH = 1 with BS2 != 0, or descriptor sizes that
   do not add up to BYTCNT rounded up = violation.
5. Close: clear OWN in memory; on card errors set DES0.CES and IDSTS.CES.
6. LD = 0: next = DES3 (CH = 1), or the following descriptor (+ DSL words), or DBADDR when ER = 1.
   LD = 1: set RI or TI unless DIC = 1 and only if the matching IDINTEN bit is set (the
   manuals' "if enabled", 5.10.2); FSM idle.
7. FIFOTH consistency (strict): MSIZE must divide RX_WMark + 1 and depth - TX_WMark; otherwise
   raise FRUN as the hardware would.
8. Verifier's additions for strict mode, each from a [V] rule: BMOD.DE cleared in mid-transfer is
   ignored until the next data command; BMOD.SWR in mid-transfer kills the transfer; a host
   access to the FIFO window while bit 25 is set is a violation (S3 §3.3.3-1); descriptor or
   buffer addresses that are not word-aligned are a violation (the hardware ignores bits 1:0);
   after a CMD12 abort only the descriptor in use is closed, later ones keep OWN = 1.

### 7.8 Boot engine

- Command with enable_boot (mandatory) or with boot_mode / CMD0 + 0xfffffffa (alternative; accept
  all three encodings of 5.13 and log which one the driver used): requires a card model that is
  in pre-boot state (after power-on, RST_n or CMD0 with 0xf0f0f0f0) with boot enabled; otherwise
  no BAR/BDS ever arrives. A card model that has already seen an ordinary command, or fewer than
  74 clocks, must refuse boot mode until its next reset (S14 §6.3.3).
- Alternative boot: the CMD0 itself completes with command done (no response) before BAR/BDS.
- expect_boot_ack = 1: raise BAR (bit 8) after the ack latency, or nothing if the card model has
  ack disabled.
- Then raise BDS (bit 9) and stream the boot partition through the read path of 7.5 for BYTCNT
  bytes; then command done + DTO (mandatory boot: [D] this is where CMD is released; behaviour
  UNKNOWN on hardware, keep it a model option).
- disable_boot: stop, command done.
- Injected ack-pattern error: mandatory boot -> no BAR, command done, stream aborted;
  alternative boot -> no BAR, BDS still raised and data keeps coming until the driver aborts.
- STATUS[7:4] reads 0 throughout.

### 7.9 Card model interface (shared with the SDHCI host model)

`power(on)`, `hw_reset(asserted)`, `clock(hz, enabled, width, ddr)`, `init_clocks()`,
`command(index, arg) -> none / short(resp, index) / long(resp[4])`, `read(buf, n) -> ok / timeout /
crc`, `write(buf, n) -> ok / crc_negative / no_status`, `busy() -> bool`,
`boot_start(alt) -> ack?, data`. An eMMC model with CID/CSD/EXT_CSD, user + boot partitions in RAM
and the state machine (idle, ready, ident, stby, tran, data, rcv, prg) belongs to the eMMC
subsystem tests, not to this host model.

### 7.10 Fault injection and violations

- One-shot faults: response timeout, response CRC, wrong response index, data timeout, data CRC
  (read), CRC-negative / no status (write), start/end bit error, stuck busy, stuck start_cmd
  (CIU clock missing), reset bit that never clears, HLE on next command, FBE on next descriptor,
  boot ack missing / wrong, boot data missing.
- Strict-mode violations worth detecting: locked-register write, clock change with the clock
  running or without an update command, command sent with the shadow clock off, data command
  while data_busy, FIFO over/under-run, wrong number of FIFO words, FIFO access through the window
  while the IDMAC owns it, clearing RXDR/TXDR without servicing (interrupt storm), RINTSTS
  cleared with all-ones during an active transfer, descriptor rule breaks, command within the
  RST_n hold-off, a second data command while one is active, missing FIFO reset after an aborted
  transfer.

### 7.11 Minimum that makes an unmodified BL0 driver run

CTRL reset bits that self-clear; update-clock handling with shadows; command engine steps 1, 3, 4
and 6-9; RESP; RINTSTS write-1-to-clear with the RXDR level rule; STATUS count/empty/busy; read path
with DTO-before-drain; FIFOTH power-on value; VERID; one card model. Everything else can come
later, but the strict checks pay for themselves early.

### 7.12 Test scenarios this model should make possible

Reset waits; clock sequence order; HLE retry; expected RTO; long-response layout; PIO read with a
FIFO smaller than a block and with a tail below the watermark; byte counts that are not word
multiples; write + busy; auto-stop with ACD and RESP1; CMD12 abort mid-transfer followed by FIFO
reset; every error bit; IDMAC single and multi-descriptor chains, DU via OWN = 0, FBE; boot mode
with and without ack and with timeouts; RST_n pulse forcing re-initialisation; both FIFO offsets.

---

## 8. Open questions and unverified items

Status column rewritten by the verifier (2026-12-23). "SETTLED" = answered from a raw-text source
in the verification session; the answer is in the section named.

| # | Item | Status after verification |
|---|---|---|
| 1 | Which DW MSHC version/configuration the kw-rtos chip has: VERID, FIFO depth, word width, IDMAC present, 32/64-bit addressing, slots, hold register, bus type, base address, IRQ, `cclk_in` rate (and any fixed divider in front of it), location of drive/sample phase controls, round-trip delay of the pads | UNKNOWN (SoC information, not public) |
| 2 | Alternative-boot CMD encoding: boot_mode = 1 (register description) versus enable_boot = 1 (procedure) | Still ERRATA?. Both texts are now [V] raw (procedure identical in S4 and S4b, both Synopsys-marked). Three candidate encodings in 5.13. Needs databook or hardware |
| 3 | How "boot ack received" is cleared (RINTSTS bit 8 versus the S4 text naming IDSTS.CES) | Mostly SETTLED: the interrupt tables of S3 and S4 say BAR/BDS are cleared by writing 1 in RINTSTS ([V]); the IDSTS.CES sentence in the mandatory procedure stays unexplained; [A] clear both |
| 4 | Whether aborting boot needs stop_abort_cmd with disable_boot; whether mandatory boot ends by itself after BYTCNT bytes; whether a boot command should carry use_hold_reg | UNKNOWN |
| 5 | The whole boot-mode procedure (5.13) and the Cyclone V step lists | Text SETTLED: read raw in S4 §15.5.14 and S4b. **Function not settled**: Altera says its ROM never used boot partitions, and no driver read implements boot mode. Unproven on silicon |
| 6 | RST_n register polarity | SETTLED for the stock IP: 0 = reset asserted (six sources, table in 4.19). Two contrary items (S3 field table, S11 code) are documented there. Still check the pad once on the real SoC |
| 7 | Long-response layout (unshifted 127:0, CRC byte position in RESP0[7:0]) | [D], now from five independent drivers plus the "bit[127:96]" register text; still not one explicit sentence in a manual. Content of RESP0[7:0] UNKNOWN (unused) |
| 8 | FIFO byte order (first wire byte = least significant byte of the word on little-endian CPUs) | SETTLED in driver code: [V] S5 and S11 (Altera's own tail-byte handling). Not stated in a manual |
| 9 | Meaning of CTRL.dma_enable (bit 5) in IDMAC configurations | SETTLED enough: documented as external-DMA only; Altera's and NXP's vendor drivers run the IDMAC without it; Linux/U-Boot/TF-A set it. [D] optional (4.1) |
| 10 | Whether CTRL.int_enable gates the IDMAC interrupt | UNKNOWN |
| 11 | Whether BMOD.SWR clears DBADDR/IDINTEN | [D] no (Linux relies on that); not stated. A small driver should rewrite DBADDR and IDINTEN after SWR and not depend on it |
| 12 | Controller behaviour when a command is issued with the card clock disabled | UNKNOWN |
| 13 | Exact qualification and re-assertion of RXDR/TXDR after write-1-to-clear (model 7.3 assumes immediate re-raise) | [D] from "level-sensitive" |
| 14 | CARDTHRCTL bit 2 (write threshold), EMMC_DDR_REG bit 31 (HS400), ENABLE_SHIFT, 64-bit IDMAC register map and 8-word descriptors | Bits 2 and 31 and ENABLE_SHIFT now also [V] in a vendor register header with field text (S13, S2). The 64-bit IDMAC map and 8-word descriptor are still [V] in Linux/U-Boot sources only (both agree); no manual read |
| 15 | What exactly changed between 2.10a / 2.40a / 2.70a / 2.80a beyond section 2.5; behaviour of offsets 0x100-0x1ff on pre-2.40a cores | UNKNOWN |
| 16 | Maximum FIFO depth | [D] 4096 from the field widths (5.1). Legal range of other synthesis parameters: UNKNOWN |
| 17 | JEDEC facts | SETTLED from S14 (JESD84-B51): boot timing, 74 clocks, both CMD0 arguments, write-once RST_n_ENABLE, H/W reset timing, CMD6/erase timeouts, BOOT_INFO, BOOT_BUS_CONDITIONS; response types of CMD16/35/36/38 from S9. Not read: the timing figures of S14 §6.15.5-6.15.6 (which line carries the boot acknowledge), newer revisions B51A/B51B |
| 18 | Run-time FIFO-depth probe after FIFOTH was overwritten (push until full) | [A], untested |
| 19 | Figures of S3/S4 (state machines, descriptor drawings, voltage-switch timing, boot flow charts) | not seen (S4 was read as HTML text; figures are images) |
| 20 | enable_od_pullup (CTRL bit 24) | SETTLED in practice: no driver sets it ([V] five drivers); leave 0. S3's "set it for MMC" sentence vs its own table: ERRATA? |
| 21 | S4 command tables give card_number = 1 for one card; S1, S3 and S4's own boot procedures say 0 | [V] raw; use 0 |
| 22 | Which Zephyr driver consumes the `snps,dw-mshc` binding | SETTLED: none directly; it is a compatible-less include used by the SDHCI-type DWC MSHC driver (2.1) |
| 23 | Inverted enumerations for STATUS fifo_full / fifo_rx_watermark | SETTLED: header errata in S1 (both) and S2 (rx_watermark); Altera's own driver works around it (4.13) |
| 24 | S4's "reset RINTSTS to 0 with another write" after the combined reset | [V] raw wording; [D] it means writing ones |
| 25 | HTO policy on reads in PIO (recoverable per the manuals, treated as an error by Linux/U-Boot, ignored by TF-A/Altera) | design decision |
| 26 | When exactly start_cmd clears for a command that waits in the one-deep queue. S3 §3.6.4-4: the bit clears when the command is "successfully loaded" unless another command is already queued (then HLE). S4 §15.5.6: with no previous command in progress the command is accepted and start_cmd cleared; with one in progress the new command is loaded into the buffer | Still not explicit for the buffered case; the model (7.4) assumes "clears when loaded into the buffer" |
| 27 | Synopsys databook itself; ESP32 TRM chapter; RK3288/RK3399 TRMs named in the brief | not obtained; RK3308 TRM, the Cyclone V / Arria 10 TRMs and four register headers used instead |
| 28 | FIFOTH power-on value = FIFO_DEPTH - 1 | [V] only as a Linux/U-Boot comment and for the Altera parts. S3 and S13 list reset 0 for FIFOTH. Whether those tables or the rule are right for other integrations: UNKNOWN (5.1) |
| 29 | Which clock the "round-trip delay > half a period" criterion for stopping the card clock refers to (`cclk_in` in S3 and S4 Table 170, card clock in S4 §15.5.12.1) | ERRATA? / UNKNOWN; design for `cclk_in` (5.7) |
| 30 | Whether DTO is raised by itself after SBE/EBE/DCRC (2.40a text: yes; 2.70a text: not guaranteed, send CMD12), and whether a read EBE waits for the data timeout first | Version-dependent wording, [V] both; behaviour on the target UNKNOWN; write for the worse case (4.9) |
| 31 | `fifo-depth` in the upstream device tree of RK3308 (shows whether Linux relies on the register probe there) | SETTLED: all three `rockchip,rk3308-dw-mshc` nodes in `arch/arm64/boot/dts/rockchip/rk3308.dtsi` (torvalds/linux master) carry `fifo-depth = <0x100>` = 256 words, matching the TRM's "256x32". Linux does not rely on the FIFOTH probe on that SoC. [V] |
| 32 | NXP LPC546xx FIFO depth and IP version (S12 has no VERID value; watermarks 15/16 suggest 32, the header's FIFO window is 64 words) | UNKNOWN; irrelevant for the register layout |

---

## 9. Verification log

Phase "Verify", 2026-12-23. The verifier assumed the notes were wrong until shown otherwise,
fetched every source again, and compared every offset, access type, reset value, bit position,
encoding, derived hex value and procedure step. Nothing in the repository was touched; only this
file was edited.

### 9.1 How the sources were obtained this time

| Source | How it was read by the verifier | Result |
|---|---|---|
| S1, S2 (Altera headers) | raw text from raw.githubusercontent.com; every `_OFST`, `_LSB`, `_MSB`, `_RESET` macro extracted by script into a per-register bit map; every field comment block of S2 and S1 read | all offsets, bit positions and reset values in sections 3 and 4 match |
| S3 (RK3308 TRM part 2, rev 1.1) | PDF fetched from the same mirror (7,240,204 bytes), text layer of pages 121-191 extracted with macOS PDFKit; all 71 pages read | matches; errata inside S3 recorded (9.4) |
| S4 (Cyclone V HPS TRM 683126 v21.2) | **raw HTML** of all 143 topics of chapter 15 through the portal API (`/api/khub/maps/<map>/toc`, `/topics/<id>/content`), converted to text; sections listed in the S4 row of section 1 read completely | every former [V2] statement confirmed in substance (two refinements: 9.3 items 3 and 13); tags upgraded to [V] |
| S4b (Arria 10 HPS TRM 683711 v25.3.1) | same API, 64 topics, diffed against S4 by script | Synopsys-marked text identical in substance, including both boot procedures |
| S5 (Linux `dw_mmc.h`, `dw_mmc.c`), S9 (`mmc.h`) | raw text; header read completely; functions read: watchdog, ctrl_reset, wait_while_busy, mci_send_cmd, prepare_command, prep_stop_abort, start_command, idmac reset/stop/init/prepare_desc/start, adjust_fifoth, ctrl_thld, submit_data(_dma), setup_bus, set_data_timeout, start_request, set_ios, hw_reset, reset, command_complete, data_complete, work_func, push/pull_data32, read/write_data_pio, interrupt, init_dma, probe. Also `synopsys-dw-mshc-common.yaml` and `rk3308.dtsi` | matches; two statements about Linux corrected (9.3) |
| S6 (U-Boot `dw_mmc.c`, `dwmmc.h`, `mmc.h`) | raw text, complete | matches |
| S7 (TF-A `dw_mmc.c`) | raw text, complete (432 lines) | matches; description of the driver refined |
| S8 (ESP-IDF `sdmmc_struct.h`) | raw text, complete; offsets recomputed from the struct layout | matches |
| S10 (Zephyr) | raw text of the files named in section 1 | the open question about the binding is settled (2.1) |
| S11 (Altera HWLIB driver), S12 (NXP header + driver), S13 (ESP32-P4 register header), S14 (JESD84-B51) | new sources, raw text | used to settle open points and as independent cross-checks |

No source was read through a summarising tool in this phase. Not reached: the Synopsys databook
(proprietary), the ESP32 TRM, the RK3288/RK3399 TRMs.

### 9.2 What was checked against what

| Part of these notes | Checked against | Verdict |
|---|---|---|
| 3.1 register offsets (every row of the table) | S1, S2 `_OFST` macros; S3 summary table; S5/S6/S7 macros; S8 struct layout; S12 struct layout; S13 `_REG` macros | all correct |
| 3.1 access types and reset values | S1/S2 layout tables and `_RESET` macros (CV fields summed by hand to 0x106 and 0x00c43081); S3 summary | all correct |
| 3.2 64-bit IDMAC map | S5 and S6 macros (they agree) | correct; still drivers-only |
| 4.1-4.24 every bit position and width | script-generated bit map from S2 macros; S1 layout tables; S3 field tables; S5/S6/S7 bit macros; S8 bit-fields; S12 masks; S13 `bitpos` | all correct |
| 4.x field semantics | S1/S2 field text, S3 field text, S4 Table 138 | correct, with the wording fixes of 9.3 |
| 4.11 CMD masks; 5.3/5.6/5.10/5.13 hex values; 5.4 FIFOTH defaults; 5.12 error masks; 5.15 timeout arithmetic | recomputed | all correct |
| 5.2 reset and init | S3 §3.6.3, §3.6.4-1/-14; S4 §15.5.1.4, §15.5.2.1, §15.5.3; S5 probe/reset; S6 init; S7 init | correct |
| 5.3 clock sequence | S3 §3.6.3 and §3.6.4-4; S4 §15.5.1.1, §15.5.2.3.1; S5, S6, S7, S11, S12 | correct |
| 5.5-5.9 command, PIO read/write, stop | S3 §3.6.4-5..-12, T3-2, T3-12..14; S4 §15.5.6-15.5.8, Tables 146-148, 154-158; S5/S6/S11 loops | correct |
| 5.10 IDMAC | S3 §3.3.3, T3-4/5/7; S4 §15.4.2.5-15.4.2.7, §15.5.9; S5/S6/S7/S11/S12 | correct after one ordering fix (9.3) |
| 5.11-5.12 busy, errors | S3 T3-1, §3.3.2-6, §3.6.4-16; S4 §15.4.3.4, §15.5.13; S5 | correct; version-dependent DTO wording added |
| 5.13 boot mode | S4 §15.5.14.1-15.5.14.6; S4b; S14 §6.3 | procedure text correct; contradictions with the register description stand |
| 5.14 RST_n | S3 §3.6.8; S2; S5; S12; S13; S14 Table 73, §7.4.83 | correct |
| 5.15 knobs | S1, S3 T3-11, §3.6.7; S4 §15.5.1, §15.5.12; S5 | one correction (which clock, 9.3) |
| 6, 7 (design proposals) | consistency with the verified rules | consistent; three additions |

### 9.3 Corrections (old -> new)

| # | Where | Old | New | Evidence |
|---|---|---|---|---|
| 1 | 4.13 STATUS errata | "S2 ... show 1 = condition true" for fifo_rx_watermark and fifo_full; only S1's enumerations inverted | S2's enumeration for fifo_rx_watermark is inverted too (only fifo_full was fixed there); conclusion (1 = true) unchanged, now backed by S6 and S11 | S1, S2 macros; S11 `alt_sdmmc_fifo_is_full` |
| 2 | 5.10.3 step order | Linux writes PLDMND = 1 after the data command | Linux writes PLDMND before the command (it is part of the DMA start that precedes the CMD write) | S5 `dw_mci_start_request` -> `dw_mci_submit_data` -> `dw_mci_idmac_start_dma`, then `dw_mci_start_command` |
| 3 | 5.15 card read threshold; 6.2 | threshold needed when the round-trip delay exceeds half a **card clock** period; "HTO risk only costs time, not data" | two of three passages name half a **`cclk_in`** period; stopping the card clock is documented as not allowed above that limit, so a FIFO-full clock stop is not unconditionally loss-free | S3 §3.6.4-15; S4 Table 170, §15.5.12.1, §15.5.7.4 |
| 4 | 4.14 FIFOTH | S1's MSIZE enumeration = "the only combinations allowed on Cyclone V" | the enumeration macros are inconsistent with the field encoding and must be ignored | S1/S2 macros vs S2 prose, S3, S5 |
| 5 | 4.1 / 5.10.3 / 6.1 CTRL bit 5 | "all three drivers set it with bit 25 ... set both" | bit 5 is optional for the IDMAC: two vendor drivers never set it | S11, S12 |
| 6 | Sources, S7 | TF-A driver "read-only" | read-oriented: it issues write commands but does not wait for their completion | S7 |
| 7 | 5.6 | response types of CMD16/35/36/38 tagged [M] | [V] | S9 |
| 8 | 2.1 | which Zephyr driver consumes `snps,dw-mshc`: not checked | none; base include of the SDHCI-type driver's binding | S10 |
| 9 | 2.1 | NXP SDIF "said to be the same IP, [M]" | same register layout, [V] | S12 |
| 10 | 5.13, 5.14, 5.11 | JEDEC facts [M] | [V] with section numbers; RST_n_FUNCTION described precisely (2-bit write-once field, 0/1/2) | S14 |
| 11 | whole file | [V2] (summarising tool) on all S4 facts | [V] (raw HTML) | S4, S4b |
| 12 | brief corrections, 5.1 | FIFO depth "= power-on FIFOTH.RX_WMark + 1" presented without reservation | reservation added: two vendor tables list FIFOTH reset 0; upstream RK3308 device tree states the depth explicitly | S3, S13, rk3308.dtsi |
| 13 | 4.9 | DTO "also set" after data errors, without version remark | 2.40a and 2.70a texts differ; SBE (and per one paragraph EBE) on read wait for the data timeout before DTO | S3 T3-1, S4 Table 138, §15.4.3.2.2.3 |
| 14 | 5.10.1 source list | S3 T3-4..T3-7 | S3's Table 3-6 is a misprint (repeats Table 3-5); DES2 taken from S4 Table 142 and drivers | S3, S4 |

No register offset, bit position, mask, reset value or derived hex constant had to be changed.

### 9.4 Errata found inside the sources (so nobody "fixes" the notes back)

- S3: Table 3-6 (DES2) repeats the DES1 table; the RST_n field table has the polarity and reset
  value opposite to its own summary and procedure; step 16 of §3.6.8 prints 0 where 1 is meant;
  TMOUT.data_timeout and BLKSIZ show reset 0 in the field tables but 0xffffff40 / 0x200 in the
  summary; §3.3.2-5 says the clock is disabled with "clk_en bit = 1"; FIFOTH reset is listed as 0;
  the init text refers to enable_OD_pullup (bit 24) which its CTRL table marks reserved.
- S1/S2: enumeration macros for STATUS (4.13), FIFOTH.MSIZE (4.14), RST_n (names ASSERT /
  DEASSERT attached to "active mode" / "not active mode") and, in S2 only, CMD.response_expect
  (names swapped) do not match the field text. Use bit positions and prose, not enumeration names.
- S4: §15.4.3.2.1.2 names the sbe bit for a missing CRC status (its table says EBE); Tables 154,
  156, 158 give card_number 1; the FSM description says a faulty descriptor is closed by setting
  OWN to 1 (closing means clearing OWN); the card-read-threshold inequalities mix words and bytes.
- S5: header macro `SDMMC_CMD_INDX` masks 5 bits (unused); the `card_busy` comment speaks of
  DAT[3:0]. S6: update-clock handling (5.3). S11: `alt_sdmmc_card_reset` polarity (4.19).
- S13: VERID default printed as 0x5432270a; FIFOTH RX_WMark drawn as 26:16; FIFOTH reset 0.
- S14: §6.3.3 points to "6.15.4" for the boot timing, which is §6.15.5-6.15.7.

### 9.5 Facts added by the verifier (all [V] unless marked)

Sections 2.3 (fixed SoC dividers in front of `cclk_in`), 4.9 fine print, 4.11 notes, 4.19
evidence table, 4.22 (BMOD.DE / SWR timing), 4.25 (FIFO window width), 5.1 (maximum depth,
probe caution), 5.2 (reset notes, documented init order), 5.3 (who follows the sequence, Cyclone V
variant), 5.5 (driver shortcuts, HLE in a polling mask), 5.6 (flag habits), 5.7 (small-FIFO
analysis, loop variants), 5.10 (alignment, endianness, "if enabled", FIFO reset on the first
descriptor), 5.12 (Linux recovery in detail, other error masks), 5.13 (device-side table from
JESD84-B51, Altera's "not used by our ROM" note, alternative-boot error behaviour, closing
notes, third candidate encoding), 5.14 (device timing and RST_n_ENABLE values), 5.15 (NCR),
6.2/6.3 and 7.5/7.7/7.8 (model options derived from the above).

### 9.6 Still not verified (see also section 8)

1. Everything about the target chip (section 8 item 1).
2. The alternative-boot CMD encoding, the boot abort encoding, use_hold_reg in boot commands,
   automatic end of mandatory boot: documentation contradicts itself or is silent; no public
   code runs boot mode on this IP; Altera did not use it.
3. Which clock period the "do not stop the card clock" limit refers to.
4. FIFOTH power-on value on integrations other than Altera's.
5. Whether int_enable gates the IDMAC interrupt; whether BMOD.SWR preserves DBADDR/IDINTEN ([D]
   yes); behaviour of a command issued with the card clock off; start_cmd timing for a buffered
   command; RXDR/TXDR re-assertion timing.
6. Long-response layout and FIFO byte order are confirmed only by driver code (five and two
   drivers), not by a sentence in a manual.
7. The 64-bit IDMAC register map and 8-word descriptor: Linux and U-Boot only.
8. Version history of the IP (what appeared in which release); maximum FIFO depth is [D].
9. Figures of S3, S4 and S14 (state machines, timing diagrams, boot flow charts): images, not read.
10. The Synopsys databook itself.
