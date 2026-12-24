# Cortex-M architecture facts for the kw-rtos port (M0 / M0+ / M3 / M4F / M7): exceptions, FPU, caches, barriers, MPU, SVC, exclusives

Research notes for the kw-rtos restructuring, phase "Research", topic "cortex-m-arch".
Written 2026-12-23. Everything is paraphrased in my own words; register names, addresses,
bit positions and constants are facts taken from the sources in section 1. No GPL code is
reproduced. Code blocks in this file are my own candidate sequences (assembled locally to
check them), not copies.

## 0. Tags

| Tag | Meaning |
|---|---|
| **[V]** | Read by me, this session, in the text extracted locally (macOS PDFKit) from the official PDF that the fetch tool retrieved. Section / table given. |
| **[V2]** | Retrieved this session, but only through the fetch tool's summarising model (GitHub raw files, Zephyr HTML page). Lower confidence; never the only basis for a register fact. |
| **[T]** | Tested here, this session, with `arm-none-eabi-gcc` 13.3.Rel1 (Arm GNU Toolchain) in the scratchpad: assembled / compiled / measured. Nothing in the repository was touched. Not run on hardware or an emulator. |
| **[A]** | My analysis or inference from [V] facts. Treat as a hypothesis to confirm. |
| **[M]** | From memory only, not confirmed in a source this session. |
| **UNKNOWN** | Looked for it; the sources do not say. |

Source keys (section 1): **V7M**, **V6M**, **AN298**, **AN321**, **AN179**, **M0GUG**, **M0PGUG**,
**M3GUG**, **M4GUG**, **M7GUG**, **M7TRM**, **M3TRM**, **M3TRM-E**, **DHT8**, **STAN**, **CMSIS**,
**FRTOS0**, **FRTOS7**, **ZEPH**. "V7M B1.5.6" = section B1.5.6 of that document; "T B3-4" = Table B3-4.

## 1. Sources actually fetched

| Key | Title | Number / revision | URL | How read |
|---|---|---|---|---|
| V7M | Armv7-M Architecture Reference Manual | ARM DDI 0403E.e (ID021621), 15 Feb 2021, 858 p. | https://documentation-service.arm.com/static/606dc36485368c4c2b1bf62f | PDF, text extracted. Read: A3.2, A3.4-A3.8, B1.4, B1.5.3-B1.5.8, B1.5.10, B1.5.19, B1.6, B2.2, B2.3 (default attributes), B3.1-B3.5, B4.8, parts of B5 and C1.8. Figures are graphics; bit positions come from the text/tables. |
| V6M | ARMv6-M Architecture Reference Manual | ARM DDI 0419E (ID070218), 29 Jun 2018, 374 p. | https://documentation-service.arm.com/static/5f8ff05ef86e16515cdbf826 | PDF. Read: A3.2, A3.4, A4, parts of A5/A6 (LDM, STM, PUSH, POP, MOV, SVC), B1 (all), B2.5, B3 (all), B4, C1.7, Appendix D3 (ARMv7-M differences). |
| AN298 | Cortex-M4(F) Lazy Stacking and Context Switching, Application Note 298 | ARM DAI0298A (ID032612), 16 Mar 2012, 30 p. | https://documentation-service.arm.com/static/5f0352c0cafe527e86f5bc66 | PDF, all sections 1-5. Diagrams (Figs 2-13) only as their text labels. |
| AN321 | ARM Cortex-M Programming Guide to Memory Barrier Instructions, Application Note 321 | ARM DAI 0321A (ID091712), 17 Sep 2012, 52 p. | https://documentation-service.arm.com/static/5efefb97dbdee951c1cd5aaf | PDF. Sections 1, 3, 4.7, 4.8, 4.11, 4.14, 4.16-4.20. **Covers M0, M0+, M1, M3, M4 only (T2); it predates the M7.** |
| AN179 | Cortex-M3 Embedded Software Development, Application Note 179 | ARM DAI0179B, March 2007, 24 p. | https://web.eecs.umich.edu/~prabal/teaching/eecs373-f10/readings/ARM_Cortex_AppNote179.pdf (university mirror of the Arm PDF; no official URL found) | PDF. Sections 2.3-2.7 (stack alignment, barriers, modes, SVC handler example 10). |
| M0GUG | Cortex-M0 Devices Generic User Guide | ARM DUI 0497A (ID112109), 2009, 140 p. | https://documentation-service.arm.com/static/5ea6ce5e9931941038def8c1 | PDF, searched: features, CONTROL, vector table, SCB table. |
| M0PGUG | Cortex-M0+ Devices Generic User Guide | ARM DUI 0662B (ID011713), 2012, 113 p. | https://documentation-service.arm.com/static/5f04abc8dbdee951c1cdc9f7 | PDF, searched: options, CONTROL, VTOR, MPU, barrier list. |
| M3GUG | Cortex-M3 Devices Generic User Guide | ARM DUI 0552A (ID121610), 2010, 180 p. | https://documentation-service.arm.com/static/5ea823e69931941038df1af5 | PDF, searched only (CPUID, MPU_TYPE, VTOR alignment). |
| M4GUG | Cortex-M4 Devices Generic User Guide | ARM DUI 0553A (ID121610), 2010, 276 p. | https://documentation-service.arm.com/static/5f2ac4ab60a93e65927bbdbf | PDF, searched: MPU, FPU registers, FPU enable example. |
| M7GUG | ARM Cortex-M7 Devices Generic User Guide | ARM DUI 0646B (ID082615), 2015, 315 p. | https://documentation-service.arm.com/static/61efd6602dd99944d051417b | PDF. Sections 2.2.4, 2.3.4, 4.5 (cache ID registers), 4.7.6, 4.8 (cache maintenance, all), 4.9 (CACR). Issue C exists but was not fetched. |
| M7TRM | ARM Cortex-M7 Processor Technical Reference Manual, r1p1 | ARM DDI 0489D (ID082615), 151 p. | https://documentation-service.arm.com/static/5e906da3c8052b1608760e3d | PDF. Sections 1.2, T1-1, 1.7, 2.5, 3.3 (CCSIDR), 5.1-5.3, 5.5.2, 5.8, 6.1, 11.2-11.3. |
| M3TRM | Cortex-M3 Technical Reference Manual, r2p0 | ARM DDI 0337H (ID032710), 133 p. | https://documentation-service.arm.com/static/5e8e107f88295d1e18d34714 | PDF, searched: features, write buffer, exclusive monitor, DWT, CPUID. |
| M3TRM-E | Cortex-M3 Technical Reference Manual, r1p1 | ARM DDI 0337E, 2006, 384 p. | https://documentation-service.arm.com/static/6036810d5319e554d4ba108e | PDF, searched: bus interface chapter 14 and signal appendix A (exclusive-access sideband signals). Old revision; used only for the signal names. |
| (M3 r2p1) | ARM Cortex-M3 Processor TRM r2p1 | ARM 100165_0201_02_en | https://documentation-service.arm.com/static/5f2286f2f3ce30357bc28b2a | PDF fetched, identity checked, no extra facts taken. |
| DHT8 | ARM Synchronization Primitives Development Article | DHT0008A (ID081709), 2009, 28 p. | https://documentation-service.arm.com/static/5e9415a4c8052b1608762858 | PDF, section 1.2 (LDREX/STREX, monitors, barriers, multi-core). Written for A/R profile; general monitor concepts only. |
| STAN | ST AN4839 "Level 1 cache on STM32F7 Series and STM32H7 Series" | Rev 2, 06 Mar 2018, 13 p. | https://www.st.com/resource/en/application_note/an4839-level-1-cache-on-stm32f7-series-and-stm32h7-series-stmicroelectronics.pdf | PDF, sections 3.2 and 4. Vendor note, used for the DMA rules only. |
| CMSIS | CMSIS_5 `CMSIS/Core/Include/cachel1_armv7.h` V1.0.3 (Apache-2.0) | develop branch | https://raw.githubusercontent.com/ARM-software/CMSIS_5/develop/CMSIS/Core/Include/cachel1_armv7.h | [V2] cache enable/disable/by-address sequences, cross-check of M7GUG. |
| FRTOS0 | FreeRTOS-Kernel V10.4.6 `portable/GCC/ARM_CM0/port.c` (MIT) | V10.4.6 | https://raw.githubusercontent.com/FreeRTOS/FreeRTOS-Kernel/V10.4.6/portable/GCC/ARM_CM0/port.c | [V2] cross-check of the ARMv6-M PendSV technique. |
| FRTOS7 | FreeRTOS-Kernel V10.4.6 `portable/GCC/ARM_CM7/r0p1/portmacro.h` (MIT) | V10.4.6 | https://raw.githubusercontent.com/FreeRTOS/FreeRTOS-Kernel/V10.4.6/portable/GCC/ARM_CM7/r0p1/portmacro.h | [V2] BASEPRI raise wrapped in CPSID/CPSIE on M7 r0p1. |
| ZEPH | Zephyr "Arm Cortex-M Developer Guide" | latest (Dec 2026) | https://docs.zephyrproject.org/latest/hardware/arch/arm_cortex_m.html | [V2] how an RTOS uses PendSV / MPU regions / SVC. |

Local tests [T]: files under the session scratchpad `cm-arch/asm/` (candidate handlers,
"which instructions does the assembler reject for cortex-m0", atomics code generation,
libgcc helper sizes, import veneers).

Not found / not reachable:

- **Arm Cortex-M7 Software Developers Errata Notice** (for erratum 837070, BASEPRI): the
  documentation-service URL returned by search gave HTTP 404. The erratum is known here only
  from search-result summaries and FRTOS7 [V2]. See 2.6.3.
- Cortex-M0 TRM (DDI 0432), Cortex-M0+ TRM (DDI 0484), Cortex-M4 TRM (DDI 0439): not fetched
  (the generic user guides were enough).
- Cortex-M3/M4 integration manuals (licensee documents): the polarity and exact behaviour of
  the exclusive-access sideband signals EXREQ/EXRESP on M3/M4 stay UNKNOWN.
- developer.arm.com HTML pages are script-rendered; not used.

---

## 2. Findings

### 2.1 The five cores at a glance

| Item | Cortex-M0 | Cortex-M0+ | Cortex-M3 | Cortex-M4(F) | Cortex-M7 | Source |
|---|---|---|---|---|---|---|
| Architecture | ARMv6-M | ARMv6-M | ARMv7-M | ARMv7E-M | ARMv7E-M | AN321 s3.5 [V]; AN298 s1 [V]; M7TRM s1.4 [V] |
| Pipeline | 3 stages | 2 stages | 3 stages | 3 stages | in-order superscalar, dynamic branch prediction | AN321 s3.5 [V]; M7TRM s1.1.1 [V] |
| CPUID reset (0xE000ED00) | 0x410CC200 | 0x410CC601 | 0x412FC230 (r2p0) | 0x410FC240 | 0x411FC271 (r1p1); r0p1 0x410FC271, r0p2 0x410FC272, r1p0 0x411FC270 | M0GUG T4-10, M0PGUG T4-9, M3TRM T4-1, M4GUG T4-12, M7TRM T3-1 + s1.7 [V] |
| Priority bits | 2 (4 levels) | 2 | 3 to 8 (SoC choice) | 3 to 8 | 3 to 8 | V6M B1.5.4 [V]; V7M B1.5.4 T B1-6 [V]; M3TRM s2.1 [V] |
| Mask registers | PRIMASK | PRIMASK | PRIMASK, FAULTMASK, BASEPRI | same | same | V6M D3.4 T D3-2 [V]; V7M B1.4.3 [V] |
| Unprivileged Thread mode | no (CONTROL has only bit 1) | optional | yes | yes | yes | M0GUG T2-8 [V]; M0PGUG s1.1.3 + CONTROL footnote [V]; V7M B1.4.4 [V] |
| MPU | none | optional, 8 regions (PMSAv6) | optional, 8 regions | optional, 8 regions | optional, 8 or 16 regions | M0GUG has no MPU chapter [V]; M0PGUG s4.5 [V]; M3TRM s2.1 [V]; M4GUG s4.5 [V]; M7TRM s6.1 [V] |
| SysTick | optional | optional | always | always | always | V6M B3.3 [V]; V6M D3.4 [V] |
| VTOR | **absent**, table fixed at 0x00000000 | optional | always | always | always | M0GUG s2.3.4 + T4-10 (no 0xE000ED08 entry) [V]; AN321 s4.11 note [V]; M0PGUG s4.3.4 [V]; V7M B3.2.5 [V] |
| FPU | none | none | none | optional, FPv4-SP (single) | optional: single only, or single + double | M4GUG s4.6 [V]; M7TRM T1-1 [V] |
| Caches | none | none | none | none | optional I and D, each 4/8/16/32/64 KB | AN321 s3.6 [V]; M7TRM T1-1 [V] |
| LDREX/STREX/CLREX | no | no | yes | yes | yes | V6M A3.4, D3.3, D3.5.3 [V]; V7M A3.4 [V] |
| Exclusive monitor inside the core | - | - | local only | local only [M] | local only, holds no address (ERG = whole address space) | M3TRM s3.6 [V]; M7TRM s2.5 [V] |
| Write / store buffer | none (r0p0) | none (r0p0) | one entry | yes | 4-entry store buffer, merges | AN321 s3.6 note [V]; M3TRM s3.5 [V]; M4GUG ACTLR.DISDEFWBUF [V]; M7TRM s5.8.2 [V] |
| Hardware divide | no | no | yes | yes | yes | AN321 s1.1 [V]; [T] |
| Unaligned LDR/STR | always faults | always faults | allowed (trap with CCR.UNALIGN_TRP) | same | same | V6M A3.2 [V]; V7M A3.2 [V] |
| DWT cycle counter | none | none | if DWT fitted | if DWT fitted [M] | if DWT fitted | V6M D3.7 [V]; M3TRM s8.2 [V]; M7TRM s11.2 [V] |

Consequences in one line each [A]:

- User-mode isolation is **impossible on Cortex-M0** (no unprivileged mode, no MPU) and
  possible on M0+ only if the SoC was built with both optional features.
- On M0 the vector table cannot be moved; RAM-loaded firmware needs ROM vectors that forward.
- M0/M0+ have no atomic instruction at all; interrupt masking gives atomicity on one core only.

### 2.2 ARMv6-M versus ARMv7-M: what changes for an RTOS port

The definitive list is V6M Appendix D3 ("ARMv7-M Differences") [V]. ARMv6-M code runs
unmodified on ARMv7-M, not the other way round (V6M D3.1, D3.2) [V].

#### 2.2.1 Instruction set

ARMv6-M = the ARMv6 16-bit Thumb set plus exactly these 32-bit instructions: BL, MRS, MSR,
DMB, DSB, ISB (V6M D3.3, A4.8) [V]. "Thumb instructions present in other architecture
variants are UNDEFINED in ARMv6-M" unless stated (V6M A5.1.1) [V].

| Restriction on ARMv6-M | Detail | Source |
|---|---|---|
| No IT, no CBZ/CBNZ, no 32-bit conditional branch | Conditional execution only by the 16-bit conditional branch, range -256..+254 bytes. `B` +/-2 KB, `BL` +/-16 MB. | V6M A4.1.2, T A4-1 [V]; [T] `ite`, `cbz`, `b.w` rejected |
| No LDREX/STREX/CLREX, no SWP | "Software must take account of this in multiprocessing environments using shared memory." | V6M D3.3 note, B3.1 note [V]; [T] |
| No hardware divide; one multiply | Only MULS 32x32->32. No UMULL/SMULL, no CLZ, RBIT, bit-field, TBB/TBH, MOVW/MOVT. | V6M A4.4.3 [V]; [T] `udiv`, `sdiv`, `umull`, `clz`, `rbit`, `bfi`, `tbb`, `movw` rejected |
| PUSH: R0-R7 and LR only. POP: R0-R7 and PC only | 8-bit register list + one extra bit (M = LR, P = PC). `pop {..., lr}` and `push {r8}` do not exist. | V6M A6.7.49, A6.7.50 [V]; [T] |
| LDM/STM: R0-R7 only, increment-after only, base R0-R7 | `stmdb`, `ldmia r0!, {r4-r11}` do not exist. STM always writes back. | V6M A6.7.25, A6.7.58, T A4-7 [V]; [T] |
| High registers R8-R12 | Reachable only by MOV, ADD, CMP (register), BX/BLX, MRS/MSR. No direct load/store of a high register. | V6M A4.1, A6.7.40 [V] |
| Load/store addressing | Base R0-R7, SP or PC; offset = small unsigned immediate or a register. No pre/post-index, no negative immediates. | V6M A4.6.2 [V]; [T] `ldr r0,[r1,#4]!` rejected |
| Immediates | MOVS imm8 only; ADD/SUB small immediates; RSB only with #0; TST/AND/ORR etc. register-only (so `tst lr, #4` is impossible). 32-bit constants come from literal pools. | V6M T A4-2 [V]; [T] |
| MRS/MSR | 32-bit encodings; register operand may be any of R0-R12, LR (not SP/PC). Only SYSm 0-3, 5-9 (xPSR views, MSP, PSP), 16 (PRIMASK), 20 (CONTROL) are defined; anything else is UNPREDICTABLE. MSR (immediate) is UNDEFINED. | V6M B4.1.1 T B4-1, B4.2.2, B4.2.3 [V] |
| No unprivileged-access instructions (LDRT/STRT...) | ARMv7-M has them; a kernel on v6-M cannot "access as the user". | V7M B3.5.6 [V]; [T] `ldrt` rejected for cortex-m0 |
| Unaligned access | Any unaligned LDR/STR/LDRH/STRH/LDM/STM/PUSH/POP takes a HardFault. No control bit (CCR.UNALIGN_TRP reads as 1). | V6M A3.2, B3.2.8 [V] |
| Multi-word instructions restart | LDM/STM/PUSH/POP interrupted by an exception are abandoned and re-executed from the start (no ICI bits). Therefore they must not be used on Device or Strongly-ordered memory. | V6M B1.5.10, D3.5 [V] |

**Assembler trap [T]:** GNU as (binutils of Arm GNU Toolchain 13.3.Rel1) assembles
`msr basepri, r0`, `mrs r0, basepri`, `msr faultmask, r0`, `msr basepri_max, r0` and `cpsid f`
for `-mcpu=cortex-m0` **without any error or warning**. On ARMv6-M those SYSm values are
UNPREDICTABLE (V6M B4.2.3) [V]. The build will not catch a BASEPRI use that leaks into an M0
image; it must be excluded by configuration.

Code-size consequences measured here [T] (`-Os`, linked against libgcc, `--gc-sections`):

| Operation | Cortex-M0 | Cortex-M3 / M4 / M7 |
|---|---|---|
| `uint32 / uint32` | 288 bytes total (library helper, once) | 6 bytes (inline UDIV) |
| `uint32 % uint32` | 292 | 10 |
| `uint64 * uint64` | 100 | 14 |
| `uint64 << n` | 32 | 28 |
| `uint64 / uint64` | 576 | 760-768 (library on every core) |
| `__atomic_fetch_add` / `compare_exchange` / `exchange` (32-bit, SEQ_CST) | **call to `__atomic_fetch_add_4` / `__atomic_compare_exchange_4` / `__atomic_exchange_4`** (not provided by a bare-metal toolchain: the firmware must define them or the link fails) | inline LDREX/STREX loop with a `dmb` before and after |
| `__atomic_load_n` / `__atomic_store_n` (SEQ_CST) | inline load/store with two `dmb` (8 bytes of barriers) | same |

DMB, DSB, ISB, MRS and MSR are 4-byte instructions on every core; CPSID/CPSIE, SVC, WFI are
2 bytes [T].

#### 2.2.2 Registers and privilege

| Item | ARMv6-M | ARMv7-M | Source |
|---|---|---|---|
| CONTROL | bit 0 nPRIV (RAZ/WI without the Unprivileged/Privileged Extension), bit 1 SPSEL | + bit 2 FPCA when the FP extension exists | V6M B1.4.4 [V]; V7M B1.4.4 [V] |
| CONTROL write | MSR, privileged only; **must be followed by ISB**. SPSEL writes are ignored in Handler mode. | same | V6M B1.4.4 [V]; V7M B1.4.4 [V] |
| PRIMASK | 1 bit; raises execution priority to 0. CPSID i / CPSIE i. Unprivileged writes ignored. | same | V6M B1.4.3 [V]; V7M B1.4.3 [V] |
| BASEPRI | absent | 8-bit field (implemented bits = priority bits); 0 = no masking; `BASEPRI_MAX` (SYSm 18) writes only if it raises the masking level | V7M B1.4.3, T B5-1 [V] |
| FAULTMASK | absent | raises priority to -1; cleared by any exception return except NMI | V7M B1.4.3 [V] |
| Stack pointers | MSP (Handler mode always, reset) and PSP; bits [1:0] always 0 | same | V6M B1.4.1 [V] |
| Reset state | Thread mode, privileged, MSP, PRIMASK 0, CONTROL 0 | same | V6M B1.5.5 [V] |

MSR SYSm encodings (both architectures): APSR 0, IAPSR 1, EAPSR 2, XPSR 3, IPSR 5, EPSR 6,
IEPSR 7, MSP 8, PSP 9, PRIMASK 16, CONTROL 20; ARMv7-M only: BASEPRI 17, BASEPRI_MAX 18,
FAULTMASK 19 (V6M T B4-1; V7M T B5-1) [V].

#### 2.2.3 Exception model differences

| Item | ARMv6-M | ARMv7-M | Source |
|---|---|---|---|
| Exceptions | Reset 1, NMI 2, HardFault 3, SVCall 11, PendSV 14, SysTick 15 (optional), IRQ0.. = 16.. ; 4-10, 12-13 reserved | + MemManage 4, BusFault 5, UsageFault 6, DebugMonitor 12 | V6M T B1-3 [V]; V7M B1.5.6 [V] |
| Faults | **Everything is HardFault** (bus error, undefined instruction, unaligned access, MPU violation, unprivileged PPB access, SVC that cannot preempt). | separate handlers, enabled by SHCSR bits 16-18, else escalate | V6M T B1-6 [V]; V7M B3.2.13 [V] |
| Fault information | **None**: CFSR, HFSR, MMFAR, BFAR, AFSR addresses are reserved. The handler only has EXC_RETURN (thread or handler) and the stacked frame. A HardFault handler may still return. | CFSR 0xE000ED28, HFSR 0xE000ED2C, MMFAR 0xE000ED34, BFAR 0xE000ED38 | V6M D3.6.1, B1.5.14, B1.5.15 [V]; V7M T B3-4 [V] |
| Priority bits | 2 bits, in bits [7:6] of each 8-bit field; no priority grouping | 3-8 bits, left-aligned; AIRCR.PRIGROUP | V6M B1.5.4, B3.4.7 [V]; V7M B1.5.4 [V] |
| Changing a priority | UNPREDICTABLE while the exception is active or enabled. For the permanently enabled SVCall and PendSV the rule is only "not active": set them in Thread mode before they can fire. SysTick and IRQs must be disabled while their priority is written. | allowed dynamically | V6M B1.5.4, B2.5 [V]; V6M T D3-2 [V] |
| External interrupts | up to 32; no ICTR, no IABR, no STIR | up to 496 | V6M D3.6.4, T D3-2 [V] |
| Stack alignment | always 8-byte (CCR.STKALIGN reads as 1) | CCR.STKALIGN (RW or RO, IMPLEMENTATION DEFINED reset; M3 r2 resets to 1; set it to 1) | V6M B1.5.7, B3.2.8 [V]; V7M B1.5.7 [V]; M3TRM s1.6.3 [V] |
| Exception return checks | none; a bad EXC_RETURN is UNPREDICTABLE | integrity checks raise UsageFault INVPC | V6M B1.5.8 [V]; V7M B1.5.8 [V] |
| EXC_RETURN values | 0xFFFFFFF1, 0xFFFFFFF9, 0xFFFFFFFD only | + 0xFFFFFFE1/E9/ED with FPU | V6M T B1-5 [V]; V7M T B1-8, B1-9 [V] |
| PPB register access | **aligned 32-bit word access only** (byte/halfword UNPREDICTABLE); unprivileged access -> HardFault | word access unless the register description says otherwise: SHPRn, NVIC_IPRn, CFSR are byte accessible; unprivileged access -> BusFault (except STIR when CCR.USERSETMPEND = 1) | V6M B3.1.1 [V]; V7M B3.1.1, B3.2.10 [V] |
| Debug registers from software | only required to be reachable through the debug port; do not touch DEMCR/DWT from firmware | readable/writable by privileged software | V6M D3.7 [V] |

Registers that exist in ARMv7-M and are **reserved in ARMv6-M** (V6M D3.6.1 [V]): SHPR1
0xE000ED18, CFSR 0xE000ED28, HFSR 0xE000ED2C, MMFAR 0xE000ED34, BFAR 0xE000ED38, AFSR
0xE000ED3C, CPUID attribute block 0xE000ED40-0xE000ED7F, CPACR 0xE000ED88, STIR 0xE000EF00.
(The appendix also lists "the System Control Register at address 0xE000ED10", which
contradicts V6M B3.2.7 where SCR at 0xE000ED10 is defined for power management; treat SCR as
present only when the SoC implements sleep support. [A])

#### 2.2.4 PendSV context switch on ARMv6-M (the exact sequence)

Problem: the hardware stacks r0-r3, r12, lr, pc, xPSR; software must save r4-r11, but
STM/PUSH can only name r0-r7. Technique (FRTOS0 uses the same one [V2]): reserve 32 bytes
below the hardware frame, store r4-r7 with STMIA, copy r8-r11 into r4-r7 with MOV, store
again; restore in the opposite order.

Candidate for kw-rtos [T: assembles with `-mcpu=cortex-m0`, 48 bytes; not executed]. It
produces **the same frame layout as the existing ARMv7-M port** (`stmdb r0!, {r4-r11}`: r4 at
the lowest address ... r11, then the hardware frame), so `kw_port_stack_init()` can stay
common:

```asm
PendSV_Handler:              @ Thread frame on PSP, low to high:
    mrs   r0, psp            @   r4 r5 r6 r7 r8 r9 r10 r11 | r0 r1 r2 r3 r12 lr pc xpsr
    subs  r0, #32            @ room for r4-r11 below the hardware frame
    stmia r0!, {r4-r7}       @ r4-r7  -> [sp+0..12]
    mov   r4, r8
    mov   r5, r9
    mov   r6, r10
    mov   r7, r11
    stmia r0!, {r4-r7}       @ r8-r11 -> [sp+16..28]
    subs  r0, #32            @ r0 = saved sp (context complete: argument of the scheduler)
    push  {r3, lr}           @ keep EXC_RETURN; MSP stays 8-byte aligned for the C call
    bl    kw_sched_swap      @ returns the next thread's saved sp in r0
    adds  r0, #16
    ldmia r0!, {r4-r7}       @ saved r8-r11; r0 now = address of the hardware frame
    mov   r8, r4
    mov   r9, r5
    mov   r10, r6
    mov   r11, r7
    msr   psp, r0
    subs  r0, #32
    ldmia r0!, {r4-r7}       @ saved r4-r7
    pop   {r3, pc}           @ loading EXC_RETURN into PC in Handler mode = exception return
```

Facts this relies on:

- A POP that loads 0xFXXXXXXX into PC in Handler mode is an exception return, same as
  `bx lr` (V6M B1.5.8; V7M B1.5.8) [V]. `pop {r3, lr}` does not exist on v6-M [T].
- On handler entry r0-r3, r12 and the flags are UNKNOWN/free; r4-r11 belong to the thread
  (V6M B1.5.6 ExceptionTaken) [V].
- PSP is not the active stack in Handler mode, so writing below it through r0 is safe from
  nested handlers (they use MSP) (V6M B1.3.1) [V].
- Arm recommends saving/restoring EXC_RETURN per thread for future compatibility even on
  v6-M (V6M B1.5.8 "Compatibility") [V]. With no FPU the value is constant (0xFFFFFFFD), so
  keeping it on MSP across the call, as above and as the current M3 port does, is safe [A].

Sizes of the three context-switch variants assembled here [T]: ARMv6-M 48 bytes, ARMv7-M
without FP 28 bytes (the existing code), ARMv7-M with FP 42 bytes (2.4.4).

Fault / SVC entry stubs must also be rewritten for v6-M, because the existing
`tst lr, #4 / ite eq / mrseq / mrsne` uses three v7-M-only features [T]:

```asm
    mov   r1, lr             @ EXC_RETURN
    movs  r0, #4
    tst   r0, r1             @ bit 2: 0 = frame on MSP, 1 = frame on PSP
    bne   1f
    mrs   r0, msp
    b     2f
1:  mrs   r0, psp
2:  ldr   r2, =kw_port_fault @ `b` to a far C function is out of the +/-2 KB range of Thumb-1 B
    bx    r2
```

### 2.3 Exception entry and exit (both architectures)

#### 2.3.1 Stack frames

Full-descending stack. The frame is pushed on the stack that was active: PSP if in Thread
mode with CONTROL.SPSEL = 1, otherwise MSP (V6M B1.5.6; V7M B1.5.6) [V].

| Offset from new SP | Basic frame (8 words, 0x20) | Extended frame (26 words, 0x68) |
|---|---|---|
| 0x00 | R0 | R0 |
| 0x04 | R1 | R1 |
| 0x08 | R2 | R2 |
| 0x0C | R3 | R3 |
| 0x10 | R12 | R12 |
| 0x14 | LR (R14) | LR |
| 0x18 | ReturnAddress | ReturnAddress |
| 0x1C | xPSR (bit 9 = "4-byte aligner was inserted") | xPSR |
| 0x20-0x5C | - | S0 ... S15 |
| 0x60 | - | FPSCR |
| 0x64 | - | reserved word |
| old SP | new SP + 0x20, or + 0x24 if xPSR[9] = 1 | new SP + 0x68, or + 0x6C if xPSR[9] = 1 |

Source: V7M B1.5.6 PushStack, B1.5.7 Fig. B1-3 and B1-4 [V]; V6M B1.5.6, B1.5.7 [V].

- **8-byte alignment**: on entry, if alignment is enforced the SP is rounded down to a
  multiple of 8 before the frame is pushed and xPSR bit 9 in the *stacked* value records
  that 4 bytes were skipped; exception return adds them back. Always on in ARMv6-M; in
  ARMv7-M when CCR.STKALIGN (bit 9 of 0xE000ED14) = 1; always forced when an extended frame
  is used (V6M B1.5.7; V7M B1.5.7) [V].
- "Any exception-handling code that must retrieve arguments from the stack ... must use the
  stacked value of xPSR[9]" (and EXC_RETURN[4]) to find the caller's stack top: offsets 0x20,
  0x24, 0x68 or 0x6C (V7M B1.5.7 "Retrieving arguments from the stack") [V]. This matters for
  system calls with more than four arguments and for the `sp` shown in fault reports.
- A manufactured frame (new thread) needs: xPSR with T (bit 24) = 1, otherwise the first
  instruction faults (INVSTATE UsageFault on v7-M, HardFault on v6-M); stacked PC with bit 0
  clear (V6M PopStack: "if pc<0> == '1' then UNPREDICTABLE"; V7M: UNPREDICTABLE if not
  halfword aligned) (V6M B1.4.2, B1.5.8; V7M B1.4.2, B1.5.8) [V]. The existing
  `kw_port_stack_init()` does both.
- ReturnAddress: next instruction for NMI, SVCall, PendSV, SysTick, IRQs; the faulting
  instruction for synchronous faults (MemManage, UsageFault, synchronous Bus/HardFault)
  (V6M B1.5.6; V7M B1.5.6 ReturnAddress()) [V].

What exception entry does besides stacking (V7M B1.5.6 ExceptionTaken; V6M same minus FP)
[V]: R0-R3, R12, APSR become UNKNOWN; Handler mode; IPSR = exception number;
CONTROL.SPSEL = 0 (MSP); CONTROL.FPCA = 0; **CONTROL.nPRIV, PRIMASK, FAULTMASK, BASEPRI are
unchanged**; the local exclusive monitor is cleared (v7-M); the event register is set; the
entry behaves as an ISB.

#### 2.3.2 EXC_RETURN

Value placed in LR on entry; written to PC (BX, POP; on v7-M also LDR/LDM to PC) in Handler
mode to return (V6M B1.5.8; V7M B1.5.8) [V]. Built by the hardware as
`Ones(27) : NOT(FPCA) : mode : SPSEL : '01'` (V7M B1.5.6 PushStack) [V]:

| Bit | Meaning | Source |
|---|---|---|
| [31:28] | 0xF, marks the value as EXC_RETURN | V7M B1.5.8 [V] |
| [27:5] | reserved, must be ones | V7M B1.5.8 [V] |
| 4 | FP extension only: 1 = basic frame, 0 = extended frame (stack space for FP state allocated). Equals NOT(CONTROL.FPCA) at entry; on return CONTROL.FPCA := NOT(bit 4). Without FPU: must be 1. | V7M B1.5.8 [V] |
| 3 | 1 = return to Thread mode, 0 = return to Handler mode | V7M B1.5.6, T B1-8 [V] |
| 2 | 1 = frame is on / return uses the Process stack, 0 = Main stack (copied to CONTROL.SPSEL on return) | V7M B1.5.6, B1.5.8 [V] |
| 1 | 0 | [V] from the values |
| 0 | 1 | [V] from the values |

| EXC_RETURN | Return to | Stack | Frame |
|---|---|---|---|
| 0xFFFFFFF1 | Handler | Main | basic |
| 0xFFFFFFF9 | Thread | Main | basic |
| 0xFFFFFFFD | Thread | Process | basic |
| 0xFFFFFFE1 | Handler | Main | extended |
| 0xFFFFFFE9 | Thread | Main | extended |
| 0xFFFFFFED | Thread | Process | extended |

(V6M T B1-5; V7M T B1-8, B1-9) [V]. Any other value: UNPREDICTABLE (v6-M), INVPC UsageFault
(v7-M). The same value loaded into PC in Thread mode is just an address in an XN region and
faults (V6M B1.5.8; V7M B1.5.8) [V].

"When switching between different processes, software must save all context for the old
process, including its associated EXC_RETURN value" (V7M B1.5.7 "Saving context on process
switch") [V]. With an FPU this is mandatory, because bit 4 differs between threads.

#### 2.3.3 Other rules a kernel depends on

- **Tail-chaining and late arrival** are permitted optimisations: the handler that actually
  runs after an entry sequence may be a different, higher-priority one, and PendSV is entered
  by tail-chain without unstacking in between (V6M B1.5.11, B1.5.12; V7M B1.5.11-12) [V].
  Because of late arrival, a handler must take the arguments of the interrupted code from the
  stacked frame, never from live r0-r3 (AN179 s2.7) [V].
- **SVC escalation**: an SVC executed when SVCall cannot preempt (PRIMASK set, inside a
  handler of equal or higher priority, BASEPRI masking it) is escalated to HardFault; at
  priority -1 or -2 it is treated as UNDEFINED / lockup (V6M B1.5.4 "Priority escalation",
  T B1-7; V7M B1.5.4) [V]. Kernel code must never issue SVC with interrupts masked.
- **Lockup**: a fault inside HardFault/NMI locks the core up at 0xFFFFFFFE until reset, NMI
  or debug halt (V6M B1.5.15) [V].
- **Vector table**: word 0 = initial MSP, word n = handler n with bit 0 set (bit 0 clear ->
  fault on the first instruction). v7-M: table address = VTOR[31:7]; must be aligned to a
  power of two >= 4 x number of exceptions, minimum 128 bytes. M0+: bit 7 is RAZ/WI, so 256
  bytes. v6-M: VTOR is RAZ/WI when not implemented; software can write all ones to TBLOFF and
  read back to learn which bits exist (V6M B1.5.3, B3.2.5; V7M B1.5.3, B3.2.5; M0PGUG s4.3.4)
  [V]. Vector fetches always use the default memory map, not the MPU (V7M B3.5.1) [V].
- **WFI** wakes on an interrupt that would preempt *if PRIMASK were 0*: PRIMASK is ignored
  for wake-up, but the rest of the execution priority (BASEPRI, FAULTMASK, active handlers)
  is not. After wake-up with PRIMASK = 1 the handler does not run until PRIMASK is cleared
  (V6M B1.5.19; V7M B1.5.19) [V]. WFI may be a NOP and may wake spuriously: always loop.
  The user guides say the same: set PRIMASK = 1 and FAULTMASK = 0; an enabled interrupt with
  "a higher priority than current exception priority" wakes the core without running its
  handler (M3GUG s2.5.3; M7GUG s2.5.3) [V]. That an interrupt masked by BASEPRI does **not**
  wake the core is my reading of these rules [A]; BASEPRI is not named in them.
- **WFE** additionally wakes on an external event, on SEV from another processor and, with
  SCR.SEVONPEND = 1, on any newly pending interrupt "even if the interrupt is disabled or
  has insufficient priority to cause exception entry" (M3GUG s2.5.3; M7GUG s2.5.3) [V].
- Deep sleep with a Wakeup Interrupt Controller can stop SysTick (M7GUG s2.5.3) [V].
- **WFE/SEV**: SEV signals an event to all processors of a multiprocessor system; the
  mechanism is IMPLEMENTATION DEFINED (SoC wiring) (V6M B1.5.18) [V].
- The exception number of the running handler is IPSR (v6-M: bits [5:0]; v7-M: [8:0]); 0 in
  Thread mode (V6M B1.4.2; V7M B1.4.2) [V].

### 2.4 FPU context (Cortex-M4F, Cortex-M7)

#### 2.4.1 Registers

| Register | Address | Bits | Reset | Source |
|---|---|---|---|---|
| CPACR | 0xE000ED88 | CP10 = [21:20], CP11 = [23:22]; 0b00 access denied (NOCP UsageFault), 0b01 privileged only, 0b10 reserved, 0b11 full access. CP10 and CP11 must be programmed identically. | UNKNOWN per V7M; 0x00000000 on M4 | V7M B3.2.20, B1.6.3 CheckVFPEnabled [V]; M4GUG s4.6 [V]; AN298 s5.3 note [V] |
| FPCCR | 0xE000EF34 | ASPEN 31, LSPEN 30, MONRDY 8, BFRDY 6, MMRDY 5, HFRDY 4, THREAD 3, USER 1, LSPACT 0 | ASPEN = 1, LSPEN = 1, LSPACT = 0 (0xC0000000 on M4) | V7M B3.2.21 [V]; M4GUG s4.6 [V] |
| FPCAR | 0xE000EF38 | ADDRESS [31:3] = location of the reserved S0 slot in the frame | UNKNOWN | V7M B3.2.22 [V] |
| FPDSCR | 0xE000EF3C | AHP 26, DN 25, FZ 24, RMode [23:22]: defaults copied to FPSCR when a new FP context is created | 0 | V7M B3.2.23, B1.6.3 [V] |
| FPSCR | not memory mapped (VMRS/VMSR) | status and control | - | V7M B1.6.2 [V] |
| CONTROL.FPCA | CONTROL bit 2 | "FP context active in the current context" | 0 | V7M B1.4.4 [V] |

Enable sequence (M4GUG s4.6.6 Example 4-1; M7GUG s4.7.6) [V]: read CPACR, OR in
`0xF << 20`, write back, **DSB, ISB**. The FPU is disabled from reset. FPCCR.ASPEN/LSPEN must
not be changed while CPACR enables CP10/CP11 or while CONTROL.FPCA = 1 (V7M B3.2.21) [V].
An FP instruction with the FPU disabled raises UsageFault with UFSR.NOCP (CFSR bit 19)
(V7M B1.6.3, B3.2.15) [V].

#### 2.4.2 What the hardware does

- With ASPEN = 1, the first FP instruction in a context sets CONTROL.FPCA = 1 and loads the
  FPSCR defaults from FPDSCR (V7M B1.6.3 ExecuteFPCheck) [V].
- Exception entry with FPCA = 1: an extended frame (104 bytes) is allocated, 8-byte aligned.
  - LSPEN = 0: S0-S15 and FPSCR are written immediately.
  - LSPEN = 1 (lazy, default): only the space is reserved; FPCAR := address of the S0 slot,
    FPCCR.LSPACT := 1, FPCCR.USER/THREAD/xxRDY record the context for a later save.
  - In both cases EXC_RETURN bit 4 = 0 and FPCA := 0 in the handler.
  (V7M B1.5.6 PushStack/UpdateFPCCR, B1.5.7) [V]
- While LSPACT = 1, the first FP instruction executed (by anyone: an ISR or the context
  switch code) first stores S0-S15 and FPSCR at FPCAR, clears LSPACT, then runs. The stores
  use the privilege recorded in FPCCR.USER and can raise MemManage/BusFault (MMFSR.MLSPERR =
  CFSR bit 5, BFSR.LSPERR = CFSR bit 13) (V7M B1.5.7, B1.6.3 PreserveFPState) [V].
- Exception return with EXC_RETURN bit 4 = 0: if LSPACT = 1 the registers were never
  displaced, so LSPACT is just cleared and nothing is read back; otherwise S0-S15 and FPSCR
  are reloaded from the frame. FPCA := NOT(bit 4) (V7M B1.5.8 PopStack) [V].
- S16-S31 are never stacked by hardware; they are callee-saved by the AAPCS (AN298 s1, s3
  note) [V].
- Recommended FPCCR settings (AN298 s2 T2) [V]: ASPEN=1/LSPEN=1 default (lazy);
  ASPEN=1/LSPEN=0 always stack; ASPEN=0/LSPEN=0 no automatic preservation (only valid when at
  most one context/handler level uses FP); LSPEN=1/ASPEN=0 is invalid.

#### 2.4.3 What a context switch must do (AN298 s1, s4) [V]

1. Decide from **bit 4 of the EXC_RETURN of the outgoing thread** whether it has an FP context.
2. If bit 4 = 0: save S16-S31 (e.g. `vstmdb`). Executing that first FP instruction also
   triggers the pending lazy save of S0-S15/FPSCR into the thread's own frame.
3. Save EXC_RETURN with the thread. Restore the next thread's EXC_RETURN; if its bit 4 = 0
   reload S16-S31; return with that EXC_RETURN so the hardware restores S0-S15/FPSCR.
4. A new thread starts with EXC_RETURN bit 4 = 1 (basic frame) (AN298 s4.4) [V].
5. CONTROL.FPCA stays 1 for a thread once it used FP; the scheduler must not edit a saved
   EXC_RETURN bit 4 (it encodes the frame size) (AN298 s4.4 note) [V].

Why step 2 is not optional [A from V7M PopStack]: if the outgoing thread's lazy state were
left pending (LSPACT = 1) and the incoming thread also had an extended frame, the hardware
would see LSPACT = 1 at return, skip the reload and the incoming thread would run with the
other thread's S0-S15.

Candidate sequence [T: assembles for `-mcpu=cortex-m4 -mfpu=fpv4-sp-d16` and
`-mcpu=cortex-m7 -mfpu=fpv5-d16`, 42 bytes; not executed]:

```asm
PendSV_Handler:                 @ software frame on PSP, low to high:
    mrs      r0, psp            @   r4..r11, EXC_RETURN, [s16..s31 if bit4==0] | hardware frame
    tst      lr, #0x10
    it       eq
    vstmdbeq r0!, {s16-s31}     @ also forces the pending lazy save of s0-s15, fpscr
    stmdb    r0!, {r4-r11, lr}  @ EXC_RETURN is part of the thread context
    bl       kw_sched_swap      @ r0 = next thread's saved sp
    ldmia    r0!, {r4-r11, lr}
    tst      lr, #0x10
    it       eq
    vldmiaeq r0!, {s16-s31}
    msr      psp, r0
    bx       lr
```

The context is complete before the scheduler is called, so another core may resume the
thread as soon as the scheduler publishes it [A].

#### 2.4.4 Threads that never use FP, and cost

- A thread that never executes an FP instruction keeps FPCA = 0: basic 32-byte frames,
  EXC_RETURN bit 4 = 1, nothing extra saved. Cost for such threads = the two `tst` tests and
  one extra word (EXC_RETURN) in the saved context [A].
- FP thread: 104-byte hardware frame (+4 aligner) on every preemption, 64 bytes for S16-S31,
  36 bytes for r4-r11 + EXC_RETURN: about **208 bytes of thread stack per switch-out**
  instead of 64-68 [A arithmetic from V frame sizes]. The space for the extended frame is
  reserved even when lazy stacking avoids the copy (V7M B1.5.7) [V].
- Handler stack (MSP): any exception that preempts a *handler* in which FPCA = 1 also
  allocates an extended frame there (V7M B1.5.6: frame size depends only on FPCA) [V].
- Time: "at least 2 x 34 = 68 cycles" per switch between FP tasks for the FP registers alone
  (AN298 s4.3) [V].
- Arm's advice: the context switch should check EXC_RETURN bit 4 even in a system that is not
  supposed to use FP, to catch a library that was built with FP instructions (AN298 s4.1) [V].
- The alternative "lazy FPU owner" scheme (keep the FPU disabled via CPACR, take the NOCP
  UsageFault on first use, switch FP state only then; AN298 s5) is cheaper on average but
  needs a UsageFault round trip, forbids FP in NMI/HardFault, and leaves a thread's FP state
  inside one core's registers while the thread is not running (AN298 s5.1-5.3) [V]. On SMP
  that last property means a migrating thread would need a cross-core flush [A]. Not
  recommended for kw-rtos.

### 2.5 Cortex-M7 caches

#### 2.5.1 Identification

| Register | Address | Content | Source |
|---|---|---|---|
| CLIDR | 0xE000ED78 (RO) | Ctype1 [2:0] ... Ctype7 [20:18]: 000 none, 001 I only, 010 D only, 011 separate I and D, 100 unified; LoUIS [23:21] RAZ; LoC [26:24]; LoUU [29:27]. M7 value listed: 0x09000003 (L1 separate I+D, LoC = LoUU = 1). | V7M B4.8.1, T B4-1 [V]; M7GUG T4-39, s4.5.1 [V] |
| CTR | 0xE000ED7C (RO) | Format [31:29] (0b100 = ARMv7, 0 = no caches), CWG [27:24], ERG [23:20], DminLine [19:16], IminLine [3:0], each log2(words). M7: 0x8303C003 -> smallest I and D line = 8 words = 32 bytes, write-back granule 8 words, ERG not given. | V7M B4.8.4 [V]; M7GUG T4-39 [V]; decode [A] |
| CCSIDR | 0xE000ED80 (RO) | for the cache selected by CSSELR: WT 31, WB 30, RA 29, WA 28, NumSets-1 [27:13], Associativity-1 [12:3], LineSize [2:0] = log2(words) - 2. M7: D-cache 4 ways, I-cache 2 ways, LineSize 1 = 32 bytes; e.g. 16 KB D-cache 0xF00FE019, 16 KB I-cache 0xF01FE009. | V7M B4.8.2 [V]; M7TRM s3.3.4 T3-7 [V] |
| CSSELR | 0xE000ED84 (RW) | InD bit 0 (1 = instruction cache), Level [3:1] (0 = L1) | V7M B4.8.3 [V] |

Note: V7M B4.8.2 text says the selected CCSIDR is read "at 0xE000ED84"; that contradicts its
own Table B4-1 and M7GUG/M7TRM, which all give CCSIDR 0xE000ED80 and CSSELR 0xE000ED84.
Use the table values [V].

M7 cache geometry: "The data cache is four-way set-associative, the instruction cache is
two-way set-associative. Both caches use a line-length of 32-bytes" (M7TRM s5.8) [V]. Each
cache is optional and 4-64 KB (M7TRM T1-1) [V]. Accesses to TCMs and to the AHBP peripheral
port never go through the caches (M7TRM s5.8) [V].

#### 2.5.2 Maintenance registers (write-only, privileged, word writes)

| Address | Name | Operation | Data written | Source |
|---|---|---|---|---|
| 0xE000EF50 | ICIALLU | invalidate whole I-cache | ignored | V7M T B2-1; M7GUG T4-64 [V] |
| 0xE000EF58 | ICIMVAU | invalidate I-cache line by address (to PoU) | address | same |
| 0xE000EF5C | DCIMVAC | invalidate D-cache line by address (to PoC) | address | same |
| 0xE000EF60 | DCISW | invalidate D-cache line by set/way | set/way | same |
| 0xE000EF64 | DCCMVAU | clean D-cache line by address to PoU | address | same |
| 0xE000EF68 | DCCMVAC | clean D-cache line by address to PoC | address | same |
| 0xE000EF6C | DCCSW | clean D-cache line by set/way | set/way | same |
| 0xE000EF70 | DCCIMVAC | clean and invalidate D-cache line by address | address | same |
| 0xE000EF74 | DCCISW | clean and invalidate D-cache line by set/way | set/way | same |
| 0xE000EF78 | BPIALL | invalidate branch predictor: **RAZ/WI on the M7, not needed** | ignored | V7M T B2-1; M7GUG s4.8.1 [V] |

- Address operand: need not be line aligned architecturally (V7M B2.2.7) [V]; the M7 uses
  bits [31:5] (M7GUG T4-65) [V].
- Set/way operand on the M7: Way [31:30], Set [13:5], level bits 0 (M7GUG T4-66) [V].
  General format: way in the top A bits, set from bit L upward, (level-1) in [3:1]
  (V7M B2.2.7) [V].
- Unprivileged access -> BusFault. A maintenance operation can itself cause an asynchronous
  BusFault; put a DSB after it so the fault is taken there (M7GUG s4.8, s4.8.6) [V].
- Definitions: **clean** = write dirty lines out so other observers see them; **invalidate** =
  discard the cached copy so the core re-reads memory, "might result in the loss of updates
  ... written by observers that access the cache" (V7M B2.2.5) [V].
- PoU operations (DCCMVAU, ICIMVAU) are for code written by this core; PoC operations
  (DCCMVAC, DCIMVAC, DCCIMVAC) are for sharing data with another bus master such as a DMA
  (M7GUG T4-64 footnotes) [V].

#### 2.5.3 Enable / disable

Controls: CCR (0xE000ED14) DC = bit 16, IC = bit 17, BP = bit 18 (RAO/WI on M7: branch
prediction always on) (V7M B3.2.8; M7TRM s4.1 note) [V]. All caches are disabled at reset
(V7M B2.2.3) [V].

| Step | Sequence | Source |
|---|---|---|
| Enable I-cache | write ICIALLU; DSB; ISB; set CCR.IC; DSB; ISB | M7GUG s4.8.5 [V]; CMSIS [V2] |
| Enable D-cache | CSSELR = 0; DSB; read CCSIDR; for every set and way write DCISW (invalidate); DSB; set CCR.DC; DSB; ISB | M7GUG s4.8.5 [V]; CMSIS [V2] |
| Disable D-cache | clear CCR.DC; DSB; for every set and way write DCCISW (clean + invalidate); DSB; ISB | M7GUG s4.8.5 "When disabling the data cache, you must clean the entire cache" [V]; CMSIS [V2] |
| Disable I-cache | DSB; ISB; clear CCR.IC; write ICIALLU; DSB; ISB | CMSIS [V2]; M7GUG s4.8.5 (ISB after enable/disable) [V] |

Rules (M7GUG s4.8.5, s4.8.7; M7TRM s5.8.4) [V]: after reset each cache **must be invalidated
before it is enabled**, otherwise behaviour is UNPREDICTABLE; always DSB + ISB after
maintenance; a DSB is needed *before* a by-address or set/way operation so earlier stores are
seen by it; one DSB completes a whole batch because operations complete in order.

Trap [V2, CMSIS comment referring to its issue 620]: the disable loop must not keep its
loop variables in stack memory. After CCR.DC is cleared, variables whose latest value sits in
a dirty cache line read back stale from RAM. Write the loop with registers only (assembly),
or clean the stack lines first.

Which memory is cached (M7TRM s5.3, T5-2; M7GUG s4.9.3 CACR) [V]:

- Only **Normal, Non-shareable, cacheable** memory is cached. **Shareable** Normal memory is
  treated as non-cacheable by default (CACR.SIWT = 0, CACR at 0xE000EF9C bit 0); with
  SIWT = 1 it is cached write-through.
- With the MPU disabled the default map applies: 0x00000000-0x1FFFFFFF Normal WT,
  0x20000000-0x3FFFFFFF Normal write-back/write-allocate, 0x60000000 WBWA, 0x80000000 WT,
  all **non-shareable** (V7M T B3-1, B2.3 DefaultMemoryAttributes) [V]. So with CCR.DC = 1
  and no MPU setup, on-chip RAM in the SRAM region is cached write-back.
- CACR.FORCEWT (bit 2) forces every cacheable region to write-through (M7GUG T4-71) [V].

#### 2.5.4 DMA and other bus masters

Architecture statement: with a DMA "a breakdown of coherency occurs when the processor has
written new data in the data cache, but the DMA reads the old data held in memory"; software
must use non-cacheable memory or maintenance operations (V7M A3.8.3) [V].

| Transfer | Before starting the DMA | After completion, before the CPU touches the data | Source |
|---|---|---|---|
| Memory -> device (device/DMA reads RAM the CPU wrote) | DSB; **clean** every line of the buffer (DCCMVAC); DSB. Also a DMB/DSB between the last CPU store and the register write that starts the DMA. | nothing | STAN s3.2, s4 [V]; M7GUG T4-64 note b [V]; AN321 s4.18 [V] |
| Device -> memory (DMA writes RAM the CPU will read) | make sure no **dirty** line overlaps the buffer: invalidate (DCIMVAC) or clean+invalidate (DCCIMVAC) the lines, DSB. Otherwise a later eviction of a dirty line overwrites what the DMA wrote. | **invalidate** every line of the buffer (DCIMVAC); DSB; then read | "after" step: STAN s3.2, s4 [V]. "before" step: [A] from the clean/evict definition in V7M B2.2.5 and M7TRM s5.8 (dirty lines are written out on eviction) |
| Alignment | Buffer start and length must be whole cache lines (32 bytes on the M7, or CTR.DminLine in general). Invalidating a partially used line throws away unrelated dirty data in the same line; cleaning a shared line after the DMA wrote it writes stale bytes over DMA data. | | [A] from V7M B2.2.5 [V] definitions; line size M7TRM s5.8 [V] |
| Alternative | Put DMA buffers in a region the MPU marks non-cacheable (TEX=001, C=0, B=0) or Shareable (S=1, with CACR.SIWT=0). "Always better to use non-cacheable regions for DMA buffers." | | V7M T B3-13 [V]; M7TRM T5-2 [V]; STAN s4 [V] |

Cost [A]: one SCS write per 32 bytes plus barriers, e.g. 16 writes for a 512-byte block.

#### 2.5.5 Several cores, each with private caches

- The M7 has no hardware cache coherency between cores: "If multiple cache units are
  present, you will also require cache coherency support. Alternatively, data that is shared
  can be located in non-cacheable memory regions" (AN321 s3.6 note) [V].
- "Memory regions used for synchronization operations between processors ... must be marked
  as Shareable. When coherency management is not available or disabled, this means that such
  regions cannot be cached, and a global monitor must be implemented" (DHT8 s1.2.4) [V].
- Non-shareable Normal memory "does not have any requirement to make the effect of a cache
  transparent"; if other observers share it, software must use cache maintenance (V7M A3.5.4)
  [V].
- Therefore [A]: on a multi-core M7 system with D-caches enabled, **every word that two cores
  read and write (lock words, software-lock flags, run queues, thread structures, IPC
  objects, anything the kernel shares) must be in memory that the MPU of each core marks
  Shareable or non-cacheable.** Lock flags in write-back cached RAM simply never reach the
  other core.
- **Thread stacks count as shared data** as soon as a thread may run on more than one core:
  the saved context and every local variable are written through one core's cache and read
  through another's (and the first core keeps stale lines for when the thread comes back).
  So with thread migration, thread stacks and thread control blocks must also be
  non-cacheable, or threads must be pinned to a core, or each switch-out must clean and each
  switch-in must invalidate the used stack range (expensive). What can stay cached: code and
  constants (I-cache, read-only data), per-core handler (MSP) and idle stacks, and data that
  only one core ever touches [A].
- LDREX/STREX on the M7 reach the bus as exclusive transfers **only** for Shareable memory;
  for non-shared memory only the core's internal monitor is used (M7TRM s5.3, s5.5.2) [V].
  See 2.9.

#### 2.5.6 Code written at run time (module loading, RAM vector tables)

- Architecture: the hardware does not keep instruction caches coherent with memory, even
  for shareable regions; software must use barriers and maintenance (V7M A3.8.3) [V].
- Sequence for one modified location (V7M B2.2.7 Example B2-1; M7GUG s4.8.7) [V]: store;
  DSB; write address to DCCMVAU (clean D to PoU); DSB; write address to ICIMVAU; (BPIALL, not
  needed on M7); DSB; ISB.
- M7 only: "If the vector table is located in a region of memory that is cacheable, you must
  treat any load or store to the vector as self-modifying code" (M7GUG s2.3.4) [V].
- Multi-core [A]: the maintenance registers act on the cache of the core that writes them.
  When core A loads code that core B will execute, A must clean its D-cache (so RAM holds the
  code) and **B must invalidate its own I-cache for that range** before running it, because
  B may still hold lines of whatever occupied that RAM earlier (a previously unloaded
  module). That needs a cross-core request (inter-processor interrupt) or an invalidate on
  every core at a known point; there is no architectural broadcast.

### 2.6 Memory barriers

#### 2.6.1 Definitions

- **DMB**: all explicit memory accesses before it are observed before any after it. Only
  memory accesses, not instruction ordering (V7M A3.7.3) [V].
- **DSB**: DMB plus: completes only when all earlier explicit accesses, and all
  context-altering SCS accesses, are complete; no later instruction executes before that
  (V7M A3.7.3) [V].
- **ISB**: flushes the pipeline so later instructions are fetched after earlier
  context-altering operations took effect. Exception entry and exception return have ISB
  semantics (V7M A3.7.3; AN321 s3.1) [V].
- ARMv7-M has only full-system barriers (no domain/type options) (V7M A3.7.3) [V]. GCC emits
  `dmb ish`; on M-profile the option makes no difference [T][A].
- SCS (0xE000E000-0xE000EFFF) is Strongly-ordered; to guarantee the side effect of an SCS
  write is visible to the next instructions use DSB then ISB (V7M A3.7.3 "Synchronization
  requirements for System Control Space updates"; V6M B2.5) [V].
- A barrier does not know about bus-level write buffers or peripheral latency; a dummy read
  back may be needed (AN321 s3.3 "External factors", s3.6, s4.14) [V].

#### 2.6.2 Where barriers are required

"Arch." = architectural requirement (write portable code to this). "M0/M0+/M3/M4" = what
AN321 says those implementations actually need. **AN321 does not cover the M7**; for the M7
follow the architectural column [A].

| Situation | Arch. requirement | M0/M0+/M3/M4 implementation | Source |
|---|---|---|---|
| MSR CONTROL (SPSEL, nPRIV, FPCA) | **ISB** after | omission only means a few prefetched instructions used the old privilege | V6M B1.4.4, B4.2.3; V7M B1.4.4; AN321 s3.3, s4.16 [V] |
| CPSID / MSR that raises execution priority (PRIMASK=1, BASEPRI up) | **none**: the change is serialised, visible to the next instruction | none | V6M B1.4.6, B4.2.3; V7M B1.4.6, B5.2 MSR notes; AN321 s4.8 [V] |
| CPSIE / MSR that lowers execution priority | the new priority is guaranteed visible only after an ISB or an exception entry/return. Needed only if a pending interrupt must be taken before the next instruction (e.g. `enable; disable` windows) | interrupt taken within 1 (M0/M0+) or 2 (M3/M4) instructions; no ISB needed between CPSIE and CPSID | V7M B5.2; V6M B4.2.3; AN321 s4.7 [V] |
| MPU registers | DMB before the sequence, DSB after, ISB if code fetch is affected; **an exception return replaces the ISB** (reprogramming inside PendSV needs no explicit ISB) | DMB/DSB can be omitted on M0+/M3/M4 | AN321 s3.3, s4.17; M0PGUG s2.2.4; M7GUG s2.2.4 [V] |
| VTOR write | DSB after, if an exception must use the new table at once | not needed on M3/M4/M0+ (SCS access has DSB behaviour) | AN321 s4.11; M0PGUG s2.2.4 [V] |
| Change a vector table entry, then enable the exception | DSB between (AN321) / DMB (M0PGUG): the two documents differ; DSB covers both | - | AN321 s3.3; M0PGUG s2.2.4 [V] |
| Before WFI / WFE | DSB | not needed on M3 r2p0+, M4, M0, M0+ in designs without a system write buffer; with one, a dummy read may be needed | AN321 s3.3, s4.14 [V] |
| SCR.SLEEPDEEP / SLEEPONEXIT change just before sleep / exception exit | DSB | - | AN321 s3.3 [V] |
| NVIC enable/disable, priority change, SysTick stop, when the effect is needed immediately | DSB (+ ISB) | side effects complete within two instructions | V6M B2.5; AN321 s3.3, s3.5 [V] |
| CPACR write (FPU on/off) | DSB; ISB | - | M4GUG s4.6.6; M7GUG s4.7.6 [V] |
| Cache enable/disable/maintenance (M7) | DSB; ISB (see 2.5) | n/a | M7GUG s4.8 [V] |
| Memory remap | DSB then ISB | - | AN321 s3.3; M0PGUG s2.2.4 [V] |
| Code modified or copied into RAM, then executed | DSB; ISB (plus cache maintenance if caches exist) | M0: DSB may be dropped; M3/M4 can have prefetched up to 6 instructions (8 counting a fetch in progress) | AN321 s3.3, s3.5, s4.20; M0PGUG s2.2.4 [V] |
| Spinlock / semaphore | DMB after taking the lock and before the write that releases it | no error on single-core M3/M4 without cache; **not guaranteed with a cache or on multi-core** | V7M A3.4.6; AN321 s4.19; DHT8 s1.2.3 [V] |
| Data, then a flag or a DMA start for another bus master | DMB (or DSB) between | no reordering on M0/M0+/M3/M4 | AN321 s3.3, s4.18 [V] |
| Store, then SEV to another core | DSB between | required on M3/M4 too | AN321 s4.18 [V] |
| AIRCR.SYSRESETREQ | DSB then loop until reset | - | V6M B1.5.16 [V] |

Implementation facts behind the relaxed column (AN321 s3.5) [V]: on M0, M0+, M3, M4 all
loads and stores complete in program order and "All use of DMB is redundant"; MSR side
effects are visible after one further instruction; the M3 has a one-entry write buffer that
DMB/DSB drain (M3TRM s3.5) [V]. The M7 has a four-entry merging store buffer drained by
DMB/DSB, cache maintenance and exclusive stores to shared memory (M7TRM s5.8.2) [V].

#### 2.6.3 Cortex-M7 BASEPRI erratum (secondary sources only)

Search-result summaries name Arm erratum 837070 for Cortex-M7 r0p0/r0p1: a write that raises
BASEPRI may take effect one instruction late, so an interrupt can still be taken at the
start of the critical section; workaround = CPSID i before and CPSIE i after the MSR. FRTOS7
[V2] does exactly that in its "r0p1" port (`cpsid i; msr basepri; isb; dsb; cpsie i`). The
Arm errata notice itself could not be fetched: **UNVERIFIED** against the primary source.
Affected revisions can be recognised by CPUID 0x410FC270/0x410FC271 (M7TRM s1.7 gives
0x410FC271 for r0p1 [V]; the r0p0 value is [A]).

#### 2.6.4 Loading a module's code into RAM: what to do before the first call

| Core | Required | Source |
|---|---|---|
| M0 / M0+ | DSB; ISB (the DSB is architecturally required; implementation could skip it) | AN321 s4.20; M0PGUG s2.2.4 [V] |
| M3 / M4 | DSB; ISB. Nothing else: no caches. (A SoC-level "program cache"/flash accelerator would need its own invalidation; not relevant for RAM unless the SoC documents one.) | AN321 s4.20 [V] |
| M7, caches off | DSB; ISB | [A] |
| M7, caches on | for every 32-byte line of the image: DCCMVAU (or DCCMVAC); DSB; then ICIMVAU per line or one ICIALLU; DSB; ISB | V7M Ex. B2-1; M7GUG s4.8.7 [V] |
| M7, image written by a DMA (eMMC host) into cacheable RAM | first invalidate the D-cache lines of the image (2.5.4), then invalidate the I-cache as above | [A] |

Also required everywhere [V]: the target address used for BX/BLX/LDR-to-PC must have bit 0
set (V6M A4.1.1; V7M A3.2.1); the region must be readable at the executing privilege level
and not XN (V7M B3.5.9). In the default map SRAM 0x20000000-0x3FFFFFFF and the two RAM
regions are executable; Peripheral, Device and System regions are XN (V7M T B3-1) [V].

### 2.7 MPU (PMSAv6-M on Cortex-M0+, PMSAv7-M on M3/M4/M7)

#### 2.7.1 Registers (same addresses in both)

| Address | Register | Fields | Source |
|---|---|---|---|
| 0xE000ED90 | MPU_TYPE (RO) | DREGION [15:8] = number of regions (0 = no MPU); IREGION [23:16] and SEPARATE [0] read 0. Always present, even without MPU. | V6M B3.5.3; V7M B3.5.5 [V] |
| 0xE000ED94 | MPU_CTRL | ENABLE 0; HFNMIENA 1 (1 = MPU also applies at priority < 0: HardFault, NMI, FAULTMASK); PRIVDEFENA 2 (1 = default map is a background region, "region -1", for privileged accesses). HFNMIENA=1 with ENABLE=0 is UNPREDICTABLE. RAZ/WI without MPU. | V6M B3.5.4; V7M B3.5.6 [V] |
| 0xE000ED98 | MPU_RNR | REGION [7:0] selects the region seen through RBAR/RASR | V6M B3.5.5; V7M B3.5.7 [V] |
| 0xE000ED9C | MPU_RBAR | ADDR = [31:5] (v7-M) / [31:8] (v6-M); VALID 4 (write 1: REGION field selects the region and is copied to MPU_RNR; reads 0); REGION [3:0] | V6M B3.5.6; V7M B3.5.8 [V] |
| 0xE000EDA0 | MPU_RASR | XN 28; AP [26:24]; TEX [21:19]; S 18; C 17; B 16; SRD [15:8]; SIZE [5:1]; ENABLE 0 | V6M B3.5.7 (heading garbled in the PDF text); V7M B3.5.9 [V] |
| 0xE000EDA4-0xE000EDB8 | MPU_RBAR_A1..A3 / MPU_RASR_A1..A3 | **ARMv7-M only**: three aliases of the RBAR/RASR pair, so one STM of 8 words (with VALID+REGION in each RBAR) updates four regions | V7M B3.5.3, B3.5.10, T B3-11 [V]; reserved in V6M T B3-24 [V] |

(V7M B3.5.8 says the VALID mechanism covers regions "in the range 0-5" in one sentence and
0-15 everywhere else; the field is 4 bits, so 0-15 [A].)

| Property | PMSAv6-M (M0+) | PMSAv7-M (M3/M4/M7) | Source |
|---|---|---|---|
| Region size | 2^(SIZE+1) bytes; SIZE 7..31 -> **256 bytes ... 4 GB** | 2^(SIZE+1); SIZE 4..31 -> **32 bytes ... 4 GB** | V6M B3.5.7 T B3-29; V7M B3.5.9 [V] |
| Alignment | base must be a multiple of the region size ("naturally aligned") | same | V6M B3.5.1; V7M B3.5.3 [V] |
| Sub-regions | 8 equal sub-regions per region, SRD bit n = 1 disables sub-region n (bit 8 = lowest addresses). Smallest sub-region 32 bytes. | same, but only for regions >= 256 bytes; SRD != 0 on 32/64/128-byte regions is UNPREDICTABLE | V6M B3.5, B3.5.1, B3.5.7; V7M B3.5.3, B3.5.9 [V] |
| Overlap | highest region number wins; background region is lowest | same | V6M B3.5; V7M B3.5.1 [V] |
| Memory types (TEX,C,B) | only TEX=000: 00 Strongly-ordered, 01 Device, 10 Normal WT, 11 Normal WB; everything else reserved | adds TEX=001 C=0 B=0 Normal **non-cacheable**, 001/11 WBWA, 010/00 non-shared Device, 1BB/AA per-level cache policy | V6M T B3-30; V7M T B3-13, B3-14 [V] |
| Violation | HardFault, no status | MemManage (MMFSR IACCVIOL bit 0, DACCVIOL bit 1, MMARVALID bit 7 + MMFAR); HardFault if MemManage disabled | V6M B3.5.1; V7M B3.5.3 [V] |
| Number of regions | 8 on the M0+ | 8 on M3/M4; 8 or 16 on M7 | M0PGUG s4.5; M3TRM s2.1; M4GUG s4.5; M7TRM s6.1 [V] |
| Unprivileged access to MPU registers | HardFault | BusFault | V6M B3.5.2; V7M B3.5.4 [V] |
| Requires | the Unprivileged/Privileged Extension | - | V6M B3.5 [V] |

AP encoding (identical in both; V6M T B3-31; V7M T B3-15) [V]:

| AP[2:0] | Privileged | Unprivileged |
|---|---|---|
| 000 | no access | no access |
| 001 | RW | no access |
| 010 | RW | read-only |
| 011 | RW | RW |
| 100 | reserved (UNPREDICTABLE) | |
| 101 | read-only | no access |
| 110 | read-only | read-only |
| 111 | read-only | read-only |

XN = 1 forbids execution; execution additionally needs read permission at the current
privilege level (V6M B3.5.7; V7M B3.5.9) [V].

Rules that bite (V6M B3.5; V7M B3.5.1, B3.5.4) [V]:

- PPB (0xE0000000-0xE00FFFFF) accesses and vector fetches always use the default map; system
  space (>= 0xE0000000) is always XN.
- MPU_RASR values are UNKNOWN after reset: **every region must be written (enabled or
  disabled) before MPU_CTRL.ENABLE is set.**
- With ENABLE=1, PRIVDEFENA=1 and no region enabled, privileged code runs as before and
  unprivileged code can access nothing.
- The MPU does not translate addresses.
- Whether CCR.DC/IC affect attributes of an enabled MPU is IMPLEMENTATION DEFINED
  (V7M B2.2.2) [V]. On the M7 the MPU region attributes decide what is cacheable (2.5.3).
- Exception return to an unprivileged thread unstacks with unprivileged permissions
  (V6M B1.5.8: "perform all stack accesses as unprivileged accesses") [V]. Stacking on entry
  uses `MemA[]`, "a memory access at the current privilege level", before the switch to
  Handler mode (V7M B1.5.6 PushStack, B2.3.4) [V], so it is checked with the interrupted
  thread's privilege [A]: a user stack overflow shows up as a stacking fault (MSTKERR, CFSR
  bit 4, on v7-M; plain HardFault on v6-M).

#### 2.7.2 How an RTOS confines an unprivileged thread

Zephyr's Cortex-M scheme [V2 ZEPH, sections "Fixed/Static/Dynamic MPU regions", "User mode
system calls"]:

- Fixed regions at boot: flash read-execute; SRAM privileged-RW.
- Static regions programmed once (RAM functions, a non-cacheable region, null-pointer trap).
- Dynamic regions rewritten **at every context switch**: unprivileged-RW region for the
  incoming user thread's stack, a stack guard region, and unprivileged-RW regions for the
  thread's memory partitions.
- "MPU guards are re-programmed at every context-switch"; most platforms have 8 regions.
- User stacks need power-of-two size and alignment on v6-M/v7-M.

Derived, cheaper variant for kw-rtos [A]:

- Use `MPU_CTRL = ENABLE | PRIVDEFENA`. Privileged code (kernel, drivers, handlers) then
  needs **no regions at all**: the default map is its background. Only user-visible memory
  consumes regions.
- Per user thread 2-4 regions: module text+rodata (AP=110 read-only, executable), module
  data+bss (AP=011, XN), user stack (AP=011, XN), optional shared/IPC window. Rewritten in
  PendSV: 2 word writes per region with RBAR.VALID (no RNR write); on v7-M up to 4 regions
  with one 8-word STM to 0xE000ED9C. No barrier needed there: the exception return is the
  ISB (2.6.2).
- A privileged thread coming in: disable those regions (write RASR with ENABLE=0), or keep
  them: harmless for privileged code because PRIVDEFENA is the background, but they do
  change attributes (XN, read-only) for privileged accesses that hit them [A]. Disabling is
  the clean choice.
- Region sizing: module memory must be padded to 2^N with an aligned base; SRD gives 1/8
  steps for N >= 8. On M0+ the minimum is 256 bytes with 32-byte steps; on v7-M 32 bytes.

#### 2.7.3 The existing stack-guard use, checked against the manuals

`kw_port_mpu_guard()` (kw-rtos/port/armv7m/kw_port.c lines 148-161) writes
`RASR = (1<<28) | (6<<24) | (4<<1) | 1` = XN, AP=110 (read-only for both levels), SIZE=4
(32 bytes), enabled, and `MPU_CTRL = 5` = ENABLE | PRIVDEFENA. All consistent with V7M
B3.5.6, B3.5.9, T B3-15 [V]. Remarks [A]:

- 32-byte regions do not exist on PMSAv6-M (minimum 256 bytes). On an M0+ the same guard is
  a 256-byte region with SRD = 0xFE (only the lowest 32-byte sub-region active) at a
  256-byte-aligned base.
- The four writes (RNR, RASR=0, RBAR, RASR) can be two (`RBAR = addr | VALID | region`,
  `RASR`), at the price of a short window in which the old attributes apply to the new base;
  inside PendSV with a disabled-first write that window is irrelevant.

### 2.8 System calls with SVC

Facts:

- `SVC #imm8`: 16-bit instruction, encoding 0xDF00 | imm8 (V6M A6.7.68) [V]. The handler is
  SVCall, exception 11, priority SHPR2[31:24] (V6M B3.2.9; V7M B3.2.11) [V].
- Stacked ReturnAddress for SVCall = the instruction after the SVC (V6M/V7M ReturnAddress())
  [V], so the SVC number is the byte at (stacked PC - 2): `((uint8_t *)frame[6])[-2]`
  (AN179 s2.7 Example 10) [V]. Instruction fetches are always little-endian (V7M A3.3.1) [V].
- The handler must first find the frame: EXC_RETURN bit 2 selects MSP or PSP (AN179 Example
  10) [V]. It must read the arguments from the frame (`frame[0..3]` = r0-r3), because a
  late-arriving exception may have changed the live registers, and it returns a value by
  writing `frame[0]` (AN179 s2.7) [V]. A 64-bit result goes in `frame[0]`/`frame[1]` [A,
  AAPCS r0:r1].
- Arguments five and up are on the caller's stack at frame + 0x20, + 4 more if stacked
  xPSR bit 9 is set, + 0x48 more if EXC_RETURN bit 4 is 0 (V7M B1.5.7) [V].
- Privilege: unprivileged code cannot write CONTROL, PRIMASK, BASEPRI or the stack pointers
  (writes ignored) and cannot touch the PPB (V6M B4.2.3; V7M B1.4.3-4, B3.5.4) [V]. The only
  way from unprivileged to privileged is an exception (AN179 s2.6) [V]. A handler can change
  CONTROL.nPRIV (the handler itself is always privileged; the bit applies to Thread mode
  after the return) (V6M B4.2.3 MSR pseudocode; V7M B1.4.4) [V].
- SVC cannot be used when it cannot preempt (2.3.3): never from a handler of equal/higher
  priority and never with PRIMASK/BASEPRI masking it.

ARMv6-M entry stub [T: assembles for cortex-m0; the v7-M version is AN179 Example 10]:

```asm
SVC_Handler:
    mov   r1, lr
    movs  r0, #4
    tst   r0, r1
    bne   1f
    mrs   r0, msp
    b     2f
1:  mrs   r0, psp            @ r0 = frame
2:  ldr   r2, [r0, #24]      @ stacked return address
    subs  r2, #2
    ldrb  r1, [r2]           @ r1 = imm8 of the SVC instruction
    ldr   r2, =kw_svc_dispatch   @ (frame, number); writes frame[0] for the result
    bx    r2
```

Two ways to run the service [A, with ZEPH as the reference for the second]:

| Style | How | Cost / limits |
|---|---|---|
| In the handler | The C dispatcher runs in Handler mode on MSP at SVCall priority and returns. | Smallest. The call cannot block (a context switch cannot happen under an active SVCall), cannot be preempted by lower-priority interrupts, uses the handler stack. Fine for short non-blocking services. |
| Privileged thread continuation (Zephyr) | The SVC handler switches the thread's PSP to a per-thread privileged stack, clears CONTROL.nPRIV, rewrites the stacked PC to the dispatcher and returns; the service runs in privileged Thread mode, may block; on exit it restores PSP and sets nPRIV again [V2 ZEPH: arguments in r1-r5, call id in r6]. | One extra privileged stack per user thread; more code; the final "drop privilege then jump to user code" must execute from code the unprivileged level may fetch, or use a second exception. |

Pointer arguments must be validated against the caller's regions in software. ARMv7-M also
has LDRT/STRT-style unprivileged accesses usable from privileged code (V7M A3.6.1, B3.5.6)
[V]; ARMv6-M does not [T].

### 2.9 LDREX / STREX and multi-core use

Semantics (V7M A3.4) [V]:

- LDREX reads and tags an address for the executing processor; STREX stores only if the
  tag is still valid and returns 0 on success, 1 on failure; CLREX clears the tag.
- **Local monitor** (one per processor): handles exclusives to **Non-shareable** memory. It
  may be implemented without any address comparison (a STREX to a different address may then
  succeed); it is permitted to be unaware of other processors' accesses. "For Non-shareable
  Normal memory, the Load Exclusive and Store Exclusive synchronization primitives do not
  take account of the possibility of accesses by more than one observer" (V7M A3.4.1, A3.5.4).
- **Global monitor**: for **Shareable** memory. Holds one tagged address and a state machine
  per processor; a successful write by any other observer in the shareability domain clears
  the tag. It "can either reside in a processor block or exist as a secondary monitor at the
  memory interfaces" (V7M A3.4.2). For Cortex-M cores this means SoC bus logic.
- Tag granule (ERG): 4 bytes to 2 KB, or the whole address space for an address-less local
  monitor (V7M A3.4.3). CTR.ERG reports it when implemented (V7M B4.8.4).
- In ARMv7-M the local monitor is cleared automatically on every exception entry and exit,
  so a context switch needs no CLREX (V7M A3.4.4; ExceptionTaken calls ClearExclusiveLocal).
- Usage rules (V7M A3.4.5): same address and size for the pair; no other store, memory
  access or cache maintenance between LDREX and STREX; keep them within 128 bytes; exclusives
  only on Normal memory; separate hot lock words by the ERG for performance.
- Barriers: DMB after acquiring and before releasing a spinlock (V7M A3.4.6).

What the cores implement:

| Core | Fact | Source |
|---|---|---|
| M3 | "implements a local exclusive monitor". The DCode and System buses carry exclusive accesses with sideband signals EXREQD/EXRESPD and EXREQS/EXRESPS; MEMATTRS bit 1 = shareable; DCode-bus accesses (0x00000000-0x1FFFFFFF) are hard-wired non-shareable regardless of the MPU. | M3TRM s3.6 [V]; M3TRM-E s14.4.1, s14.4.2, s14.5.4, T A-6/A-7 [V] |
| M3/M4 | When exactly EXREQ is asserted (all exclusives or only shareable ones) and the meaning of EXRESP = 1: **UNKNOWN** from the public TRMs (my recollection: EXRESP high = exclusive failed; tied low when the SoC has no monitor [M]). | - |
| M7 | Local monitor without address. Non-shared memory: internal monitor only. Shared memory: internal monitor plus an external monitor through AXI (ARLOCK/AWLOCK exclusive transfers) or AHBP (EXREQP/EXRESPP). Shared *cacheable* memory with CACR.SIWT=1 produces no exclusive bus transfers. | M7TRM s2.5, s5.3, T5-2, s5.4, s5.5.2 [V] |
| M7 without a global monitor | "Software must avoid performing exclusive accesses to shared regions of memory if no global exclusive monitor is implemented that covers the region": a load with EXREQP=1 answered EXRESPP=1 takes a BusFault; an AXI slave that answers OKAY (not EXOKAY) to an exclusive read is treated as an error (SLVERR). | M7TRM s5.5.2 T5-36, s5.2 note [V] |

Why multi-core use needs the global monitor [A, from the [V] rules above]: with only local
monitors each core's STREX is judged against that core's own LDREX. Two cores can both
LDREX the free lock word, and both STREX succeed, because neither monitor saw the other
core's store. The lock is then held twice: silently wrong, no fault. This is the situation
whenever the lock word is in Non-shareable memory (the default map makes all RAM
non-shareable, 2.5.3) or the SoC has no monitor on that RAM. DHT8 s1.2.2 adds that for a
Shareable region without a global monitor Store-Exclusive "always fail[s]" (its text says
"returning 0", which contradicts STREX's 0 = success; read it as "never succeeds") [V, with
that caveat]; on the M7 the documented outcome is the BusFault/SLVERR above.

A SoC that wants LDREX-based SMP therefore needs all three [A]: (1) a global exclusive
monitor in the bus fabric covering the kernel's RAM; (2) that RAM presented as Shareable
where the core requires it (M7: MPU region with S=1; M3: MEMATTRS from the MPU or the
integration); (3) no private caching of that RAM. None of this can be detected from the
architecture registers; it is a board/SoC fact. ARMv6-M cores cannot use it at all.

### 2.10 NVIC / SCB / SysTick / debug registers a kernel uses

| Address | Register | Bits used by a kernel | v6-M | Source |
|---|---|---|---|---|
| 0xE000E008 | ACTLR | implementation defined | yes | V6M T B3-4; V7M T B3-6 [V] |
| 0xE000E010 | SYST_CSR | ENABLE 0, TICKINT 1, CLKSOURCE 2 (1 = processor clock; reads 1 if no reference clock), COUNTFLAG 16 (set on 1->0, cleared by reading CSR or writing CVR) | optional | V6M B3.3.3; V7M T B3-7 [V] |
| 0xE000E014 | SYST_RVR | RELOAD [23:0]; period N cycles -> N-1; 0 stops the counter at the next wrap | optional | V6M B3.3.1, B3.3.4 [V]; N-1 rule: M4GUG s4.4 [V] |
| 0xE000E018 | SYST_CVR | CURRENT [23:0]; any write clears it and COUNTFLAG, does not pend SysTick; reset value UNKNOWN: write RVR, then CVR, then enable | optional | V6M B3.3.1, B3.3.5 [V] |
| 0xE000E01C | SYST_CALIB | TENMS [23:0] (0 = unknown), SKEW 30, NOREF 31 | optional | V6M B3.3.6 [V] |
| 0xE000E100 / E180 | NVIC_ISERn / ICERn | write 1 to enable / disable IRQ | 1 register each | V6M T B3-18; V7M T B3-8 [V] |
| 0xE000E200 / E280 | NVIC_ISPRn / ICPRn | write 1 to pend / un-pend | 1 register each | same |
| 0xE000E300 | NVIC_IABRn | active bits | **no** | V6M D3.6.4; V7M T B3-8 [V] |
| 0xE000E400 | NVIC_IPRn | one byte per IRQ, priority left-aligned | 8 words, bits [7:6] per byte, word access only | V6M B3.4.7 [V] |
| 0xE000ED00 | CPUID | IMPLEMENTER [31:24], VARIANT [23:20], ARCHITECTURE [19:16] (0xC = v6-M, 0xF = CPUID scheme), PARTNO [15:4], REVISION [3:0] | yes | V6M B3.2.3; V7M B3.2.3 [V] |
| 0xE000ED04 | ICSR | NMIPENDSET 31, **PENDSVSET 28**, PENDSVCLR 27, PENDSTSET 26, PENDSTCLR 25, ISRPENDING 22, VECTPENDING [20:12], RETTOBASE 11 (v7-M), VECTACTIVE [8:0] | VECTACTIVE/ISRPENDING only with the debug extension: use IPSR instead | V6M B3.2.4 T B3-6; V7M B3.2.4 [V] |
| 0xE000ED08 | VTOR | TBLOFF [31:7] | absent on M0, optional on M0+ | V6M B3.2.5; V7M B3.2.5 [V] |
| 0xE000ED0C | AIRCR | VECTKEY [31:16] must be written 0x05FA (reads 0xFA05 on v7-M, UNKNOWN on v6-M); ENDIANNESS 15 (RO); PRIGROUP [10:8] (v7-M); SYSRESETREQ 2; VECTCLRACTIVE 1 and VECTRESET 0 are debug-only | no PRIGROUP, no VECTRESET | V6M B3.2.6; V7M B3.2.6 [V] |
| 0xE000ED10 | SCR | SLEEPONEXIT 1, SLEEPDEEP 2, SEVONPEND 4 | yes if sleep implemented | V6M B3.2.7; V7M B3.2.7 [V] |
| 0xE000ED14 | CCR | NONBASETHRDENA 0, USERSETMPEND 1, UNALIGN_TRP 3, DIV_0_TRP 4, BFHFNMIGN 8, STKALIGN 9, DC 16, IC 17, BP 18 | read-only; bits 9 and 3 read 1 | V6M B3.2.8; V7M B3.2.8 [V] |
| 0xE000ED18 | SHPR1 | PRI_4 MemManage [7:0], PRI_5 BusFault [15:8], PRI_6 UsageFault [23:16] | reserved | V7M B3.2.10 [V] |
| 0xE000ED1C | SHPR2 | PRI_11 SVCall [31:24] | bits [31:30] | V6M B3.2.9; V7M B3.2.11 [V] |
| 0xE000ED20 | SHPR3 | PRI_14 PendSV [23:16], PRI_15 SysTick [31:24], PRI_12 DebugMonitor [7:0] | bits [23:22], [31:30] | V6M B3.2.10; V7M B3.2.12 [V] |
| 0xE000ED24 | SHCSR | MEMFAULTENA 16, BUSFAULTENA 17, USGFAULTENA 18; pended bits 12-15; active bits 0, 1, 3, 7 (SVCall), 8, 10 (PendSV), 11 (SysTick) | debug extension only: do not use | V7M B3.2.13; V6M T B3-4 note d [V] |
| 0xE000ED28 | CFSR | MMFSR [7:0]: IACCVIOL 0, DACCVIOL 1, MUNSTKERR 3, MSTKERR 4, MLSPERR 5, MMARVALID 7. BFSR [15:8]: IBUSERR 8, PRECISERR 9, IMPRECISERR 10, UNSTKERR 11, STKERR 12, LSPERR 13, BFARVALID 15. UFSR [31:16]: UNDEFINSTR 16, INVSTATE 17, INVPC 18, NOCP 19, UNALIGNED 24, DIVBYZERO 25. Write 1 to clear. | reserved | V7M B3.2.15 [V] |
| 0xE000ED2C | HFSR | VECTTBL 1, FORCED 30, DEBUGEVT 31 | reserved | V7M B3.2.16 [V] |
| 0xE000ED34 / ED38 | MMFAR / BFAR | fault addresses, valid only with the VALID bits | reserved | V7M B3.2.17-18 [V] |
| 0xE000ED78-ED84 | CLIDR, CTR, CCSIDR, CSSELR | see 2.5.1 | reserved | V7M T B4-1 [V] |
| 0xE000ED88 | CPACR | see 2.4.1 | reserved | V7M B3.2.20 [V] |
| 0xE000ED90-EDB8 | MPU | see 2.7.1 | optional | [V] |
| 0xE000EDFC | DEMCR | TRCENA 24: global enable for DWT and ITM | not for firmware | V7M C1.6 [V] |
| 0xE000EF00 | STIR | software-triggered interrupt | no | V7M T B3-6 [V] |
| 0xE000EF34-EF3C | FPCCR, FPCAR, FPDSCR | see 2.4.1 | no | V7M T B3-5 [V] |
| 0xE000EF50-EF78 | cache maintenance | see 2.5.2 | no | V7M T B2-1 [V] |
| 0xE000EF9C | CACR (M7 only) | SIWT 0, ECCDIS 1, FORCEWT 2 | no | M7GUG T4-68, T4-71 [V] |
| 0xE0001000 | DWT_CTRL | CYCCNTENA 0; NOCYCCNT 25 (1 = no cycle counter) | no cycle counter in v6-M | V7M C1.8 T C1-21 and DWT_CTRL [V] |
| 0xE0001004 | DWT_CYCCNT | 32-bit cycle counter; exists only if NOCYCCNT = 0 | no | V7M C1.8 [V] |

DWT cycle counter per core:

- M0 / M0+: none. ARMv6-M "does not provide any other cycle counter or DWT trace support"
  beyond an optional PC sample register, and its debug registers need only be reachable from
  the debug port (V6M D3.7, C1.7) [V].
- M3: the DWT is optional; "The DWT if present contains counters for clock cycles (CYCCNT)"
  (M3TRM s8.1, s8.2) [V].
- M7: DWT_CYCCNT at 0xE0001004, reset 0; "Any register that is configured as not present
  reads as zero" (M7TRM s11.2, s11.3) [V].
- M4: same structure as M3 [M].
- Use: set DEMCR.TRCENA, then DWT_CTRL.CYCCNTENA; check DWT_CTRL.NOCYCCNT first (V7M C1.6,
  C1.8) [V].

Priority values: all fields are 8 bits with the implemented bits at the top; unimplemented
low bits read as zero (V7M B1.5.4) [V]. Writing 0xFF therefore always selects the lowest
priority on any core; the highest configurable is 0. Lowest value by core: 0xC0 on v6-M
(2 bits), 0xE0 with 3 bits, 0xF0 with 4 bits (V7M T B1-6; V6M B3.4.7) [V].

---

## 3. Recommendations for kw-rtos

All of this section is [A] (design advice), built on the [V]/[T] facts above.

### 3.1 Architecture layer shape

1. `arch/arm` needs **three context-switch variants**, selected by the CPU kind at build time:
   - `v6m` (M0, M0+): the 48-byte sequence of 2.2.4, PRIMASK only, HardFault only.
   - `v7m` (M3; M4/M7 built without FP): the existing 28-byte sequence.
   - `v7m_fp` (M4F, M7 with FP): the 42-byte sequence of 2.4.3; saved frame gains one word
     (EXC_RETURN) and optionally 16 words (S16-S31).
   `v6m` and `v7m` can share one frame layout and one `stack_init`; `v7m_fp` needs its own
   (initial EXC_RETURN = 0xFFFFFFFD stored in the frame).
2. Fault and SVC entry stubs need a Thumb-1 form (2.2.4, 2.8). Far tail calls from naked
   Thumb-1 stubs must go through a register (`ldr r2, =f; bx r2`).
3. Every SCS access in shared C code must be a 32-bit word access (v6-M rule); do not use
   byte writes to SHPR/IPR even though v7-M allows them.
4. Do not read or write CFSR/HFSR/MMFAR/BFAR/SHCSR/SHPR1/CPACR/DEMCR/DWT on v6-M builds: they
   are reserved or debug-only. `kw_fault_info` must be filled with zeros there, plus
   EXC_RETURN and the stacked frame, which is all ARMv6-M offers.
5. One build-time constant per CPU kind for: priority bits (or just always write 0xFF for
   "lowest"), cache line (32 on M7, 0 otherwise), has-BASEPRI, has-VTOR, has-FPU, has-MPU and
   MPU minimum region (32 or 256).
6. Per-core setup: SHPR, SysTick, MPU, CPACR/FPCCR, CCR, VTOR and the caches live in each
   core's private peripheral bus, so every core must program its own copy during its start.
   (The PPB being per-core is [A]/[M]; the architecture calls it "private" and describes
   non-shareable device memory as possibly "a different physical peripheral for each
   processor", V7M A3.5.5 [V].) There is no architectural core-number register and no
   architectural inter-processor interrupt in ARMv6-M/ARMv7-M: both stay board functions, as
   `kw_board_core_id()` / `kw_board_ipi_send()` already assume.

### 3.2 Interrupt masking

- M0/M0+: `mrs r0, primask; cpsid i` (6 bytes) / `msr primask, r0` (4 bytes). No barrier.
- v7-M: the ISB after raising the mask is not required (the raise is serialised), so the
  `isb` in `kw_port_irq_save()` (kw-rtos/port/armv7m/kw_port.h line 19) can go: 4 bytes per
  inlined call site and some cycles. The ISB after *restoring* is only needed where the code
  relies on a pending interrupt being taken before the very next instruction; for the M7
  keep it or make it an explicit `kw_arch_irq_window()` used only in such places.
- If BASEPRI masking stays (`KW_CFG_KERNEL_IRQ_PRIO`): raise with `msr basepri_max` so a
  nested lock never lowers an already stricter mask; and guard the M7 r0p0/r0p1 erratum
  (2.6.3) with a config option that wraps the raise in `cpsid i`/`cpsie i`.
- Never execute WFI with BASEPRI raised (masked interrupts would not wake the core); the
  idle path must use PRIMASK, as the current tickless code does.
- Put a DSB before WFI in the idle path for M7 and portable builds (4 bytes).
- Never issue SVC while interrupts are masked or from a handler (HardFault by escalation).

### 3.3 Atomics and locks

- On M0/M0+ GCC turns `__atomic_fetch_*`, `__atomic_exchange_n` and
  `__atomic_compare_exchange_n` into calls to `__atomic_*_4` [T]. The planned atomic layer
  must either define those symbols or never use the builtins on v6-M. SEQ_CST loads/stores
  cost two DMBs each on every core [T]; where the kernel does not need them (single-core
  build, or data already protected by a lock) use relaxed ordering.
- NATIVE (LDREX/STREX) backend: valid on one core always; on several cores only with a
  SoC global monitor over the kernel RAM (2.9). Add a bring-up self-test (two cores increment
  one shared word N times each with LDREX/STREX; total must be 2N) because a missing monitor
  is otherwise silent on M3/M4.
- Software lock (the owner's Peterson-style protocol): the barrier between "write my flag"
  and "read the others" must be a DMB. It is redundant on M0/M0+ (no write buffer, in-order)
  but required on M3/M4 (write buffer) and M7 (store buffer) for the store to be visible to
  the other core before the load. The flags, like every shared word, must be outside any
  per-core cache (M7) and, with bus-level write buffers between core and RAM, the SoC must
  guarantee that a DMB-completed store is visible to the other master (AN321 s3.3 "External
  factors" says a barrier cannot see bus-level buffers): **board fact to confirm**.
- WFE/SEV could make lock waiting low-power if the SoC wires the cores' event signals
  together (IMPLEMENTATION DEFINED): optional.

### 3.4 FPU option

- `KW_CFG_FPU = 0` (default): build with soft float, never enable CPACR, and on M4F/M7 parts
  make sure of it at start (clear CP10/CP11 if a boot stage enabled them, clear CONTROL.FPCA).
  Then every frame is 8 words and the small `v7m` switch is correct. Any stray FP instruction
  traps as UsageFault NOCP instead of corrupting frames. Cheap debug check: assert
  EXC_RETURN bit 4 = 1 in PendSV.
- `KW_CFG_FPU = 1`: enable CPACR on every core (DSB, ISB), leave FPCCR at its reset value
  (lazy stacking), use the `v7m_fp` switch. Document the stack cost: +72 bytes per preemption
  and +64 bytes per switch-out for FP threads (about 208 bytes of context instead of 64), and
  +72 bytes of MSP per nesting level in which a handler used FP.
- When a faulting thread is killed and its context is discarded, clear FPCCR.LSPACT (and do
  not let PendSV save FP state into the dead thread's stack): a pending lazy save would
  otherwise write 68 bytes into that stack later. The existing kill path reserves only 64
  bytes for the dying thread's final push (kw_port.c line 209), which is too small once the
  FP variant can push 36 + 64 bytes.
- Do not implement the "FPU owner" lazy scheme (2.4.4) on SMP.

### 3.5 Cortex-M7 caches

- Provide `kw_arch_cache_*`: `icache_enable/disable`, `dcache_enable/disable`,
  `dcache_clean(addr, len)`, `dcache_invalidate(addr, len)`, `icache_invalidate(addr, len)`
  and `sync_code(addr, len)` (clean D to PoU + invalidate I + DSB + ISB). Empty inline
  functions on every other core. The set/way loops for enable/disable must not use stack
  variables (2.5.3).
- I-cache: safe to enable generally; the only users of `sync_code()` are the module loader,
  the boot loaders after copying an image, and RAM vector-table updates. On SMP the module
  loader (and unloader, when RAM is reused) must make **every** core invalidate its I-cache
  for the range (2.5.6): plan an IPI-driven `kw_arch_sync_code_all()` or restrict the I-cache
  to firmware code and keep the module RAM non-cacheable.
- D-cache with more than one core: either leave it off (simplest, and what the size budget
  suggests) or enable the MPU on every core with a Shareable/non-cacheable region covering
  all kernel-shared RAM, all DMA buffers **and the stacks of every thread that is allowed to
  migrate** (2.5.5). After that little writable data is left that may be cached, so the
  honest default for an SMP M7 build is "I-cache on, D-cache off". Document this as a hard
  rule of the M7 SMP configuration; the default memory map (MPU off) makes all RAM
  write-back cacheable and non-shareable.
- `kw_dma_map()/unmap()` on M7: map-to-device = clean; map-from-device = invalidate (or
  clean+invalidate) before, invalidate again at unmap; require buffers aligned to and padded
  to 32 bytes (`KW_ARCH_CACHE_LINE`), or allocate them from the non-cacheable region and make
  map/unmap no-ops. A DMB/DSB before starting the DMA on all cores.
- eMMC host drivers that DMA straight into a module/firmware load area must also invalidate
  the I-cache for that range.

### 3.6 Code loaded into RAM (firmware by BL0/BL1, modules by the loader)

- After the copy and before the first call: DSB; ISB on every core kind; plus `sync_code()`
  on M7 (2.6.4). Call targets stored in import slots / entry pointers need bit 0 set.
- Import veneers per CPU kind [T]: ARMv7-M `ldr.w pc, [pc, #slot]` = 4 bytes;
  ARMv6-M has no load-to-PC and no way to load r12 directly, so the argument-preserving form
  is `push {r0}; ldr r0, slot; mov ip, r0; pop {r0}; bx ip` = 10 bytes (+2 pad). It uses 4
  bytes of the caller's stack for a moment and corrupts only r12, which the AAPCS allows.
- Thumb-1 branch ranges limit position-independent module code: conditional +/-256 bytes,
  unconditional +/-2 KB, BL +/-16 MB; constants come from literal pools.
- All image/header parsing must be alignment-safe on v6-M (byte access or memcpy): an
  unaligned word load is a HardFault there. Setting CCR.UNALIGN_TRP = 1 in M3 debug builds
  finds such code early.

### 3.7 Vector table for RAM-loaded firmware

- M0: no VTOR. The ROM (BL0) owns the table at 0; it must forward every exception to a
  handler table in RAM (or the SoC remaps RAM to 0: unknown). Forwarding costs a few
  instructions per exception and must preserve LR/EXC_RETURN and r4-r11.
- M0+: probe VTOR (write all ones to TBLOFF, read back) and use it when present; table
  aligned to 256 bytes.
- v7-M: write VTOR, then DSB; table aligned to max(128 bytes, next power of two of the table
  size). On M7 with caches, a RAM table in cacheable memory is "self-modifying code".

### 3.8 MPU and user isolation (`KW_CFG_USERSPACE`)

- Not available on Cortex-M0; optional hardware on M0+; needs `MPU_TYPE.DREGION != 0`.
  Refuse the option at build time for M0 and check MPU_TYPE at start elsewhere.
- Scheme: `MPU_CTRL = ENABLE | PRIVDEFENA` (kernel needs no regions), 2-4 per-thread regions
  rewritten in PendSV with RBAR.VALID (2 words per region; one 8-word STM on v7-M), disabled
  for privileged threads. Program every region's RASR before enabling the MPU.
- Module memory layout must be MPU-friendly: text+rodata and data+bss each in a
  power-of-two, size-aligned block (SRD for 1/8 steps); minimum granularity 32 bytes on v7-M,
  256-byte regions with 32-byte sub-regions on M0+.
- System calls: `svc #n` (n = 8-bit immediate read at stacked PC - 2, or pass the id in a
  register to avoid reading code memory), arguments in the stacked r0-r3, result written to
  the stacked r0. Start with handler-mode dispatch for non-blocking calls; blocking calls
  need the privileged-thread continuation and a per-thread privileged stack (RAM cost).
- On v6-M a user fault is an anonymous HardFault: the kill-thread policy must work from
  EXC_RETURN bit 3 (thread) and CONTROL.nPRIV alone.
- With isolation off nothing of this may be linked in: threads stay privileged (nPRIV = 0),
  no SVC veneers, MPU untouched except the optional stack guard.

### 3.9 Size notes for BL0 (16 KB on Cortex-M0)

- Avoid 64-bit division (576 bytes) and, if possible, 32-bit division/modulo (288 bytes,
  once) in BL0; `uint64` multiply costs 100 bytes. The current `kw_port_time_us()` style
  (64-bit multiply and divide) is not for BL0.
- Barriers and MRS/MSR are 4 bytes each; keep interrupt lock/unlock out of line on M0 if
  call sites are many (6 + 4 bytes inline versus a 4-byte BL each).
- LDM/STM/PUSH/POP must not touch device registers on any core (restart on v6-M, restart
  inside IT blocks on v7-M): the register access library must use single-word accesses.

### 3.10 Existing code versus the manuals (kw-rtos/port/armv7m)

| Place | Observation |
|---|---|
| kw_port.h:19-20, 30, 32 | `isb` after raising BASEPRI is unnecessary; `basepri_max` is safer for nesting; M7 r0p0/r0p1 erratum unhandled (2.6.3). |
| kw_port.c:67 | OR-ing 0xFFFF0000 into SHPR3 is correct on every core (PendSV, SysTick lowest; low bits RAZ/WI). Must stay a word access and stay before SysTick/IRQ enabling (v6-M: changing an enabled exception's priority is UNPREDICTABLE). |
| kw_port.c:68-70 | RVR, CVR, CSR order matches the required SysTick start sequence. SysTick is optional on M0/M0+: the tick source must be replaceable by a board timer. |
| kw_port.c:74 | SHCSR fault enables: v7-M only. |
| kw_port.c:76-77 | DEMCR/DWT writes: v7-M only; check DWT_CTRL.NOCYCCNT (bit 25) before trusting CYCCNT. Not allowed on v6-M. |
| kw_port.c:81, 152-161 | MPU guard values are correct for PMSAv7; 32-byte region impossible on M0+ (2.7.3). |
| kw_port.c:107-118 | PendSV: correct for v7-M without FP. Ignores EXC_RETURN bit 4, so it is wrong the moment any thread sets CONTROL.FPCA. |
| kw_port.c:121-136 | Idle: WFI under PRIMASK is architecturally fine; add DSB before WFI. |
| kw_port.c:189-193 | `exc_return & 8` = thread mode: correct. `frame_valid` tests MSTKERR (bit 4) and STKERR (bit 12): correct; with FP also consider MLSPERR (5) / LSPERR (13). `f.sp = frame + 32` ignores the aligner (xPSR bit 9) and extended frames. |
| kw_port.c:220-235 | Fault entry uses `tst lr,#4` + IT: v7-M only. `b kw_port_fault` is fine on v7-M (B.W), out of range on Thumb-1. |
| kw_port.c:4-6 comment | Matches 2.9: LDREX/STREX across cores needs a global monitor. Add: and the RAM must not be privately cached (M7). |

---

## 4. Open questions / unverified items

1. **Cortex-M7 erratum 837070 (BASEPRI)**: not confirmed in an Arm document (errata notice
   URL returned 404). Known only from search summaries and FreeRTOS's r0p1 port [V2].
2. **EXREQ/EXRESP behaviour on M3/M4**: signal names are [V] (old r1p1 TRM); when EXREQ is
   asserted and the polarity/meaning of EXRESP, and what STREX returns with no monitor
   fitted, are UNKNOWN from public documents. On the M7 it is documented (BusFault).
3. **Does the target SoC have a global exclusive monitor**, and over which RAM? Board fact;
   decides whether the NATIVE atomic backend is usable on multi-core v7-M parts at all.
4. **Are the target M7 cores built with caches, TCMs, an FPU, 8 or 16 MPU regions?** All are
   implementation options (M7TRM T1-1). Are M0+ parts built with MPU / unprivileged
   extension / VTOR / SysTick? Read MPU_TYPE, probe VTOR, CTR, CLIDR, MVFR0 at bring-up.
5. **Bus-level write buffers** between cores and shared RAM (they defeat DMB-based ordering
   for the software lock) and any SoC "program cache": board facts.
6. Cortex-M4 specifics taken from memory or by analogy with the M3 (local-only exclusive
   monitor, DWT contents): [M]. The Cortex-M4 TRM (DDI 0439) was not fetched.
7. Cortex-M0 and M0+ TRMs not fetched: per-core option lists come from the generic user
   guides only. "M0/M0+ have no FPU / no cache" for M0/M0+/M3 is from AN321 s3.6 (cache) and
   from the absence of any FP chapter (FPU) [A].
8. M7 FPU version name (FPv5) is [M]; the single/double option is [V] (M7TRM T1-1).
9. The M7 generic user guide used is issue B (2015); issue C exists and was not compared.
10. V6M Appendix D3.6.1 lists SCR (0xE000ED10) as reserved in ARMv6-M while V6M B3.2.7
    defines it: unresolved inconsistency inside the manual.
11. DHT0008A's sentence that a STREX to an unmonitored Shareable region fails "returning 0"
    contradicts the 0 = success convention: treat as a documentation error.
12. PPB registers being per-core in a multi-core Cortex-M SoC, and the absence of any
    architectural core-id register or inter-processor interrupt, are [A]/[M] (nothing in the
    SCS tables I read provides one).
13. All candidate assembly in this file is **assembled only** [T]; none of it has been
    executed on hardware or in an emulator. The v6-M and FP sequences need a test (the
    planned ARMv6-M instruction simulator can cover the v6-M one).
14. Interrupt-latency cycle counts per core were not looked up; none is quoted here.
15. Zephyr and CMSIS/FreeRTOS facts are [V2] (seen only through the fetch tool's model).
