# SDHCI standard register set + Synopsys DWC_mshc (SDHCI-compatible host) - implementation reference

Research date: 2026-12-23. Adversarial verification pass: 2026-12-23 (corrections are applied in place and
listed in the "Verification log" at the end). Scope: register-level facts and sequences needed to write (a) a tiny
eMMC-only SDHCI host driver for the Synopsys DesignWare Cores Mobile Storage Host Controller
"DWC_mshc" and (b) a C behavioural model of it for host tests.

Naming trap: **DWC_mshc** (this note) is the SDHCI-compatible core (register set 0x00-0xFF as in the
SD Association "SD Host Controller" specification + a vendor area). **DW_mshc / DWC_mobile_storage**
("dw_mmc", registers CTRL/PWREN/CLKDIV/...) is a different, non-SDHCI Synopsys core and is NOT covered here.

## 0. Evidence tags

| Tag | Meaning |
|---|---|
| `[V:Sx ...]` | I read this in source Sx (section 1) during this session. Text after the source id is the section / table / field. |
| `[M]` | From memory only. Not confirmed in any source this session. Do not treat as verified. |
| `[A]` | My own analysis / inference / arithmetic / design advice built on `[V]` facts. Not a quoted fact. |
| `UNKNOWN` | Could not be determined. |

All descriptions are in my own words; nothing below is copied text. Register names, offsets and bit
positions are facts taken from the sources.

## 1. Sources

| ID | Document | Revision / date | URL | Fetched? How used |
|---|---|---|---|---|
| S1 | SD Specifications Part A2, *SD Host Controller Simplified Specification* (SD Association, Technical Committee) | Version 3.00, 2011-02-25, 157 pages | Official (terms-acceptance gate): `https://www.sdcard.org/downloads/pls/archive/`. Copy actually read: `https://www.ercankoclar.com/wp-content/uploads/2017/11/SD-Specifications-Part-A2-SD-Host-Controller-Simplified-Specification.pdf` | YES, whole document read (text extracted from the PDF). Page footers identify it as the SDA v3.00 document. Main source for part (a). |
| S2 | *SD Host Controller Simplified Specification* | Version 4.20 (footer "(c) 2002-2018 SD Association"; sdcard.org lists release 2018-07-25) | Official (gated): `https://www.sdcard.org/downloads/pls/`. Excerpts read: `https://naizhengtan.github.io/26spring/docs/lab6/host_ctrl_registers.pdf` (p.32), `.../SDMA_cmd_config.pdf` (pp.36-47), `.../SDMA_status.pdf` (pp.50, 57-59, 76, 79-81), `.../SDMA_flow.pdf` (pp.173-174) | PARTIAL: only those 23 pages. Register map 0x00-0x7F, registers 0x00-0x0E, parts of Present State / Normal Interrupt Status, SDMA sequence. |
| S3 | Nuvoton MA35D1 NonOS BSP, `Library/Device/Nuvoton/MA35D1/Include/sdh_reg.h` (SPDX Apache-2.0) | branch `master` as of 2026-12-23 | `https://raw.githubusercontent.com/OpenNuvoton/MA35D1_NonOS_BSP/master/Library/Device/Nuvoton/MA35D1/Include/sdh_reg.h` | YES. Vendor register description of a DWC_mshc instance; the text names "Synopsys DesignWare Cores DWC_mshc/DWC_mshc_lite" and refers to the "DWC_mshc Databook". Main source for part (b) and for v4.x bit fields as implemented by DWC_mshc. |
| S4 | HPMicro hpm_sdk (SPDX BSD-3-Clause): `soc/HPM6700/ip/hpm_sdxc_regs.h`, `drivers/inc/hpm_sdxc_drv.h`, `drivers/src/hpm_sdxc_drv.c` | branch `main` as of 2026-12-23 | `https://raw.githubusercontent.com/hpmicro/hpm_sdk/main/soc/HPM6700/ip/hpm_sdxc_regs.h` (and the two driver paths in the same repo) | YES. Second vendor instance ("SDXC"); same register/field names incl. `MSHC_VER_ID`; one comment says "MSHC Host Controller". The header never says "Synopsys": identification as DWC_mshc is `[A]` from identical names/texts with S3. Vendor driver used to confirm init/tuning sequences. |
| S5 | Zephyr Project (SPDX Apache-2.0): `drivers/sdhc/sdhc_dwcmshc.h`, `sdhc_dwcmshc.c`, `sdhc_dwcmshc_rockchip.c`, `sdhc_standard_core.h` | branch `main` as of 2026-12-23 | `https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/main/drivers/sdhc/<file>` | YES, macro definitions and comments only in the first pass; the verification pass also read the driver logic (command flags, clock, PIO, error path, tuning, I/O settings). Third, independent confirmation of vendor-area offsets (Rockchip RK35xx glue) and of ADMA2 descriptor layouts. |
| S6 | Sophgo SG200X TRM, repo `sophgo/sophgo-doc` (BSD-2-Clause): `SG200X/TRM/contents/en/peripherals/sdmmc.rst`, `.../cn/peripherals/sdmmc_register_overview.table.rst` | branch `main` as of 2026-12-23 | `https://raw.githubusercontent.com/sophgo/sophgo-doc/main/SG200X/TRM/contents/en/peripherals/sdmmc.rst` | PARTIAL (overview, speed table, first application notes, register overview table). Independent vendor wording of the SDHCI sequences. Its vendor block is at 0x200 with a different layout: NOT a reference for DWC_mshc offsets. |
| S7 | Synopsys product page "SD/eMMC Host Controller IP" | web page, 2026-12-23 | `https://www.synopsys.com/dw/ipdir.php?ds=dwc_sd_emmc_host_controller` | YES (feature list only). |
| S8 | Infineon AURIX TC4xx Documentation v1.0.0, SDMMC "Feature list" and "Functional overview" | web pages, 2026-12-23 | `https://documentation.infineon.com/aurixtc4xx/docs/hdx1540271101891`, `.../caw1540271102247` | YES. Block-level only (no registers). Cites SD Host Controller Standard Specification v4.20 and eMMC 5.1. Lists "Programmed Input Output (PIO) - operation without DMA", SDMA, ADMA2, ADMA3 and a 1 KB SRAM for two 512-byte blocks. |

Sources added by the verification pass (same day, see "Verification log" at the end):

| ID | Document | Revision / date | URL | Fetched? How used |
|---|---|---|---|---|
| S1b | SD Specifications Part A2, *SD Host Controller Simplified Specification* | Version 2.00, 2007-02-08, 144 pages | Copy read: `https://www.ercankoclar.com/wp-content/uploads/2017/11/Simplified_SD_Host_Controller_Spec.pdf` (title page and footers identify the SDA v2.00 document) | YES, selected parts: Table 2-1, Table 1-11 (the 64-bit ADMA2 descriptor that v3.00 removed), DMA Select. |
| S3d | Nuvoton MA35D1 NonOS BSP driver for the same DWC_mshc instance as S3: `Library/StdDriver/src/sdh.c`, `Library/StdDriver/inc/sdh.h` (SPDX Apache-2.0) | branch `master` as of 2026-12-23 | `https://raw.githubusercontent.com/OpenNuvoton/MA35D1_NonOS_BSP/master/Library/StdDriver/src/sdh.c` (and `inc/sdh.h`) | YES. Vendor driver: command flags, reset, clock, error handling, tuning, `VENDOR0_BA = SDH0_BASE + 0x500`. SDMA only (no PIO path). |
| S4m | HPMicro hpm_sdk (BSD-3-Clause): `middleware/hpm_sdmmc/lib/hpm_sdmmc_common.c`, `hpm_sdmmc_emmc.c`, `hpm_sdmmc_host.c`; `soc/HPM6700/HPM6750/hpm_sdxc_soc_drv.h`; `soc/*/hpm_soc_feature.h`; `soc/HPM6700/HPM6750/HPM6750_svd.xml` | branch `main` as of 2026-12-23 | `https://raw.githubusercontent.com/hpmicro/hpm_sdk/main/<path>` | YES (targeted reads). Command types used by the card layer, SoC glue outside the core, PIO feature macro, SVD (its reset values are all-zero placeholders, see 4.26). |
| S9 | Infineon AURIX TC3xx (TC39B) SFR headers `IfxSdmmc_reg.h`, `IfxSdmmc_regdef.h` (header text: "Version: TC39XB_UM_V1.5.0, Specification: TC3xx User Manual V1.5.0") and iLLD driver `Sdmmc/Std/IfxSdmmc.c`, `IfxSdmmc.h`, `Sdmmc/Emmc/IfxSdmmc_Emmc.c` (Boost Software License 1.0) | repo `Infineon/AURIX_code_examples`, branch `master` as of 2026-12-23 | `https://raw.githubusercontent.com/Infineon/AURIX_code_examples/master/code_examples/Blinky_LED_1_KIT_TC397_TFT/Libraries/Infra/Sfr/TC39B/_Reg/IfxSdmmc_reg.h` (regdef next to it); driver under `.../Libraries/iLLD/TC39B/Tricore/Sdmmc/` | YES. Fourth instance with the DWC_mshc register names (`MSHC_VER_ID`, `MBIU_CTRL`, `EMMC_CTRL`, `BOOT_CTRL`, `EMBEDDED_CTRL`, `P_VENDOR_SPECIFIC_AREA`). The files never say "Synopsys": identification is `[A]` by identical names, as for S4. Vendor area at **0x180**, not 0x500. Vendor driver with a PIO path. |
| S10 | OpenBSD `sys/dev/fdt/dwmshc.c` (ISC licence), driver for the Rockchip RK3528/RK3568/RK3588 instances | `$OpenBSD: dwmshc.c,v 1.9 2026/04/07` | `https://raw.githubusercontent.com/openbsd/src/master/sys/dev/fdt/dwmshc.c` | YES, register macros only. Independent non-GPL list of absolute offsets 0x500-0x544 and their bits. |
| S11 | Linux kernel, GPL-2.0: `drivers/mmc/host/sdhci-of-dwcmshc.c`, `sdhci-pci-dwc-mshc.c`, `sdhci-of-bst.c`, `sdhci.h`, `sdhci-uhs2.h` | `torvalds/linux` branch `master` as of 2026-12-23 | `https://raw.githubusercontent.com/torvalds/linux/master/drivers/mmc/host/<file>` | YES, macro names and numeric values only, used as FACTS for cross-checking (offsets, bit positions). No code or comment text was copied. |

Sources looked for but NOT read (be honest about the gaps):

- **sdcard.org official PDFs**: download page requires pressing "Accept" on legal terms. Nobody was present
  to approve that, so I did not accept them and did not download from sdcard.org. S1/S2 were read from
  third-party hosted copies of the same documents.
- **Synopsys DWC_mshc Databook / User Guide**: not public. Never seen.
- **Rockchip RK3568 TRM** (`https://dl.radxa.com/rock3/docs/hw/datasheet/Rockchip%20RK3568%20TRM%20Part2%20V1.1-20210301.pdf`,
  44.8 MB; Part 1 17.9 MB): exists, but exceeds the 10 MB limit of the fetch tool; not read. RK3588 TRM: same.
- **T-Head TH1520 manuals** (git.beagleboard.org): behind a bot-check page; not bypassed, not read.
- **TI DRA821/AM64 TRM HTML**: page exceeds the fetch limit; not read.
- **Intel Agilex 5 HPS**: `[M]` uses a Cadence SD/eMMC host, not DWC_mshc; not checked. **StarFive JH7110**: `[M]`
  uses DW_mshc (dw_mmc), not DWC_mshc; not checked.
- **JEDEC JESD84 (eMMC)**: not read in this task; every eMMC-protocol statement below is `[M]`. The sibling
  note `research/emmc-jedec.md` (written by another agent in the same run) covers the device
  side with its own evidence tags and is the authority for response types, timings (RST_n, tuning), speed
  modes and EXT_CSD; this note only covers the host controller.
- The original research pass took no fact from GPL driver source. The verification pass cross-checked a
  small number of offsets and bit positions against the Linux kernel (S11); every such item carries the tag
  `S11`, is a plain fact (register name, offset, bit number) and no GPL code or comment text is reproduced.
- **Infineon AURIX TC4x SDMMC training PDF** (`infineon.com/.../infineon-aurix-tc4x-secure-digital-multi-media-card-v1.0.pdf-training-en.pdf`):
  HTTP 403 for the fetch tool; not read. (A web-search result summary says it names "DWC_mshc"; a search
  summary is not a read source, so that stays `[M]`.)
- **SD Host Controller Simplified Specification v4.20, complete**: only the 23 excerpt pages of S2 were found.
  The only complete third-party copy seen in search results is on a document-sharing site that the fetch tool
  cannot read.

## 2. Overview

- SDHCI = one 256-byte register set per slot, offsets 0x00-0xFF; 0xF0-0xFF is a "common area". The host
  controller must accept byte, word and double-word accesses; reserved bits read 0 and ignore writes
  `[V:S1 1.2, 2.1.1]`.
- Register groups: command generation 0x00-0x0F, response 0x10-0x1F, buffer data port 0x20-0x23,
  host control/present state 0x24-0x2F, interrupts 0x30-0x3D, host control 2 0x3E-0x3F, capabilities
  0x40-0x4F, force event 0x50-0x53, ADMA 0x54-0x5F, preset values 0x60-0x6F, shared bus 0xE0-0xE3 (v3),
  common 0xF0-0xFF `[V:S1 Fig 1-2]`.
- Version register 0xFE low byte: 0x00 = v1.00, 0x01 = v2.00, 0x02 = v3.00 `[V:S1 T2-46]`; 0x03 = v4.00,
  0x04 = v4.10, 0x05 = v4.20 `[V:S3 HOST_CNTRL_VERS_R]`.
- Data paths: PIO through the 32-bit Buffer Data Port, SDMA (single address, interrupt at buffer boundary),
  ADMA2 (descriptor table) `[V:S1 1.4, 1.13]`. ADMA3 exists from v4.x `[V:S3]` (ignore).
- The host driver runs on the system clock, the card on SDCLK; the controller synchronises. Software cannot
  control the bus in real time, only through registers `[V:S1 1.9]`.
- **DWC_mshc**: Synopsys SD/eMMC host IP. Product page: SD 6.0, SDIO 4.10, eMMC 5.1, SDMA/ADMA2/ADMA3, AXI
  master 32/64-bit, HS400, command queueing engine, software/assisted/hardware tuning `[V:S7]`. The DWC
  register description lists specification version codes up to 0x05 = v4.20 `[V:S3]` and an AHB master
  option with selectable burst types `[V:S3 MBIU_CTRL_R]`.
- One SoC host that claims SD Host Controller Standard Specification v4.20 + eMMC 5.1 (Infineon AURIX TC4xx
  SDMMC) is built from a register unit, a DMA engine, a FIFO controller with a single-port RAM packet
  buffer, a slave bus for the registers and a master bus for DMA `[V:S8]`. The same pages list PIO
  ("operation without DMA"), SDMA, ADMA2 and ADMA3 as transfer modes and a 1 KB SRAM that buffers up to two
  512-byte blocks `[V:S8]`. That this SDMMC is a DWC_mshc instance is `[M]`; the pages do not name the IP
  vendor. The older AURIX TC3xx SDMMC has SFR headers with exactly the DWC_mshc register names `[V:S9]`
  (identification by names only, `[A]`).
- DWC_mshc adds: pointer registers at 0xE6/0xE8/0xEA, a vendor area (version, MSHC control, bus-master
  control, eMMC control, boot control, tuning control/status), and a command-queueing register block
  `[V:S3, S4]`. The vendor area sits at 0x500 on MA35D1, HPM6700 and RK35xx `[V:S3d; S4; S5; S10]` but at
  **0x180** on AURIX TC39B `[V:S9]`: it is a configuration parameter, read the pointer.
- Instances for which a non-GPL driver or header was read in this work: Nuvoton MA35D1 (S3/S3d), HPMicro
  HPM6700 family (S4/S4m), Rockchip RK3568/RK3588 (S5, S10), Infineon AURIX TC39B (S9). The Linux driver
  (S11) has device-tree match entries for Rockchip RK3568/RK3576/RK3588, T-Head TH1520, Canaan K230, Sophgo
  CV1800B/SG2002/SG2042, ESWIN EIC7700, StarFive JHB100, HPE GSC and a generic "snps,dwcmshc-sdhci"
  `[V:S11]`; it also defines a PHY register block at 0x300 that its TH1520, K230, SG2042 and EIC7700 code
  paths program (section 3.2).
- DWC_mshc exports many controls as *signals* for SoC glue instead of implementing them inside the core:
  `intclk_en`, `intclk_stable`, `card_clk_en`, `card_clk_stable`, `clk2card_on`, `card_clk_freq_sel[9:0]`,
  `card_clk_gen_sel`, `sd_vdd1_on`, `sd_vdd1_sel`, `uhs1_swvolt_en`, `uhs1_drv_sth`, `sample_cclk_sel`,
  `tuning_cclk_sel`, `autotuning_cclk_sel`, `sd_rst_n`, `sd_rst_n_oe`, `card_detect_n`, `card_write_prot`,
  `host_reg_vol_stable`, `led_control` `[V:S3/S4 field descriptions]`. **Consequence `[A]`: clock division,
  power switching, delay lines and card detect behave as the SoC integration wired them; the SDHCI
  registers may be only requests.** These are chip facts that are UNKNOWN for the target chip.

## 3. Register map

### 3.1 Standard SDHCI registers (offsets from the controller base)

Width = natural register width. "Ver" = first spec version that defines it.

| Off | Width | Name | Ver | DWC_mshc name (S3) | Evidence |
|---|---|---|---|---|---|
| 0x00 | 32 | SDMA System Address / Argument 2 (v3); 32-bit Block Count when Host Version 4 Enable = 1 (v4.10) | 1 / 3 / 4.10 | SDMASA_R | `[V:S1 T2-1, 2.2.1; S2 2.2.1]` |
| 0x04 | 16 | Block Size | 1 | BLOCKSIZE_R | `[V:S1 2.2.2]` |
| 0x06 | 16 | (16-bit) Block Count | 1 | BLOCKCOUNT_R | `[V:S1 2.2.3; S2 2.2.3]` |
| 0x08 | 32 | Argument 1 | 1 | ARGUMENT_R | `[V:S1 2.2.4]` |
| 0x0C | 16 | Transfer Mode | 1 | XFER_MODE_R | `[V:S1 2.2.5; S2 2.2.5]` |
| 0x0E | 16 | Command | 1 | CMD_R | `[V:S1 2.2.6; S2 2.2.6]` |
| 0x10, 0x14, 0x18, 0x1C | 4 x 32 | Response 0-1, 2-3, 4-5, 6-7 (REP[127:0]) | 1 | RESP01_R .. RESP67_R | `[V:S1 2.2.7]` |
| 0x20 | 32 | Buffer Data Port | 1 | BUF_DATA_R | `[V:S1 2.2.8]` |
| 0x24 | 32 | Present State | 1 | PSTATE_REG | `[V:S1 2.2.9]` |
| 0x28 | 8 | Host Control 1 | 1 | HOST_CTRL1_R | `[V:S1 2.2.10]` |
| 0x29 | 8 | Power Control | 1 | PWR_CTRL_R | `[V:S1 2.2.11]` |
| 0x2A | 8 | Block Gap Control | 1 | BGAP_CTRL_R | `[V:S1 2.2.12]` |
| 0x2B | 8 | Wakeup Control | 1 | WUP_CTRL_R | `[V:S1 2.2.13]` |
| 0x2C | 16 | Clock Control | 1 | CLK_CTRL_R | `[V:S1 2.2.14]` |
| 0x2E | 8 | Timeout Control | 1 | TOUT_CTRL_R | `[V:S1 2.2.15]` |
| 0x2F | 8 | Software Reset | 1 | SW_RST_R | `[V:S1 2.2.16]` |
| 0x30 | 16 | Normal Interrupt Status | 1 | NORMAL_INT_STAT_R | `[V:S1 2.2.17]` |
| 0x32 | 16 | Error Interrupt Status | 1 | ERROR_INT_STAT_R | `[V:S1 2.2.18]` |
| 0x34 | 16 | Normal Interrupt Status Enable | 1 | NORMAL_INT_STAT_EN_R | `[V:S1 2.2.19]` |
| 0x36 | 16 | Error Interrupt Status Enable | 1 | ERROR_INT_STAT_EN_R | `[V:S1 2.2.20]` |
| 0x38 | 16 | Normal Interrupt Signal Enable | 1 | NORMAL_INT_SIGNAL_EN_R | `[V:S1 2.2.21]` |
| 0x3A | 16 | Error Interrupt Signal Enable | 1 | ERROR_INT_SIGNAL_EN_R | `[V:S1 2.2.22]` |
| 0x3C | 16 | Auto CMD Error Status | 1 (as Auto CMD12) | AUTO_CMD_STAT_R | `[V:S1 2.2.23]` |
| 0x3E | 16 | Host Control 2 | 3 | HOST_CTRL2_R | `[V:S1 2.2.24]` |
| 0x40 | 64 | Capabilities (0x40 low, 0x44 high) | 1 | CAPABILITIES1_R, CAPABILITIES2_R | `[V:S1 2.2.25]` |
| 0x48 | 64 | Maximum Current Capabilities (0x4C reserved in v3) | 1 | CURR_CAPABILITIES1_R, _2_R | `[V:S1 2.2.26]` |
| 0x50 | 16 | Force Event for Auto CMD Error Status (write-only) | 2 | FORCE_AUTO_CMD_STAT_R | `[V:S1 2.2.27]` |
| 0x52 | 16 | Force Event for Error Interrupt Status (write-only) | 2 | FORCE_ERROR_INT_STAT_R | `[V:S1 2.2.28]` |
| 0x54 | 8 | ADMA Error Status | 2 | ADMA_ERR_STAT_R | `[V:S1 2.2.29]` |
| 0x58 | 64 | ADMA System Address (0x58 low, 0x5C high) | 2 | ADMA_SA_LOW_R, ADMA_SA_HIGH_R | `[V:S1 2.2.30]` |
| 0x60 | 16 | Preset Value: Initialization | 3 | PRESET_INIT_R | `[V:S1 T2-41]` (S3 comment says 0x5C; its own struct and S1 say 0x60) |
| 0x62 | 16 | Preset Value: Default Speed | 3 | PRESET_DS_R | `[V:S1 T2-41]` |
| 0x64 | 16 | Preset Value: High Speed | 3 | PRESET_HS_R | `[V:S1 T2-41]` |
| 0x66 | 16 | Preset Value: SDR12 | 3 | PRESET_SDR12_R | `[V:S1 T2-41]` |
| 0x68 | 16 | Preset Value: SDR25 | 3 | PRESET_SDR25_R | `[V:S1 T2-41]` |
| 0x6A | 16 | Preset Value: SDR50 | 3 | PRESET_SDR50_R | `[V:S1 T2-41]` |
| 0x6C | 16 | Preset Value: SDR104 | 3 | PRESET_SDR104_R | `[V:S1 T2-41]` |
| 0x6E | 16 | Preset Value: DDR50 | 3 | PRESET_DDR50_R | `[V:S1 T2-41]` |
| 0x74 | 16 | Preset Value for UHS-II | 4 | PRESET_UHS2_R | `[V:S2 T2-1 p.32; S3]` |
| 0x78 | 64 | ADMA3 ID (Integrated Descriptor) Address (0x78 low, 0x7C high) | 4 | ADMA_ID_LOW_R | `[V:S2 T2-1 p.32; S3]` |
| 0x80-0xCF | - | UHS-II registers (v4): block size 0x80, block count 0x84, command packet 0x88, transfer mode 0x9C, command 0x9E, response 0xA0, message 0xB4/0xB8, device interrupt 0xBC-0xBF, software reset 0xC0, timer 0xC2, UHS-II interrupt status / status enable / signal enable 0xC4 / 0xC8 / 0xCC. Not used in SD/eMMC mode | 4 | - | Offsets `[V:S11 sdhci-uhs2.h]` (the spec pages themselves were not read); S2 p.58 mentions "UHS-II Block Size (080h)" and "UHS-II Command (09Eh)" `[V:S2]`. (The earlier draft of this note gave the range as 0x80-0xBF from memory: wrong, it extends to 0xCF.) |
| 0xE0 | 32 | Shared Bus Control (v3, optional) | 3 | - | `[V:S1 2.2.32]` |
| 0xE0, 0xE2, 0xE4 | 16 | v4: pointers for UHS-II settings (0xE0) / UHS-II host capabilities (0xE2) / test (0xE4) | 4 | - | 0xE0 and 0xE2 `[V:S11 sdhci-uhs2.h]`; 0xE4 `[M]` |
| 0xE6 | 16 | Pointer for Embedded Control (bits 11:0 = offset) | 4 | P_EMBEDDED_CNTRL | `[V:S3; S4; S11]` |
| 0xE8 | 16 | Pointer for Vendor Specific Area 1 (bits 11:0 = base offset of the vendor registers) | 4 | P_VENDOR_SPECIFIC_AREA | `[V:S3; S4; S5; S9; S11]` |
| 0xEA | 16 | Pointer for Vendor Specific Area 2 (in DWC_mshc = base of the command-queueing registers). Field width: 16 bits in S3 and S4, 12 bits (11:0) in S9 | 4 | P_VENDOR2_SPECIFIC_AREA | `[V:S3; S4; S9]` |
| 0xFC | 16 | Slot Interrupt Status | 1 | SLOT_INTR_STATUS_R | `[V:S1 2.2.33]` |
| 0xFE | 16 | Host Controller Version | 1 | HOST_CNTRL_VERS_R | `[V:S1 2.2.34]` |

32-bit views used by some headers (little endian): 0x04 = Block Size + Block Count<<16; 0x0C = Transfer
Mode + Command<<16; 0x28 = HostCtl1 + Power<<8 + BlockGap<<16 + Wakeup<<24; 0x2C = Clock + Timeout<<16 +
SwReset<<24; 0x30 = Normal + Error<<16 (same for 0x34, 0x38); 0x3C = AutoCmdErr + HostCtl2<<16; 0x50 =
both force-event registers; 0xFC = SlotInt + Version<<16 `[V:S4 struct + masks; S6 table]`.

### 3.2 DWC_mshc vendor-specific area 1

Base = `read16(0xE8) & 0x0FFF`. Observed base = **0x500** on MA35D1 `[V:S3; S3d sdh.h VENDOR0_BA]`, HPM6700
`[V:S4]`, RK3528/RK3568/RK3588 `[V:S10 absolute offsets]`, and as the fallback default in the Rockchip glue
`[V:S5 DWCMSHC_AREA1_DEFAULT]`; observed base = **0x180** on Infineon AURIX TC39B `[V:S9]`. The Sophgo
CV1800B/SG200x controller, which Linux drives as a DWC_mshc variant `[V:S11 match table]`, has its vendor
block at 0x200 with a different, SoC-specific layout `[V:S6 register overview]`. **Always read the pointer**
`[A]`; never hard-code 0x500.

| Offset from base (abs. when base = 0x500) | Width | Name | Evidence |
|---|---|---|---|
| +0x00 (0x500) | 32 | MSHC_VER_ID_R: release number of the core (RO) | `[V:S3; S4; S9 (0x180); S10]` |
| +0x04 (0x504) | 32 | MSHC_VER_TYPE_R: release type (RO) | `[V:S3; S4; S9 (0x184); S10]` |
| +0x08 (0x508) | 8 | MSHC_CTRL_R: MSHC control (the Rockchip glue and Linux call this offset "HOST_CTRL3") | `[V:S3; S5; S10; S11]`. Not listed in S4 and S9. |
| +0x10 (0x510) | 8 (S3) / declared 32 (S9) | MBIU_CTRL_R: bus-master (AHB) burst control | `[V:S3 comment (0x510); S9 (0x190 = 0x180 + 0x10); S11 sdhci-of-bst.c (0x510)]`. **S3's C struct is wrong here**: its padding places the member at +0x0E, and S3d writes the register through that struct, i.e. to the wrong address. Use +0x10. Not present in S4. |
| +0x2C (0x52C) | 16 | EMMC_CTRL_R: eMMC control | `[V:S3; S4; S5; S9 (0x1AC); S10; S11]` |
| +0x2E (0x52E) | 16 | BOOT_CTRL_R: eMMC boot control | `[V:S4]` (bits 16-31 of the 32-bit word at 0x52C), `[V:S9]` (0x1AE = 0x180 + 0x2E), `[V:S10]` (0x52e), `[V:S3 struct layout]`. Four sources agree; **S3's comment "Offset: 0x530" is an error in that header.** |
| +0x30 (0x530) | 32 | GP_IN_R general purpose input port | `[M]` existence and offset; not in S3/S4/S9/S10. S4 marks 0x530-0x53F reserved on its SoC |
| +0x34 (0x534) | 32 | GP_OUT_R general purpose output port | A vendor-area register named "GPIO_OUT" at +0x34 exists in the Linux glue for the Synopsys PCI prototyping platform, where bit 0 resets an external clock generator `[V:S11 sdhci-pci-dwc-mshc.c]`. Not in S3/S4/S9/S10. Function is integration-specific |
| +0x40 (0x540) | 32 | AT_CTRL_R: tuning / auto-tuning control | `[V:S3; S4; S5; S10; S11]`. Absent in S9 (that SoC has no tuning) |
| +0x44 (0x544) | 32 | AT_STAT_R: tuning / auto-tuning status | `[V:S3; S4; S10; S11]` |
| pointed to by 0xE6 | 32 | EMBEDDED_CTRL_R: embedded control (successor of the v3 Shared Bus Control, same field layout) | Pointer `[V:S3; S4]`. Field layout `[V:S3 SDH_EMBEDDED_CTRL_* macros; S9 regdef]`, see section 4.20. Location on AURIX TC39B: 0x280 `[V:S9]`; elsewhere read the pointer |

PHY / delay-line register blocks are NOT part of the vendor area and differ per SoC:

| SoC family | Block | Evidence |
|---|---|---|
| Rockchip RK3528 / RK3568 / RK3588 | Rockchip DLL registers at absolute 0x800 (DLL_CTRL), 0x804 (RXCLK), 0x808 (TXCLK), 0x80C (STRBIN), 0x810 (CMDOUT), 0x81C (MISC_CON, S5 and S11 only), 0x840 (DLL_STATUS0), 0x844 (DLL_STATUS1, S10 only) | `[V:S5; S10; S11]` |
| TH1520 / K230 / SG2042 / EIC7700 / JHB100 class (PHY block that S11 names with a DWC_MSHC prefix; that it is the Synopsys SD/eMMC PHY is `[M]`) | Block at absolute 0x300 (a constant in S11, not read from a pointer register): PHY_CNFG +0x00 (bit 0 reset release, bit 1 power-good, 19:16 / 23:20 pad drive P / N), CMDPAD_CNFG +0x04, DATAPAD_CNFG +0x06, CLKPAD_CNFG +0x08, STBPAD_CNFG +0x0A, RSTNPAD_CNFG +0x0C (16-bit pad registers: 2:0 receiver select with 1 = 1.8 V and 2 = 3.3 V, 4:3 weak pull, 8:5 / 12:9 slew P / N), COMMDL_CNFG +0x1C, SDCLKDL_CNFG +0x1D, SDCLKDL_DC +0x1E, SMPLDL_CNFG +0x20, ATDL_CNFG +0x21, DLL_CTRL +0x24, DLL_CNFG1 +0x25, DLL_CNFG2 +0x26, DLLDL_CNFG +0x28, DLL_OFFST +0x29, DLLBT_CNFG +0x2C, DLL_STATUS +0x2E (bit 0 locked, bit 1 error) | `[V:S11 sdhci-of-dwcmshc.c macro names and values]`. No vendor document read; treat as a map, not as a programming guide |
| HPMicro HPM6700 | No PHY registers inside the controller: TMCLK enable, clock inversion, card-clock delay chain and strobe delay live in SoC control registers outside the core | `[V:S4m hpm_sdxc_soc_drv.h]` |
| Infineon AURIX TC39B | SoC wrapper registers after the core: CLC 0x300, module ID 0x304, access enable 0x30C / 0x310, kernel reset 0x314 / 0x318 / 0x31C | `[V:S9]` |

PHY programming for HS200/HS400 is SoC-specific and UNKNOWN for the target chip.

### 3.3 Command-queueing (CQE) block = vendor area 2 (ignore for a tiny driver)

Base = `read16(0xEA)`; absolute 0x180 on HPM6700. Registers (absolute offsets on HPM6700) `[V:S4 struct]`:
CQVER 0x180, CQCAP 0x184, CQCFG 0x188, CQCTL 0x18C, CQIS 0x190, CQISE 0x194, CQISGE 0x198, CQIC 0x19C,
CQTDLBA 0x1A0, CQTDBR 0x1A8, CQTCN 0x1AC, CQDQS 0x1B0, CQDPT 0x1B4, CQTCLR 0x1B8, CQSSC1 0x1C0, CQSSC2
0x1C4, CQCRDCT 0x1C8, CQRMEM 0x1D0, CQTERRI 0x1D4, CQCRI 0x1D8, CQCRA 0x1DC.

## 4. Bit fields

Attribute legend `[V:S1 T2-2]`: RO = read only, never changes; ROC = read-only status, 0 after reset;
RW = read/write; RW1C = write 1 clears, write 0 no effect; RWAC = write 1 requests, hardware clears,
write 0 no effect; HwInit = fixed by hardware/firmware, read-only; Rsvd = reads 0, write ignored;
WO = write-only address.

### 4.1 0x00 SDMA System Address / Argument 2 / 32-bit Block Count (RW)

| Mode | Meaning | Evidence |
|---|---|---|
| SDMA, Host Version 4 Enable = 0 | 32-bit system address of the data buffer. After the controller stops at a buffer boundary it holds the next address; writing the top byte (offset 0x03) restarts the transfer. Read only when no transfer is running. | `[V:S1 2.2.1]` |
| Auto CMD23 (v3) | Argument of the automatically issued CMD23 = 32-bit block count. Not usable together with SDMA in v3 mode. Per S1 the controller does NOT count the transfer with this register: without ADMA the transfer length still comes from the 16-bit Block Count (0x06, max 65535), with ADMA from the descriptor table. | `[V:S1 2.2.1, 1.15, T1-14]` |
| Host Version 4 Enable = 1 | Register becomes the 32-bit block count (0 = stop count); SDMA then uses the ADMA System Address register (0x58) and may use Auto CMD23. Selected only when the 16-bit Block Count (0x06) is 0. (In v4.00 it served as a 32-bit count only for the Auto CMD23 argument; the general 32-bit count is a v4.10 definition.) | `[V:S2 2.2.1, 2.2.3; S3]` |

DWC note: with Host Version 4 Enable = 0 and Auto CMD23 on non-DMA/ADMA transfers, write 0 to 0x06 first,
then the non-zero count here `[V:S3 BLOCKCOUNT_R, SDMASA_R notes]`. **This vendor text conflicts with S1** for
the non-DMA case (S1: the 16-bit count controls the length; a 16-bit count of 0 with Block Count Enable = 1
means "no transfer", T2-8). Which rule the core follows in v3-compatible mode is not confirmed by any driver
read here: S9 uses Auto CMD23 only in v4 mode with the 16-bit count set to the block number, S5 uses Auto
CMD12, S3d and S4 use DMA. `[A]` The tiny driver should not use Auto CMD23 in v3-compatible mode: send CMD23
itself (normal command), then CMD18/CMD25 with Block Count Enable = 1 and the 16-bit count.

### 4.2 0x04 Block Size (16 bit)

| Bits | Attr | Field | Values | Evidence |
|---|---|---|---|---|
| 11:0 | RW | Transfer Block Size | 0 = no data transfer; 1..0x800 bytes (limit = Max Block Length capability). Memory cards: 512. Write ignored / read invalid during a transfer. | `[V:S1 T2-4]` |
| 14:12 | RW | (Host) SDMA Buffer Boundary | n -> 4 KiB << n (0 = 4K ... 7 = 512K). SDMA pauses and raises DMA Interrupt when the address carries out of that boundary. Unused by ADMA and PIO. | `[V:S1 T2-4]` |
| 15 | Rsvd | - | 0 | `[V:S1]` |

### 4.3 0x06 Block Count (16 bit, RW)

Number of blocks; used only when Block Count Enable = 1 and for multi-block transfers; decremented per
block; 0 = stop count (no block transferred). Access only while idle `[V:S1 T2-5]`.

### 4.4 0x08 Argument 1 (32 bit, RW)

Command argument = bits 39:8 of the command frame `[V:S1 T2-6]`.

### 4.5 0x0C Transfer Mode (16 bit)

Writes are ignored while Command Inhibit (DAT) = 1 `[V:S1 2.2.5]`.

| Bit | Attr | Field | Values | Evidence |
|---|---|---|---|---|
| 0 | RW | DMA Enable | 1 = use DMA selected by Host Control 1 DMA Select; DMA starts when Command upper byte is written | `[V:S1 T2-7]` |
| 1 | RW | Block Count Enable | 1 = use Block Count register (multi-block only). 0 = infinite transfer, or ADMA2 length given only by descriptors (mandatory if > 65535 blocks). DWC text: set 0 when ADMA is used | `[V:S1 T2-7, 1.15; S3]` |
| 3:2 | RW | Auto CMD Enable | 00 off, 01 Auto CMD12, 10 Auto CMD23, 11 reserved (v3) / Auto CMD Auto Select (v4.10: picks CMD23 or CMD12 from Host Control 2 CMD23 Enable) | `[V:S1 T2-7; S2 2.2.5]` |
| 4 | RW | Data Transfer Direction Select | 1 = read (card to host), 0 = write; 0 for non-data commands | `[V:S1 T2-7]` |
| 5 | RW | Multi / Single Block Select | 1 = multiple block | `[V:S1 T2-7]` |
| 6 | RW | Response Type R1/R5 | v4.00: 0 = R1, 1 = R5 for the response error check | `[V:S2 2.2.5]` |
| 7 | RW | Response Error Check Enable | v4.00: controller checks R1/R5 error bits, raises Response Error | `[V:S2 2.2.5]` |
| 8 | RW | Response Interrupt Disable | v4.00: suppress Command Complete (use with bit 7) | `[V:S2 2.2.5]` |
| 15:9 | Rsvd | - | (15:6 reserved in v3) | `[V:S1; S2]` |

Transfer type `[V:S1 T2-8]`: Multi = 0 -> single block. Multi = 1, BlockCountEnable = 0 -> infinite.
Multi = 1, BCE = 1, count != 0 -> multiple. Multi = 1, BCE = 1, count = 0 -> no transfer ("stop").

Useful constants `[A]` (v3 bits only): single read 0x0010; single write 0x0000; multi read with count
0x0032; multi write with count 0x0022; + Auto CMD12 add 0x0004; + Auto CMD23 add 0x0008; + DMA add 0x0001.

### 4.6 0x0E Command (16 bit)

Writing the upper byte (offset 0x0F) issues the command. The controller does not block the write when
Command Inhibit (CMD) = 1; the driver must check first `[V:S1 2.2.6]`.

| Bits | Attr | Field | Values | Evidence |
|---|---|---|---|---|
| 1:0 | RW | Response Type Select | 00 none; 01 136-bit; 10 48-bit; 11 48-bit + busy check | `[V:S1 T2-9]` |
| 2 | RW | Sub Command Flag | v4.10 (Rsvd in v3); driver bookkeeping only | `[V:S2 2.2.6]` |
| 3 | RW | Command CRC Check Enable | 1 = check response CRC | `[V:S1 T2-9]` |
| 4 | RW | Command Index Check Enable | 1 = check response index | `[V:S1 T2-9]` |
| 5 | RW | Data Present Select | 1 = data on DAT lines. 0 for CMD-only commands and for busy-only (R1b) commands | `[V:S1 T2-9]` |
| 7:6 | RW | Command Type | 00 normal; 01 suspend; 10 resume; 11 abort (CMD12, or CMD52 I/O abort) | `[V:S1 T2-9]` |
| 13:8 | RW | Command Index | 0..63 | `[V:S1 T2-9]` |
| 15:14 | Rsvd | - | | `[V:S1]` |

Response-type encoding `[V:S1 T2-10]`:

| Response | RespType | Index chk | CRC chk | Low-byte value (no data) `[A]` |
|---|---|---|---|---|
| none | 00 | 0 | 0 | 0x00 |
| R2 | 01 | 0 | 1 | 0x09 |
| R3, R4 | 10 | 0 | 0 | 0x02 |
| R1, R5, R6, R7 | 10 | 1 | 1 | 0x1A |
| R1b, R5b | 11 | 1 | 1 | 0x1B |

Add 0x20 when the command moves data; add 0xC0 for an abort command. DWC notes `[V:S3 CMD_R]`: for the tuning
command both CRC check and index check must be enabled; CRC check must be 0 for no-response, R3 and R4
commands; index check must be 0 for no-response, R2, R3 and R4 commands.

**Command Type for CMD0 and CMD12 on DWC_mshc (corrected by the verification pass).** One sentence of the
S3 register description says that CMD_TYPE "shall" be 11b when issuing an abort with CMD12/CMD52 *or a reset
command with CMD0/CMD52* `[V:S3 CMD_R]`. No driver that was read does this for CMD0:

| Driver (DWC_mshc instance) | CMD0 | CMD12 | Evidence |
|---|---|---|---|
| Nuvoton MA35D1 BSP | type 00 (flags contain only response / CRC / index / data bits) | type 00 | `[V:S3d SDH_send_command]` |
| HPMicro SDK | type 00 (command struct zeroed, `sdxc_cmd_type_normal_cmd = 0`) | type 11 when sent as an abort in error recovery | `[V:S4m sdmmc_go_idle_state, emmc_error_recovery; S4 sdxc_error_recovery]` |
| Zephyr `sdhc_dwcmshc.c` (RK35xx) | type 00 (the driver never sets bits 7:6) | type 00 | `[V:S5 sdhc_dwcmshc_cmd_flags]` |
| Infineon iLLD (AURIX TC39B) | type normal in the command table | type normal | `[V:S9 IfxSdmmc_CMD table]` |
| Linux SDHCI core (all DWC_mshc SoCs) | type 00 (the abort-type constant is not used anywhere in the core) | type 00 | `[V:S11 sdhci.c]` |

Conclusion `[A]`: issue CMD0 as a normal command (**0x0000**), exactly as plain SDHCI requires. Use type 11b
(0xC0) for CMD12 when it terminates a running or failed data transfer, as S1 3.8 specifies (0x0CDB). The S3
sentence most plausibly concerns CMD0/CMD52 used to kill a transfer in progress. The host model should accept
both encodings for CMD0.

eMMC command -> Command register value (index<<8 | flags). Encoding is `[V]` as above; **which response
type each eMMC command uses is `[M]` in this note (JEDEC was not read here)**; the verification pass compared
the column with the command table of the sibling note `emmc-jedec.md` (which carries its own JESD84-B51
evidence) and found no difference:

| eMMC command | Response `[M]` | Value `[A]` | | eMMC command | Response `[M]` | Value `[A]` |
|---|---|---|---|---|---|---|
| CMD0 GO_IDLE_STATE | none | 0x0000 (see the Command Type note above) | | CMD16 SET_BLOCKLEN | R1 | 0x101A |
| CMD1 SEND_OP_COND | R3 | 0x0102 | | CMD17 READ_SINGLE_BLOCK | R1 + data | 0x113A |
| CMD2 ALL_SEND_CID | R2 | 0x0209 | | CMD18 READ_MULTIPLE_BLOCK | R1 + data | 0x123A |
| CMD3 SET_RELATIVE_ADDR | R1 | 0x031A | | CMD21 SEND_TUNING_BLOCK (HS200) | R1 + data | 0x153A |
| CMD6 SWITCH | R1b | 0x061B | | CMD23 SET_BLOCK_COUNT | R1 | 0x171A |
| CMD7 SELECT_CARD | R1 (R1b) | 0x071A (0x071B) | | CMD24 WRITE_BLOCK | R1 + data | 0x183A |
| CMD8 SEND_EXT_CSD | R1 + 512-byte data | 0x083A | | CMD25 WRITE_MULTIPLE_BLOCK | R1 + data | 0x193A |
| CMD9 SEND_CSD | R2 | 0x0909 | | CMD35 / CMD36 ERASE_GROUP_START/END | R1 | 0x231A / 0x241A |
| CMD12 STOP_TRANSMISSION | R1 / R1b, abort type | 0x0CDB | | CMD38 ERASE | R1b | 0x261B |
| CMD13 SEND_STATUS | R1 | 0x0D1A | | | | |

### 4.7 0x10-0x1F Response (ROC)

| Response kind | Bits of the bus frame stored | Stored in | Evidence |
|---|---|---|---|
| R1, R1b, R3, R4, R5, R5b, R6 (48-bit) | R[39:8] | REP[31:0] (0x10) | `[V:S1 T2-12]` |
| R2 (136-bit, CID/CSD) | R[127:8] | REP[119:0] (0x10..0x1E); the CRC7 + end bit are not stored | `[V:S1 T2-12]` |
| Auto CMD12 response (R1b), Auto CMD23 response (R1) | R[39:8] | REP[127:96] (0x1C) | `[V:S1 T2-12]` |

Unmodified parts of the register are preserved `[V:S1 2.2.7]`. To rebuild a 128-bit CID/CSD in the card's
bit numbering, shift the 120 stored bits left by 8 (`out[i] = (REP[i] << 8) | (REP[i-1] >> 24)`)
`[V:S4 sdxc_receive_cmd_response]`. CRC is checked over R[47:1] (48-bit) or R[119:1] (136-bit) `[V:S1]`.

### 4.8 0x20 Buffer Data Port (32 bit, RW)

Window to the internal block buffer; see 5.6 for the rules `[V:S1 1.7, 2.2.8]`.

### 4.9 0x24 Present State (32 bit, read-only)

| Bit | Attr | Field | Meaning | Evidence |
|---|---|---|---|---|
| 0 | ROC | Command Inhibit (CMD) | 1 from the write of Command upper byte until the response end bit (for Auto CMD12/23: until the response of the read/write command). 1->0 raises Command Complete. Stays 1 on a command-conflict error or "command not issued by Auto CMD12 error". v4.10: also held at 1 while response-error status is pending until Software Reset For CMD Line | `[V:S1 T2-15; S2 p.58]` |
| 1 | ROC | Command Inhibit (DAT) | = DAT Line Active OR Read Transfer Active. 1->0 raises Transfer Complete | `[V:S1 T2-15]` |
| 2 | ROC | DAT Line Active | Read: set after the end bit of the read command, cleared at the end bit of the last block (or stop at block gap). Write: set after the end bit of the write command, cleared when the card releases busy after the last block. Busy commands (R1b): set after the command, cleared when busy ends | `[V:S1 T2-15]` |
| 3 | ROC | Re-Tuning Request | Controller asks for re-tuning. **DWC_mshc never sets it; software must run its own re-tuning timer** | `[V:S1; S3 RE_TUNE_REQ]` |
| 7:4 | RO | DAT[7:4] Line Signal Level | v4 (Rsvd in v3) | `[V:S2 Fig 2-9; S3]` |
| 8 | ROC | Write Transfer Active | Set after the end bit of the write command; cleared after the CRC status of the last block | `[V:S1 T2-15]` |
| 9 | ROC | Read Transfer Active | Set after the end bit of the read command; cleared when the last block has been moved to the system (read out). 1->0 raises Transfer Complete | `[V:S1 T2-15]` |
| 10 | ROC | Buffer Write Enable | 1 = block buffer can take data (PIO write). 0->1 raises Buffer Write Ready. Not set again after the last block was written | `[V:S1 T2-15]` |
| 11 | ROC | Buffer Read Enable | 1 = a block is available in the buffer (PIO read). 0->1 raises Buffer Read Ready; goes 0 when the block has been read out | `[V:S1 T2-15]` |
| 15:12 | Rsvd | - | | `[V:S1]` |
| 16 | RO | Card Inserted | Debounced. 1->0 raises Card Removal and makes the controller clear SD Bus Power and SD Clock Enable and tri-state CMD/DAT. Not affected by Software Reset For All | `[V:S1 T2-14]` |
| 17 | RO | Card State Stable | 1 = debouncing finished | `[V:S1 T2-14]` |
| 18 | RO | Card Detect Pin Level | Inverse of SDCD#, not debounced | `[V:S1 T2-14]` |
| 19 | RO | Write Protect Switch Pin Level | 1 = write enabled | `[V:S1 T2-14]` |
| 23:20 | RO | DAT[3:0] Line Signal Level | bit 20 = DAT0 (busy visible here) | `[V:S1 T2-14]` |
| 24 | RO | CMD Line Signal Level | | `[V:S1 T2-14]` |
| 25 | RO | Host Regulator Voltage Stable | v4 | `[V:S2 Fig 2-9; S3]` |
| 26 | Rsvd | - | | `[V:S3]` |
| 27 | RO | Command Not Issued by Error | v4.10 | `[V:S2 Fig 2-9; S3; S4]` |
| 28 | RO | Sub Command Status | v4.10 | `[V:S2 Fig 2-9; S3; S4]` |
| 29 / 30 / 31 | RO | In Dormant State / Lane Synchronization / UHS-II IF Detection | v4, UHS-II only; always 0 in SD/eMMC mode on DWC_mshc | `[V:S2 Fig 2-9; S3]` |

### 4.10 0x28 Host Control 1 (8 bit, RW)

| Bit | Field | Values | Evidence |
|---|---|---|---|
| 0 | LED Control | 1 = LED on (unused on DWC instance S3) | `[V:S1 T2-16; S3]` |
| 1 | Data Transfer Width | 1 = 4-bit, 0 = 1-bit | `[V:S1 T2-16]` |
| 2 | High Speed Enable | v3: 1 = outputs change on the rising SDCLK edge (<= 50 MHz), 0 = falling edge (<= 25 MHz). **DWC_mshc: outputs always change on the rising edge of its TX clock regardless of this bit; the bit only selects the High Speed preset value** | `[V:S1 T2-16; S3 HIGH_SPEED_EN note]` |
| 4:3 | DMA Select | 00 SDMA; 01 reserved; 10 32-bit-address ADMA2; 11 reserved in v3 simplified. DWC/v4: with Host Version 4 Enable = 0: 11 = 64-bit-address ADMA2 (96-bit descriptors); with Host Version 4 Enable = 1: 10 = ADMA2, 11 = ADMA2 or ADMA3 | `[V:S1 T2-16; S3 DMA_SEL]` |
| 5 | Extended Data Transfer Width | 1 = 8-bit bus (embedded devices; capability bit 18). 0 = width from bit 1 | `[V:S1 T2-16]` |
| 6 | Card Detect Test Level | Value used as "card inserted" when bit 7 = 1 | `[V:S1 T2-16]` |
| 7 | Card Detect Signal Selection | 1 = use bit 6 (test) instead of the SDCD# pin. Mask card-detect interrupts while switching | `[V:S1 T2-16]` |

### 4.11 0x29 Power Control (8 bit, RW)

| Bits | Field | Values | Evidence |
|---|---|---|---|
| 0 | SD Bus Power (VDD1) | 1 = power on. Set the voltage select first. Cleared by the controller on "no card". Clearing it tri-states CMD/DAT and drives SDCLK low. DWC: drives output `sd_vdd1_on`; in SD mode clearing it also clears SD Clock Enable | `[V:S1 T2-17; S3 PWR_CTRL_R]` |
| 3:1 | SD Bus Voltage Select (VDD1) | SD: 111 = 3.3 V, 110 = 3.0 V, 101 = 1.8 V, others reserved. **DWC eMMC mode: 111 = 3.3 V, 110 = 1.8 V, 101 = 1.2 V.** DWC: value appears on output `sd_vdd1_sel` | `[V:S1 T2-17; S3]` |
| 4 | SD Bus Power for VDD2 | v4 / UHS-II; irrelevant | `[V:S3]` |
| 7:5 | SD Bus Voltage Select for VDD2 | v4 / UHS-II; irrelevant | `[V:S3]` |

What vendor drivers actually write here (shows that the field is only a signal to the SoC):
Nuvoton writes 0x0F (power on + 111b) once after reset `[V:S3d SDH_set_power]`; HPMicro sets the power bit
with the voltage field cleared to 000b at init and later writes the field as 0 (3.3 V) or 1 (1.8 V), i.e.
NOT the SD encoding `[V:S4 sdxc_init, sdxc_select_voltage, sdxc_bus_voltage_option_t]`; Infineon writes the
voltage field as 111b in host init (also for eMMC) and sets the power bit at the start of card init, before
enabling the card clock `[V:S9 IfxSdmmc_setBusVoltage, IfxSdmmc_Emmc_initHostController, initCard]`; Zephyr
writes the standard code together with the power bit `[V:S5]`. `[A]` For the target chip take the code from the SoC
integration data; 0x0F (3.3 V) or 0x0D (eMMC 1.8 V code 110b) are the values that follow the S3 text.

### 4.12 0x2A Block Gap Control (8 bit)

| Bit | Attr | Field | Evidence |
|---|---|---|---|
| 0 | RW | Stop At Block Gap Request: stop the transfer at the next block gap (keep set until Transfer Complete) | `[V:S1 T2-18]` |
| 1 | RWAC | Continue Request: restart a stopped transfer (ignored while bit 0 = 1) | `[V:S1 T2-18]` |
| 2 | RW | Read Wait Control (SDIO) | `[V:S1 T2-18]` |
| 3 | RW | Interrupt At Block Gap (SDIO, 4-bit) | `[V:S1 T2-18]` |
| 7:4 | Rsvd | | `[V:S1]` |

### 4.13 0x2B Wakeup Control (8 bit, RW)

Bit 0 = wake on card interrupt, bit 1 = wake on insertion, bit 2 = wake on removal `[V:S1 T2-19]`.

### 4.14 0x2C Clock Control (16 bit)

| Bits | Attr | Field | Meaning | Evidence |
|---|---|---|---|---|
| 0 | RW | Internal Clock Enable | 1 = internal clock runs (registers stay accessible when 0). DWC: output `intclk_en`; if the SoC does not use it, keep it 1 | `[V:S1 T2-20; S3]` |
| 1 | ROC | Internal Clock Stable | 1 = clock stable after bit 0 was set. DWC: follows `intclk_stable` after bit 0 = 1 and `card_clk_stable` after PLL Enable = 1 (check twice) | `[V:S1 T2-20; S3]` |
| 2 | RW | SD Clock Enable | 1 = SDCLK driven to the card. Frequency may be changed only while 0. Cleared by the controller when Card Inserted goes 0. DWC: output `clk2card_on` | `[V:S1 T2-20; S3]` |
| 3 | RW | PLL Enable | Rsvd in v3 `[V:S1]`; defined by the v4 specification (the spec page was not read; Linux uses bit 3 under this name only for controllers reporting version >= 4.10 with v4 mode enabled `[V:S11 sdhci.h, sdhci.c]`). DWC: output `card_clk_en`; meaningful when Host Version 4 Enable = 1 (with Host Version 4 Enable = 0 the Internal Clock Enable bit may start the PLL); if unused by the SoC, set it to 1 | `[V:S3; S4; S9]`. Drivers: set by HPMicro and Infineon (both run in v4 mode) `[V:S4 sdxc_init; S9 IfxSdmmc_setUpInternalClock]`, never set by the Nuvoton and Zephyr drivers (v3-compatible mode) `[V:S3d SDH_set_clock; S5 sdhc_dwcmshc_enable_clk]` |
| 4 | Rsvd | - | | `[V:S3]` |
| 5 | RW / RO | Clock Generator Select | 0 = divided clock, 1 = programmable clock (only if Capabilities Clock Multiplier != 0, else reads 0). DWC: output `card_clk_gen_sel` | `[V:S1 T2-20; S3]` |
| 7:6 | RW | Upper bits (9:8) of SDCLK Frequency Select | v3 | `[V:S1 T2-20]` |
| 15:8 | RW | SDCLK Frequency Select bits 7:0 | DWC: the 10-bit value is output as `card_clk_freq_sel` | `[V:S1 T2-20; S3]` |

Divider encodings `[V:S1 T2-20]`:

- 8-bit divided clock (v1/v2 only): only one bit set: 0x01 = /2, 0x02 = /4 ... 0x80 = /256, 0x00 = base clock.
- **10-bit divided clock (v3+, mandatory)**: N = 0 -> base clock; N = 1..0x3FF -> base / (2 * N) (max /2046).
- Programmable clock (optional): f = base * M / (N + 1), M = Clock Multiplier + 1.
- If Preset Value Enable = 1 the controller loads these fields from the preset registers.

`[A]` 10-bit divisor for a target: `N = 0 if target >= base else ceil(base / (2 * target))`, clamp to 0x3FF;
`reg = ((N & 0xFF) << 8) | ((N >> 8) << 6)`.

How DWC_mshc vendor drivers compute the field (evidence that the mapping is an SoC matter, because the core
only exports `card_clk_freq_sel`):

| Driver | Computation | Evidence |
|---|---|---|
| Nuvoton MA35D1 | `div = (ref / 2) / clock` with a fixed 180 MHz reference; only the low 8 bits are written (bits 15:8), the upper two bits are never programmed | `[V:S3d SDH_set_clock]` |
| Zephyr (generic path) | standard v3 rule: smallest even divisor d with ref / d <= target, field = d / 2; programmable mode if Clock Multiplier != 0 | `[V:S5 sdhc_dwcmshc_calc_clk]` |
| Zephyr Rockchip glue | does NOT use the divider: the source clock is set in the SoC clock controller and the field is written as 0 | `[V:S5 sdhc_dwcmshc_rockchip.c]` |
| Infineon iLLD (TC39B) | field = `f_in / (2 * f) - 1` (one less than the standard value) and Clock Generator Select = 1 when Clock Multiplier != 0. Whether this is the mapping of that SoC's clock generator or a driver inaccuracy is UNKNOWN | `[V:S9 IfxSdmmc_configureClock]` |

`[A]` Keep the frequency-to-field conversion behind one board/SoC hook; do not assume the standard formula
holds on the target chip until measured.

### 4.15 0x2E Timeout Control (8 bit)

Bits 3:0 Data Timeout Counter Value n: timeout = TMCLK period x 2^(13+n), n = 0..0xE (0xE = 2^27); 0xF
reserved. Change it only with Data Timeout Error Status Enable cleared `[V:S1 T2-21]`. TMCLK frequency comes
from Capabilities bits 5:0 / bit 7 (may be 0 = "ask the system"). DWC note: for eMMC boot the same field
must hold the ~1 s boot data timeout `[V:S3 TOUT_CTRL_R]`.

### 4.16 0x2F Software Reset (8 bit, RWAC; write 1, poll until 0)

| Bit | Field | Clears | Evidence |
|---|---|---|---|
| 0 | Software Reset For All | Whole controller except card detect; all RW/ROC/RW1C/RWAC bits to 0; Capabilities keep their value. Cleared when Capabilities are valid. Card must be re-initialised afterwards | `[V:S1 T2-22]` |
| 1 | Software Reset For CMD Line | Present State Command Inhibit (CMD); Normal Int Status Command Complete. v4.10: also the response-error state that holds Command Inhibit (CMD) | `[V:S1 T2-22; S3]` |
| 2 | Software Reset For DAT Line | Data circuit incl. DMA. Buffer emptied; Present State: Buffer Read/Write Enable, Read/Write Transfer Active, DAT Line Active, Command Inhibit (DAT); Block Gap Control: Continue Request, Stop At Block Gap Request; Normal Int Status: Buffer Read Ready, Buffer Write Ready, DMA Interrupt, Block Gap Event, Transfer Complete | `[V:S1 T2-22]` |

### 4.17 0x30 Normal Interrupt Status (16 bit) and 0x34 / 0x38 enables

Same bit positions in Status (0x30), Status Enable (0x34) and Signal Enable (0x38). Bit 15 of both enable
registers is fixed 0 `[V:S1 2.2.19, 2.2.21]`.

| Bit | Attr (status) | Field | Set when | Evidence |
|---|---|---|---|---|
| 0 | RW1C | Command Complete | End bit of the response (or command sent, for no-response commands). Not for the Auto CMD12/23 response. Suppressed by Response Interrupt Disable (v4) and during tuning | `[V:S1 T2-23, Fig 2-13, 2.2.24 tuning text; S2 p.81; S3 XFER_MODE_R note]` |
| 1 | RW1C | Transfer Complete | Read: Read Transfer Active 1->0 (last block read out by the system). Write: DAT Line Active 1->0 (last block written and busy released). Busy command: busy released. Also after stop-at-block-gap. Not set during tuning | `[V:S1 T2-23]` |
| 2 | RW1C | Block Gap Event | Transfer stopped at a block gap (only if Stop At Block Gap Request = 1) | `[V:S1 T2-23]` |
| 3 | RW1C | DMA Interrupt | SDMA buffer boundary reached; or ADMA2 descriptor line with Int = 1 done. Never after Transfer Complete | `[V:S1 T2-23]` |
| 4 | RW1C | Buffer Write Ready | Buffer Write Enable 0->1 | `[V:S1 T2-23]` |
| 5 | RW1C | Buffer Read Ready | Buffer Read Enable 0->1; also once per tuning command while Execute Tuning = 1 | `[V:S1 T2-23]` |
| 6 | RW1C | Card Insertion | Card Inserted 0->1 | `[V:S1 T2-23]` |
| 7 | RW1C | Card Removal | Card Inserted 1->0 | `[V:S1 T2-23]` |
| 8 | ROC | Card Interrupt | Level from the card (SDIO); cleared by removing the cause, or masked by clearing its status enable | `[V:S1 T2-23]` |
| 9 / 10 / 11 | ROC | INT_A / INT_B / INT_C | Shared-bus interrupt pins; not supported on DWC_mshc | `[V:S1; S3]` |
| 12 | ROC | Re-Tuning Event | Re-Tuning Request 0->1 (never on DWC_mshc) | `[V:S1; S3]` |
| 13 | ROC | FX Event | v4.10 | `[V:S2 p.76; S3]` |
| 14 | Rsvd | reserved in S2; DWC uses it as CQE_EVENT | DWC: a command-queueing / crypto event occurred (details in the CQE interrupt status register). S9 gives it the same access type as the write-1-to-clear bits 0-7 ("rwh"), whereas bits 8-13 and 15 are read-only there | `[V:S2 p.76 "Rsvd"; S3; S4; S9]` |
| 15 | ROC | Error Interrupt | OR of all bits of Error Interrupt Status | `[V:S1 T2-23]` |

Priority rules `[V:S1 T2-23]`: Transfer Complete = 1 means the command finished even if Data Timeout Error
is also set. Command Timeout Error = 1 means no valid response even if Command Complete is also set.

### 4.18 0x32 Error Interrupt Status (16 bit, RW1C) and 0x36 / 0x3A enables

| Bit | Field | Set when | Evidence |
|---|---|---|---|
| 0 | Command Timeout Error | No response within 64 SDCLK cycles after the command end bit; also (immediately) on CMD line conflict | `[V:S1 T2-24]` |
| 1 | Command CRC Error | Response CRC wrong; or CMD line conflict (then bit 0 is set too) | `[V:S1 T2-24, T2-25]` |
| 2 | Command End Bit Error | Response end bit is 0 | `[V:S1 T2-24]` |
| 3 | Command Index Error | Response index differs from the command | `[V:S1 T2-24]` |
| 4 | Data Timeout Error | Busy timeout (R1b), busy timeout after write CRC status, write CRC status timeout, read data timeout | `[V:S1 T2-24]` |
| 5 | Data CRC Error | Read data CRC wrong, or write CRC status not "010" (DWC text adds: or write CRC status timeout) | `[V:S1 T2-24; S3]` |
| 6 | Data End Bit Error | 0 at the end bit of read data or of the CRC status | `[V:S1 T2-24]` |
| 7 | Current Limit Error | Power fail. Always 0 on DWC_mshc | `[V:S1 T2-24; S3]` |
| 8 | Auto CMD Error | Any of bits 4:0 (v4: 5:0) of Auto CMD Error Status went 0->1 | `[V:S1 T2-24; S3]` |
| 9 | ADMA Error | Error during ADMA transfer, incl. descriptor with Valid = 0. DWC also: bus-master error response | `[V:S1 T2-24; S3]` |
| 10 | Tuning Error | Unrecoverable tuning-circuit error outside the tuning procedure | `[V:S1 T2-24]` |
| 11 | Rsvd (v3) / Response Error (v4.00) | R1/R5 error found by the response error check | `[V:S1; S3; S4; S9; S11 sdhci.h]` (bit number from four implementations; the v4 spec page itself was not read) |
| 12 | Vendor specific (S1). DWC: Boot Acknowledge Error | DWC: boot acknowledge timed out or its pattern was not "010" (eMMC boot only) | `[V:S1 "15:12 vendor specific"; S3; S4]` |
| 15:13 | Vendor specific (S1). DWC: reserved | DWC: always read 0 | `[V:S1; S3]` |

CMD-line errors = bits 3:0, DAT-line errors = bits 6:4 (used by error recovery) `[V:S1 3.10.1]`. To detect a
CMD line conflict both status enables for bits 0 and 1 must be set `[V:S1 2.2.20 note]`.

### 4.19 0x3C Auto CMD Error Status (16 bit, ROC) and 0x50 force

Valid only while Error Interrupt Status bit 8 is set `[V:S1 2.2.23]`.

| Bit | Field | Evidence |
|---|---|---|
| 0 | Auto CMD12 Not Executed (an earlier error prevented it); bits 4:1 then meaningless | `[V:S1 T2-30]` |
| 1 | Auto CMD Timeout Error (64 SDCLK) | `[V:S1 T2-30]` |
| 2 | Auto CMD CRC Error | `[V:S1 T2-30]` |
| 3 | Auto CMD End Bit Error | `[V:S1 T2-30]` |
| 4 | Auto CMD Index Error | `[V:S1 T2-30]` |
| 5 | Auto CMD Response Error (v4, with response error check) | `[V:S3; S4]` |
| 7 | Command Not Issued By Auto CMD12 Error | `[V:S1 T2-30]` |

### 4.20 0x3E Host Control 2 (16 bit)

| Bits | Attr | Field | Values | Evidence |
|---|---|---|---|---|
| 2:0 | RW | UHS Mode Select | SD: 000 SDR12, 001 SDR25, 010 SDR50, 011 SDR104, 100 DDR50, 111 UHS-II (v4). **DWC eMMC mode (CARD_IS_EMMC = 1): 000 legacy, 001 High Speed SDR, 011 HS200, 100 High Speed DDR, 111 HS400; 010/101/110 reserved.** Stop SDCLK before changing | `[V:S1 T2-32; S3; S4; S5 "HS400 = 7"]` |
| 3 | RW | 1.8V Signaling Enable | 0->1 starts 3.3 V -> 1.8 V I/O switch; controller clears it if the switch fails. DWC: output `uhs1_swvolt_en`; must be 1 for all UHS-I modes | `[V:S1 T2-32; S3]` |
| 5:4 | RW | Driver Strength Select | 00 type B, 01 A, 10 C, 11 D (1.8 V only). DWC: output `uhs1_drv_sth` | `[V:S1 T2-32; S3]` |
| 6 | RWAC | Execute Tuning | 1 starts the tuning procedure; auto-clears at the end; writing 0 aborts | `[V:S1 T2-32]` |
| 7 | RW | Sampling Clock Select | Result of tuning: 1 = tuned clock in use (success), 0 = fixed clock (failed). Writing 0 resets the tuning circuit; writing 1 is ignored per S1. DWC: output `sample_cclk_sel` | `[V:S1 T2-32; S3]` |
| 8 | RW | UHS-II Interface Enable | v4; keep 0 | `[V:S3]` |
| 9 | Rsvd | | | `[V:S3]` |
| 10 | RW | ADMA2 Length Mode | v4.10: 0 = 16-bit, 1 = 26-bit descriptor length | `[V:S3; S4]` |
| 11 | RW | CMD23 Enable | v4.10: card supports CMD23 (used by Auto CMD Auto Select / ADMA3) | `[V:S2 2.2.5 text; S3]` |
| 12 | RW | Host Version 4 Enable | 1 = v4 mode: SDMA address moves to 0x58; 0x00 becomes the 32-bit block count; 64-bit ADMA2 uses 128-bit descriptors; ADMA3 selectable; 32/64-bit addressing chosen by bit 13 | `[V:S2 2.2.1, 3.7.2.2; S3; S4]` |
| 13 | RW | 64-bit Addressing | Effective when bit 12 = 1 | `[V:S3]` |
| 14 | RW | Asynchronous Interrupt Enable | SDIO | `[V:S1 T2-32]` |
| 15 | RW | Preset Value Enable | 1 = controller takes divider / clock generator / driver strength from the preset register of the selected speed mode | `[V:S1 T2-32]` |

**EMBEDDED_CTRL_R (target of pointer 0xE6, 32 bit)**: same fields as the v3 Shared Bus Control register that
S1 defines at 0xE0 `[V:S1 2.2.32]`; the DWC_mshc layout is confirmed by two instances
`[V:S3 SDH_EMBEDDED_CTRL_* macros; S9 Ifx_SDMMC_EMBEDDED_CTRL_Bits]`:

| Bits | Field | Access (S9) |
|---|---|---|
| 2:0 | NUM_CLK_PIN: number of clock pins | r |
| 5:4 | NUM_INT_PIN: number of interrupt input pins | r |
| 14:8 | BUS_WIDTH_PRESET: bus width preset per device | r |
| 18:16 | CLK_PIN_SEL: clock pin select | rw |
| 22:20 | INT_PIN_SEL: interrupt pin select | rw |
| 30:24 | BACK_END_PWR_CTRL: back-end power control per device | rw |
| 3, 7:6, 15, 19, 23, 31 | reserved | |

S3 defines the field macros but has no struct member or offset for the register; S9 places it at 0x280 on
its SoC. Irrelevant for one soldered eMMC.

### 4.21 0x40 Capabilities (64 bit, HwInit)

| Bits | Field | Values | Evidence |
|---|---|---|---|
| 5:0 | Timeout Clock Frequency | 1..63 in the unit of bit 7; 0 = get it another way | `[V:S1 T2-34]` |
| 7 | Timeout Clock Unit | 0 = kHz, 1 = MHz | `[V:S1 T2-34]` |
| 15:8 | Base Clock Frequency for SD Clock | MHz, 8 bits in v3 (10..255), 6 bits in v1/v2; rounded up; 0 = get it another way | `[V:S1 T2-34]` |
| 17:16 | Max Block Length | 0 = 512, 1 = 1024, 2 = 2048 | `[V:S1 T2-34]` |
| 18 | 8-bit Support for Embedded Device | | `[V:S1 T2-34]` |
| 19 | ADMA2 Support | | `[V:S1 T2-34]` |
| 20 | reserved (legacy ADMA1) | | `[V:S1 T2-34]` |
| 21 | High Speed Support | | `[V:S1 T2-34]` |
| 22 | SDMA Support | | `[V:S1 T2-34]` |
| 23 | Suspend/Resume Support | | `[V:S1 T2-34]` |
| 24 / 25 / 26 | Voltage Support 3.3 V / 3.0 V / 1.8 V | DWC names bit 25 "SD 3.0 V or embedded 1.2 V" | `[V:S1 T2-33; S3]` |
| 27 | Rsvd (v3) / 64-bit System Address Support for V4 | | `[V:S1; S3]` |
| 28 | 64-bit System Bus Support (v3) = 64-bit System Address Support for V3 | | `[V:S1 T2-33; S3]` |
| 29 | Asynchronous Interrupt Support | | `[V:S1 T2-33]` |
| 31:30 | Slot Type | 00 removable card, 01 embedded slot for one device, 10 shared bus, 11 reserved (v3) / UHS-II multiple embedded (S3) | `[V:S1 T2-33; S3]` |
| 32 / 33 / 34 | SDR50 / SDR104 / DDR50 Support | | `[V:S1 T2-33]` |
| 35 | Rsvd (v3) / UHS-II Support (v4) | | `[V:S1; S3]` |
| 36 / 37 / 38 | Driver Type A / C / D Support | | `[V:S1 T2-33]` |
| 43:40 | Timer Count for Re-Tuning | 0 = off, n = 2^(n-1) s (1..0xB), 0xF = other source | `[V:S1 T2-33]` |
| 45 | Use Tuning for SDR50 | | `[V:S1 T2-33]` |
| 47:46 | Re-Tuning Modes | 00 mode 1 (timer), 01 mode 2 (timer + request), 10 mode 3 (auto re-tuning) | `[V:S1 T2-33]` |
| 55:48 | Clock Multiplier | 0 = no programmable clock; else M = value + 1 | `[V:S1 T2-33]` |
| 59 | ADMA3 Support (v4) | | `[V:S3; S4]` |
| 60 | 1.8 V VDD2 Support (v4) | | `[V:S3; S4]` |
| others | reserved | | `[V:S1; S3]` |

0x48 Maximum Current Capabilities: bits 7:0 for 3.3 V, 15:8 for 3.0 V, 23:16 for 1.8 V, unit 4 mA, 0 = other
source `[V:S1 T2-35, T2-36]`; v4: bits 39:32 for 1.8 V VDD2 `[V:S3; S4]`.

### 4.22 0x50 / 0x52 Force Event (write-only test registers)

Writing 1 to a bit of 0x50 sets the same bit in Auto CMD Error Status (bits 0-4, 7; v4 also 5). Writing 1 to a
bit of 0x52 sets the same bit in Error Interrupt Status **if the matching Status Enable bit is 1** (bits 0-9
and 15:12 in v3; DWC also 10, 11, 12). An interrupt line needs Signal Enable too. Writing 0 has no effect
`[V:S1 2.2.27, 2.2.28; S4 FORCE_EVENT masks]`. Support of these test registers is mandatory `[V:S1 1.14]`.
Very useful for driver error-path tests on the host model `[A]`.

### 4.23 0x54 ADMA Error Status, 0x58 ADMA System Address

- 0x54 bits 1:0 ADMA Error State: 00 = ST_STOP (address register points after the bad line), 01 = ST_FDS
  (points at the bad line), 10 never, 11 = ST_TFR (points after the bad line). Bit 2 = ADMA Length Mismatch
  Error (total descriptor length != block count x block size while Block Count Enable = 1, or not a multiple
  of the block size) `[V:S1 T2-39]`.
- 0x58 (64 bit, RW): address of the current descriptor line; the driver writes the table start; the
  controller advances it; the low 2 bits are ignored (4-byte alignment). 32-bit ADMA uses the low word
  `[V:S1 T2-40]`. In v4 mode it is also the SDMA data address `[V:S2 3.7.2.2; S3]`.

### 4.24 0x60-0x6E Preset Value registers (16 bit each, HwInit)

Bits 9:0 SDCLK Frequency Select Value, bit 10 Clock Generator Select Value, bits 15:14 Driver Strength Select
Value (00 B, 01 A, 10 C, 11 D) `[V:S1 T2-43]`. Selection `[V:S1 T2-42]`: 1.8V Signaling Enable = 0 and High
Speed Enable = 0 -> Default Speed (0x62); = 0 and HS Enable = 1 -> High Speed (0x64); 1.8V enable = 1 -> by
UHS Mode Select (0x66 SDR12 ... 0x6E DDR50). 0x60 (Initialization) is never selected automatically. Values
are SoC-specific; a tiny driver leaves Preset Value Enable = 0 `[A]`.

### 4.25 0xFC Slot Interrupt Status, 0xFE Host Controller Version

- 0xFC bits 7:0: OR of interrupt and wakeup signal per slot (bit 0 = slot 1) `[V:S1 T2-45]`. DWC_mshc is
  single-slot and always returns 0 here `[V:S3; S4]`: do not use it to detect a pending interrupt.
- 0xFE bits 7:0 specification version (see section 2), bits 15:8 vendor version number (not for driver use)
  `[V:S1 T2-46; S3]`.

### 4.26 DWC_mshc vendor registers (offsets relative to the vendor base)

**MSHC_CTRL_R (+0x08, 8 bit)** `[V:S3; S10 (both bits); S11 (bit 0)]`

| Bit | Field | Meaning |
|---|---|---|
| 0 | CMD_CONFLICT_CHECK | 1 = check for a CMD line conflict one card-clock cycle after driving (compare driven and sampled CMD). To be cleared only when the feedback delay incl. pads exceeds one clock period minus setup |
| 3:1 | reserved | 0 |
| 4 | SW_CG_DIS | 1 = disable the core's internal clock gating. Change only with the core clocks (except the bus clock) stopped |

Use of bit 0 in drivers (contradictory, so it is a per-SoC timing decision): the Nuvoton driver clears it for
card clocks >= 100 MHz and sets it below `[V:S3d SDH_set_clock, sdh.h SDH_CHCEK_FREQ]`; the Zephyr Rockchip
glue clears it in its below-100-MHz branch `[V:S5 sdhc_dwcmshc_rockchip.c]`; the OpenBSD RK35xx driver
writes the whole byte to 0 `[V:S10]`. A false CMD-conflict shows up as Command Timeout Error + Command CRC
Error together (4.18).

**MBIU_CTRL_R (+0x10)** `[V:S3; S9; S11 sdhci-of-bst.c]`: bit 0 UNDEFL_INCR_EN (prefer undefined-length INCR
bursts), bit 1 BURST_INCR4_EN, bit 2 BURST_INCR8_EN, bit 3 BURST_INCR16_EN (allow that burst type on the AHB
master); upper bits reserved (8-bit register in S3, declared 32-bit in S9). Only matters for DMA.

**EMMC_CTRL_R (+0x2C, 16 bit)**

| Bit | Field | Meaning | Evidence |
|---|---|---|---|
| 0 | CARD_IS_EMMC | Software tells the core the device is eMMC (1) or not (0) | `[V:S3; S4; S5; S9; S10; S11]` |
| 1 | DISABLE_DATA_CRC_CHK | 1 = mask the CRC16 / CRC-status error on writes (for eMMC bus test CMD19, where the device sends no CRC status) | `[V:S3; S4; S9; S10]` |
| 2 | EMMC_RST_N | Drives output `sd_rst_n`: 0 = reset asserted (active low), 1 = de-asserted | `[V:S3; S4; S10; S11 sdhci-of-bst.c]`. Not present on S9 (bits 7:2 reserved there) |
| 3 | EMMC_RST_N_OE | Drives output-enable `sd_rst_n_oe` of the reset pad | `[V:S3; S4; S10]`. Not present on S9 |
| 8 | ENH_STROBE_ENABLE | 1 = in HS400 sample the CMD line with the data strobe (enhanced strobe); 0 = sample CMD with the RX clock | `[V:S4; S5 BIT(8); S9; S10; S11]` (S3 instance lists bits 10:4 as neither field nor reserved) |
| 9 | CQE_ALGO_SEL | Command-queue scheduling: 0 = priority + FCFS, 1 = FCFS only | `[V:S4; S9; S10]` |
| 10 | CQE_PREFETCH_DISABLE | 1 = disable CQE prefetch/pipelining | `[V:S4; S10]`. Reserved on S9 |
| 15:11 | reserved | | `[V:S3]` |

Reset values: UNKNOWN (no source read gives them; the S4m SVD lists reset value 0 for every SDXC register
including the read-only pointer and capability registers, so it is a placeholder, not evidence).

What CARD_IS_EMMC does inside the core is not documented in any source read. Observed use:

| Driver | When CARD_IS_EMMC is set | Evidence |
|---|---|---|
| Infineon iLLD | in host init for an eMMC, before the first command | `[V:S9 IfxSdmmc_Emmc_initHostController]` |
| HPMicro | by the eMMC card layer during initialisation, before CMD0 | `[V:S4 sdxc_enable_emmc_support; S4m hpm_sdmmc_emmc.c]` |
| Zephyr Rockchip glue | only when the timing is HS400 (together with UHS mode code 7) | `[V:S5 rockchip_dwcmshc_set_ios_post]` |
| Linux glue | generic path: when HS400 timing is selected (stated purpose: enable the data strobe). TH1520 path: during PHY setup when the slot is declared eMMC-only. HPE GSC path: in a dedicated "set eMMC" routine | `[V:S11 sdhci-of-dwcmshc.c]` |
| Nuvoton | never, although the driver brings up eMMC (CMD1) and has high-speed and HS200 paths | `[V:S3d]` |

`[A]` So legacy and High Speed SDR work on at least two instances with the bit at 0 (the mode codes 0 and 1
mean the same thing in SD and eMMC interpretation). Setting it at init for an eMMC-only design is what two
vendor drivers do and is the safe default; it is required for HS400.

**BOOT_CTRL_R (+0x2E, 16 bit)** `[V:S3; S4; S9; S10 (offset, bits 0, 8, 15:12)]`

| Bit | Field | Meaning |
|---|---|---|
| 0 | MAN_BOOT_EN | Write 1 (together with VALIDATE_BOOT) to start a mandatory boot operation; write 0 ignored; cleared by the core when the boot transfer completes or is terminated |
| 6:1 | reserved | |
| 7 | VALIDATE_BOOT | Write-only qualifier that validates the MAN_BOOT_EN write. Bit 7 in three register descriptions `[V:S3; S4 (bit 23 of the 32-bit word); S9]`; the S10 driver header defines it as bit 1, which contradicts them and is taken to be a mistake in S10 `[A]` (S10 does not use boot mode) |
| 8 | BOOT_ACK_ENABLE | 1 = expect and check the boot acknowledge pattern 0-1-0 (mandatory and alternate boot) |
| 11:9 | reserved | |
| 15:12 | BOOT_TOUT_CNT | Boot-ack timeout (nominal 50 ms): TMCLK x 2^(13+n), 0xF reserved |

**AT_CTRL_R (+0x40, 32 bit)**

| Bits | Field | Meaning | Evidence |
|---|---|---|---|
| 0 | AT_EN | 1 = auto-tuning engine on (default 1 when the core is configured for re-tuning mode 3). Change only while SD Clock Enable = 0 | `[V:S3; S4]` |
| 1 | CI_SEL | When a corrected centre phase may be applied: 0 = in a block gap, 1 = at the end of the transfer | `[V:S3; S4]` |
| 2 | SWIN_TH_EN | 0 = sweep all taps and take the largest window; 1 = take the first window meeting SWIN_TH_VAL. Program only while Sampling Clock Select = 0 | `[V:S3; S4]` |
| 3 | RPT_TUNE_ERR | 1 = debug: report framing errors during tuning (normally suppressed) | `[V:S3; S4]` |
| 4 | SW_TUNE_EN | 1 = software-managed tuning; makes AT_STAT_R.CENTER_PH_CODE writable | `[V:S3; S4]` |
| 7:5 | reserved | | `[V:S3]` |
| 11:8 | WIN_EDGE_SEL | Edge phases for drift monitoring: 0 = use computed edges; k = centre +/- (k+1) taps (0xF = +/-16) | `[V:S3; S4]` |
| 15:12 | reserved | | `[V:S3]` |
| 16 | TUNE_CLK_STOP_EN | 1 = gate the card clock (`clk2card_on` low) while changing phase codes, for glitch-free switching; 0 if the delay line switches glitch-free | `[V:S3; S4; S5 BIT(16)]` |
| 18:17 | PRE_CHANGE_DLY | Max latency between TX and RX clock: n = "less than n+1 cycles" | `[V:S3; S4; S5 shift 17]` |
| 20:19 | POST_CHANGE_DLY | Max cycles the delay line needs after a phase change: n = "less than n+1 cycles" | `[V:S3; S4; S5 shift 19]` |
| 30:24 | SWIN_TH_VAL | Window threshold in taps (value k = k+1 taps); range depends on the delay-line length | Start bit 24 in all sources; width differs: 7 bits `[V:S4 mask 0x7F000000]` (its text: 0..0x1F for a 32-tap line), 4 bits in S3's mask and bit range (27:24) although S3's text describes values up to 0x7F for a 128-tap line, 8 bits (31:24) `[V:S11]`. `[A]` Treat it as 7 bits and never exceed the delay-line length |

The other AT_CTRL_R fields are confirmed by two more independent sources: all of them by `[V:S11]`, bits 2,
3, 4, 16, 18:17 and 20:19 by `[V:S10]`. Example values used for RK35xx: TUNE_CLK_STOP_EN = 1 with
PRE_CHANGE_DLY = 3 and POST_CHANGE_DLY = 3 `[V:S10]`, or PRE_CHANGE_DLY = 2 and POST_CHANGE_DLY = 3 `[V:S5]`.

**AT_STAT_R (+0x44, 32 bit)** `[V:S3; S4; S10]`: bits 7:0 CENTER_PH_CODE (current value on `tuning_cclk_sel`;
writable when SW_TUNE_EN = 1), bits 15:8 R_EDGE_PH_CODE, bits 23:16 L_EDGE_PH_CODE, 31:24 reserved.

**MSHC_VER_ID_R / MSHC_VER_TYPE_R**: 32-bit read-only release number / release type `[V:S3; S4; S9; S10]`.
Encoding `[M]`: ASCII, e.g. 0x3138302A = "180*" meaning release 1.80. Not confirmed: no source read in either
pass states the encoding or shows a real value (searched again during verification; the S4m SVD reset value
of 0 is a placeholder). Use the registers only for a diagnostic print, never for behaviour.

## 5. Programming sequences

All "wait" steps need a software timeout; S1 says so explicitly `[V:S1 3 intro]`. Sequence numbers refer to
S1 chapter 3 unless tagged otherwise.

### 5.1 Software reset and bring-up

1. Write Software Reset For All (0x2F bit 0) = 1; poll until it reads 0 `[V:S1 2.2.16]`.
2. Read 0xFE (version), 0x40/0x44 (capabilities), 0xE8 (vendor base) `[A]`.
3. DWC, eMMC: set EMMC_CTRL_R.CARD_IS_EMMC = 1 before the first command, as the HPMicro and Infineon
   drivers do `[V:S4m; S9]` (the bit is 0 in two other drivers for everything below HS400, see 4.26).
   Do it after every Software Reset For All: the S3 text says that this reset resets "all registers except
   the capabilities register" `[V:S3 SW_RST_ALL]`; it does not say whether that includes the vendor area, so
   assume it does. Both drivers program the bit after the reset.
4. Program the data timeout (5.10), bus power (5.3), clock at <= 400 kHz (5.2).
   Then, before CMD0, let the card clock run for the power-up time the device needs (the Infineon driver
   waits for 74 clock cycles after enabling the card clock `[V:S9 IfxSdmmc_Emmc_initCard]`; the eMMC
   requirement itself is in `emmc-jedec.md`).
5. Status enables: write the wanted bits to 0x34 / 0x36. Polling driver: leave 0x38 / 0x3A = 0. Interrupt
   driver: set the same bits in 0x38 / 0x3A. Clear stale status by writing 1s to 0x30 / 0x32 `[A]` (the vendor
   driver S4 enables all status bits, zeroes signal enables and clears all status at init `[V:S4 sdxc_init]`).
6. Optional v4 mode: set Host Version 4 Enable (and ADMA2 Length Mode) in Host Control 2 only if DMA
   features of v4 are used `[V:S4 sdxc_init does this; A: not needed for PIO]`.

Vendor init orders actually used on DWC_mshc instances (corrected and extended by the verification pass):

| Driver | Order | Evidence |
|---|---|---|
| HPMicro | reset all -> (SoC: enable TMCLK) -> data timeout -> write Host Control 1 / Power byte group with SD Bus Power = 1, DMA Select = 0 and voltage field = 000b -> Internal Clock Enable -> wait Internal Clock Stable -> PLL Enable -> wait Internal Clock Stable again -> SD Clock Enable -> status enable = all, signal enable = 0, clear all status -> Host Control 2: clear UHS mode and Sampling Clock Select, set Host Version 4 Enable + ADMA2 Length Mode | `[V:S4 sdxc_init]` (the earlier draft had bus power before the data timeout: wrong order) |
| Infineon (eMMC) | SoC module enable -> reset all -> voltage select -> data timeout -> CARD_IS_EMMC -> divider for 400 kHz -> Internal Clock Enable, wait stable, PLL Enable, wait stable -> Host Version 4 Enable -> ADMA2 26-bit length -> status enables (Command Complete, Transfer Complete, DMA, Buffer Write Ready, Buffer Read Ready, all errors) -> pins -> SD Bus Power on -> SD Clock Enable -> wait 74 clocks -> CMD0 -> CMD1 loop -> CMD2 -> CMD3 -> CMD9 -> CMD7 -> bus width -> speed | `[V:S9 IfxSdmmc_Emmc_initModule, initHostController, initCard]` |
| Nuvoton | reset all -> Power Control = 0x0F -> MBIU burst setting -> status enables (normal 0x80FB, error 0x0271) -> 1-bit, normal speed -> clock: Clock Control = 0, write divider + Internal Clock Enable, wait stable, SD Clock Enable (no PLL Enable, v3-compatible mode) -> CMD0 | `[V:S3d SDH_Init, SDH_set_clock]` |
| Zephyr | reset all -> status + signal enables for command / data / error bits, clear status -> per I/O setting: power, bus width, High Speed Enable, UHS mode with the card clock gated -> clock: Internal Clock Enable, wait stable, SD Clock Enable (no PLL Enable, v3-compatible mode) | `[V:S5 sdhc_dwcmshc.c]` |

### 5.2 Clock supply / stop / frequency change `[V:S1 3.2]`

Supply:
1. Compute the divisor from Capabilities Base Clock Frequency (if 0: take the clock rate from board data).
2. Write SDCLK Frequency Select (+ upper bits) and Internal Clock Enable = 1 (SD Clock Enable still 0).
3. Poll Internal Clock Stable = 1.
4. DWC: set PLL Enable = 1 and poll Internal Clock Stable = 1 again `[V:S3 CLK_CTRL_R; S4; S9]`. Per the S3
   text this step belongs to v4 mode (Host Version 4 Enable = 1); in v3-compatible mode two drivers skip it
   `[V:S3d; S5]` and Linux performs it only for version >= 4.10 with v4 mode on `[V:S11]`. Both drivers that
   do it set the bit before they set Host Version 4 Enable, so doing it unconditionally is tolerated on
   those SoCs; S3 recommends 1 when the SoC does not use the signal.
5. Set SD Clock Enable = 1.

Frequency change as done by the Infineon driver: SD Clock Enable = 0 -> PLL Enable = 0 -> new divider ->
Internal Clock Enable / wait stable / PLL Enable / wait stable -> SD Clock Enable = 1
`[V:S9 IfxSdmmc_switchClockFrequency]`. The Nuvoton driver first waits until both inhibit bits are 0, then
writes the whole Clock Control register to 0 (internal clock off), then divider + Internal Clock Enable,
waits for stable, then sets SD Clock Enable `[V:S3d SDH_set_clock]`.

Stop: only when Command Inhibit (CMD) = 0 and Command Inhibit (DAT) = 0; write SD Clock Enable = 0
`[V:S1 3.2.2; S6]`. Frequency change = stop, then supply with the new divisor `[V:S1 3.2.3]`.

SDCLK must not run while card power is off `[V:S1 1.10]`. Limits quoted by S1 for SD: 400 kHz
identification, 25 MHz default, 50 MHz high speed `[V:S1 2.2.14]`; eMMC limits 26 / 52 MHz for legacy / HS
`[V:S6 table]`, HS200/HS400 200 MHz (`[M]` here; the sibling note `emmc-jedec.md` lists 200 MHz for HS200
from JESD84-B51; S6's own SoC limit for HS200 is 187.5 MHz `[V:S6 table]`).

`[A]` DWC trap: the divider value is exported on `card_clk_freq_sel`; whether an SDHCI-style divider exists
behind it depends on the SoC clock block. Some integrations do not rely on it and change the source clock
in the SoC clock controller instead: the Zephyr DWC_mshc driver has a platform `set_clock` hook that
replaces SDHCI divider programming, and its Rockchip glue installs that hook and sets the core clock rate
through the clock controller `[V:S5 sdhc_dwcmshc.h ops comment; sdhc_dwcmshc_rockchip.c]`.

### 5.3 Bus power `[V:S1 3.3]`

1. Read voltage support (Capabilities 26:24). 2. Write SD Bus Voltage Select. 3. Set SD Bus Power = 1 (steps 2
and 3 may be one write). To change the voltage: clear SD Bus Power, write the new select, set SD Bus Power.
For a soldered eMMC whose supplies are not switched by `sd_vdd1_on`, the write is still required on some
integrations because the controller gates its outputs with this bit (S1 2.2.11: with the power bit off the
controller tri-states CMD/DAT and holds SDCLK low `[V:S1 T2-17]`; that this matters on the target chip is `[A]`).

### 5.4 Bus width and speed mode

- Width: after the card accepted the new width, 1-bit: Host Control 1 bit 1 = 0 and bit 5 = 0; 4-bit: bit 1 =
  1 (and bit 5 = 0); 8-bit: bit 5 = 1 `[V:S1 3.4, T2-16]`; all three vendor drivers that support 8 bits clear
  bit 1 when they set bit 5 `[V:S3d; S4 sdxc_set_data_bus_width; S5]`. (S1 3.4 also masks the SDIO card interrupt around the change:
  irrelevant for eMMC.)
- High speed: after the card switched, set High Speed Enable (bit 2) and raise the clock (stop SDCLK around
  the change when presets are enabled) `[V:S1 T2-16, 3.9]`.
- UHS / eMMC mode field: clear SD Clock Enable, write UHS Mode Select, set SD Clock Enable `[V:S1 T2-32]`.
  Vendor driver: writes UHS Mode Select and sets High Speed Enable for every mode above the lowest
  `[V:S4 sdxc_set_speed_mode]`.

### 5.5 Command without data `[V:S1 3.7.1]`

Issue:
1. Poll Command Inhibit (CMD) = 0.
2. If the command uses busy (R1b) and is not an abort command: poll Command Inhibit (DAT) = 0.
   Stricter rule from the same spec `[V:S1 2.2.9 implementation note; S2 p.58]`: while the DAT lines are
   busy only CMD0, CMD12 and CMD13 (CMD52 for SDIO) may be issued with just Command Inhibit (CMD) = 0; every
   other command must wait for Command Inhibit (DAT) = 0. Simplest correct driver rule `[A]`: wait for both
   inhibit bits to be 0 for every command except CMD12 and CMD13. Vendor practice: S3d waits for both bits
   for every command except CMD12; S9 waits for both bits for every command; S5 waits for the DAT bit only
   for commands with data and never for CMD12 `[V:S3d SDH_send_command; S9 IfxSdmmc_sendCommand;
   S5 sdhc_dwcmshc_wait_inhibit]`.
3. Write Argument 1 (0x08).
4. Write Command (0x0E); the write of byte 0x0F launches it. (Registers are written in ascending offset
   order; the last write is always 0x0F `[V:S1 1.5]`.)

Complete:
5. Wait Command Complete (0x30 bit 0) or Error Interrupt (bit 15). Clear by writing 1. Commands without a
   response (CMD0) also end with Command Complete, set once the command has been sent `[V:S1 Fig 2-13]`; the
   Infineon and Nuvoton drivers wait for it after CMD0 on DWC_mshc `[V:S9 IfxSdmmc_sendCommand; S3d]`.
6. Read the response (0x10; 0x10-0x1C for R2).
7. R1b: wait Transfer Complete (bit 1) = end of busy; clear it. While waiting only commands without busy may
   be issued. A busy longer than the programmed data timeout raises Data Timeout Error (bit 4 of 0x32).
8. Check the card status bits in the response.

### 5.6 Command with data, PIO `[V:S1 3.7.2.1, 1.7]`

1. Block Size (0x04). 2. Block Count (0x06) for multi-block. 3. Argument 1. 4. Transfer Mode (0x0C: direction,
multi, block count enable, auto CMD; DMA Enable = 0). 5. Command with Data Present = 1. (1+2 and 4+5 may be
single 32-bit writes.) Before step 1 both inhibit bits must be 0.
6. Wait Command Complete, clear, read response.
7. Write direction: for each block: wait Buffer Write Ready (bit 4), clear it, write the block to 0x20.
   Read direction: for each block: wait Buffer Read Ready (bit 5), clear it, read the block from 0x20.
8. Single/multiple transfer: wait Transfer Complete, clear. Infinite transfer: abort sequence (5.9).

Buffer Data Port rules `[V:S1 1.7.1]`:
- Access is sequential, little-endian byte order, starting at byte lane 0 for every block. 32-bit accesses
  are always allowed; 16- and 8-bit accesses must be aligned and in order.
- The buffer holds exactly one Block Size of data. Write: when Block Size bytes have been written, Buffer
  Write Enable drops; surplus bytes of the last word are ignored. Read: when all bytes were read, Buffer
  Read Enable drops; surplus bytes of the last word are undefined.
- After a Ready event a whole block may be moved without re-checking the enable bit.
- Read: Transfer Complete comes after the last block has been read out of the buffer. Write: after the last
  block is on the card and busy is released `[V:S1 1.9]`.
- Polling variant `[A]`: poll Present State bit 11 / bit 10 or the status bits; both work because the status
  bits latch whenever their Status Enable is 1, independent of Signal Enable `[V:S1 1.8]`.

PIO on DWC_mshc in practice (added by the verification pass; matters because the tiny driver is PIO-only):

| Driver | PIO path | Evidence |
|---|---|---|
| Infineon iLLD (TC39B) | Yes, default path. Polls Buffer Read Ready / Buffer Write Ready per block, clears it, moves `(block size + 3) / 4` 32-bit words through 0x20, then polls Transfer Complete. Its single-block WRITE does not wait for Buffer Write Ready before writing the data port (it starts right after Command Complete) | `[V:S9 IfxSdmmc_Emmc_singleBlockTransfer, multiBlockTransfer]` |
| Zephyr (RK35xx) | Yes, used whenever ADMA2 is unavailable or the buffer is unsuitable. Per block: if Present State Buffer Read/Write Enable is set move one block with 32-bit accesses (a short last word is padded), else wait for the Ready event | `[V:S5 sdhc_dwcmshc_transfer_pio and caller]` |
| HPMicro | Compiled only when the SoC feature macro `SDXC_SOC_SUPPORT_PIO_MODE` is 1; the feature headers of HPM6750, HPM6360 and HPM6880 do not define it, so a non-DMA request is rejected by the driver on those SoCs | `[V:S4 hpm_sdxc_drv.c; S4m hpm_soc_feature.h]` |
| Nuvoton | No PIO path at all (SDMA with a 512 KiB boundary) | `[V:S3d]` |

`[A]` PIO is part of the standard register set and is exercised on two DWC_mshc instances; the AURIX TC4xx
feature list names it explicitly `[V:S8]`. Whether the target chip's instance has any restriction (the
HPMicro macro suggests an SoC-level reason there, but none is documented) is UNKNOWN: test PIO first on
silicon, and keep the data-path interface narrow enough to add SDMA/ADMA2 later.

Multi-block termination options `[V:S1 1.11, 1.15, 2.2.5]`: (a) Auto CMD12 (controller sends CMD12 after
the last block; response in REP[127:96]; completion = Transfer Complete); (b) Auto CMD23 (controller sends
CMD23 with the count from 0x00 before the data command; needs v3+; CMD23 response in REP[127:96]; if CMD23
fails the data command is not sent and Auto CMD Error is raised); (c) driver sends CMD23 itself and then the
data command with Block Count Enable = 1 and no auto command `[M: eMMC supports CMD23]`.

### 5.7 SDMA `[V:S1 3.7.2.2; S2 3.7.2.2]`

1. Write the buffer address: 0x00 (Host Version 4 Enable = 0) or 0x58 (Host Version 4 Enable = 1).
2. Block Size incl. SDMA Buffer Boundary, Block Count, Argument, Transfer Mode with DMA Enable = 1 (DMA
   Select = 00), Command.
3. Wait Command Complete, clear, read response.
4. Loop: wait Transfer Complete or DMA Interrupt. Transfer Complete has priority: clear both, done. DMA
   Interrupt: clear it, write the next address (writing the top byte of the address register restarts the
   transfer), continue.
Constraints: buffer must be contiguous up to each boundary; in v3 mode SDMA and Auto CMD23 exclude each
other (same register) `[V:S1 1.15]`.

### 5.8 ADMA2 `[V:S1 1.13, 3.7.2.3]`

Descriptor line, 32-bit addressing (8 bytes, little endian: attribute word, length word, address)
`[V:S1 Fig 1-10; S5 struct]`:

| Bits | Field | Meaning |
|---|---|---|
| 0 | Valid | 1 = line is valid; 0 -> ADMA Error and stop |
| 1 | End | 1 = last line; Transfer Complete after it |
| 2 | Int | 1 = raise DMA Interrupt after this line |
| 3 | 0 | (v4 uses it as Act0 for ADMA3 `[V:S4 act:3 field]`) |
| 5:4 | Act2:Act1 | 00 Nop (skip line), 01 reserved (= Nop), 10 Tran (transfer data), 11 Link (address = next table) |
| 15:6 | reserved 0 | v4.10 26-bit length mode: upper 10 bits of the length `[V:S4 len_upper:10]` |
| 31:16 | Length | bytes; 0 = 65536 |
| 63:32 | Address | 4-byte aligned |

Common attribute values `[A]`: Tran + Valid = 0x21; Tran + Valid + End = 0x23; Link + Valid = 0x31; Nop + Valid
+ End = 0x03.

64-bit addressing: v3-compatible mode (Host Version 4 Enable = 0, DMA Select = 11) uses 96-bit (12-byte)
lines = the 8-byte line plus the upper address word; v4 mode with 64-bit Addressing = 1 uses 128-bit
(16-byte) lines `[V:S3 HOST_VER4_ENABLE text; S5 12-byte struct + comment]`. The 96-bit line is defined by
the v2.00 specification: bits 15:0 attribute (same bits as the 32-bit line), 31:16 length, 95:32 address,
and DMA Select = 11b selects "64-bit Address ADMA2" `[V:S1b T1-11, 2.2.10]`. (S1b also says the 64-bit
address is set on a 64-bit boundary, i.e. the low 3 address bits are 0.) In the 128-bit line the first 12
bytes keep that layout and the last 4 bytes are unused: Linux uses one descriptor structure (attribute,
length, address low, address high) with a line size of 16 bytes in v4 mode and 12 bytes otherwise
`[V:S11 sdhci.h]`; the v4 spec figure itself was not read. The attribute constants used there (0x21 Tran +
Valid, 0x03 Nop + End + Valid, 0x02 End) match the values above. S1 itself removed the 64-bit descriptor
description `[V:S1 1.13.4]`.

Rules `[V:S1 1.13.3, T1-11]`: address granularity 4 bytes; length field 1..0xFFFF = that many bytes and
0x0000 = 65536 bytes per the length table, although the requirements text limits a line to under 64 KB
(S1 is inconsistent here; safest `[A]`: never use 0, cap a line at 0xFFFC bytes); the sum of all Tran
lengths must be a multiple of the block size, else the transfer never terminates (data timeout). With Block
Count Enable = 1 the sum must equal Block Size x Block Count, else ADMA Length Mismatch `[V:S1 T2-39]`.

Sequence: build the table; write its address to 0x58; Block Size, Block Count, Argument; Transfer Mode with
DMA Enable = 1; Host Control 1 DMA Select = 10; Command. Wait Command Complete, read response. Wait Transfer
Complete or ADMA Error. On ADMA Error: clear it, read 0x54, abort the card transfer (CMD12) `[V:S1 3.7.2.3]`.
While an ADMA2 transfer is stopped at a block gap (Stop At Block Gap Request) no SD command at all may be
issued, not only no DAT command `[V:S1 1.13.5]` (the earlier draft said "other DAT commands": too weak).
Set DMA Select before the command is launched (S5 writes Host Control 1 and 0x58 before Block Size / Block
Count / the combined Transfer Mode + Command write `[V:S5 sdhc_dwcmshc_setup_data]`).
DWC integration note from another RTOS: DMA transfers must not cross a 128 MiB address boundary
`[V:S5 comment + constant]` (irrelevant for RAM <= 256 KiB).

### 5.9 Abort and error recovery `[V:S1 3.8, 3.10]`

Asynchronous abort: issue CMD12 with Command Type = abort (needs only Command Inhibit (CMD) = 0), then write
Software Reset For CMD Line + For DAT Line and poll both to 0.
Synchronous abort: set Stop At Block Gap Request, wait Transfer Complete, clear it, issue CMD12 (abort), then
reset CMD + DAT lines as above.

Error Interrupt recovery `[V:S1 3.10.1]`:
1. Disable error interrupt signals.
2. If any of Error Status bits 3:0 is set: Software Reset For CMD Line, poll to 0.
3. If any of bits 6:4 is set: Software Reset For DAT Line, poll to 0.
4. Save the error status, then clear it (write 1s).
5. Issue the abort command (CMD12).
6. Poll both inhibit bits to 0.
7. If the abort command itself got a CMD-line error (bits 3:0) or a Data Timeout Error: non-recoverable.
8. Wait more than 40 microseconds, read DAT[3:0] line levels in Present State: all high -> recoverable,
   otherwise non-recoverable (power-cycle / full re-init).
9. Re-enable error interrupt signals.
If CMD12 gets no response, check the card state with CMD13: "tran" means the stop worked `[V:S1 3.10 note]`.

What DWC_mshc drivers do after ANY failed command (added by the verification pass): clear all status bits,
then Software Reset For CMD Line, then Software Reset For DAT Line (Zephyr: DAT reset only if the command
had data, was a tuning command or had a busy response); a failed open-ended multi-block transfer is followed
by CMD12 `[V:S3d SDH_send_command error path; S5 sdhc_dwcmshc_do_request, sdhc_dwcmshc_request]`. This
matters on a v4.10+ controller: the specification keeps Command Inhibit (CMD) at 1 while a response-error
status, Command Not Issued by Error or Command Not Issued by Auto CMD12 Error is set, and names Software
Reset For CMD Line as the way to clear them `[V:S2 p.58; S3 SW_RST_CMD]` (the section that lists exactly which
error bits count, 1.17, was not available). `[A]` Minimal robust rule for the tiny driver: after any command
or data error, write 1s to 0x30/0x32, reset the CMD line, reset the DAT line, poll both reset bits to 0, and
only then issue the next command (this is also the sequence a probe-time CMD timeout needs).

Auto CMD12 error `[V:S1 3.10.2, 1.11]`: read Auto CMD Error Status. Bit 0 set = CMD12 was not sent: recover
the previous command's error, then send CMD12 manually. Otherwise: reset CMD line, send CMD12, then reset DAT
line. Bit 7 tells whether a queued CMD-only command was dropped. For writes, find how much was written from
the card (S1 suggests ACMD22 for SD; eMMC equivalent UNKNOWN here) and retry the rest.

Tuning Error (bit 10): abort the running command, clear Sampling Clock Select, tune again
`[V:S1 T2-24, 2.2.24]`.

### 5.10 Data timeout `[V:S1 3.5, T2-21]`

Before any transaction: read Timeout Clock Frequency/Unit, pick n so that 2^(13+n) / f_TMCLK >= the needed
time, write n to 0x2E with Data Timeout Error Status Enable temporarily cleared. `[A]` examples: TMCLK = 1 MHz
-> n = 0xE gives ~134 s, n = 7 gives ~1.05 s; TMCLK = 24 MHz -> n = 0xE gives ~5.6 s (S4 assumes 24 MHz on its
SoC `[V:S4 comment]`). If Capabilities says 0, the TMCLK rate is board data.

### 5.11 Tuning (SD CMD19 / eMMC CMD21) `[V:S1 2.2.24 Fig 2-29]`

1. (Optional reset of the tuning circuit: write Sampling Clock Select = 0.)
2. Set Execute Tuning = 1.
3. Loop: issue the tuning command (read, Data Present = 1, one block); wait Buffer Read Ready; clear it. The
   flow has no data-port read step (neither in S1 Fig 2-29 nor in the vendor driver S4). Command Complete
   and Transfer Complete are not generated and response errors are not reported during tuning.
4. Exit the loop when Execute Tuning reads 0, or after 40 iterations / 150 ms.
5. Sampling Clock Select = 1 -> success. 0 -> failed: stay on the fixed clock, lower the speed.
Re-tuning: keep Sampling Clock Select = 1 and run the same loop; needed when a re-tuning timer expires
(Capabilities 43:40) or on Re-Tuning Event; modes 1/2 limit a single transfer to 4 MiB `[V:S1 T2-33]`.

DWC specifics:
- Tuning block: 64 bytes on a 4-bit bus, 128 bytes on an 8-bit bus; block count 1 `[V:S4 tuning code; S3d;
  S5]` (eMMC CMD21: `[M]` here, confirmed with sizes in the sibling note `emmc-jedec.md`). S4 runs in v4 mode
  and therefore writes the 32-bit word at 0x04 as "block size, 16-bit count 0" and puts the count 1 into
  register 0x00 (32-bit Block Count) `[V:S4 sdxc_perform_tuning_flow_sequence]`; a v3-mode driver just writes
  Block Size (single-block command, count unused) `[V:S3d; S5]`.
- Simpler vendor flows also exist: Nuvoton and Zephyr set only Execute Tuning (clock left running, Sampling
  Clock Select untouched), send tuning commands each waiting for Buffer Read Ready (loop limit 40 in Zephyr,
  16 in the Nuvoton driver), stop when Execute Tuning reads 0, and on failure clear both Execute Tuning and
  Sampling Clock Select `[V:S3d SDH tuning routine, MAX_TUNING_LOOP; S5 sdhc_dwcmshc tuning routine]`.
  Nuvoton makes sure the Buffer Read Ready status enable (bit 5) is set before it starts `[V:S3d]`.
- The tuning command must have CRC check and index check enabled; response error check must be off; no
  Command Complete during tuning even with Response Interrupt Disable = 0 `[V:S3 CMD_R, XFER_MODE_R notes]`.
- Vendor flow `[V:S4 sdxc_perform_tuning_flow_sequence]`: SD clock off -> set Execute Tuning together with
  Sampling Clock Select -> SD clock on -> loop as above -> if Sampling Clock Select = 0 afterwards run the
  tuning-error recovery (clears Sampling Clock Select).
- Auto-tuning: with SD clock off set AT_CTRL_R.AT_EN, then run the standard flow `[V:S4]`.
- Software tuning: set SW_TUNE_EN, step CENTER_PH_CODE through all taps (clock off while changing), send the
  tuning command per tap, reset CMD and DAT lines after each try, pick the middle of the passing range
  `[V:S4 sdxc_perform_software_tuning]`.
- DWC_mshc raises no re-tuning request; software must keep its own timer `[V:S3]`.
- Delay-line / PHY setup needed before tuning: SoC-specific, UNKNOWN.

### 5.12 eMMC specifics on DWC_mshc

| Topic | What to do | Evidence |
|---|---|---|
| Device type | EMMC_CTRL_R.CARD_IS_EMMC = 1 (when drivers set it: table in 4.26) | `[V:S3; S4 sdxc_enable_emmc_support; S9]` |
| Hardware reset (RST_n) | EMMC_RST_N_OE = 1; EMMC_RST_N = 0, wait, = 1, wait. Pulse and recovery times are JEDEC values: >= 1 us low, >= 200 us before the first command (`[M]` in this note; the sibling note `emmc-jedec.md` has both as verified from JESD84-B51 Table 73, plus the 74-clock rule). Works only if the board wires `sd_rst_n` and the device has RST_n enabled (EXT_CSD[162] RST_n_FUNCTION = 1, sibling note). The two bits do not exist on every instance (absent on S9); the reset value of EMMC_RST_N is UNKNOWN, so write the de-asserted level (1) explicitly before enabling the pad output | fields `[V:S3; S4; S10]`; order of the two writes `[A]` |
| Voltage code | Power Control 3:1: 111 = 3.3 V, 110 = 1.8 V, 101 = 1.2 V | `[V:S3]` |
| 8-bit bus | Host Control 1 bit 5 after the device accepted BUS_WIDTH `[M: CMD6]` | `[V:S1 T2-16]` |
| Legacy / HS SDR / HS DDR / HS200 / HS400 | UHS Mode Select = 0 / 1 / 4 / 3 / 7 | `[V:S3; S4]` |
| HS400 enhanced strobe | EMMC_CTRL_R.ENH_STROBE_ENABLE = 1 | `[V:S4 sdxc_enable_enhanced_strobe; S5]` |
| HS200 tuning | 5.11 with CMD21 | `[V:S4 for flow]`, `[M]` for CMD21 |
| Boot operation | BOOT_CTRL_R (MAN_BOOT_EN + VALIDATE_BOOT, BOOT_ACK_ENABLE, BOOT_TOUT_CNT); block size/count in 0x04/0x06; data timeout ~1 s in 0x2E; errors: Boot Acknowledge Error (0x32 bit 12). Exact sequence and how the data is read: UNKNOWN (databook). The only code seen is a helper pair in S4: one function writes block size + block count and BOOT_ACK_ENABLE (it clears BOOT_TOUT_CNT and MAN_BOOT_EN), another sets or clears MAN_BOOT_EN; a caller that performs a complete boot read was not read | fields `[V:S3; S4; S9]`; helpers `[V:S4 sdxc_set_mmc_boot_config, sdxc_enable_mmc_boot]` |
| Bus test | DISABLE_DATA_CRC_CHK = 1 during CMD19 bus testing | `[V:S3]` |
| Full HS200/HS400 switch procedure, strobe DLL, PHY | JEDEC + SoC PHY specific | `[M]` / UNKNOWN |

## 6. What a tiny polling / interrupt driver needs vs can ignore `[A]`

Target: eMMC only, soldered, no SD/SDIO, RAM 64-128 KiB, BL0 in 16 KiB ROM. Commands used by the eMMC
subsystem: 0, 1, 2, 3, 6, 7, 8, 9, 12, 13, 16, 17, 18, 23, 24, 25, 35, 36, 38.

Needed (minimal, PIO, polling; an interrupt variant only adds 0x38/0x3A and an ISR that copies and clears
0x30/0x32):

| Register | Use |
|---|---|
| 0x2F | Software Reset All at init; CMD / DAT line resets in error recovery |
| 0xFE, 0x40 | Version; base clock, timeout clock, 8-bit support (or take all from board data when they read 0) |
| 0xE8, vendor +0x2C | Vendor base; CARD_IS_EMMC; optional RST_n control |
| 0x29 | Bus power + voltage code |
| 0x2C | Internal clock enable/stable, (PLL enable), divisor, SD clock enable |
| 0x2E | Data timeout (also covers R1b busy) |
| 0x28 | Bus width (bits 1, 5), High Speed Enable (bit 2), possibly card-detect test bits (6, 7) |
| 0x3E | UHS Mode Select only if HS DDR / HS200 are wanted; otherwise leave 0 |
| 0x34, 0x36 | Status enables: Command Complete, Transfer Complete, Buffer Read/Write Ready + error bits 0-6 (+8 if Auto CMD12 is used) |
| 0x30, 0x32 | Poll + write-1-to-clear |
| 0x24 | Inhibit bits before commands; DAT0 level (bit 20) as busy indicator in recovery |
| 0x04, 0x06, 0x08, 0x0C, 0x0E | Command and data setup |
| 0x10-0x1C | Responses |
| 0x20 | Data (32-bit accesses) |

BL0 (read-only boot) subset: no write path, no erase, single-block or CMD23+CMD18 reads, legacy speed
(<= 26 MHz) or HS SDR, 1-bit or 4/8-bit bus, no tuning, no DMA, no interrupts.

Practices seen in the DWC_mshc drivers that cost nothing and remove traps (verification pass):

- Write Transfer Mode and Command as ONE 32-bit write to 0x0C for every command, with Transfer Mode = 0 for
  commands without data. That clears mode bits left by the previous data command and can never re-trigger
  a command through a read-modify-write `[V:S5 sdhc_dwcmshc_do_request; S4 sdxc_send_command]`. (This is a
  plain write, not the read-modify-write that hazard 5 warns about. While Command Inhibit (DAT) = 1 the
  Transfer Mode half is write-protected and only the Command half takes effect, which is what CMD12 / CMD13
  during a transfer need `[V:S1 1.5]`.)
- Clear all bits of 0x30/0x32 before launching a command `[V:S3d; S4; S5]`.
- Program the data timeout (0x2E) before every data command and before every R1b command
  `[V:S3d; S5]` (S3d simply uses 0xE, the maximum).
- Keep the vendor-base lookup lazy and tolerant: S5 falls back to 0x500 only if the pointer reads 0.

Can be ignored for a soldered eMMC:

| Feature | Registers / bits | Why |
|---|---|---|
| Card detect, insertion/removal interrupts, debouncing | Present State 16-18; Normal Int 6, 7; Wakeup Control | Device is soldered. BUT see hazard: the controller still gates power/clock on "card inserted" |
| Write-protect switch | Present State 19 | No switch |
| Bus power *switching* sequence by OCR, 3.3 -> 1.8 V signal voltage switch (CMD11), 1.8V Signaling Enable | Power Control sequence 3.3; Host Control 2 bit 3; S1 3.6.1 | eMMC supplies are fixed by the board; no CMD11 in eMMC `[M]` |
| SDIO: card interrupt, read wait, interrupt at block gap, suspend/resume, async interrupt, shared bus, INT_A/B/C | Normal Int 8-11; Block Gap 2, 3; Command Type 01/10; Host Control 2 bit 14; 0xE0 / embedded control | No SDIO |
| SD card identification flow (CMD8/ACMD41/CMD55) | S1 3.6 | eMMC uses CMD1 `[M]` |
| LED, wakeup, current limit, max current registers | 0x28 bit 0; 0x2B; 0x32 bit 7; 0x48 | Not present / not needed |
| Preset values | 0x60-0x6E, Host Control 2 bit 15 | Driver programs the divider itself |
| UHS-II, ADMA3, command queueing, FX event, response error check, sub-command flag | 0x74, 0x80-0xCF, 0x78, CQE block, v4 bits | Not needed |
| SDMA / ADMA2 | 0x00 as address, 0x54, 0x58, DMA Select, MBIU_CTRL_R | PIO is smaller; add ADMA2 later only if throughput matters |
| Tuning, AT_CTRL_R / AT_STAT_R, re-tuning | Host Control 2 bits 6, 7 | Only for HS200/HS400 |
| Boot mode | BOOT_CTRL_R | BL0 reads with normal commands |
| Force Event | 0x50, 0x52 | Driver never writes them; tests do |

## 7. Behavioural model for host tests `[A]`

Goal: a C model behind the simulated register bus so the unmodified driver runs on a PC. Everything here is
design advice derived from the `[V]` semantics above; nothing in this section is a quoted fact.

### 7.1 Interfaces

- `read(offset, width)` / `write(offset, width, value)` with width 1, 2 or 4 and any aligned offset in
  0x000..(vendor base + 0x47). Implement registers as a byte-addressable array plus per-byte handlers so that
  an 8-bit write to 0x2F, a 16-bit write to 0x0E and a 32-bit write to 0x0C all hit the same logic. A 32-bit
  write to 0x0C must apply Transfer Mode first, then Command (and launch). A write that touches byte 0x0F
  launches the command; a write to 0x0E low byte alone must not.
- `irq_level()` callback, recomputed after every register access and every model step.
- `step()` / "advance time" entry so tests can keep a command pending (to test driver timeouts) or complete
  it immediately (default: complete during the launching write, events visible on the next read).
- A card back end: `card_command(index, arg, &response, &flags)` plus block read/write callbacks. Use the
  eMMC card model of the eMMC subsystem tests; the host model must not know eMMC semantics beyond response
  length and busy.
- Test hooks: inject next-command errors (timeout, CRC, index, end bit), data errors (CRC, timeout, end bit),
  busy duration, clock-stable delay, reset duration, "card not present".

### 7.2 State

Registers of section 3.1/3.2 that are RW; plus internal: block buffer (up to 2048 bytes) with read and write
positions, remaining block count, direction, transfer-active flags, pending Auto CMD12/CMD23, tuning
iteration counter, latched card-inserted state, vendor registers, model time.

Reset values (power-on and Software Reset For All): all RW/ROC/RW1C registers 0 `[V:S1 2.1.3]`.
Capabilities, Max Current, presets, Host Controller Version, pointer registers and MSHC_VER_* are constants
chosen by the test fixture. Suggested fixture defaults `[A]`: version low byte 0x05; Slot Type = 01
(embedded); 8-bit support = 1; High Speed = 1; SDMA/ADMA2 = 0 or 1 per test; base clock and timeout clock
either a number or 0 (to exercise the "from board data" path); 0xE8 = 0x500; 0xEA = 0x180 (second
fixture: 0xE8 = 0x180 as on AURIX TC39B, with 0xEA = 0 so that the two areas do not overlap); MSHC_VER_ID /
TYPE = any recognisable constant (real values UNKNOWN). Vendor register reset values are UNKNOWN: use 0 and
make tests independent of them.

### 7.3 Register side effects that must be modelled

| Area | Behaviour |
|---|---|
| Reserved bits | Read 0, ignore writes |
| RW1C (0x30 bits 0-7, 0x32 all) | Write 1 clears, write 0 keeps. Bits 8-15 of 0x30 are not clearable by write |
| Status Enable | A source latches into Status only if its Status Enable bit is 1. Clearing a Status Enable bit clears the matching Status bit `[V:S1 1.8]` |
| Error summary | 0x30 bit 15 = (0x32 != 0), read-only |
| Interrupt line | `(0x30 & 0x38 & 0x7FFF) != 0 or (0x32 & 0x3A) != 0`. (Wakeup path can be omitted.) |
| Slot Interrupt Status | DWC behaviour: always 0 |
| Software Reset | RWAC: bit reads 1 for a configurable number of reads/steps, then 0. Apply the clear lists of 4.16. Reset All restores all RW registers to 0 but keeps capabilities and card-detect state. The S3 text says "all registers are reset except the capabilities register" without mentioning the vendor area explicitly `[V:S3 SW_RST_ALL]`: make it a model option and default to the strict choice (vendor registers cleared too), which catches a driver that does not re-program CARD_IS_EMMC after a reset |
| Clock Control | Internal Clock Stable follows Internal Clock Enable after a configurable delay; with PLL Enable 0->1 drop it and raise it again after a delay. SD Clock Enable is forced 0 when "card inserted" is 0. Commands launched with SD Clock Enable = 0 or Internal Clock Stable = 0 never complete (driver bug detector) |
| Power Control | SD Bus Power forced 0 when "card inserted" is 0; commands with bus power 0 never complete |
| Card detect | Card Inserted = pin state, or Card Detect Test Level when Card Detect Signal Selection = 1; Card State Stable = 1. Changes raise Insertion/Removal (if enabled) |
| Write protection | Block Size, Block Count, Transfer Mode ignore writes while Command Inhibit (DAT) = 1 `[V:S1 1.5]` |
| Command launch | On write of 0x0F: if Command Inhibit (CMD) is already 1 flag a model assertion (driver error). Set Command Inhibit (CMD). Decode response type, checks, data present, command type. Accept CMD0 with Command Type 00 (what every driver read does) and with 11 (what one sentence of S3 asks for); treat Command Type 11 on any command as "stop the data state machine" |
| No response (00) | Clear Command Inhibit (CMD), raise Command Complete |
| Response present | Ask the card. No answer -> Command Timeout Error and no Command Complete. S1 does not state whether Command Inhibit (CMD) drops by itself after a response timeout; its recovery sequence resets the CMD line whenever an error bit 3:0 is set. Make this a model option; default "strict": Command Inhibit (CMD) stays 1 until Software Reset For CMD Line, so a driver that skips the recovery step is caught. The strict default agrees with the v4.10+ rule that the inhibit bit is held while a response-error status is set `[V:S2 p.58]` and with what the Nuvoton and Zephyr drivers do after every failed command `[V:S3d; S5]`; the exact silicon behaviour of DWC_mshc in v3-compatible mode is still UNKNOWN. With an answer: store R[39:8] in 0x10 or R[127:8] in 0x10..0x1F, apply CRC/index checks only if enabled, clear inhibit, raise Command Complete |
| Busy (11) | Set DAT Line Active + Command Inhibit (DAT) after the command; after the busy time clear them and raise Transfer Complete; if busy exceeds the programmed timeout raise Data Timeout Error instead |
| Read data | Set Read Transfer Active, DAT Line Active, Command Inhibit (DAT). Per block: fill the buffer from the card, set Buffer Read Enable, raise Buffer Read Ready. Each read of 0x20 returns the next 1/2/4 bytes; when Block Size bytes are consumed clear Buffer Read Enable, decrement the count; if more blocks, load the next one (new Buffer Read Ready); after the last block clear the active flags and raise Transfer Complete (only after the driver drained the buffer) |
| Write data | Set Write Transfer Active, DAT Line Active, Command Inhibit (DAT); set Buffer Write Enable, raise Buffer Write Ready. Each write of 0x20 stores bytes; at Block Size bytes clear Buffer Write Enable, hand the block to the card; if more blocks raise Buffer Write Ready again; after the last block (and busy) clear flags and raise Transfer Complete. No Buffer Write Ready after the last block |
| Single / multi / infinite | Per Transfer Mode bits 5 and 1 and the block count (4.5). Infinite continues until an abort command |
| Auto CMD12 | After the last block send CMD12 to the card, store its response in 0x1C. Errors -> Auto CMD Error Status + Error bit 8 |
| Auto CMD23 | Before the data command send CMD23 with argument = register 0x00; store the response in 0x1C; on error do not send the data command, raise Error bit 8 |
| Abort (type 11) | Accept while Command Inhibit (DAT) = 1; stop the data state machine; driver follows with DAT/CMD line resets |
| Data errors | Per hook: Data CRC / End Bit / Timeout Error at the affected block; the transfer stops; flags stay set until Software Reset For DAT Line (this is what forces drivers to implement recovery correctly) |
| Present State line levels | DAT0 (bit 20) = 0 while the card is busy, else DAT[3:0] = 1111; CMD level = 1 |
| Force Event | 0x50: OR into Auto CMD Error Status (and raise Error bit 8 if enabled). 0x52: OR into Error Status where Status Enable = 1 |
| Tuning | While Execute Tuning = 1: a tuning command raises only Buffer Read Ready (no Command/Transfer Complete, no data port access needed). After N commands (N configurable, <= 40) clear Execute Tuning and set Sampling Clock Select = 1 (or 0 for the failure test). Writing 0 to Sampling Clock Select resets the counter |
| Host Version 4 Enable | If modelled: 0x00 becomes the 32-bit block count used when 0x06 == 0; SDMA address is taken from 0x58 |
| SDMA (optional) | Copy between "system memory" (host pointer translation) and the card; stop at the boundary given by Block Size 14:12, raise DMA Interrupt, resume on a write of byte 0x03 (or 0x5B in v4 mode) |
| ADMA2 (optional) | Walk 8-byte descriptors from 0x58; honour Valid/End/Int/Act; Length 0 = 65536; Valid = 0 -> ADMA Error with state 01 and 0x58 pointing at the line; length mismatch -> bit 2 of 0x54 |
| Vendor area | Base taken from the fixture's 0xE8 value: run the driver tests with at least two bases (0x500 and 0x180, both seen on real SoCs) so that a hard-coded base fails. MSHC_VER_* constants; MSHC_CTRL_R, MBIU_CTRL_R, EMMC_CTRL_R, BOOT_CTRL_R, AT_CTRL_R plain RW storage (bit 7 of BOOT_CTRL_R write-only: reads 0); AT_STAT_R writable only in bits 7:0 and only when SW_TUNE_EN = 1. Optional strictness: reject eMMC speed codes in UHS Mode Select when CARD_IS_EMMC = 0; track EMMC_RST_N edges and reset the card model |

### 7.4 Deliberate simplifications

No real clocks or bit timing; "64 SDCLK" command timeout and data timeouts are modelled as events controlled
by hooks. CMD line conflict, read wait, block-gap stop/continue, suspend/resume, SDIO interrupts, UHS-II,
ADMA3 and CQE can be left out (registers read 0). Bus width, speed mode and divider values are only recorded
so tests can assert that the driver programmed them in the right order (e.g. divider changed only while SD
Clock Enable = 0; bus width changed only after the card model accepted the switch).

### 7.5 Tests the model should enable

Init order (reset polled, clock stable polled before SD Clock Enable); command with each response type; R2
reconstruction; single and multi-block PIO read/write incl. block sizes not a multiple of 4; R1b busy and
busy timeout; command timeout (no card answer) followed by CMD-line reset; data CRC error followed by the
recovery sequence of 5.9; Auto CMD12 error; write-1-to-clear discipline (model asserts if a status bit is
still set when the next command is launched); behaviour when Capabilities report 0 clocks; forced errors
through 0x52; card-detect-not-present trap of section 8.

## 8. Open questions / unverified items / hazards

Hazards for the driver author:

1. **Vendor base is a pointer**: read 0xE8 (12 bits); 0x500 was seen on three SoC families but the AURIX
   TC39B instance has it at 0x180 `[V:S3; S4; S5; S9; S10]`.
2. **BOOT_CTRL_R offset** (resolved by the verification pass): vendor base + 0x2E, confirmed by four sources
   `[V:S3 struct; S4; S9; S10]`; the "0x530" in S3's comment is wrong. Related trap: **do not reuse the S3 C
   struct**. It declares the 32-bit registers at 0x40-0x4C as 16-bit members, so every member from 0x44
   onwards sits at the wrong offset in C (only its comments show the intended offsets), and its vendor struct
   puts MBIU_CTRL_R at +0x0E instead of +0x10 `[V:S3]`.
3. **Clock divider may not exist in the core**: DWC_mshc exports the divider as a signal; honouring it is the
   SoC's job `[V:S3 signal names; A]`. Capabilities base clock may read 0. The target chip's behaviour is UNKNOWN.
4. **Card detect still matters for a soldered eMMC**: on "no card" the controller clears SD Bus Power and SD
   Clock Enable and tri-states the bus `[V:S1 T2-14, T2-17, T2-20]`. If the SoC does not tie `card_detect_n`
   active, force it with Host Control 1 bit 7 = 1 and bit 6 = 1 `[A]`. None of the vendor drivers read
   (S3d, S4, S5, S9) does this for eMMC, so on those SoCs the input is evidently tied or handled by glue
   (S4's header does not even define bits 6 and 7; the AURIX TC4xx page says the SoC has no card insertion
   detection `[V:S8]`). First bring-up check on the target chip: read Present State bits 18:16 after reset.
5. **Mixed register widths**: a 32-bit read-modify-write on 0x30 clears every pending RW1C status bit (normal
   and error); on 0x0C it rewrites the Command upper byte and so launches the command again; on 0x2C it also
   writes Timeout Control and Software Reset, on 0x28 also Power / Block Gap / Wakeup (harmless only when those
   bytes go back unchanged). Use the natural register width, and plain writes (never OR-in) for status `[A]`.
6. **Order of writes**: Command upper byte last; Transfer Mode is write-protected while Command Inhibit (DAT)
   = 1, so a stale Transfer Mode silently survives if the driver writes it too early `[V:S1 1.5]`.
7. **R1b**: Command Complete is not the end; wait for Transfer Complete, and the data timeout register must
   cover the busy time (erase, SWITCH) `[V:S1 3.7.1.2, T2-24]`.
8. **High Speed Enable does not change output timing on DWC_mshc** `[V:S3]`; timing closure at 52 MHz depends
   on SoC delay settings (UNKNOWN).
9. **No re-tuning requests from DWC_mshc** `[V:S3]`: HS200 needs a software timer. Simplest: do not use HS200.
10. **Command Type for CMD0 / CMD12** (corrected by the verification pass): the S3 register description asks
    for type 11b also for a CMD0 "reset command" `[V:S3 CMD_R note]`, but the Nuvoton, HPMicro, Zephyr and
    Infineon drivers and the Linux core all send CMD0 as a normal command (0x0000) on DWC_mshc
    `[V:S3d; S4m; S5; S9; S11]`. Use 0x0000 for CMD0; use type 11b for CMD12 when it aborts a transfer
    (0x0CDB), as S1 requires. The earlier draft's advice "use 0x00C0 for CMD0" is withdrawn.
11. **Host Version 4 Enable changes register meanings** (0x00, 0x58, DMA Select) `[V:S2; S3]`. Decide once at
    init and never toggle with a transfer pending.
12. **Slot Interrupt Status reads 0 on DWC_mshc** `[V:S3]`: do not use it in a shared ISR.
13. **Auto CMD23 in v3-compatible mode is ambiguous on DWC_mshc**: S1 counts a non-ADMA transfer with the
    16-bit Block Count, the S3 text wants the 16-bit count at 0 and the count in register 0x00
    `[V:S1 2.2.1, 1.15; S3]`. Do not use Auto CMD23 in the tiny driver (4.1).
14. **A failed command leaves the command circuit blocked until a CMD-line reset**: v4.10+ keeps Command
    Inhibit (CMD) at 1 while response-error status is pending `[V:S2 p.58]`, and both vendor drivers that
    were checked reset the CMD line after every error `[V:S3d; S5]`. This includes the expected timeouts
    during probing. Always follow an error with the status clear + CMD reset (+ DAT reset) sequence (5.9).
15. **Voltage code, clock divider and PLL Enable are requests to SoC glue, with per-SoC conventions**: HPMicro
    writes voltage codes 0 / 1 instead of 111b / 110b, Infineon programs divider - 1, Rockchip ignores the
    divider and changes the source clock, two drivers never set PLL Enable `[V:S4; S9; S5; S3d]`. Put all
    three behind one board hook.
16. **Stale Transfer Mode**: Transfer Mode is not rewritten by a plain 16-bit Command write. A data command
    followed by a non-data command leaves direction / multi-block / auto-command bits set unless the driver
    clears them; write Transfer Mode + Command as one 32-bit word for every command `[V:S5]`, `[A]`.
17. **PIO is not exercised by every vendor driver**: HPMicro compiles its PIO path out on the SoCs checked
    and Nuvoton has none; Infineon and Zephyr use PIO `[V:S4; S4m; S3d; S9; S5]`. Verify PIO on the target
    chip before building BL0 on it.
18. **CARD_IS_EMMC is not needed for legacy / HS SDR on two instances, but its effect is undocumented**
    `[V:S3d; S5; S11]`. Set it at init for eMMC (HPMicro and Infineon practice) and again after each
    Software Reset For All.
19. **Status Enable registers are 0 after reset** (all RW bits reset to 0 `[V:S1 2.1.3, T2-22]`): until 0x34
    / 0x36 are written no event latches into 0x30 / 0x32 (`[V:S1 1.8]`), so even a pure polling driver that
    never uses the interrupt line must program them, and must do so again after every Software Reset For
    All. Signal Enable (0x38 / 0x3A) may stay 0 for polling.
20. **Clear Buffer Read Ready / Buffer Write Ready BEFORE moving the block**, not after (order of S1 Fig 3-13):
    the next block's Ready event can arrive while the current block is still being moved, and a late clear
    would erase it `[V:S1 3.7.2.1]`, `[A]`.

Unverified or unknown (also returned in the structured output):

(List updated by the verification pass; settled items were removed, see the "Verification log".)

- `[M]` GP_IN_R existence and offset (+0x30). (GP_OUT_R at +0x34 is now supported by one source, S11.)
- `[M]` Default location of EMBEDDED_CTRL_R (only the TC39B value 0x280 is known; read the pointer at 0xE6).
- `[M]` MSHC_VER_ID_R / MSHC_VER_TYPE_R value encoding (ASCII release strings); real values UNKNOWN.
- UNKNOWN: reset values of all vendor registers (EMMC_RST_N, AT_EN, MSHC_CTRL_R, MBIU_CTRL_R ...).
- UNKNOWN: exact effect of CARD_IS_EMMC inside the core (one GPL driver says it enables the data strobe for
  HS400); whether Software Reset For All clears the vendor registers; full boot-mode sequence; HS400 /
  enhanced-strobe procedure; the PHY / delay-line register block of the target chip (two families of blocks
  are now listed in 3.2 for other SoCs); DWC_mshc_lite differences.
- UNKNOWN: which block counter a v3-compatible-mode Auto CMD23 PIO transfer uses on DWC_mshc (S1 and S3
  disagree, 4.1); whether PIO has any restriction on the target chip's configuration.
- UNKNOWN: exact list of "response error statuses" that hold Command Inhibit (CMD) in v4.10+ (S2 refers to
  its section 1.17, which was not available), and whether DWC_mshc does the same in v3-compatible mode.
- Width conflicts between sources: SWIN_TH_VAL 4 / 7 / 8 bits (S3 / S4 / S11); P_VENDOR2_SPECIFIC_AREA
  16 bits (S3, S4) vs 12 bits (S9); MBIU_CTRL_R 8-bit (S3) vs declared 32-bit (S9); VALIDATE_BOOT bit 7
  (S3, S4, S9) vs bit 1 (S10).
- UNKNOWN (chip-specific, must come from the SoC owner): controller base address, IRQ, base clock and TMCLK
  frequency, whether Internal Clock Enable / PLL Enable / FREQ_SEL / `sd_vdd1_*` / `sd_rst_n` /
  `card_detect_n` are wired, configured capabilities (8-bit, ADMA2, HS200, 64-bit), AHB or AXI master.
- v4.20 spec pages not read (only 23 excerpt pages exist in S2): the register map page for 0x80-0xFF, the
  UHS-II registers, ADMA3, the 128-bit ADMA2 descriptor figure and the 26-bit length figure, section 1.17,
  and the spec's own tables for Response Error (bit 11) and PLL Enable (bit 3). For the last two, and for the
  pointer registers 0xE0 / 0xE2 / 0xE6 / 0xE8 and the UHS-II offsets, the values now rest on vendor headers
  plus the Linux headers (S3, S4, S9, S11), not on the spec text. Pointer 0xE4 is `[M]`.
- `[M]` in this note, verified in the sibling note `emmc-jedec.md`: response type per command, CMD21 tuning
  command and block sizes, RST_n timings, 200 MHz limit for HS200, CMD23. Absence of CMD11 in eMMC: the
  sibling note lists index 11 as reserved/obsolete.
- Errors inside source S3 (do not copy them): PRESET_INIT_R comment 0x5C (correct: 0x60); MBIU_CTRL_R struct
  position +0x0E (correct: +0x10); BOOT_CTRL_R comment 0x530 (correct: +0x2E); 16-bit member types for the
  32-bit registers at 0x40-0x4C; SWIN_TH_VAL mask 4 bits although the text describes 7 bits.
- S4 (HPMicro) and S9 (Infineon AURIX TC39B) are identified as DWC_mshc by matching register names and
  texts only `[A]`; S3 is the only header that names Synopsys DWC_mshc.
- Official sdcard.org PDFs (terms-acceptance gate, not accepted in either pass), the Synopsys databook, the
  Rockchip RK3568/RK3588 TRMs, T-Head TH1520 manuals, TI TRMs and the Infineon TC4x training PDF were not
  read (reasons in section 1).

## Verification log

Adversarial verification pass, 2026-12-23, by a second agent that did not write the note. Every correction
below has already been applied in the sections above; this log records what was checked, against what, and
what changed.

### V.1 How the sources were obtained again

| Source | How it was re-obtained in this pass | Identity check |
|---|---|---|
| S1 (SDHC spec v3.00) | Fetched again from the mirror URL in section 1; page text extracted from the PDF (157 pages) with a small PDFKit tool. sdcard.org itself was not used: its download needs "Accept" on legal terms and nobody was present to accept them | Title page "Version 3.00, February 25, 2011", SDA footers on every page; SHA-256 of the fetched file starts `1e35379a75986230`. All of chapters 1, 2 and 3.1-3.10 were read line by line against sections 2-5 and 7 of this note |
| S1b (SDHC spec v2.00) | New. Found by searching for other copies of the specification; fetched from the same mirror host; 144 pages | Title page "Version 2.00, February 8, 2007"; SHA-256 starts `d7ac4c4e5c6ae9ec`. Read: Table 2-1, Table 1-11, DMA Select |
| S2 (SDHC spec v4.20 excerpts) | The four excerpt PDFs fetched again and text-extracted (1 + 12 + 8 + 2 = 23 pages, printed page numbers 32, 36-47, 50, 57-59, 76, 79-81, 173-174) | Footers "(c) 2002-2018 SD Association ... Version 4.20". A complete v4.20 copy was searched for and not found in readable form |
| S3 (Nuvoton `sdh_reg.h`) | Read again from the raw GitHub URL: the whole documentation block for every register, both structs, and every `_Pos` / `_Msk` macro (3136 lines) | Apache-2.0 header; text names Synopsys DWC_mshc. SHA-256 starts `5a535f10d056ac52` |
| S3d (Nuvoton `sdh.c`, `sdh.h`) | New. Read: reset, power, command send, data wait, clock, tuning, init | Apache-2.0 header |
| S4 (HPMicro `hpm_sdxc_regs.h`, driver) | Read again: struct, all MASK/SHIFT macros, the comment blocks of the vendor registers; driver functions for init, command, response, PIO, error recovery, tuning, bus width, speed, voltage, boot config | BSD-3-Clause header. `hpm_sdxc_regs.h` SHA-256 starts `4bd1b314a91f87e4` |
| S4m (HPMicro middleware, SoC glue, SVD) | New | BSD-3-Clause |
| S5 (Zephyr) | Read again: `sdhc_dwcmshc.h` whole; `sdhc_dwcmshc.c` reset, clock, command flags, PIO, data setup, inhibit wait, request/error path, I/O settings, tuning; `sdhc_dwcmshc_rockchip.c` macros, clock path, vendor register use; `sdhc_standard_core.h` descriptor and version definitions | Apache-2.0 |
| S6 (Sophgo TRM) | Read again: speed tables, clock-off procedure, register overview table | - |
| S7, S8 (Synopsys product page, Infineon TC4xx pages) | Fetched again; these three pages were read through the fetch tool's page summariser, not as raw text | Feature lists match the note |
| S9 (Infineon AURIX TC39B headers + iLLD driver) | New. Found by searching for other SoCs whose headers use the DWC_mshc register names | Boost Software License 1.0 header; "TC3xx User Manual V1.5.0". `IfxSdmmc_regdef.h` SHA-256 starts `54d6e9eb213976c6` |
| S10 (OpenBSD `dwmshc.c`) | New | ISC licence header; SHA-256 starts `79110c411f51b019` |
| S11 (Linux, GPL) | New, facts only (macro names and numbers; which driver sets which bit). Nothing copied | SPDX GPL-2.0 headers |

Not reachable in this pass either: sdcard.org official PDFs (terms gate), Synopsys databook (not public),
complete v4.20 specification, Infineon TC4x SDMMC training PDF (HTTP 403), Rockchip / T-Head / TI manuals
(not retried; the original reasons stand).

### V.2 What was checked and found correct

- Section 2 register groups and section 3.1 offsets 0x00-0x6E, 0xE0 (v3), 0xFC, 0xFE: against S1 Fig 1-2 and
  Table 2-1, S1b Table 2-1 and S2 p.32 (0x74, 0x78). All correct.
- Sections 4.1-4.25, every bit position, width, attribute and encoding that carries an S1 tag: against S1
  Tables 2-3 to 2-46 and Figures 2-1 to 2-40. All correct, including the easy-to-confuse ones: Block Size
  boundary field 14:12; Transfer Mode bits 0-5; Command bits and Table 2-10 (0x09 / 0x02 / 0x1A / 0x1B);
  response mapping R[39:8] / R[127:8] and the CRC ranges R[47:1] / R[119:1]; Present State bits 0-3, 8-11,
  16-24; Host Control 1 bits; Power Control codes 111/110/101; Clock Control bits and the three divider
  modes; timeout 2^(13+n); Software Reset clear lists; Normal / Error interrupt bits 0-15; Auto CMD Error
  bits 0-4 and 7; Host Control 2 (v3 bits); Capabilities and Maximum Current fields; Force Event (bits
  11:10 reserved in v3); ADMA Error states; Preset layout and selection table; Shared Bus Control fields;
  version codes 0-2.
- The v4 additions tagged S2: register 0x00 / 0x06 selection rule, Transfer Mode bits 6-8 and Auto CMD Auto
  Select, Sub Command Flag, Present State bits 7:4 and 25-31, FX Event (bit 13), bit 14 reserved, the
  v4.10 Command Inhibit (CMD) hold rule, SDMA sequence with 0x58. All correct against the S2 excerpt text.
- All `[A]` arithmetic: Transfer Mode constants (0x0010, 0x0032, 0x0022, +0x04, +0x08, +0x01), the eMMC
  command values in 4.6 (each recomputed as index << 8 | flags), descriptor attribute bytes 0x21 / 0x23 /
  0x31 / 0x03, divider packing, the timeout examples in 5.10. All correct.
- Sequences 5.2-5.10 against S1 chapter 3 (Figures 3-3 to 3-22 and their step lists) and 1.7, 1.13, 1.15:
  correct, with the two wording fixes listed below.
- Every DWC-specific statement tagged S3 in sections 2 and 4 (signal names, eMMC mode codes 0/1/3/4/7,
  eMMC voltage codes 111/110/101, High Speed Enable note, Re-Tuning Request never set, Slot Interrupt Status
  always 0, PLL Enable text, Internal Clock Stable "check twice", Data CRC Error and ADMA Error additions,
  Boot Acknowledge Error bit 12, Auto CMD Response Error bit 5, all vendor register fields): re-read in the
  S3 text. Correct.
- Every statement tagged S4 (masks, struct offsets, 32-bit views, response shift, tuning flows, speed-mode
  helper, 24 MHz TMCLK assumption): re-read. Correct, except the init order (below).
- Every statement tagged S5 and S6: re-read. Correct.
- eMMC facts marked `[M]` (response types, CMD21, tuning block sizes, RST_n timings) were compared with the
  sibling note `emmc-jedec.md`; no contradiction.

### V.3 Corrections made (old -> new)

| # | Where | Old | New | Basis |
|---|---|---|---|---|
| 1 | 4.6, 8 (hazard 10), 7.3 | "CMD0 needs Command Type 11b on DWC_mshc; use 0x00C0 for CMD0" | CMD0 is a normal command (0x0000); only CMD12-as-abort uses 11b. The S3 sentence is kept as a quoted fact but four vendor drivers and the Linux core contradict the earlier advice | S3d, S4m, S5, S9, S11 |
| 2 | 3.2, 8 (hazard 2) | BOOT_CTRL_R at +0x2E "by inference `[A]`, unresolved, verify on silicon" | `[V]`: +0x2E in four sources; S3's "0x530" comment is an error | S4, S9, S10, S3 struct |
| 3 | 3.2, 4.26 | MBIU_CTRL_R +0x10 "taken as correct `[A]`" | `[V]`: +0x10 (S9: 0x190 with base 0x180; S11: 0x510). S3's struct (+0x0E) is wrong and S3d writes through it | S3 comment, S9, S11 |
| 4 | 3.2, 4.20, 8 | EMBEDDED_CTRL_R layout "`[M]`, NOT verified" | `[V]`: fields 2:0, 5:4, 14:8, 18:16, 22:20, 30:24 with access types; location 0x280 on TC39B | S3 macros (missed by the first pass), S9 |
| 5 | 3.2 | GP_IN_R / GP_OUT_R both `[M]` | GP_OUT_R (+0x34) supported by one source; GP_IN_R (+0x30) stays `[M]` | S11 |
| 6 | 2, 3.2, 7, 8 (hazard 1) | vendor base "0x500 on three SoCs" | also 0x180 on AURIX TC39B; Sophgo block at 0x200 with its own layout; never hard-code | S9, S6, S11 |
| 7 | 3.2 | "Not verified at all: any PHY / delay-line block" | Two families listed with offsets (Rockchip DLL at 0x800; a PHY block at 0x300 used by TH1520 / K230 / SG2042 / EIC7700 code), plus SoC-glue examples | S5, S10, S11, S4m, S9 |
| 8 | 3.1 | UHS-II registers "0x80-0xBF `[M]`" | 0x80-0xCF with the individual offsets; pointers 0xE0 / 0xE2 confirmed, 0xE4 stays `[M]` | S11 |
| 9 | 5.1 | HPMicro init order "reset all -> set bus power -> data timeout -> ..." | "reset all -> data timeout -> bus power write -> ..."; three more vendor init orders added | S4, S9, S3d, S5 |
| 10 | 5.8 | "no other DAT commands while ADMA is stopped at a block gap" | no SD command at all | S1 1.13.5 |
| 11 | 5.8 | 96-bit descriptor layout rested on S3/S5 only; last 4 bytes of the 128-bit line `[M]` | 96-bit line read in the SDA v2.00 specification; 128-bit line = same 12 bytes + 4 unused, per the Linux implementation (spec figure still unread) | S1b T1-11, S11 |
| 12 | 4.1, 8 (hazard 13) | DWC Auto CMD23 note presented without comment | flagged as conflicting with S1; Auto CMD23 excluded from the tiny driver | S1 2.2.1 / 1.15 vs S3 |
| 13 | 4.14, 5.2 | "DWC: set PLL Enable and poll again" as an unconditional step | v4-mode step; skipped by two v3-mode drivers; bit name/number cross-checked | S3, S3d, S4, S5, S9, S11 |
| 14 | 4.26, 5.1, 5.12, 8 (hazard 18) | "set CARD_IS_EMMC before using eMMC speed-mode codes" as plain advice | table of when each driver sets it (two at init, two only for HS400, one never) | S3d, S4m, S5, S9, S11 |
| 15 | 4.26 | SWIN_TH_VAL "7 bits vs 4 bits" | 4 / 7 / 8 bits in three sources; S3's text itself implies 7 | S3, S4, S11 |
| 16 | 4.26 | BOOT_CTRL_R evidence S3/S4 | + S9, S10; VALIDATE_BOOT bit 7 vs S10's bit 1 recorded | S9, S10 |
| 17 | 4.26 | EMMC_CTRL_R evidence S3/S4/S5 | + S9, S10, S11; per-instance differences (no RST_N bits and no bit 10 on S9) | S9, S10, S11 |
| 18 | 4.17 | bit 14 attribute not stated | write-1-to-clear style access on S9; bits 8-13, 15 read-only | S9 |
| 19 | 5.5 | only the Fig 3-11 rule for Command Inhibit (DAT) | added the stricter CMD0/CMD12/CMD13 rule and vendor practice | S1 2.2.9 note, S2 p.58 |
| 20 | 5.6 | PIO assumed available | evidence table: PIO used by two vendor drivers, compiled out in one, absent in one | S9, S5, S4, S4m, S3d, S8 |
| 21 | 5.9, 7.3, 8 (hazard 14) | Command Inhibit (CMD) after a timeout "design choice, not verified" | supported by the v4.10+ rule and by two drivers' error paths; v3-mode silicon behaviour still UNKNOWN | S2 p.58, S3, S3d, S5 |
| 22 | 4.11, 4.14, 8 (hazard 15) | voltage code and divider described only from the register text | what four drivers really write (0x0F; 0/1; 111b; divider - 1; divider ignored) | S3d, S4, S5, S9 |
| 23 | 1 | "No fact below was taken from GPL driver source" | still true for the first pass; S11 facts from this pass are tagged | S11 |
| 24 | 8 (new hazards 16, 17, 19, 20) | - | stale Transfer Mode; PIO not exercised everywhere; status enables are 0 after reset; clear the Ready bit before moving a block | S5, S4, S3d, S1 |
| 25 | 5.1, 7.3 | "whether Reset For All clears the vendor registers: assumption that it does not" | S3 says all registers except Capabilities are reset; the model default is now "cleared" | S3 SW_RST_ALL |
| 26 | 6 | UHS-II range "0x74-0xBF" in the ignore list | "0x74, 0x80-0xCF" | S11 |

No register offset, bit position or encoding of the STANDARD register set had to be changed. All changes
concern the DWC_mshc vendor layer, driver advice, evidence tags, and one memory-based range (0x80-0xBF).

### V.4 Tag changes

- Upgraded to verified: BOOT_CTRL_R offset; MBIU_CTRL_R offset; EMBEDDED_CTRL_R layout; GP_OUT_R offset (one
  source); 96-bit ADMA2 descriptor; UHS-II offsets and pointers 0xE0 / 0xE2 (implementation headers, not the
  spec text); PLL Enable = bit 3 and Response Error = bit 11 (now four implementations each).
- Downgraded / withdrawn: the CMD0 = 0x00C0 advice; the unconditional PLL Enable step; "0x80-0xBF".
- Unchanged `[M]` / UNKNOWN: see the list in section 8.

### V.5 Still unverified after this pass

1. Reset values of every DWC vendor register and of EMMC_RST_N in particular.
2. MSHC_VER_ID_R / MSHC_VER_TYPE_R encoding and real values.
3. GP_IN_R (+0x30); default address of EMBEDDED_CTRL_R; pointer register 0xE4.
4. What CARD_IS_EMMC changes inside the core; whether Software Reset For All clears the vendor registers.
5. DWC_mshc boot-mode sequence, HS400 / enhanced-strobe procedure, DWC_mshc_lite differences.
6. Which counter a v3-mode Auto CMD23 non-DMA transfer uses on DWC_mshc; behaviour of Command Inhibit (CMD)
   after a response timeout in v3-compatible mode on silicon.
7. v4.20 specification text for: map 0x80-0xFF, section 1.17, 128-bit descriptor, 26-bit length, the spec's
   own tables for PLL Enable and Response Error.
8. Everything chip-specific: base address, IRQ, base clock, TMCLK, wiring of `card_clk_freq_sel`,
   `card_clk_en`, `sd_vdd1_*`, `sd_rst_n`, `card_detect_n`, configured capabilities, bus master type, PHY or
   delay-line block, and whether PIO has any restriction.
9. That HPMicro SDXC and Infineon AURIX SDMMC are DWC_mshc instances (identical register names only).
