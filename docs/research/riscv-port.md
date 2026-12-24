# RISC-V (RV32, machine mode, microcontroller class): facts for the kw-rtos port and for relocatable loadable modules

Phase "Research", topic `riscv-port`. Written 2026-12-23.
Reader: the engineers/agents who will design and write `arch/riscv/`, the CLINT timer driver, the
RISC-V side of the module packer/loader and the RISC-V toolchain file, without redoing this reading.

Nothing here was compiled or executed: **no RISC-V compiler, assembler, linker or emulator exists on
this machine.** Every statement about what a toolchain *does* comes from reading its documentation or
its source text, never from running it. Statements that still need a real toolchain are collected in
section 4.

## 0. Tags and citation keys

| Tag | Meaning |
|---|---|
| **[V key]** | Read by me in this session in the raw text of the named source (fetched with `curl`, read as text; PDFs converted with macOS PDFKit). `key` is the source key of section 1, followed by a file / section / rule name. |
| **[A]** | My own analysis, arithmetic or design derived from [V] facts. Not stated by a source. |
| **[M]** | From memory only, not confirmed in a source this session. Treat as unverified. |
| **[R]** | Read in the kw-rtos repository (branch `feature/kw-rtos-restructure`, baseline `b9f68d3`) this session. |
| **UNKNOWN / UNVERIFIED** | Looked for and not found, or could not be confirmed. |

No summarising fetch tool was used for any [V] fact. GPL-licensed sources (GCC, binutils, Linux,
U-Boot) were read for behaviour only; nothing from them is reproduced; all code sketches below are mine.

Rule names such as `mstatus_xret_op` are the normative-rule anchors (`[#norm:...]`) that the current
ISA manual sources carry; they are stable search keys inside the cited file.

## 1. Sources actually fetched

All fetched 2026-12-23. Local copies lived only in the session scratch directory (not kept).

| Key | Document | Version / state | URL (as fetched) | What was read |
|---|---|---|---|---|
| **P** | The RISC-V Instruction Set Manual, Volume II: Privileged Architecture (AsciiDoc sources) | repository `riscv/riscv-isa-manual` commit `2c955229b05f39d2dd4762eb2d96d3b7e4051f75` (2026-12-21). Preface: Machine ISA **1.13**, Smepmp 1.0, Smrnmi 1.0, Smdbltrp 1.0, all ratified; working text after release 20260120 | `https://raw.githubusercontent.com/riscv/riscv-isa-manual/2c955229b05f39d2dd4762eb2d96d3b7e4051f75/src/priv/` + `machine.adoc`, `csrs.adoc`, `preface.adoc`, `insns.adoc`, `smepmp.adoc`, `smrnmi.adoc`, and the figure sources `images/wavedrom/{mstatusreg-rv321,mstatushreg,mseccfg,trap-return,wfi,mm-env-call}.edn`, `images/bytefield/{mtvec,mipreg-standard,miereg-standard,mcausereg,pmpcfg,pmp-rv32,pmpaddr-rv32,counteren,counterinh,mnstatus,priv-instr-set}.edn` | `machine.adoc`: misa, mhartid, mstatus (privilege stack, double trap, MPRV, TW, FS), mtvec, medeleg/mideleg, mip/mie, counters, mscratch, mepc, mcause (+ both tables), mtval, mtime/mtimecmp, ECALL/EBREAK, xRET, WFI, reset, NMI, PMP: all read in full. `csrs.adoc`: address conventions, machine CSR table, field kinds. Bit positions come from the figure source files (they list fields LSB first). |
| **U** | The RISC-V Instruction Set Manual, Volume I: Unprivileged Architecture | same commit; preface: RV32I 2.1, RV32E 2.0, RVWMO 2.0, Zifencei 2.0, Zicsr 2.0, A 2.1, Zalrsc 1.0, Zaamo 1.0, Zihintpause 2.0 | same base URL, `src/unpriv/` + `rv32.adoc`, `rv32e.adoc`, `zicsr.adoc`, `zifencei.adoc`, `a-st-ext.adoc`, `zalrsc.adoc`, `zaamo.adoc`, `rvwmo.adoc` (intro), `ztso.adoc`, `zihintpause.adoc`, `zicntr.adoc`, `zc.adoc`, `zce.adoc`, `zcmp.adoc` (trap text only), `rv-32-64g.adoc` (encodings), `intro.adoc` (IALIGN, instruction length), `preface.adoc`; `src/profiles/rvi20.adoc` | as listed |
| **ABI** | RISC-V ABIs Specification (psABI) | repository `riscv-non-isa/riscv-elf-psabi-doc` commit `96c634b21f81bc5c970482251618549ad466c1ba` (2026-12-22, "draft release 20261222") | `https://raw.githubusercontent.com/riscv-non-isa/riscv-elf-psabi-doc/96c634b21f81bc5c970482251618549ad466c1ba/` + `riscv-cc.adoc`, `riscv-elf.adoc`, `riscv-atomic.adoc`, `riscv-dwarf.adoc` | `riscv-cc`: register convention, integer convention, ILP32E, named ABIs, type sizes, va_list. `riscv-elf`: code models, e_flags, relocation table (complete), calculation/field symbols, absolute/PC-relative/GOT/PLT/call sections, R_RISCV_ALIGN, attributes, relaxation types up to compressed LUI. `riscv-atomic`: complete. |
| **ACL** | RISC-V Advanced Core Local Interruptor Specification | **1.0-rc4, "Draft state"**, dated 2022-01-10; repository now `riscvarchive/riscv-aclint` (the old `riscv/riscv-aclint` URL redirects there), last commit `4e570bfd` (2022-01-14) | `https://raw.githubusercontent.com/riscvarchive/riscv-aclint/main/riscv-aclint.adoc` | complete |
| **PLIC** | RISC-V Platform-Level Interrupt Controller Specification | **1.0.0, Ratified**, 3/2023; `riscv/riscv-plic-spec` commit `f8ec1b7e` (2023-03-12) | `https://raw.githubusercontent.com/riscv/riscv-plic-spec/master/riscv-plic.adoc` | complete |
| **CLIC9** | Core-Local Interrupt Controller (CLIC) RISC-V Privileged Architecture Extensions | tag `v0.9` of `riscv/riscv-fast-interrupt`; header says "under development" | `https://raw.githubusercontent.com/riscv/riscv-fast-interrupt/v0.9/src/clic.adoc` | background, overview, CSR list, mtvec mode section |
| **ACLIC** | Advanced Core-Local Interrupt Controller (ACLIC) RISC-V Privileged Architecture Extensions | `riscv/riscv-fast-interrupt` master commit `462e9402` (2026-11-26); header says "Stable state" (not ratified) | `https://raw.githubusercontent.com/riscv/riscv-fast-interrupt/462e9402828fbf9d801e9a329706f81bd85d9428/src/aclic.adoc` | introduction and section list only |
| **E31** | SiFive E31 Core Complex Manual | v1p2, 2017-10-11 | `https://static.dev.sifive.com/E31-RISCVCoreIP.pdf` (PDF, 44 pages) | chapters 1, 6 (interrupts), 7 (PLIC), 8 (CLINT), 9 (PMP) |
| **FE310** | SiFive FE310-G000 Manual | v2p3, 2017-10-11 | `https://static.dev.sifive.com/FE310-G000.pdf` (PDF, 95 pages) | core description, CLINT chapter |
| **FU540** | SiFive FU540-C000 Manual | v1p0, 2018-04-06 | `https://static.dev.sifive.com/FU540-C000-v1.0.pdf` (PDF, 144 pages) | chapters 8-10 (interrupts, CLINT table 36 with five harts, PLIC table 37) |
| **GCCDOC** | Using the GNU Compiler Collection (online manual of GCC trunk) | fetched 2026-12-23 | `https://gcc.gnu.org/onlinedocs/gcc/RISC-V-Options.html`, `.../_005f_005fatomic-Builtins.html`, `.../Link-Options.html`, `.../Code-Gen-Options.html` | the option entries quoted below |
| **GCCWIKI** | GCC wiki, "Atomic/GCCMM/LIbrary" (external library interface of `__atomic`) | wiki page, raw text | `https://gcc.gnu.org/wiki/Atomic/GCCMM/LIbrary?action=raw` | complete |
| **GCCSRC** | GCC source, trunk **17.0.0** at commit `3f681a69` (2026-12-23), GitHub mirror `gcc-mirror/gcc` (GPL: behaviour only) | — | `https://raw.githubusercontent.com/gcc-mirror/gcc/master/` + `gcc/config/riscv/{sync.md,sync-rvwmo.md,elf.h,linux.h,riscv.h,riscv.opt,riscv-c.cc,t-elf-multilib}`, `gcc/{optabs.cc,builtins.cc}`, `libgcc/config/riscv/{save-restore.S,t-elf}` | the parts named in the text |
| **BFD** | GNU binutils source, trunk (`BFD_VERSION` 2.47.50), sourceware gitweb HEAD (GPL: behaviour only) | — | `https://sourceware.org/git/?p=binutils-gdb.git;a=blob_plain;hb=HEAD;f=` + `bfd/elfnn-riscv.c`, `include/elf/riscv.h`, `ld/emulparams/elf32lriscv-defs.sh`, `gas/doc/c-riscv.texi` | PLT generation, `riscv_zero_pcrel_hi_reloc`, relaxation functions and their selection, relocation numbering, assembler options/directives |
| **TC** | RISC-V Toolchain Conventions | `riscv-non-isa/riscv-toolchain-conventions` main, commit `d10a24bb` (2026-12-15) | `https://raw.githubusercontent.com/riscv-non-isa/riscv-toolchain-conventions/main/src/toolchain-conventions.adoc` | triplets, -march/-mabi/-mcmodel, stack alignment, save/restore, linker options |
| **CAPI** | RISC-V C API Specification | `riscv-non-isa/riscv-c-api-doc` main, commit `a326b730` (2026-12-16) | `https://raw.githubusercontent.com/riscv-non-isa/riscv-c-api-doc/main/src/c-api.adoc` | preprocessor macros, `interrupt` / `naked` attributes |
| **OSBI** | OpenSBI (BSD-2-Clause), master | — | `https://raw.githubusercontent.com/riscv-software-src/opensbi/master/` + `Makefile`, `firmware/fw_base.S` | PIE build flags, relocation loop |
| **UBOOT** | U-Boot master (GPL: behaviour only) | — | `https://raw.githubusercontent.com/u-boot/u-boot/master/arch/riscv/` + `config.mk`, `Makefile`, `cpu/start.S` | PIE flags, self-relocation |
| **LNX** | Linux master `arch/riscv/Makefile` (GPL: behaviour only) | — | `https://raw.githubusercontent.com/torvalds/linux/master/arch/riscv/Makefile` | module and relocatable-kernel flags |
| **ZEP** | Zephyr main (Apache-2.0) | — | `https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/main/` + `arch/riscv/core/{isr.S,switch.S,elf.c,pmp.c}`, `include/zephyr/arch/riscv/syscall.h`, `cmake/compiler/gcc/target_riscv.cmake`, `arch/riscv/Kconfig` | structure of trap entry / switch, LLEXT relocation list and flags, PMP stack guard technique, system-call registers |
| **MAN** | Linux man-pages, syscall(2) | — | `https://man7.org/linux/man-pages/man2/syscall.2.html` | the two per-architecture tables |
| **SBI** | RISC-V Supervisor Binary Interface Specification, chapter "Binary Encoding" | `riscv-non-isa/riscv-sbi-doc` master | `https://raw.githubusercontent.com/riscv-non-isa/riscv-sbi-doc/master/src/binary-encoding.adoc` | calling convention list |
| **IBEX** | lowRISC Ibex documentation (master) | — | `https://raw.githubusercontent.com/lowRISC/ibex/master/doc/` + `01_overview/compliance.rst`, `03_reference/{exception_interrupts,pmp,cs_registers}.rst` | ISA list, modes, interrupts, mtvec, PMP |
| **HZ3** | Hazard3 `Readme.md` (branch `stable`) | — | `https://raw.githubusercontent.com/Wren6991/Hazard3/stable/Readme.md` | feature list, toolchain build note |
| **CV32** | OpenHW CV32E40P documentation, `intro.rst` | master | `https://raw.githubusercontent.com/openhwgroup/cv32e40p/master/docs/source/intro.rst` | ISA list, removed features |

Not fetched / not found:

- No SiFive "CLINT specification" as a stand-alone document; the three SiFive manuals above are the CLINT sources.
- The GitHub REST API became rate-limited part-way; commit ids after that point were taken from the repositories' Atom feeds. `riscv-sbi-doc`, OpenSBI, U-Boot, Linux, Zephyr, Ibex, Hazard3, CV32E40P files were fetched from the default branch without recording a commit id.
- Arm documents were not consulted for this topic. Every statement about Cortex-M in section 2.17 is [M].

## 2. Findings

### 2.1 Machine-level CSRs a small M-mode kernel touches

CSR address rule: bits 11:10 = `11` means read-only, bits 9:8 = lowest privilege that may access. Access
without privilege, or a write to a read-only CSR, raises illegal-instruction. Access to a non-existent
CSR is "reserved" by the spec [V P csrs.adoc rules `Zicsr_rw`, `Zicsr_access`, `Zicsr_illegal_mode`,
`Zicsr_illegal_acc`, `Zicsr_nonexistent_rsv`]; that real cores answer it with an illegal-instruction trap is [M].

| CSR | Addr | Width (RV32) | Content and bit positions | Source |
|---|---|---|---|---|
| `mstatus` | 0x300 | 32 | bit 1 SIE, **bit 3 MIE**, bit 5 SPIE, bit 6 UBE, **bit 7 MPIE**, bit 8 SPP, bits 10:9 VS, **bits 12:11 MPP**, **bits 14:13 FS**, bits 16:15 XS, **bit 17 MPRV**, bit 18 SUM, bit 19 MXR, bit 20 TVM, **bit 21 TW**, bit 22 TSR, bit 23 SPELP, bit 24 SDT, bits 30:25 WPRI, bit 31 SD; bits 0, 2, 4 WPRI | [V P csrs.adoc table; `images/wavedrom/mstatusreg-rv321.edn`] |
| `mstatush` | 0x310 | 32, RV32 only | bit 4 SBE, bit 5 MBE, bit 6 GVA, bit 7 MPV, bit 9 MPELP, **bit 10 MDT**, rest WPRI | [V P `mstatushreg.edn`, rule `mstatush_sz_acc`] |
| `misa` | 0x301 | 32 | bits 31:30 MXL (1 = 32-bit, 2 = 64-bit); bits 25:0 one bit per letter: bit 0 A, 1 B, 2 C, 3 D, 4 E, 5 F, 7 H, 8 I, 12 M, 16 Q, 18 S, 20 U, 21 V, 23 X. **May read as zero** (then use another discovery method). E always reads as the complement of I. A set bit means "implemented", a clear bit does not prove absence. | [V P machine.adoc "Machine ISA", tables `misa_mxl_enc`, `misa_extensions_enc_tbl`, rules `misa_csr_implemented`, `misa_e_not_i`] |
| `medeleg` / `mideleg` | 0x302 / 0x303 | — | Exist only in harts with S-mode ("should not exist" otherwise). An M/U-only kernel must not touch them. | [V P rule `medeleg_mideleg_omit_wo_s_mode`] |
| `mie` | 0x304 | 32 | **bit 3 MSIE, bit 7 MTIE, bit 11 MEIE**; bit 1 SSIE, 5 STIE, 9 SEIE, 13 LCOFIE; bits 15:0 standard, bits 16 and up "for platform use" (local/fast interrupts) | [V P `miereg-standard.edn`, rule `mip_mie_enc_txt`] |
| `mip` | 0x344 | 32 | same positions: **bit 3 MSIP, bit 7 MTIP, bit 11 MEIP**. All three are **read-only** in `mip`: MSIP is changed through the memory-mapped `msip`, MTIP by writing `mtimecmp`, MEIP by the external interrupt controller. | [V P `mipreg-standard.edn`, rules `mip_msip_rdonly`, `mip_mtip_rdonly`, `mip_meip_rdonly`] |
| `mtvec` | 0x305 | 32 | bits 31:2 BASE (address bits 31:2, low two address bits are zero), bits 1:0 MODE: 0 Direct (every trap to BASE), 1 Vectored (exceptions to BASE, interrupt *n* to BASE + 4·n), 2 and 3 reserved. WARL, may even be read-only; Vectored may demand coarser BASE alignment. | [V P "Machine Trap-Vector Base-Address", table `mtvec_mode_enc`, rules `mtvec_base_align_4b`, `mtvec_base_align_func_mode`, `mtvec_rdonly`] |
| `mcounteren` | 0x306 | 32 | bit 0 CY, bit 1 TM, bit 2 IR, bits 31:3 HPMn. Exists only in harts with U-mode. | [V P `counteren.edn`, rule `mcounteren_presence`] |
| `mcountinhibit` | 0x320 | 32 | bit 0 CY, bit 2 IR, bits 31:3 HPMn (bit 1 is zero). Setting CY stops `mcycle`. | [V P `counterinh.edn`, rule `mcountinhibit_clear_op`] |
| `mscratch` | 0x340 | 32 | free read/write register for M-mode; mandatory. Intended to hold a pointer to hart-local M-mode context and to be swapped with a user register at trap entry. | [V P "Machine Scratch", rule `mscratch_sz_acc`] |
| `mepc` | 0x341 | 32 | address of the interrupted / faulting instruction. Bit 0 always zero; bits 1:0 always zero when only IALIGN = 32 is supported. Written only by trap entry (or by software). | [V P rules `mepc_align`, `mepc_op`] |
| `mcause` | 0x342 | 32 | **bit 31 Interrupt**, bits 30:0 Exception Code (WLRL). | [V P `mcausereg.edn`, rule `mcause_intr_op`] |
| `mtval` | 0x343 | 32 | zero, or faulting address (misaligned / access-fault / breakpoint), or the faulting instruction bits (illegal instruction). Which exceptions set it is platform-defined; it may be read-only zero. | [V P "Machine Trap Value", rules `mtval_op`, `mtval_rdonly0`, `mtval_vaddr_wr_faulting_addr`, `mtval_instr_bits_lead_in`] |
| `menvcfg` / `menvcfgh` | 0x30A / 0x31A | — | not needed by a minimal M-mode kernel | [V P csrs.adoc table] |
| `mseccfg` / `mseccfgh` | 0x747 / 0x757 | — | Smepmp: bit 0 MML, bit 1 MMWP, bit 2 RLB | [V P `mseccfg.edn`] |
| `pmpcfg0..15` | 0x3A0..0x3AF | 32 | RV32: four 8-bit entry configs per CSR; `pmpcfg0` = pmp0cfg (bits 7:0) .. pmp3cfg (bits 31:24); `pmpcfg1` = entries 4..7, and so on. (On RV64 the odd-numbered ones are illegal.) | [V P `pmp-rv32.edn`, rules `pmp_cfg_rv32_layout`, `pmp_cfg_rv64_illegal`] |
| `pmpaddr0..63` | 0x3B0..0x3EF | 32 | bits 33:2 of a 34-bit physical address | [V P `pmpaddr-rv32.edn`, rule `pmp_addr_encoding`] |
| `mcycle` / `mcycleh` | 0xB00 / 0xB80 | 64 total | clock cycles of the core, arbitrary value after reset, writable, may be shared by harts of one core | [V P rules `mcycle_op`, `mcycle_minstret_rst`, `mcycle_shared`] |
| `minstret` / `minstreth` | 0xB02 / 0xB82 | 64 total | retired instructions | [V P rule `minstret_op`] |
| `mvendorid`, `marchid`, `mimpid` | 0xF11, 0xF12, 0xF13 | 32 | identification; may read 0 | [V P csrs.adoc] |
| `mhartid` | 0xF14 | 32 | hart id, read-only, mandatory. Ids are unique, **one hart has id 0, ids need not be contiguous**. | [V P rules `mhartid_sz_acc_op`, `mhartid_one_is_zero`, `mhartid_unique`] |
| `mnscratch`, `mnepc`, `mncause`, `mnstatus` | 0x740, 0x741, 0x742, 0x744 | 32 | Smrnmi only. `mnstatus` bit 3 = NMIE, bits 12:11 = MNPP. | [V P csrs.adoc; `mnstatus.edn`] |
| `cycle`, `time`, `instret` (+`h` at 0xC80..) | 0xC00, 0xC01, 0xC02 | — | user-level read-only shadows; `time` shadows the memory-mapped `mtime` | [V P csrs.adoc; rule `time_op_rdonly`] |

Field kinds: **WPRI** = preserve on write, ignore on read; **WLRL** = write only legal values; **WARL** = any
value may be written, a legal value is read back (so "write then read back" is the probing method).
[V P csrs.adoc "CSR Field Specifications"]

CSR instructions (extension Zicsr): `csrrw`, `csrrs`, `csrrc` and the immediate forms `csrrwi`, `csrrsi`,
`csrrci` with a 5-bit zero-extended immediate. Each is one atomic read-modify-write of one CSR. `csrrs`/`csrrc`
with `rs1 = x0` (or immediate 0) do not write at all. [V U zicsr.adoc rules `csrrw_op`, `csrrs_op`, `csrrc_op`,
`csrrwi_csrrsi_csrrci_ops`, table `csrsideeffects`]

Consequence [A]: `csrrci a0, mstatus, 8` saves the old `mstatus` and clears MIE in one instruction (MIE is bit 3,
value 8 fits the 5-bit immediate); `csrrsi`/`csrs` with the saved bit restores it. The priv spec notes that the
xIE bits were placed low exactly for this [V P note in "Privilege and Global Interrupt-Enable Stack"].
MSIE (bit 3) is reachable with an immediate too; MTIE (0x80) and MEIE (0x800) are not: they need a register operand.

### 2.2 Traps: entry, return, causes, vectors

**Trap entry into M-mode** (from privilege `y`): `MPIE := MIE; MIE := 0; MPP := y`; `mepc` := address of the
interrupted or faulting instruction; `mcause` := cause; `mtval` := zero or datum; `pc` := `mtvec` target.
Nothing else is saved; no stack is switched; no register is touched.
[V P rules `mstatus_xpie_xie_xpp_trap_op`, `mepc_op`, `mcause_op`, `mtval_op`, `mtvec_mode_direct_op`, `mtvec_mode_vectored_op`]

**MRET**: `MIE := MPIE; privilege := MPP; MPIE := 1; MPP := least-privileged supported mode (U if U-mode exists,
else M)`; if the new privilege is not M, `MPRV := 0`; `pc := mepc`. MRET is always provided.
[V P rules `mstatus_xret_op`, `xret_op`, `mret_presence`]

- MRET **may or may not clear an LR reservation**; a trap handler that needs it cleared must do a dummy SC
  itself. [V P rule `xret_clr_lr_resv`]
- An interrupt *i* traps to M-mode when (a) current mode is M and `mstatus.MIE` = 1, or current mode is lower
  than M (then MIE does not matter); and (b) bit *i* is set in both `mip` and `mie`; and (c) not delegated.
  The condition is re-evaluated "immediately" after an xRET and after an explicit write to `mip`, `mie`,
  `mstatus` or `mideleg`; otherwise only "in a bounded amount of time". [V P rules `intr_mip_mie_op`,
  `intr_mip_mie_bounded_time`, `intr_mip_mie_xret_csrwr`]
- Fixed priority of simultaneous M-mode interrupts: **MEI, then MSI, then MTI** (then SEI, SSI, STI, LCOFI).
  Platform interrupts (bits 16 and up) have platform-defined priority, "typically" the highest.
  [V P rule `intr_m_mode_pri` and its note]
- There is **no hardware nesting or priority threshold** in this basic scheme: MIE is the only global gate, and
  it is cleared on entry. Nesting means the handler sets MIE again after saving `mepc`/`mstatus`. [A from the above]
- A trap taken while the handler is still saving `mepc`/`mcause` overwrites them (this is the "double trap"
  problem the spec describes). The handler must not fault or enable interrupts in that phase.
  [V P notes in "Privilege ... Stack" and "Double Trap Control"]

**`mcause` values** [V P table `mcause_exccode_enc_img`; "0x8000_0007" example also in V E31 s6.3.4]:

| Interrupt bit | Code | Meaning | `mcause` on RV32 |
|---|---|---|---|
| 1 | 3 | Machine software interrupt | 0x80000003 |
| 1 | 7 | Machine timer interrupt | 0x80000007 |
| 1 | 11 | Machine external interrupt | 0x8000000B |
| 1 | 1 / 5 / 9 | Supervisor software / timer / external | — |
| 1 | 13 | Counter-overflow interrupt | — |
| 1 | ≥16 | platform use (local interrupts) | — |
| 0 | 0 | Instruction address misaligned | 0 |
| 0 | 1 | Instruction access fault | 1 |
| 0 | 2 | Illegal instruction | 2 |
| 0 | 3 | Breakpoint | 3 |
| 0 | 4 | Load address misaligned | 4 |
| 0 | 5 | Load access fault | 5 |
| 0 | 6 | Store/AMO address misaligned | 6 |
| 0 | 7 | Store/AMO access fault | 7 |
| 0 | 8 | Environment call from U-mode | 8 |
| 0 | 9 | Environment call from S-mode | 9 |
| 0 | 11 | Environment call from M-mode | 11 |
| 0 | 12 / 13 / 15 | Instruction / load / store page fault | — |
| 0 | 16 | Double trap | 16 |
| 0 | 18 | Software check | 18 |
| 0 | 19 | Hardware error | 19 |
| 0 | 24-31, 48-63 | custom | — |

Notes on causes:

- LR counts as a load, SC and AMO as stores, for the cause number. [V P rules `mcause_exccode_ld_ldrsv`, `mcause_exccode_st_sc_amo`]
- Instruction-address-misaligned is raised by the *jump/branch* with a misaligned target, and cannot occur at
  all when IALIGN = 16 (C or Zca present). [V P note under `exc_priority`; V U rv32.adoc note after `jump_misaligned_exception`]
- Misaligned loads/stores: behaviour depends on the execution environment: may work, may trap with cause 4/6,
  or may raise an access fault instead. Aligned loads/stores never raise the misaligned exception and are
  atomic; misaligned ones might not be. [V U rv32.adoc rules `misaligned_ldst_exc_type`, `ldst_no_exc_aligned`, `ldst_atomicity_for_aligned`]
- ECALL and EBREAK set `mepc` to **their own address**, not the next instruction. They do not count as retired.
  [V P rules `ecall_ebreak_epc_value`, `ecall_ebreak_no_minstret_inc`] ECALL has no compressed form in Zca;
  EBREAK has (`c.ebreak`). [V U zca.adoc mentions only `c.ebreak`; "no c.ecall" is my reading of that list, [A]]
  A 32-bit instruction has its two lowest bits `11`; a 16-bit one has `00`, `01` or `10`
  [V U intro.adoc], which is how a handler finds the length of the instruction at `mepc`.
- GCC marks unreachable code with `ebreak` (cause 3). [V U rv32.adoc note in "Environment Call and Breakpoints"]
- Synchronous exception priority (highest first): instruction breakpoint, instruction access fault, illegal
  instruction, instruction address misaligned, ecall, ebreak, load/store breakpoint, then (optionally)
  misaligned, then access fault, then misaligned if not higher. [V P table `exc_priority`]

**Vectoring facts from real cores**:

| Core | `mtvec` behaviour | Source |
|---|---|---|
| SiFive E31 | Direct or Vectored; in Vectored mode BASE must be 128-byte aligned; 16 local interrupts at `mie`/`mip` bits 16..31 with codes 16..31, priority above MEI/MSI/MTI | [V E31 s6.3.2-6.4] |
| lowRISC Ibex | MODE is read-only **01 (always vectored)**, BASE always 256-byte aligned; exceptions go to BASE; 15 fast interrupts at 16..30, NMI at 31 | [V IBEX cs_registers.rst "mtvec", exception_interrupts.rst] |
| OpenHW CV32E40P | direct or vectored | [V CV32 intro.rst] |
| CLIC mode (draft) | MODE = `11` with bits 5:2 = 0 selects CLIC mode; BASE then 64-byte aligned; adds `mtvt` (0x307), `mnxti` (0x345), `mintstatus` (0xFB1), `mintthresh` (0x347), `mscratchcsw` (0x348), `mscratchcswl` (0x349); `mie`/`mip`/`mideleg` inactive | [V CLIC9 "CLIC CSRs", "New xtvec CSR Mode for CLIC"] |

**Reset state**: privilege = M; `mstatus.MIE` = 0 and `MPRV` = 0; `misa` = maximal set; `pc` = implementation-defined
reset vector; `mcause` = reset cause (0 if not distinguished); PMP A and L fields = 0 (unless the platform says
otherwise); no valid LR reservation; **everything else, including all `x` registers, `mtvec`, `mie`, is
UNSPECIFIED**. [V P "Reset" rules `m_mode_priv_at_reset`, `mstatus_mie_mprv_rst`, `pmp_a_l_rst`, `rst_other_state_unspec`]

**NMI**: jumps to an implementation-defined vector in M-mode regardless of enables, writes `mepc` and `mcause`
(so it can destroy the state of an M-mode handler in progress: the basic NMI is not resumable).
[V P "Non-Maskable Interrupts"] With **Smrnmi**, `mnstatus.NMIE` (bit 3) resets to **0 and while it is 0 all
interrupts are disabled**; software can set it but not clear it. [V P smrnmi.adoc rules `mnstatus_nmie_disable`,
`mnstatus_nmie_reset`, `mnstatus_nmie_set_clear`] Ibex implements this and its manual says software must execute
`csrsi mnstatus, 8` once after setting `mtvec`, or no interrupt is ever taken. [V IBEX exception_interrupts.rst]

**Smdbltrp** (optional): `mstatush.MDT` (bit 10 on RV32) resets to **1**; while MDT = 1, MIE cannot be set by a CSR
write; a trap while MDT = 1 is an "unexpected trap" (critical-error state unless Smrnmi can take it); MRET
clears MDT. [V P rules `mstatus_mdt_rst`, `mstatus_mie_set_mdt_0`, `trap_unexp_hndl_no_rnmi`, `mstatus_mdt_clr_mret_sret`]

### 2.3 Privileged instructions and encodings

| Instruction | Encoding | Size | Notes | Source |
|---|---|---|---|---|
| `ecall` | 0x00000073 | 4 | traps with cause 8 / 9 / 11 by current mode | [V U rv-32-64g.adoc listing; V P "Environment Call and Breakpoint"] |
| `ebreak` | 0x00100073 | 4 (2 as `c.ebreak`) | cause 3 unless a debugger takes it | same |
| `mret` | 0x30200073 | 4 | | [V P `priv-instr-set.edn`: funct7 0011000, rs2 00010] |
| `wfi` | 0x10500073 | 4 | | [V P same: funct7 0001000, rs2 00101] |
| `fence pred,succ` | `fm[31:28] PI[27] PO[26] PR[25] PW[24] SI[23] SO[22] SR[21] SW[20] rs1 000 rd 0001111` | 4 | `fence rw,rw` = 0x0330000F, `fence iorw,iorw` = 0x0FF0000F (hex values computed by me from the layout, [A]) | [V U `mem-order.edn`, listing lines for FENCE / FENCE.TSO] |
| `fence.i` | `imm12 rs1 001 rd 0001111`, standard software uses zeros: 0x0000100F ([A] computed) | 4 | needs Zifencei | [V U listing, zifencei.adoc] |
| `pause` | a `fence` with pred = W, succ = 0, fm = 0, rd = rs1 = x0 (0x0100000F, [A] computed) | 4 | Zihintpause; a pure hint | [V U zihintpause.adoc rule `pause_enc_fence`] |

Reserved fence settings must be executed as an ordinary fence by base implementations
[V U rv32.adoc rule `fence_unused_flds_rsv` and following text], so the `pause` encoding is harmless on a core
without Zihintpause ([A]; the *mnemonic* still needs `_zihintpause` in `-march` or a `.4byte`).

Sizes: all of the above and all CSR instructions are 4 bytes; none has a 16-bit form except `c.ebreak`. [M for
"no compressed CSR instruction"]

### 2.4 Calling convention (psABI) and what a context frame must hold

Registers [V ABI riscv-cc.adoc "Integer Register Convention", "Integer Calling Convention", "ILP32E Calling Convention"]:

| Reg | Name | Role | Preserved across calls | In ILP32E (RV32E) |
|---|---|---|---|---|
| x0 | zero | constant 0 | — | same |
| x1 | ra | return address | no | same |
| x2 | sp | stack pointer | yes | same |
| x3 | gp | global pointer | "unallocatable"; procedures should not modify it | same |
| x4 | tp | thread pointer | "unallocatable"; procedures should not modify it | same |
| x5-x7 | t0-t2 | temporaries (x5 is also the alternate link register) | no | same: the only temporaries |
| x8-x9 | s0-s1 | callee-saved (s0 = frame pointer if one is used) | yes | same: the only callee-saved |
| x10-x15 | a0-a5 | arguments; a0/a1 also return values | no | same: the only argument registers |
| x16-x17 | a6-a7 | arguments | no | do not exist |
| x18-x27 | s2-s11 | callee-saved | yes | do not exist |
| x28-x31 | t3-t6 | temporaries | no | do not exist |

- Stack grows down. **ILP32: `sp` is 16-byte aligned (128-bit) at procedure entry and must stay aligned during
  the whole procedure. ILP32E: only 4-byte (32-bit) alignment.** [V ABI riscv-cc.adoc; V TC "Specifying stack
  alignment"; V ABI attribute `Tag_RISCV_stack_align` default 16 / 4; V GCCSRC riscv.h `ABI_STACK_BOUNDARY`]
- A system that takes interrupts on the interrupted stack need not realign `sp` if all code follows the
  standard ABI. Data below `sp` may not be relied on (so an interrupt may push right below `sp`: there is no
  red zone). [V ABI riscv-cc.adoc, same section]
- 64-bit scalars use two registers, low half in the lower-numbered one; variadic 64-bit arguments use an
  *aligned* (even-numbered first) register pair. Aggregates over 8 bytes are passed by reference. [V ABI]
- Type sizes for ILP32 and ILP32E: int/long/pointer 4, long long 8 (alignment 8), `long double` 16 bytes
  (alignment 16, software quad precision). [V ABI "C/C++ Type Sizes and Alignments"]
- ILP32E is described by the psABI as "the current implementation in GCC ... may be subject to change", and
  by the GCC manual as "not well-specified at present". It cannot be combined with D. If an ILP32E program
  runs on a core that does have x16-x31 or f0-f31, those are plain temporaries. [V ABI "ILP32E Calling
  Convention"; V GCCDOC `-mabi`]
- Hard-float ABIs (ILP32F/ILP32D): fa0-fa7 arguments, fs0-fs11 callee-saved, the rest temporaries. Under the
  soft-float ABI (ILP32) on a core with F, **no** f register is preserved across calls. `fcsr` must be
  per-thread. [V ABI "Floating-Point Register Convention", "Hardware Floating-Point Calling Convention"]
- The psABI does not define a system-call convention. [V ABI "Calling Convention for System Calls"]
- Compiler-internal register uses to respect in hand-written stubs [V GCCSRC riscv.h]: x0-x4 are fixed
  registers (never allocated); t0 and t1 are the prologue/epilogue temporaries; **t2 is the static-chain
  register**; `-msave-restore` millicode `__riscv_save_N` / `__riscv_restore_N` is entered with **t0 as link
  register** and uses t1 internally [V GCCSRC libgcc save-restore.S; V TC "Save restore support"; the unprivileged
  spec also names x5 the alternate link register for exactly this, V U rv32.adoc].
- The standard PLT stub loads the target into **t3** and jumps with `jalr t1, t3` (t1 receives a link address
  for the lazy resolver) [V ABI "Procedure Linkage Table"]; t3 does not exist on RV32E, and GNU ld refuses to
  build a PLT for an RVE object ("RVE PLT generation not supported") [V BFD elfnn-riscv.c
  `riscv_make_plt_header` and the entry builders].

**What must be saved** [A, derived from the table]:

| Situation | Registers | Words (RV32I / ILP32) | Words (RV32E / ILP32E) |
|---|---|---|---|
| Interrupt that returns to the same thread and calls C | caller-saved: ra, t0-t6, a0-a7; plus `mepc` and `mstatus` only if the handler re-enables interrupts or may switch | 16 (+2) = 18 → 72 bytes, 80 after 16-byte rounding | ra, t0-t2, a0-a5 = 10 (+2) = 12 → 48 bytes |
| Preemptive switch (thread can be resumed anywhere) | all of x1, x5-x31 (28 registers; not x0, not sp, which is the frame address, not gp/tp, see below) + `mepc` + `mstatus` | 30 → 120 bytes, **128 bytes** after rounding (2 spare words) | x1, x5-x15 (12) + 2 = **14 words = 56 bytes** |
| Voluntary switch entered by a normal function call | callee-saved only: ra, sp, s0-s11 (the compiler already assumes everything else is destroyed by the call) | 13-14 words | ra, sp, s0, s1: 4-5 words |
| F extension present, thread uses FP | + f0-f31 and `fcsr` when `mstatus.FS` = Dirty | + 33 words (F) or + 65 words (D) | n/a |

- `gp` and `tp` are not thread state under this ABI (compiled code never writes them), so a kernel that owns
  both need not put them in the frame. [A from V ABI]
- For comparison [R]: the existing ARMv7-M port saves 16 words (8 by hardware, r4-r11 by PendSV) = 64 bytes per
  preempted thread (`port/armv7m/kw_port.c`, `kw_port_stack_init`). An RV32I thread costs twice that, an RV32E
  thread slightly less. [A]
- `mstatus.FS` (bits 14:13): 0 Off (FP instructions trap as illegal), 1 Initial, 2 Clean, 3 Dirty. Save only
  when Dirty, then set Clean; SD (bit 31) summarises "something is dirty". Implementations may report Dirty
  conservatively, or support only Off and Dirty. [V P "Extension Context Status", table `mstatus_fs_vs_xs_enc`,
  rules `mstatus_fs_vs_xs_off_op`, `mstatus_fs_imprecise`, `mstatus_fs_no_dirty_track`, `mstatus_sd_formula`]
- Zcmp (`cm.push`/`cm.pop`, optional, conflicts with Zcd): if a trap hits in the middle, `mepc` is the address
  of the instruction and the whole sequence is re-executed after return; whether an *interrupt* can split it is
  implementation-defined. The stack memory must be idempotent. [V U zcmp.adoc rule `Zcmp_trap` and the note after it]
  A trap handler written as above is compatible with that.

### 2.5 Context switch designs and "pend a switch"

What the kernel expects from the architecture layer today [R]:

- `kw_port_pend_switch()` is called with the kernel lock held and interrupts masked (thread or ISR context)
  from `resched_core()`; `kw_wait_commit()` then does `kw_unlock(key)` and carries the comment "the context
  switch happens here" before it reads `cur->wait_result` (`kernel/kw_kernel.c`). **The kernel therefore
  requires that a pended switch is taken exactly when interrupts are unmasked, before the next instruction of
  the thread.** ARMv7-M gives that with PendSV plus `isb`.
- The switch handler calls `void *kw_sched_swap(void *sp)` with the outgoing context completely saved at `sp`
  and resumes the returned context (`kernel/kw_internal.h`, `port/armv7m/kw_port.c` `PendSV_Handler`).

Mechanisms available on RISC-V:

| Mechanism | How | Does it meet "switch happens at unmask"? | Cost / requirement |
|---|---|---|---|
| **Switch at trap exit** | The common trap exit checks a per-hart "reschedule" flag after the C handler returns (only when returning to thread level), calls the scheduler with the saved frame, restores the returned frame, `mret`. | Covers every request made from an ISR. Nothing extra to pend. | No extra trap. This is what Zephyr does (`check_reschedule` → `z_get_next_switch_handle` → `z_riscv_switch`). [V ZEP isr.S] |
| **`ecall` from thread context** | In M-mode `ecall` traps synchronously with cause 11, **also when MIE = 0** (it is an exception, not an interrupt). Handler adds 4 to the saved `mepc` and goes to the trap-exit switch. | Yes, exactly at the instruction. Because it is synchronous it cannot be "pended" inside a critical section: it has to be executed at the unmask point. | One flag test where interrupts are unmasked, one trap. Base ISA only: works on every core. Zephyr has this as an option (`CONFIG_RISCV_ALWAYS_SWITCH_THROUGH_ECALL`, reason code `RV_ECALL_SCHEDULE` in t0), and adds 4 to `mepc` "because the ecall instruction is always 4 bytes". [V ZEP Kconfig, isr.S, syscall.h; V P rule `ecall_ebreak_epc_value`] |
| **Self software interrupt through `msip`** | Store 1 to this hart's own `msip`; handler stores 0 and switches. Latches while MIE = 0, like PendSV. | **Not guaranteed.** A change of the memory-mapped `msip` is reflected in `mip.MSIP` "eventually, but not necessarily immediately" [V P rule `msip_update_max_time`], so MIE may be set again before the interrupt is visible and the thread runs on. It becomes exact only if the pend routine waits until `mip` bit 3 reads 1, because the trap condition must be re-evaluated immediately after the CSR write that sets MIE [V P rule `intr_mip_mie_xret_csrwr`]. | Needs an MSWI/CLINT and a hart whose MSIP is not hard-wired to zero (allowed for single-hart systems [V P rule `mip_msip_mie_msie_maybe_rdonly0`]). Shares the line with IPIs. |
| **Direct call to a switch routine** | Thread code calls an assembly routine that saves callee-saved registers and `sp`, switches, returns in the new thread (Zephyr default: `z_riscv_switch(new, old)` saves ra, s0-s11 and sp in the thread structure, with a `fence rw,w` before publishing the hand-over word on SMP). | Yes, no trap at all. | Two context formats (trap frame and callee-saved block), or a synthetic full frame; the scheduler must be callable from thread level. [V ZEP switch.S] |

Design that fits `kw_sched_swap()` with one frame format and the least assembly [A, a proposal; not compiled]:

- **Per-hart pointer in `tp` (x4).** The compiler never allocates x4 [V GCCSRC riscv.h `FIXED_REGISTERS`] and
  kw-rtos has no thread-local storage, so `tp` can hold `&kw_cpus[core]` for the life of the hart.
  `kw_arch_core_id()` becomes one byte load through `tp`, `kw_arch_in_isr()` a load of a nesting counter. `tp`
  belongs to the hart, not the thread, so it is **not** part of the frame (threads migrate). `mscratch` stays
  free for the U-mode entry trick of 2.10. (The psABI's own suggestion for a platform register is `gp`, with
  gp-relaxation disabled [V ABI "Integer Register Convention"]; using `tp` instead keeps gp-relaxation for the
  firmware. U-Boot reserves x3 this way with `-ffixed-x3` [V UBOOT config.mk]. Zephyr instead keeps the
  per-CPU pointer in `mscratch` when SMP or userspace is enabled and reads it with `csrr`, 4 bytes per use
  [V ZEP isr.S macro `get_current_cpu`].)
- **One trap entry** (direct mode target and the target of every vector slot):
  `addi sp, sp, -FRAME`; store x1, x5..x31 (x5..x15 on RV32E); read `mepc`, `mstatus` into temporaries and store
  them; `mv s0, sp` (frame address, survives C calls); if the hart's nesting counter was 0, load `sp` from the
  hart's interrupt stack top; increment the counter; `csrr a0, mcause`; `mv a1, s0`; call the C dispatcher
  (interrupt: CLINT timer, software/IPI, PLIC claim loop; exception: fault code or ecall). On return: decrement
  the counter; if it is 0 and the hart's reschedule flag is set, `a0 = kw_sched_swap(s0)` else `a0 = s0`;
  `mv sp, a0`; reload `mepc` and `mstatus` from the frame into the CSRs; reload registers;
  `addi sp, sp, FRAME`; `mret`.
- **Initial frame of a thread**: `mepc` = `kw_thread_trampoline`, a0 = thread pointer, ra = address of a "thread
  returned" trap, `mstatus` = MPP = 3 (bits 12:11) + MPIE (bit 7) = **0x1880** (so MRET enters M-mode with
  interrupts on), all else 0. `sp` (the frame address) must be 16-byte aligned for ILP32. [A; values from V P bit positions]
- **`kw_arch_pend_switch()`**: in ISR context nothing to do (trap exit sees the flag the kernel already set).
  In thread context set a per-hart "yield requested" byte. **`kw_arch_irq_restore(key)`**: if the key has MIE
  set and the yield byte is set, clear it and execute `ecall` with interrupts still masked, then (after the
  thread is resumed) set MIE. The saved `mstatus` of the ecall frame has MPIE = 0, so the thread comes back
  masked and unmasks itself: semantics identical to PendSV. The trap-exit switch should clear the same byte,
  so that a request already served by an interrupt does not cause a second, empty trap. The thread may resume
  on another hart: nothing derived from `tp` may be kept across the `ecall`. In C, `tp` can be reached with a
  global register variable (`register struct kw_cpu *cpu __asm__("tp");`, [M] that GCC accepts this for x4). [A]
- **IPI**: `kw_arch_ipi(core)` stores 1 to `msip[hart index of core]`; the MSI handler stores 0 to its own
  `msip` first, then calls `kw_ipi_isr()`. A spurious second entry is possible for the same "eventually"
  reason and is harmless because `kw_ipi_isr()` works from an exchanged reasons word [R `kernel/kw_smp.c`]. [A]
- **LR/SC**: if any code on the system uses LR/SC, the switch path should execute one dummy `sc.w` to a
  scratch word, as the unprivileged spec advises for preemptive context switches [V U zalrsc.adoc note
  "A store-conditional instruction to a scratch word..."]. ARMv7-M clears its exclusive monitor by itself; RISC-V
  does not promise that [V P rule `xret_clr_lr_resv`].
- **Stack overflow**: pushing the frame on the interrupted stack means an overflowed thread stack faults
  *inside* trap entry and the first trap's `mepc`/`mcause` are lost [V P double-trap text]. A cheap guard is to
  compare `sp` against the thread's stack base before pushing (then continue on the interrupt stack). [A]
- No equivalent of BASEPRI exists in the basic interrupt scheme: `KW_CFG_KERNEL_IRQ_PRIO` ("zero-latency
  interrupts above the kernel mask" [R `port/armv7m/kw_port.h`]) can only be imitated by clearing the kernel's
  own `mie` bits (MSIE, MTIE, MEIE) instead of MIE and leaving platform interrupts (bits ≥ 16) enabled. That
  mask (0x888) does not fit a CSR immediate. [A]

### 2.6 CLINT and ACLINT (timer and software interrupts)

**SiFive CLINT register map** (offsets from the CLINT base; E31/FE310/FU540 all place it at 0x0200_0000, size 0x1_0000):

| Offset | Width | Register | Description | Source |
|---|---|---|---|---|
| 0x0000 + 4·h | 4 bytes | `msip[h]` | bit 0 is the hart's MSIP; bits 31:1 hard-wired 0; reset value 0. Writing 1 raises, writing 0 clears the machine software interrupt of hart *h*. Any hart may write any hart's register: this is the IPI. | [V E31 Table 8.1, s8.2; V FE310 Table 11.1; V FU540 Table 36 (harts 0..4 at 4-byte steps), s9.2; V P rules `msip_sz_acc`, `msip_enc`] |
| 0x4000 + 8·h | 8 bytes | `mtimecmp[h]` | timer compare of hart *h*; **not reset** | [V E31 Table 8.1, s8.3; V FU540 Table 36 (8-byte steps)] |
| 0xBFF8 | 8 bytes | `mtime` | free-running counter shared by all harts; reset to 0 on these SiFive parts | [V E31 Table 8.1 (0x0200_BFF8); V FE310; V FU540 Table 36 (…bff8), s9.3] |

(The FU540 v1p0 table prints its addresses with six hex digits, e.g. "0x200000", while its memory-map table
gives the CLINT range as 0x0200_0000-0x0200_FFFF; I take the offsets, not the base, from that table. [V FU540])

**Architectural timer rules** [V P "Machine Timer (mtime and mtimecmp) Registers"]:

- `mtime`: 64 bits on RV32 too, constant frequency, wraps; the platform must tell the tick period.
- MTIP is pending while `mtime >= mtimecmp` (unsigned) and stays pending until `mtimecmp` becomes greater.
  It is cleared **only** by writing `mtimecmp` (rule `mip_mtip_rdonly`).
- The comparison result reaches MTIP "eventually": a handler that moves `mtimecmp` and returns at once may
  take one spurious timer interrupt; software must tolerate that (spec note).
- RV32 writes one 32-bit half at a time. Glitch-free 64-bit update, in my words: **(1) write all-ones to the
  low half, (2) write the new high half, (3) write the new low half**. Step 1 guarantees the intermediate
  value is never below both old and new. The spec's sample assumes little-endian layout (low half at
  offset 0, high half at offset 4) and a strongly ordered I/O region.
- `time`/`timeh` CSRs are read-only shadows of `mtime` (may be implemented by trapping).
- Reading a 64-bit counter on RV32: read high, read low, read high again, repeat if the two highs differ
  [V U zicntr.adoc sample for `rdcycleh`]; the same loop applies to the memory-mapped `mtime` [A].
- All harts' real-time clocks must agree within one tick. [V U zicntr.adoc rule `Zicntr_time_hart_sync`]

**ACLINT** (draft, never ratified; repository archived under `riscvarchive`) splits the CLINT into devices
with their own base addresses [V ACL]:

| Device | Registers | Offsets | Limits |
|---|---|---|---|
| **MSWI** | `MSIP0`.. (4 bytes each, bit 0 only, reset 0) | 0x0000 + 4·index; 0x3FFC reserved | 4095 harts |
| **MTIMER** | `MTIMECMP0`.. (8 bytes each, unknown after reset) at "compare base" + 8·index (0x0000..0x7FF0); `MTIME` (8 bytes, reset 0) at its own separate base | — | 4095 harts |
| **SSWI** | `SETSSIP0`.. (S-mode IPIs) | 0x0000 + 4·index | not needed for M-mode-only |

- A SiFive CLINT equals one MSWI at offset 0x0000-0x3FFF plus one MTIMER at 0x4000-0xBFFF. [V ACL "Backward
  Compatibility With SiFive CLINT"] Hence MTIMECMP index 0 at 0x4000 and MTIME at 0x4000 + 0x7FF8 = 0xBFF8 [A, consistent with the SiFive tables].
- The **index used by these devices is a per-device "HART index", which "may or may not have any relationship"
  with `mhartid`**. [V ACL MTIMER and MSWI sections] Together with "hart ids need not be contiguous" (2.1), the
  mapping core number → hart id → CLINT index is board data. [A]
- A driver that takes two base addresses (MSIP base, MTIMECMP base) plus the MTIME address covers both the
  monolithic CLINT and a split ACLINT. [A]

### 2.7 PLIC (external interrupts)

RISC-V PLIC Specification 1.0.0 (ratified). All registers are 32 bits, accessed with `lw`/`sw`. [V PLIC "Memory Map"]

| Offset from PLIC base | Register | Notes |
|---|---|---|
| 0x000000 | reserved (source 0 does not exist) | |
| 0x000004 + 4·(s−1), i.e. 4·s | priority of source *s* (1..1023) | 0 = "never interrupt"; larger = more urgent; number of levels is platform-specific (7 on E31/FU540 [V E31 ch.7, FU540 ch.10]); WARL |
| 0x001000 + 4·(s/32) | pending bits, bit (s mod 32) | read-only view; cleared by a claim |
| 0x002000 + 0x80·c + 4·(s/32) | enable bits of context *c* | up to 15872 contexts |
| 0x200000 + 0x1000·c | priority threshold of context *c* | interrupts with priority **≤ threshold** are masked; 0 lets every non-zero priority through |
| 0x200004 + 0x1000·c | claim / complete of context *c* | read = claim: returns the id of the highest-priority pending enabled source (0 if none) and atomically clears its pending bit. write id = completion. |

Behaviour [V PLIC]:

- A "context" is one privilege mode of one hart; which context number belongs to which hart/mode is defined
  by the platform, not by the spec. Example FU540: hart 0 M = context 0, hart 1 M = 1, hart 1 S = 2, ...
  [V FU540 Table 37]. E31 (single hart, M only): context 0 [V E31 Table 7.1].
- Ties in priority are broken by the lower source id.
- The PLIC raises MEIP of every context that has the source enabled; the first hart to claim wins, a late
  claimer reads 0. A claim is legal at any time, even with MEIP clear, and ignores the threshold.
- The gateway forwards no further request from the same source until the completion write arrives. A
  completion id that is not enabled for the context is silently ignored.
- After a claim MEIP may stay set (other sources pending): the handler can loop on claim until it reads 0.
- **The PLIC has no notion of preemption or nesting**; that is up to the hart.
- Level-triggered sources: if the device drops the line after the request was latched, the handler still
  gets the id and must cope with a device that needs nothing.

### 2.8 CLIC and ACLIC: status only

- The classic **CLIC** (the `mtvec.MODE = 11` scheme with `mtvt`, `mnxti`, levels 1..255, up to 4096 inputs
  per hart, optional selective hardware vectoring) was never ratified; tag v0.9 of the task-group repository
  still says "under development" and that it "provides only hart-local interrupt control". Shipping cores
  implement vendor-specific snapshots of it. [V CLIC9 header and "Background and Motivation"; "vendor
  snapshots" is [M]]
- As of 2026-11-26 the same repository no longer contains that document. It contains an **"Advanced
  Core-Local Interrupt Controller (ACLIC)"** specification in "Stable" state (not ratified) built on the AIA
  (APLIC domains accessed through indirect CSRs), with new extensions Smidctrl, Smnip, Smijt, Smehv, Smcsps,
  Smip; it "aims for single-hart systems". [V ACLIC introduction]
- Therefore neither is a safe baseline for an SMP kernel today. [A]

### 2.9 Atomicity without the A extension, and memory ordering

**The ISA**:

- RV32I/RV32E without A (and without any Za* subset) have **no** atomic read-modify-write instruction; the
  spec says RV32I can emulate almost any extension *except* A and the Za* extensions, which need hardware.
  [V U rv32.adoc first note]
- A = Zalrsc + Zaamo. [V U a-st-ext.adoc rule `A_comprises`]
  - Zalrsc: `lr.w` registers a reservation set, `sc.w` writes 0 to `rd` on success and non-zero on failure, and
    always invalidates the reservation. Address must be 4-byte aligned. Forward progress is guaranteed only
    for *constrained* loops: at most 16 instructions placed sequentially, only base-ISA instructions (and their
    compressed forms) between LR and SC, no loads, stores, backward jumps, taken backward branches, `jalr`,
    `fence`, system instructions; same address and size; and the memory region must have the "LR/SC
    eventuality" property, which **the execution environment has to state**. Then some hart eventually succeeds
    (livelock freedom, not starvation freedom). [V U zalrsc.adoc rules `sc-w_success`, `sc_reservation_invalidate`,
    `lr_sc_alignment`, `constrained_lrsc_*`, `lrsc_eventuality_region`]
  - Zaamo: `amoswap/amoadd/amoand/amoor/amoxor/amomin[u]/amomax[u].w`, single-instruction atomics with optional
    `aq`/`rl` ordering bits; aimed at "microcontroller class implementations" that have no cache and cannot
    naturally do LR/SC. [V U zaamo.adoc rule `amo_ops_supported` and note]
- Aligned word loads and stores are individually atomic. [V U rv32.adoc rule `ldst_atomicity_for_aligned`]
- Memory model: **RVWMO** (weak ordering): one hart sees its own accesses in order, other harts may see them
  reordered; `fence pred,succ` orders the predecessor set before the successor set as seen by other harts and
  devices. Ztso (optional) gives total store order; under it only fences with both PW and SR set remain
  necessary. [V U rvwmo.adoc rule `rvwmo_single_hart_op`; rv32.adoc "Memory Ordering Instructions"; ztso.adoc note]
- C11 mapping (psABI atomics ABI) [V ABI riscv-atomic.adoc table `c11mappings`]:

| C11 operation | RVWMO instruction sequence |
|---|---|
| relaxed load / store | plain `l{b,h,w}` / `s{b,h,w}` |
| acquire load | load; `fence r,rw` |
| seq_cst load | `fence rw,rw`; load; `fence r,rw` |
| release store | `fence rw,w`; store |
| seq_cst store | `fence rw,w`; store; `fence rw,rw` |
| `atomic_thread_fence` acquire / release / acq_rel / seq_cst | `fence r,rw` / `fence rw,w` / `fence.tso` / `fence rw,rw` |
| fetch-and-op, exchange (with A) | `amo<op>.w` with `.aq` / `.rl` / `.aqrl` per ordering |
| compare-exchange and the rest (with A) | `lr.w` ... `sc.w` loop with ordering bits |

  Atomics do not order I/O accesses; I/O needs fences with the I/O bits. [V ABI riscv-atomic.adoc "Other Conventions"]
  Objects built without A carry atomic-ABI tag value UNKNOWN (0). [V ABI `Tag_RISCV_atomic_abi` note]

**What GCC does** (trunk 17.0.0 source; behaviour of older releases is [M] unless noted):

| Builtin (32-bit object) | With A (Zalrsc and/or Zaamo) | **Without A** | Source |
|---|---|---|---|
| `__atomic_load_n`, `__atomic_store_n` on 1/2/4-byte objects | inline | **inline too**: the patterns `atomic_load<mode>` / `atomic_store<mode>` have no ISA condition and emit the plain access plus the fences of the table above | [V GCCSRC sync.md (conditions `""`), sync-rvwmo.md] |
| `__atomic_thread_fence` / `mem_thread_fence` | inline fence | inline fence | [V GCCSRC sync.md `mem_thread_fence`] |
| `__atomic_exchange_n` | inline (`amoswap`, or LR/SC when only Zalrsc) | **call `__atomic_exchange_4`** | pattern needs `TARGET_ZAAMO \|\| TARGET_ZALRSC` [V sync.md]; fallback leaves the library call [V builtins.cc `expand_builtin_atomic_exchange`] |
| `__atomic_compare_exchange_n` | inline with Zalrsc (or Zacas); **library call if only Zaamo** | **call `__atomic_compare_exchange_4`** | pattern needs `TARGET_ZALRSC \|\| TARGET_ZACAS` [V sync.md] |
| `__atomic_fetch_{add,sub,and,or,xor,nand}` | inline | **call `__atomic_fetch_<op>_4`** | pattern needs Zaamo or Zalrsc [V sync.md]; no CAS loop possible without a CAS pattern [V optabs.cc `expand_atomic_fetch_op`] |
| `__atomic_{add,sub,and,or,xor,nand}_fetch` | inline | **call `__atomic_fetch_<op>_4`** (the *fetch-first* name) and recompute the new value inline | [V builtins.cc `expand_builtin_atomic_fetch_op` (parameter `ext_call`); V GCCWIKI last section] |
| `__atomic_test_and_set` / `atomic_flag` | inline | trunk: expansion fails and a call is left ([V optabs.cc `expand_atomic_test_and_set`, builtins.cc]); older releases silently emitted a **non-atomic** load+store here ([M]) | avoid in kernel code |
| 8-byte objects on RV32 | library calls `__atomic_*_8` (object wider than a word) | same | [V optabs.cc `expand_atomic_load` comment] |
| 1/2-byte read-modify-write | inline masked LR/SC by default (`-minline-atomics`), library with `-mno-inline-atomics` | library calls `__atomic_*_1/_2` | [V GCCDOC `-minline-atomics`; V sync.md conditions with `TARGET_INLINE_SUBWORD_ATOMIC`] |

Library interface the kernel would have to provide (libatomic ABI) [V GCCWIKI]:

```
uint32_t __atomic_exchange_4 (uint32_t *mem, uint32_t val, int model);
bool     __atomic_compare_exchange_4 (uint32_t *mem, uint32_t *expected, uint32_t desired,
                                      int success_model, int failure_model);   /* strong only; no 'weak' argument */
uint32_t __atomic_fetch_add_4 (uint32_t *mem, uint32_t val, int model);        /* returns the OLD value */
uint32_t __atomic_fetch_sub_4 / _and_4 / _or_4 / _xor_4 (same shape);
uint32_t __atomic_load_4 (uint32_t *mem, int model);  void __atomic_store_4 (uint32_t *mem, uint32_t val, int model);
bool     __atomic_is_lock_free (size_t size, void *ptr);
/* model: relaxed 0, consume 1, acquire 2, release 3, acq_rel 4, seq_cst 5 */
```

The compiler "must" use either inline code or library calls consistently for a given object size
[V GCCWIKI]; on RV32 without A that is violated in spirit: loads/stores are inline while the modifying
operations are calls, so the library functions must be atomic **with respect to plain word loads and stores**
(masking interrupts on one hart; a real lock among harts, where a concurrent plain store by another hart to
the same word is then a design bug of the caller, not something the library can fix). [A]

kw-rtos today [R]: `kernel/`, `fw/` use `__atomic_load_n`, `__atomic_store_n`, `__atomic_exchange_n`,
`__atomic_compare_exchange_n`, `__atomic_add_fetch`, `__atomic_sub_fetch`, `__atomic_and_fetch`,
`__atomic_or_fetch` and `__atomic_fetch_{add,sub,or,and,xor}` on `uint32_t` only (64-bit atomics appear only in
`port/sim`). Compiled for `rv32imc` they would need exactly seven external functions:
`__atomic_exchange_4`, `__atomic_compare_exchange_4`, `__atomic_fetch_add_4`, `__atomic_fetch_sub_4`,
`__atomic_fetch_and_4`, `__atomic_fetch_or_4`, `__atomic_fetch_xor_4`. [A from the table]

Size note [A from V sync-rvwmo.md]: each `seq_cst` load costs two fences (8 bytes) and each `seq_cst` store two
fences around the access; `fence` has no 16-bit form. On a single-hart build they are pure overhead.

Predefined macros to select a backend at compile time: `__riscv_a` (A present; value = version),
`__riscv_zalrsc`, `__riscv_zaamo` by the naming rule `__riscv_<ext>`; the older `__riscv_atomic` is deprecated
but still defined by GCC when A is enabled. Also `__riscv_xlen`, `__riscv_e` / `__riscv_32e`, `__riscv_abi_rve`,
`__riscv_c` (old: `__riscv_compressed`), `__riscv_m` (old: `__riscv_mul`), `__riscv_float_abi_soft`,
`__riscv_cmodel_medlow` / `_medany`, `__riscv_zicsr`, `__riscv_zifencei`. [V CAPI "Architecture Extension Test
Macros", "Deprecated Preprocessor Definitions"; V GCCSRC riscv-c.cc]

### 2.10 Isolation: PMP, U-mode, system calls

**PMP** [V P "Physical Memory Protection"]:

- 0, 16 or 64 entries may exist per the spec text; lowest-numbered first; every field is WARL and may be
  read-only zero (so cores with 4 or 8 working entries exist: E31 has 8 with `pmpcfg2/3` hard-wired to zero,
  Ibex is configurable 1..16, Hazard3 up to 16). [V P rule `pmp_entry_count`; V E31 s9.1; V IBEX pmp.rst; V HZ3]
- Entry config byte: **bit 0 R, bit 1 W, bit 2 X, bits 4:3 A, bits 6:5 zero, bit 7 L**. R = 0 with W = 1 is
  reserved. [V P `pmpcfg.edn`, rule `pmp_rwx_warl`]
- A field: **0 OFF, 1 TOR, 2 NA4, 3 NAPOT**. [V P table `pmpcfg_a_enc`]
  - TOR: entry *i* matches `pmpaddr[i-1] <= addr < pmpaddr[i]` (address in units of 4 bytes; lower bound 0 for
    entry 0), whatever the config of entry *i−1*. Empty if the lower bound is not below the upper.
  - NA4: the 4 bytes at `pmpaddr << 2`.
  - NAPOT: trailing one-bits of `pmpaddr` give the size: *n* trailing ones → 2^(n+3) bytes. For a region of
    size S = 2^k (k ≥ 3) at base B (multiple of S): `pmpaddr = (B >> 2) | ((S >> 3) - 1)` ([A], from table
    `pmpaddr_napot_enc`). `0x1FFFFFFF` covers the whole 32-bit space; all-ones covers 2^35 bytes.
- Granularity: grain = 2^(G+2) bytes, the same for all entries. G ≥ 1: NA4 not selectable. Bits below the grain
  read as ones (NAPOT) or zeros (OFF/TOR). Probe: write 0 to `pmp0cfg`, all-ones to `pmpaddr0`, read it back; the
  index of the lowest set bit is G. [V P rules `pmp_region_granularity_g`, `pmp_na4_select_restriction`, note]
- **Priority**: the lowest-numbered entry that matches *any* byte of the access decides. If that entry does
  not cover *all* bytes, the access fails. [V P rules `pmp_entry_priority`, `pmp_full_match_required`]
- **Who is checked**: S/U-mode accesses always; M-mode data accesses when `mstatus.MPRV` = 1 and MPP ≠ M
  (never instruction fetches); M-mode in general only against entries with L = 1.
  **No entry matches: M-mode succeeds; U-mode fails if at least one PMP entry is implemented.**
  [V P rules `pmp_check_priv_modes`, `pmp_rwx_check`, `pmp_no_entry_match`]
- **L bit**: the entry (and for TOR also `pmpaddr[i-1]`) can no longer be written **until reset**, and its
  R/W/X then also bind M-mode. [V P rules `pmp_l_bit_write_protection`, `pmp_locked_until_reset`,
  `pmp_l_bit_m_mode_enforcement`]
- Violations are precise access faults: cause 1 (fetch), 5 (load), 7 (store). [V P rules `pmp_access_fault_exception`, `pmp_violation_precise_trap`]
- Without page-based virtual memory no `sfence.vma` is needed after changing PMP CSRs. [V P end of "Physical Memory Protection and Paging"]
- Smepmp (`mseccfg` MML/MMWP/RLB) changes the meaning of L to "M-mode-only rule"; it is sticky and meant to be
  set by boot code. Not needed for the basic use below. [V P smepmp.adoc, `mseccfg` text]

**Confining a thread with U-mode + PMP** [A unless tagged]:

- A U-mode thread can touch only what a PMP entry grants. Typical per-thread set: its code+rodata (R+X), its
  data+bss+stack (R+W), nothing else. The kernel (M-mode) is unaffected by non-locked entries.
- Keep the per-thread entries in entries 0..3 so that one write of `pmpcfg0` switches all four configs;
  `pmpaddr` CSRs cannot be indexed at run time (the CSR number is part of the instruction), so the switch code
  is one `csrw` per address register.
- Entering user code: put MPP = 0 (U) and MPIE = 1 in the saved `mstatus`, the entry point in `mepc`, and
  `mret`. A trap from U-mode arrives with MPP = 0, from M-mode with MPP = 3: that is how the handler knows
  which stack it is on. [V P MPP rules]
- Stack switch at trap entry: keep the hart's kernel-stack pointer in `mscratch` while user code runs and 0
  while in M-mode; entry does `csrrw sp, mscratch, sp`, and if the new `sp` is 0 the trap came from M-mode and
  the swap is undone. This is the use the spec describes for `mscratch`. [V P "Machine Scratch"; the zero
  convention is [M]] Zephyr's variant: `mscratch` always holds the per-CPU pointer; with userspace enabled
  the entry does `csrrw s0, mscratch, s0`, parks t0/t1 in that block, and reads `mstatus` to see whether the
  trap came from user mode. [V ZEP isr.S]
- `gp`/`tp` must be reloaded on entry from U-mode, because user code can change them. [A]
- `mstatus.TW` = 1 makes `wfi` in U-mode an illegal instruction (after a bounded time or always); with TW = 0
  U-mode may execute `wfi`. `mcounteren` (if U-mode exists) gates `cycle`/`time`/`instret` for user code.
  [V P rules `mstatus_tw_op`, `mcounteren_clr_ill_inst_exc`]
- **System calls**: `ecall` in U-mode → cause 8, `mepc` at the `ecall`; the handler adds 4. Register
  conventions in use: Linux: number in **a7**, arguments **a0-a5**, results a0/a1 [V MAN]; SBI: a7 = extension
  id, a6 = function id, a0-a5 arguments, a0 = error, a1 = value [V SBI]; Zephyr: number in **t0**, arguments
  a0-a5, result a0 [V ZEP syscall.h]. a6/a7 do not exist on RV32E, so a7 cannot be used there. [V ABI ILP32E]
- **Validating user pointers**: with MPRV = 1 and MPP = U, M-mode loads and stores are checked with U-mode's
  PMP permissions (fetches are not affected); MRET to a lower mode clears MPRV. [V P rules
  `mstatus_mprv_ldst_op`, `mstatus_mprv_inst_xlat_op`, `mstatus_mprv_clr_mret_sret_less_priv`]
- **Stack guard for M-mode threads** (the equivalent of `KW_CFG_MPU_STACK_GUARD`): a non-locked entry does not
  bind M-mode and a locked one cannot be moved, so a movable per-thread guard is impossible with plain PMP
  semantics. Zephyr's solution: run kernel-mode code with **MPRV = 1 and MPP = U**, so non-locked entries apply
  to M-mode data accesses, with a lowest-priority "catch-all" RWX entry restoring normal access everywhere
  else; execute permission cannot be restricted this way. [V ZEP pmp.c comments and `set_pmp_mprv_catchall`,
  Kconfig `PMP_STACK_GUARD`] Trap entry overwrites MPP with 3 (M), so handlers run unrestricted until they
  re-arm it. [A from V P trap rules]

### 2.11 WFI

[V P "Wait for Interrupt"]

- A hint that the hart may stall until an interrupt might need service. **A legal implementation is a NOP**;
  it may also resume for any reason. Software must re-check its condition and loop.
- Wake-up ignores the global enables (`mstatus.MIE`) and delegation but should honour the per-source bits in
  `mie`: the hart must resume when an interrupt that is enabled in `mie` becomes pending, **even with MIE = 0**.
- If the interrupt is enabled globally, the trap is taken "on the following instruction", i.e. `mepc` = address
  after the `wfi`. If not (MIE = 0), execution simply continues at `pc + 4`.
- Available in M-mode always; in U-mode only when not prevented by TW.
- Idle pattern that cannot lose a wake-up [A]: mask (`csrci mstatus, 8`), test the "work pending" condition,
  `wfi`, unmask. An interrupt that arrives between the test and the `wfi` is already pending and makes `wfi`
  fall through. This is the same shape as the tickless idle of the ARMv7-M port [R `kw_port_idle`].
- With Smrnmi, NMIE counts as a global enable for this purpose (a core with NMIE = 0 still wakes). [V P smrnmi.adoc rule `mnstatus_wfi`]

### 2.12 ELF relocations (psABI)

`e_machine` = **EM_RISCV (243)**. `e_flags`: bit 0 RVC (0x1), bits 2:1 float ABI (0 soft, 0x2 single, 0x4
double, 0x6 quad), bit 3 **RVE (0x8)**, bit 4 TSO (0x10). A linker must refuse to mix different float-ABI or
RVE values. RISC-V ELF uses RELA (explicit addends) only. Instructions are always little-endian.
[V ABI riscv-elf.adoc "File Header", "Policy for Merging..."; V BFD elf32lriscv-defs.sh `NO_REL_RELOCS=yes`]

Symbols in the formulas: S = symbol value, A = addend, P = place (address of the relocated field), B = load
base of the object, G = offset of the symbol's GOT entry, GOT = address of the GOT, V = value already at the
place. [V ABI "Calculation Symbols"]

| No. | `R_RISCV_` | Kind | Field | Calculation | Notes |
|---|---|---|---|---|---|
| 0 | NONE | — | — | — | |
| 1 | **32** | static and dynamic | 32-bit word | S + A | |
| 2 | 64 | both | 64-bit word | S + A | RV64 |
| 3 | **RELATIVE** | dynamic | word | B + A | "adjust a link address to its load address" |
| 4 | COPY | dynamic | — | — | executables only |
| 5 | **JUMP_SLOT** | dynamic | word | S | slot of a PLT entry |
| 6-12 | TLS_DTPMOD32/64, TLS_DTPREL32/64, TLS_TPREL32/64, TLSDESC | dynamic | word | TLS | |
| 16 | **BRANCH** | static | B-type imm | S + A − P | ±4 KiB (−4096..+4094) |
| 17 | **JAL** | static | J-type imm | S + A − P | ±1 MiB |
| 18 | **CALL** | static | U+I pair (`auipc`+`jalr`) | S + A − P | deprecated alias of 19 |
| 19 | **CALL_PLT** | static | U+I pair | S + A − P | `call`, `tail`; uses a PLT entry only if the target is preemptible or an ifunc |
| 20 | **GOT_HI20** | static | U-type | G + GOT − P | `%got_pcrel_hi(sym)`; addend must be 0; low part uses 24 |
| 21, 22 | TLS_GOT_HI20, TLS_GD_HI20 | static | U-type | TLS | |
| 23 | **PCREL_HI20** | static | U-type (`auipc`) | S + A − P; encoded value = (S + A − P + 0x800) >> 12 | `%pcrel_hi(sym)` |
| 24 | **PCREL_LO12_I** | static | I-type | low 12 bits of the value of the paired high-part relocation | **its symbol is the label of the `auipc`, not the target**; addend must be 0 |
| 25 | **PCREL_LO12_S** | static | S-type | same | same |
| 26 | **HI20** | static | U-type (`lui`) | S + A; encoded value = (S + A + 0x800) >> 12 | absolute, `%hi(sym)` |
| 27 | **LO12_I** | static | I-type | S + A (low 12 bits) | absolute, `%lo(sym)` |
| 28 | **LO12_S** | static | S-type | S + A (low 12 bits) | absolute |
| 29-32 | TPREL_HI20, TPREL_LO12_I, TPREL_LO12_S, TPREL_ADD | static | TLS | — | |
| 33-36 | ADD8, ADD16, **ADD32**, ADD64 | static | 8/16/32/64-bit | V + S + A | label arithmetic, paired with SUB |
| 37-40 | SUB8, SUB16, **SUB32**, SUB64 | static | same | V − S − A | |
| 41 | GOT32_PCREL | static | 32-bit word | G + GOT + A − P | |
| 42 | reserved | | | | |
| 43 | **ALIGN** | static | — | — | marks alignment padding (addend = number of padding bytes; required alignment = smallest power of two greater than the addend); needed only in sections that contain RELAX relocations; the linker deletes padding to restore alignment after relaxing |
| 44 | **RVC_BRANCH** | static | CB-type | S + A − P | 8-bit offset field |
| 45 | **RVC_JUMP** | static | CJ-type | S + A − P | 11-bit offset field |
| 46-50 | reserved in the psABI | | | | GNU binutils uses them **internally**: 46 RVC_LUI, 47 GPREL_I, 48 GPREL_S, 49 TPREL_I, 50 TPREL_S (results of relaxation) [V BFD include/elf/riscv.h] |
| 51 | **RELAX** | static | — | — | "the instruction at this place may be relaxed"; always paired with a real relocation at the same offset |
| 52 | SUB6 | static | low 6 bits of a byte | V − S − A | |
| 53-56 | SET6, SET8, SET16, **SET32** | static | 6/8/16/32-bit | S + A | |
| 57 | 32_PCREL | static | 32-bit word | S + A − P | |
| 58 | IRELATIVE | dynamic | word | ifunc_resolver(B + A) | |
| 59 | PLT32 | static | 32-bit word | S + A − P | |
| 60, 61 | SET_ULEB128, SUB_ULEB128 | static | ULEB128 | S + A / V − S − A | debug info |
| 62-65 | TLSDESC_HI20, TLSDESC_LOAD_LO12, TLSDESC_ADD_LO12, TLSDESC_CALL | static | TLS | — | |
| 191 | VENDOR | static | — | — | prefix of a vendor relocation (192-255) |

[V ABI riscv-elf.adoc table `reloc-table`, "Absolute Addresses", "PC-Relative Symbol Addresses", "Procedure
Calls", "PC-Relative Jumps and Branches", "Relocation for Alignment"]

**Which survive in a fully linked position-independent image (`-pie` / `-shared`)**: only the *dynamic* ones.
In practice on RV32: `R_RISCV_RELATIVE` (internal absolute words, including GOT entries of local symbols),
`R_RISCV_32` against a dynamic symbol (a data word or GOT entry that must hold the address of a symbol
resolved at load time; binutils writes it as "R_RISCV_NN"), `R_RISCV_JUMP_SLOT` (`.got.plt` entries of PLT
stubs); plus COPY, IRELATIVE and the TLS ones, which a freestanding module does not produce. **Every one of
them patches one whole 32-bit word.** All instruction-patching types (16-28, 44, 45, ...) are consumed by
the static linker. [V ABI "Type" column; V BFD elfnn-riscv.c, the places that emit dynamic relocations]

A static (non-PIC) link with `--emit-relocs` / `-q` keeps *all* static relocation records in the output, already
applied; relaxation rewrites the records it changes (to JAL, RVC_JUMP, or the internal types 46-48). [V BFD
relax functions; `-q` keeping records is the documented purpose of the option, [M] for the ld manual text]

### 2.13 Code models, relaxation, and the traps for an image linked at address 0

**Code models** [V ABI "Code Models"; V GCCDOC `-mcmodel`; V TC]:

| Model | Address formation | Relocations in code | Position-independent? |
|---|---|---|---|
| `medlow` (default unless GCC was configured with `--with-cmodel`) | `lui` + `addi`/load/store | HI20 + LO12_I/S (absolute) | no. On RV32 it reaches the whole address space. |
| `medany` | `auipc` + `addi`/load/store | PCREL_HI20 + PCREL_LO12_I/S | "technically position independent" (psABI), as long as code and data move together; "not guaranteed to function correctly when linked into position-independent executables or libraries" (GCC manual). On RV32 it reaches the whole address space. |
| PIC / PIE (`-fpic`, `-fPIC`, `-fpie`, `-fPIE`; `medlow` is ignored) | local symbols as medany; non-local symbols through the GOT: `auipc` + `lw` | PCREL_* and GOT_HI20 + PCREL_LO12_I | yes |
| `large` | literal pools | — | **RV64 only**; there is no RV32 "long call / literal word" model |

- Calls are `auipc`+`jalr` (CALL_PLT) in every model. [V ABI "Procedure Calls"]
- Jump tables: with any model other than `medlow`, GCC emits *differences of labels* (PC-relative tables);
  with `medlow`, absolute `.word` label entries (each one an R_RISCV_32). Tables live in `.rodata` (in `.text`
  only for `large`). [V GCCSRC riscv.h `CASE_VECTOR_PC_RELATIVE`, `ASM_OUTPUT_ADDR_VEC_ELT`,
  `ASM_OUTPUT_ADDR_DIFF_ELT`, `JUMP_TABLES_IN_TEXT_SECTION`]
- Small data: objects up to `-msmall-data-limit=N` bytes (default **8**) go to `.sdata` / `.sbss`
  (and small constants to `.srodata*`). [V GCCDOC; V GCCSRC riscv.opt `Init(8)`; V BFD elf32lriscv-defs.sh
  for the section names] A linker script that only lists `.data*` and `.bss*` does not place them.
- Undefined weak symbols in `medany` code: the psABI wants them accessed through the GOT; doing otherwise is
  "deprecated". [V ABI "Medium Any Code Model"]

**Linker relaxation** (on by default in GCC, gas and ld) [V ABI "Linker Relaxation"; V GCCDOC `-mrelax`; V BFD c-riscv.texi; V TC]:

| Relaxation | From → to | Condition |
|---|---|---|
| Function call | `auipc`+`jalr` (8 bytes) → `jal` (4) | target within ±1 MiB |
| Compressed call / tail call | → `c.jal` (2; RV32 only, `rd` = ra) / `c.j` (2) | within ±2 KiB, RVC allowed |
| Global-pointer | `lui`/`auipc` + low part → one instruction relative to `gp` | symbol within ±2 KiB of `__global_pointer$`; `gp` must hold that value |
| Zero-page | `lui` + low part → one instruction relative to `x0` | symbol address in 0..0x7FF or the top 2 KiB |
| Compressed LUI | `lui` → `c.lui` | value fits |
| GOT load | `auipc`+`lw` from GOT → direct `auipc`+`addi` (or `li` for absolute symbols) | symbol bound at link time |

The linker relaxes only places that carry an `R_RISCV_RELAX` record; `-mno-relax` makes the compiler/assembler
not emit those (and then no `R_RISCV_ALIGN` either), and GCC passes `--no-relax` to ld. `gp` must be loaded once
by start-up code with relaxation switched off around that instruction (`.option push; .option norelax; la gp,
__global_pointer$; .option pop`). [V ABI gp-relax note; V BFD c-riscv.texi `.option`; V GCCSRC elf.h LINK_SPEC]

**What GNU ld (trunk 2.47.50) really does, read from the source** [V BFD elfnn-riscv.c]:

1. PC-relative → `gp`/`x0`-relative rewriting (`_bfd_riscv_relax_pc`) is selected **only for non-PIC links**.
   Its range test says: when gp-relaxation is off *or `__global_pointer$` is 0/undefined*, relax to **x0**
   whenever the symbol's absolute link address fits a signed 12-bit immediate (`riscv_relax_pc_in_range`).
   Targets in code sections and mergeable sections are excluded; data and bss are not.
   → **In a non-PIC image linked at address 0 with relaxation on, every access to a data/bss symbol that
   lies in the first 2 KiB is turned into absolute `x0`-relative addressing and the `auipc` is deleted.** Such
   an image is no longer relocatable, and the instruction is not a patchable word. With `-q` the trace is a
   relocation of internal type 47 or 48.
2. The same zero-page rule applies to `lui`-based (medlow) code, also "when gp relaxation is disabled"
   (`_bfd_riscv_relax_lui`).
3. Call relaxation prefers `c.j`/`c.jal`, then `jal`; only when the target is out of `jal` range *and* near
   address zero *and* the link is non-PIC does it produce an absolute `jalr rd, x0, addr`. Inside an image
   smaller than 1 MiB this case cannot arise. [A for the last sentence]
4. PC-relative references to **absolute symbols and undefined weak symbols** (value 0, `--defsym`,
   `--just-symbols`): `riscv_zero_pcrel_hi_reloc` would convert the `auipc` pair into an absolute `lui` pair,
   but it returns early when the link is PIC **or when the target is RV32** (on RV32 `auipc` can always
   reach). → On RV32 such a reference stays PC-relative: after the image is moved by B it yields
   *value + B*. An "is this weak symbol present" test becomes wrong, and a PC-relative call to an absolute
   firmware address lands in the wrong place.
5. `R_RISCV_HI20` in a PIC link is a hard error ("can not be used when making a shared object; recompile with
   -fPIC"); so is a JAL/branch to a symbol that may bind externally.
6. PLT: header 8 instructions (32 bytes), each entry 4 instructions (**16 bytes**), `.got.plt` starts with 2
   reserved words; **no PLT for RVE objects** (t3 missing): the link fails with a warning text.
7. Alignment handling (`R_RISCV_ALIGN`) is marked as a *required* relaxation pass: it is not skipped when
   target-specific optimisations are disabled, so objects assembled with relaxation (e.g. a stock `libgcc.a`)
   stay correctly aligned in a `--no-relax` link. (That `--no-relax` is what sets that "disabled" flag is [M].)
8. The bare-metal emulation `elf32lriscv` has both the shared-object and the PIE built-in scripts enabled
   (`GENERATE_SHLIB_SCRIPT`, `GENERATE_PIE_SCRIPT`), and its default script defines `__global_pointer$` only
   when not building a shared object. [V BFD elf32lriscv-defs.sh]

### 2.14 Ways to build a module whose loader only patches 32-bit words

Target: the KWM2 shape of the design frame [R `design/FRAME.md` §6]: one contiguous image,
a list of word offsets to which the load base is added, an import table of 32-bit slots, per-import veneers.
Current ARM flow for comparison [R `tools/kwmod.py`, `tools/kwmod.ld`]: static link at address 0 with `-q`,
`-mlong-calls -mword-relocations`, the packer classifies the relocation records.

There is **no RISC-V equivalent of `-mlong-calls` / `-mword-relocations`** on RV32 (the `large` model is
RV64-only, 2.13). Position independence comes from PC-relative code instead.

| # | Recipe | What the packer reads | Evidence | Verdict |
|---|---|---|---|---|
| **A** | Compile `-mcmodel=medany -fno-pic -mno-relax -msmall-data-limit=0 -fno-common` (+ `-fno-unwind-tables -fno-asynchronous-unwind-tables -ffreestanding`); every import is *defined inside the module* by a packer-generated veneer object (function imports) or reached through an explicit slot pointer (data imports); static link at address 0 with `-nostdlib -Wl,-q -Wl,--no-relax -T kwmod.ld` | the static relocation records (`SHT_RELA`) kept by `-q`, classified as in the table below | Compile side has precedent: Linux builds RISC-V kernel modules with `-mcmodel=medany` and `-mno-relax` [V LNX]; Zephyr builds loadable extensions with `-mno-relax` (its loader cannot do `R_RISCV_ALIGN`) and `-msmall-data-limit=0` (to avoid `.sdata`/`.sbss`) [V ZEP target_riscv.cmake]. Both of those load *relocatable objects* and patch instructions. The psABI calls medany code "technically position independent" [V ABI]. The exact pipeline "static link at 0 + `-q` + add-base loader" has **no precedent I could find**. | Same pipeline shape as ARM. **Needs testing.** Without `-mno-relax` it is broken by 2.13 item 1. |
| **P** | Compile `-fPIE` (model: medany/PIC), imports defined by the veneer object as in A; link as a static PIE: `-nostdlib -Wl,-pie -Wl,--no-dynamic-linker -T script` | `.rela.dyn`: only `R_RISCV_RELATIVE` entries (offset, addend) | **Known to work on bare-metal GNU toolchains**: OpenSBI requires exactly `-fPIE` + `-Wl,-pie -Wl,--no-dynamic-linker`, tests the linker for it, and relocates itself by walking `.rela.dyn` and applying RELATIVE entries as `*(offset + delta) = addend + delta` [V OSBI Makefile, fw_base.S]; U-Boot compiles `-fpic -ffixed-x3` and links `-static -pie`, handling RELATIVE and symbol-based `R_RISCV_32` [V UBOOT config.mk, start.S]. Relaxation can stay on: the PC-relative→x0 rewriting is not used in PIC links (2.13 item 1) [V BFD] and OpenSBI leaves relaxation on with GNU ld [V OSBI: `-mno-relax` only for LLD]. | Strongest evidence for the link step. Extra sections appear (`.dynamic`, `.dynsym`, `.dynstr`, hash, `.got`, `.rela.dyn`) that the script must place and the packer must drop. The combination with our veneers and packer **needs testing**. |
| **S** | Compile `-fPIC`; link `-shared -nostdlib -Wl,-Bsymbolic`; imports stay *undefined* | `.rela.dyn` / `.rela.plt`: RELATIVE, `R_RISCV_32` with a symbol (data word or GOT slot of an import), `R_RISCV_JUMP_SLOT` (PLT slot of an imported function) + `.dynsym` names | The linker creates the import slots (GOT) and the veneers (PLT) itself. GCC's bare-metal link spec passes `-shared` through [V GCCSRC elf.h] and the emulation has a shared-object script [V BFD]. No bare-metal user of `-shared` found. | **Untested.** Costs 32 bytes PLT header + 16 bytes per stub + 2 dead `.got.plt` words per module; **impossible for RV32E** (2.13 item 6). `-fno-plt` removes the PLT but makes every call site `auipc`+`lw`+`jalr`. |
| **O** | Load relocatable objects (`-r` / plain `.o`) and patch instructions on the target, as Zephyr LLEXT does (handles 32, RELATIVE, JUMP_SLOT, BRANCH, JAL, CALL, CALL_PLT, PCREL_HI20/LO12_I/S with pair lookup, HI20, LO12_I/S, ADD/SUB/SET, 32_PCREL, PLT32, RVC_BRANCH, RVC_JUMP; refuses ALIGN) [V ZEP elf.c] | everything | works in Zephyr | Rejected for kw-rtos: a full relocation engine on the target against a 128-256 KiB code budget. [A] |

Honest summary: **compile flags with precedent**: `-mcmodel=medany`, `-mno-relax`, `-msmall-data-limit=0`
(Linux, Zephyr); **link mode with precedent on bare-metal toolchains**: `-fPIE` + `-pie` giving
RELATIVE-only relocations (OpenSBI, U-Boot). Everything specific to kw-rtos (veneers, `-q` classification,
address-0 link, `-shared`, RV32E, LLD) is unverified until a toolchain is available.

**Packer classification for recipe A** [A, from 2.12 and 2.13]. "External" = symbol index is undefined
(including undefined weak) or absolute (`SHN_ABS`).

| Class | Types (number) | Target inside the module | Target external |
|---|---|---|---|
| absolute word | 32 (1) | offset must be 4-aligned and inside the image → relocation table entry (word already holds the link-time value because the link is static) | undefined weak: leave 0; anything else: error |
| PC-relative, decided by the symbol of the relocation | BRANCH (16), JAL (17), CALL (18), CALL_PLT (19), PCREL_HI20 (23), RVC_BRANCH (44), RVC_JUMP (45), 32_PCREL (57), PLT32 (59) | nothing to do | **error** (2.13 item 4): PC-relative reference to an absolute or weak-undefined symbol |
| PC-relative low part | PCREL_LO12_I (24), PCREL_LO12_S (25) | nothing (its symbol is the local label of the high part) | cannot occur |
| pure differences / markers | NONE (0), ADD8..SUB64 (33-40), ALIGN (43), RELAX (51), SUB6 (52), SET6..SET32 (53-56), SET/SUB_ULEB128 (60, 61) | ignore | ignore |
| absolute address inside instructions | HI20 (26), LO12_I (27), LO12_S (28) | **error**: some object was compiled `medlow` (a stock `libgcc.a` member, or hand-written `lui`) | error |
| linker-internal results of relaxation | 46-50 (RVC_LUI, GPREL_I, GPREL_S, TPREL_I, TPREL_S) | **error**: relaxation was not disabled | error |
| GOT / TLS / dynamic | 20-22, 29-32, 41, 62-65, 3-12 | error (not expected in a non-PIC static link) | error |

**Veneer for one imported function** (generated by the packer flow; my design, not compiled):

```
        .section .text.kwimp.NAME, "ax"
        .globl  NAME
        .type   NAME, @function
NAME:
1:      auipc   t1, %pcrel_hi(.Lslot_NAME)
        lw      t1, %pcrel_lo(1b)(t1)
        jr      t1                      # 2 bytes with C: 10 bytes total, 12 without
        .section .kwm.imports, "aw"
        .balign 4
.Lslot_NAME:
        .word   HASH_OF_NAME            # replaced by the loader with the firmware address
```

- Scratch register **t1**: it exists on RV32E, is caller-saved, is not the static chain (t2) and not the
  millicode link register (t0). (The standard PLT's t3 would break RV32E.) [A from 2.4]
- Call sites stay `call NAME` → `auipc`+`jalr` (8 bytes under `-mno-relax`; 4 or 2 if relaxation can be kept).
- A *data* import cannot be expressed as a veneer. In recipes A and P it needs a source-level indirection
  (SDK header turns the name into `(*slot)`); only recipe S gets it from the linker. [A]

**Linker script additions for RISC-V modules** [A from V facts]: place `*(.sdata .sdata.* .srodata .srodata.*)`
with the data and `*(.sbss .sbss.* .scommon)` with the bss (2.13); do **not** define `__global_pointer$`;
discard `*(.eh_frame*)` (libgcc's division routines are built with unwind tables [V GCCSRC libgcc t-elf]),
`.comment`, `.note*`, `.riscv.attributes` (type `SHT_RISCV_ATTRIBUTES` = 0x70000003, not allocated [V ABI]).

**libgcc in modules**: the bare-metal GCC adds to libgcc `save-restore.S` (the `-msave-restore` millicode),
`muldi3.S`, `multi3.c`, `div.S`, `atomic.c` [V GCCSRC libgcc t-elf]. The stock libraries are compiled with the
default model (`medlow` unless the toolchain was configured otherwise [V GCCDOC]); any member that takes the
address of a global table therefore contains HI20/LO12 and cannot be relocated by a word-patching loader
(which members do is UNVERIFIED). Safe rule: a module imports such helpers from the firmware; the packer
rejects what it cannot relocate. The millicode routines themselves reference no data. [A]

**RELA handling**: relocation sections are `SHT_RELA` (type 4), 12-byte entries `r_offset, r_info, r_addend`,
`r_info = (symbol << 8) | type` for ELF32 (the current packer parses only `SHT_REL`, 8-byte entries [R
`tools/kwmod.py`]). For dynamic relocations (recipes P, S) take the value from `r_addend`, as OpenSBI and
U-Boot do; whether ld also stores it in the section word is UNVERIFIED. [V OSBI, UBOOT; A]

### 2.15 Making loaded code executable: `fence.i`

[V U zifencei.adoc]

- RISC-V does not guarantee that a store to instruction memory is seen by instruction fetch **of the same
  hart** until that hart executes `fence.i`. `fence.i` orders all earlier explicit accesses and fetches before
  all later fetches of this hart.
- It does **nothing for other harts**. To publish new code to all harts: the writing hart executes a data
  `fence` and then asks every other hart to execute `fence.i`.
- A core with only uncached RAM just flushes its pipeline; a core with caches may flush both caches.
- Zifencei is a separate extension (not part of RV32I 2.1): `-march` needs `_zifencei`, and a core without it
  traps on the opcode. Ibex has it "always enabled" [V IBEX]; the RVI20 profile lists it as optional [V U
  profiles/rvi20.adoc]. Whether every target core has it is board data.
- Loader sequence [A]: after copying and patching a module: `fence rw,rw`; `fence.i` on the loading hart;
  cross-call all other online harts to execute `fence.i` (kw-rtos has `kw_smp_call()` [R `kernel/kw_smp.c`]);
  only then publish the module. The same applies after a boot loader copies the next stage into RAM.

### 2.16 Toolchain facts

| Topic | Fact | Source |
|---|---|---|
| Target triplets | `riscv32-unknown-elf` (bare metal); ld emulation `elf32lriscv` | [V TC] |
| ISA string | starts with `rv32i` / `rv32e` / `rv32g`, single letters then `_`-separated multi-letter names, e.g. `rv32imc_zicsr_zifencei`. GCC's default ISA spec version is 20191213, where **CSR instructions and `fence.i` are not part of the base**: add `_zicsr` (and `_zifencei`). binutils trunk has removed the option to choose an older spec. | [V GCCDOC `-misa-spec`, `-march`; V BFD c-riscv.texi `-misa-spec`; V U zicsr.adoc note] |
| ABI | `-mabi=ilp32` (soft float), `ilp32f`, `ilp32d`, `ilp32e` (only with `rv32e`). Always give both `-march` and `-mabi` when cross-compiling. | [V GCCDOC; V TC] |
| Default multilibs of a stock bare-metal GCC | rv32i/ilp32, rv32im/ilp32, rv32iac/ilp32, rv32imac/ilp32, rv32imafc/ilp32f, rv64imac/lp64, rv64imafdc/lp64d; `rv32imc` reuses the **`rv32im`** libraries, `rv32ic` the `rv32i` ones. **No `rv32e` set, and no compressed set without A.** Vendors change this with `--with-multilib-generator` (Hazard3's instructions do exactly that). | [V GCCSRC t-elf-multilib; V HZ3] |
| Link spec (bare metal) | passes `-melf32lriscv`, `--no-relax` for `-mno-relax`, `-shared`; default libraries are newlib's `-lc -lgloss`, start file `crt0.o` | [V GCCSRC elf.h] |
| Code size options | `-msave-restore` (prologue/epilogue through `__riscv_save_N`/`__riscv_restore_N`, N = 0..12, at most 2 on ILP32E; stack use `roundup(N+1, 4)·4` bytes on ILP32, `(N+1)·4` on ILP32E); `-mrelax` (default on); `-msmall-data-limit`; `-mshorten-memrefs` (default on); Zcmp/Zcb where the core has them | [V GCCDOC; V TC "Save restore support"; V GCCSRC riscv.opt] |
| Alignment options | `-mstrict-align`: do not generate unaligned accesses (default depends on `-mcpu`); `-mpreferred-stack-boundary=N` (default 4 = 16 bytes; all code including libraries must agree) | [V GCCDOC] |
| Attributes | `__attribute__((interrupt))` (default mode "machine": saves every register the function uses and returns with `mret`), `__attribute__((naked))`; the two are incompatible | [V CAPI "Function Attributes"] |
| Assembler | options `-mrelax`/`-mno-relax`, `-fpic`/`-fno-pic`, `-mcsr-check`; directives `.option push/pop`, `rvc/norvc`, `relax/norelax`, `pic/nopic`, `arch, +ext`; operators `%hi %lo %pcrel_hi %pcrel_lo %got_pcrel_hi` | [V BFD c-riscv.texi] |
| Linker options | `--relax`/`--no-relax`, `--relax-gp`/`--no-relax-gp` (the subset that assumes `gp`; zero-page relaxation is *not* part of that subset in binutils) | [V TC; V BFD `_bfd_riscv_relax_lui` comment] |
| `-static-pie` | defined by the GCC manual as "static position independent executable ... without a dynamic linker"; the bare-metal link spec has no special handling for it (the Linux one maps it to `-static -pie --no-dynamic-linker -z text`) | [V GCCDOC; V GCCSRC elf.h, linux.h] |

### 2.17 What "a RISC-V comparable to Cortex-M0..M7" can mean

No RISC-V profile for microcontrollers exists in the ISA manual: the profile chapter has RVI20, RVA20/22/23
and RVB23 only. RVI20U32 is "RV32I, no mandatory extensions", with M, A, F, D, C, Zifencei, Zicntr optional and
misaligned access possibly unsupported. [V U profiles directory listing and rvi20.adoc] The definition is
therefore the project's own.

Real microcontroller-class cores read this session:

| Core | ISA | Modes / PMP | Interrupts | Source |
|---|---|---|---|---|
| SiFive E31 (FE310) | RV32IMAC | M + U (FE310-G000: "Machine mode only"); PMP 8 regions, 4-byte grain | CLINT + PLIC (up to 255 sources, 7 levels) + 16 local interrupts; latency 4 cycles | [V E31 s1.2, 1.4, 6.5, 9.1; V FE310 s1.2] |
| lowRISC Ibex | RV32I or RV32E; C always; M, B (Zba/Zbb/Zbs), Zcb, Zcmp optional; Zicsr, Zifencei, Zicntr always; **no A** | M + U; PMP optional, 1..16 regions, with Smepmp; Smrnmi | software (3), timer (7), external (11), 15 fast (16..30), NMI; `mtvec` always vectored | [V IBEX] |
| OpenHW CV32E40P | RV32IMC with Zicsr, Zifencei, Zicntr always; F or Zfinx optional; custom Xcv; **no A, no U-mode, no PMP** | M only | direct or vectored | [V CV32 intro.rst] |
| Hazard3 | RV32I or RV32E + optional M, A ("with AHB5 global exclusives"), C, Zicsr, Zba/Zbb/Zbc/Zbs, Zbkb, Zcb, Zcmp, ... | M + U (+ debug); PMP up to 16 regions | — | [V HZ3] |

Observations [A]: C is universal; M is common; **A is often absent** (Ibex, CV32E40P) and where present its
multi-hart meaning depends on the bus ("global exclusives", like Cortex-M's global monitor); U-mode + PMP is
common but not universal; the external interrupt controller is the least standard part.

Proposed correspondence (Arm column [M]):

| Arm class | Arm traits [M] | RISC-V counterpart | `-march` / `-mabi` |
|---|---|---|---|
| Cortex-M0/M0+ | ARMv6-M, Thumb-1, no divide, no exclusive access, no or small MPU | RV32E or RV32I with C, optional M (or Zmmul), no A, M-mode only or M + U | `rv32ec_zicsr` or `rv32emc_zicsr`, `ilp32e`; or `rv32imc_zicsr`, `ilp32` |
| Cortex-M3 | ARMv7-M, Thumb-2, divide, LDREX/STREX, optional MPU | **RV32IMC**, optional A, M + U with PMP optional | `rv32imc_zicsr_zifencei`, `ilp32` |
| Cortex-M4(F) | + DSP, optional single-precision FPU | RV32IMAC (+ Zba/Zbb/Zbs), optional F | `rv32imac...`, `ilp32`; with FPU `rv32imafc...`, `ilp32f` |
| Cortex-M7 | caches, optional double-precision FPU | RV32IMAC/IMAFC/IMAFDC with caches (then `fence.i` and cache management for DMA matter) | as above; `ilp32d` with D |

**Recommended single baseline** (section 3, R1): RV32IMC + Zicsr + Zifencei, ILP32, machine mode, basic
(CLINT-mode) interrupts through `mtvec`, ACLINT-compatible MTIMER + MSWI, PLIC for external interrupts.
CLIC/ACLIC noted as an alternative but not implemented (2.8).

## 3. Recommendations for kw-rtos

**R1. Baseline CPU ("the comparable RISC-V").** `-march=rv32imc_zicsr_zifencei -mabi=ilp32`, M-mode kernel.
Optional and build-time selected: A (or Zalrsc/Zaamo), F, U-mode + PMP (only for `KW_CFG_USERSPACE`), RV32E/ILP32E
as a second, explicitly "less tested" variant. The kernel must run with **no A**. Do not depend on CLIC/ACLIC.

**R2. Interrupt architecture.** Standard `mie`/`mip` + `mtvec`. Provide a 32-entry table of 4-byte jumps
(`.option norvc` around it) aligned to 256 bytes whose every slot jumps to the one trap entry; write `mtvec`
with MODE = 1, read it back, and accept whatever mode sticks. That covers direct-only cores, vectored-only
cores (Ibex) and the E31's 128-byte rule with the same code. [A from 2.2]

**R3. Arch layer mapping** (`kw_arch_*`, after the rename of the frame):

| Kernel hook | RISC-V implementation |
|---|---|
| `irq_save` / `irq_restore` | `csrrci key, mstatus, 8` (keep only bit 3 of the old value) / set bit 3 again if it was set, after the yield check of R4 |
| `core_id`, `in_isr`, per-hart data | `tp` = pointer to this hart's `struct kw_cpu`; nesting counter there. Never save/restore `tp`/`gp` in thread frames. |
| `stack_init` | 2.5: 128-byte frame (ILP32) with `mepc`, `mstatus` = 0x1880, a0, ra; RV32E: 56 bytes |
| `ipi(core)` | store 1 to `msip[index]`; MSI handler stores 0 first, then `kw_ipi_isr()` |
| tick / alarm | `mtimecmp` of this hart, written with the three-step sequence of 2.6; "no alarm" = all-ones; periodic tick advances from the previous compare value; tolerate spurious MTI |
| `clock_ticks`, `time_us` | 64-bit `mtime` read with the high-low-high loop. Avoid a 64-bit division per call: pick the tick as a power-of-two number of `mtime` counts or keep kernel time in `mtime` units (`__udivdi3` is large). [A] |
| `cycles_local` | `mcycle` (clear `mcountinhibit.CY` at start if the CSR exists) |
| `cpu_relax` | `pause` encoding (2.3) |
| `mb` | `fence rw,rw`; for the software lock the barrier between "write my flag" and "read the others" must contain PW and SR, which `fence rw,rw` does (this is the store→load case that even TSO does not order, 2.9). Use `fence iorw,iorw` if the flags live in an I/O region. |
| `idle` | mask, check, `wfi`, unmask (2.11); loop, because `wfi` may be a NOP |
| MPU stack guard hook | MPRV technique of 2.10, or leave unsupported on RISC-V at first |
| `KW_CFG_KERNEL_IRQ_PRIO` | not available in the baseline (2.5, last bullet) |

**R4. Pend-switch.** Switch at trap exit for ISR requests; for thread context use `ecall` at the unmask point
driven by a per-hart "yield requested" byte (2.5). Do not use a self `msip` interrupt as the PendSV
replacement: its arrival time is not specified and MSIP may not exist on single-hart cores. Keep one frame
format; the direct-call/synthetic-frame switch is an optimisation for later.

**R5. Atomics.** Map the frame's backends as: no A → UP (mask interrupts) on one hart, SWLOCK or SYNCLOCK on
several; A present → NATIVE allowed only when the SoC states LR/SC works across harts for kernel RAM, and then
add a dummy `sc.w` in the switch path. Because the kernel will call its own out-of-line functions through
`kw/atomic.h`, **no `__atomic_*_4` symbol should remain undefined**; add a link-time check for that on
RISC-V, and do not use `atomic_flag`/`__atomic_test_and_set`. Build *modules* without A so that their
read-modify-write atomics become imports resolved by whatever backend the firmware has (one module binary
for all backends). With Zaamo only, exchange and fetch-ops are inline but compare-exchange is still a call.

**R6. Boot/reset checklist per hart** (BL0, BL1 and firmware start code) [A from 2.2]: registers are
undefined at reset, so: load `gp` (relaxation off around it) if gp-relaxation is used, `sp`, `tp`; set
`mtvec`; write 0 to `mie`; clear bss / copy data; if the core has Smrnmi set `mnstatus.NMIE` (CSR 0x744 bit 3);
if it has Smdbltrp clear `mstatush.MDT` (CSR 0x310 bit 10) before setting MIE; program PMP if U-mode will be
used (otherwise leave it: M-mode has full access with no matching entry); enable MSIE/MTIE/MEIE; only then MIE.
These two extension steps must be build options, because touching a CSR the core lacks traps.

**R7. Isolation (`KW_CFG_USERSPACE`).** U-mode threads; per-thread PMP entries 0..3 (one `pmpcfg0` write +
address CSR writes at switch); `ecall` from U (cause 8) as the system-call gate behind the import slots;
number in **t0** (works on RV32E), arguments a0-a5; `mscratch` swap at entry; reload `tp`/`gp` on entry from U;
`mstatus.TW` and `mcounteren` set deliberately. With the option off none of this is compiled and `mscratch`
is unused.

**R8. Modules on RISC-V.**
- Module file identity: `e_machine` 243 plus `e_flags` (RVC, RVE, float ABI) and XLEN go into the KWM2 CPU-kind
  tag; the loader refuses a mismatch.
- Start with **recipe A** (same pipeline shape as ARM): `-mcmodel=medany -mno-relax -msmall-data-limit=0`,
  packer-generated veneers using t1, RELA parsing, the classification table of 2.14 with hard errors for types
  26-28 and 46-50 and for PC-relative references to absolute/weak symbols. Keep **recipe P** documented as the
  fallback with the better precedent. Do not use linker-made PLTs (RV32E, size).
- Linker script: add `.sdata/.srodata/.sbss`, discard `.eh_frame`, never define `__global_pointer$` in a module.
- Do not link stock libgcc data-touching helpers into modules; export the helpers from the firmware.
- After loading: `fence rw,rw`, `fence.i` here, `fence.i` on every other hart via `kw_smp_call()`.

**R9. Firmware build.** `medlow` or `medany` are both fine at a fixed address on RV32; keep relaxation and
gp-relaxation on for size; consider `-msave-restore`. Take `libgcc.a` from `-print-libgcc-file-name` with the
exact `-march`/`-mabi`; expect an uncompressed `rv32im` libgcc on a stock toolchain and **no** ILP32E libgcc.
Budget RAM for 16-byte stack alignment and 128-byte thread frames (2.4).

**R10. Drivers.** CLINT timer driver takes three addresses (MSIP base, MTIMECMP base, MTIME) and a per-core
index table, so it serves SiFive CLINT and split ACLINT. PLIC driver: priority, enable-per-context, threshold,
claim/complete, context number from board data; enable each source for one hart only to avoid wasted traps.

**R11. Verification without a compiler.** The RISC-V code cannot be built here. Keep the assembly to one trap
entry/exit and one start file; keep everything else in C behind CSR accessor macros so that the host build
can at least compile the C with stub accessors; unit-test the packer's RISC-V path with hand-made ELF32 RELA
inputs covering each row of the classification table.

## 4. Open questions / unverified items

1. **Nothing was compiled, assembled, linked or run for RISC-V.** All toolchain behaviour is from manuals and
   source reading of GCC trunk 17.0.0 and binutils trunk 2.47.50; released versions (e.g. GCC 13/14,
   binutils 2.42) may differ in details.
2. Recipe A end to end (medany + `-mno-relax`, static link at address 0, `-q`, add-base loader): no precedent
   found; needs a real build and a run.
3. Recipe P with our veneer object and linker script; which dynamic sections ld insists on keeping; whether a
   PIE linked at address 0 with relaxation on is really free of `x0`-relative rewriting (source says the
   rewriting is disabled for PIC links; not run).
4. `-shared` with `riscv32-unknown-elf-gcc`: the link spec passes it and the emulation has the script, but no
   bare-metal user was found. `-static-pie` has no special handling in the bare-metal spec.
5. Whether GNU ld stores the addend of `R_RISCV_RELATIVE` also in the section word (packer should use
   `r_addend` regardless).
6. Which members of a stock `libgcc.a` contain absolute (HI20/LO12) references; whether 64-bit shifts,
   `__builtin_ctz` (used in `kernel/kw_kernel.c` `rq_best()`), popcount, byte swap become libgcc calls on
   `rv32imc` at `-Os` ([M]: `ctz`/`clz` need Zbb to be inline).
7. Older GCC behaviour for `__atomic_test_and_set` without A (silent non-atomic code) is from memory.
8. Multilib sets of specific prebuilt toolchains (xPack, vendor SDKs); how GCC maps
   `rv32imc_zicsr_zifencei` to a multilib directory.
9. Exact assembler diagnostics when `_zicsr` is missing; exact text of the ld manual for `-q`.
10. "No compressed CSR instruction", "ECALL has no 16-bit form": the first from memory, the second inferred
    from the Zca chapter.
11. The convention "`mscratch` = 0 while in M-mode" is from memory (the spec only describes the swap).
12. LLD behaviour (relaxation, PIE, RVE) was not looked at.
13. Cortex-M column of 2.17 and the statements about other shipping microcontrollers are from memory.
14. Target SoC facts that decide several options and are unknown: number of harts and their `mhartid` values,
    whether MSIP/MTIMER exist and at which addresses, `mtime` frequency, external interrupt controller, PMP
    entry count and grain, presence of A / Zifencei / Smrnmi / Smdbltrp / Zcmp, whether LR/SC or AMO work
    across harts for RAM ("LR/SC eventuality" region), misaligned-access behaviour.
15. ACLINT is a draft in an archived repository and ACLIC is not ratified: either may never become a
    standard; the SiFive CLINT layout is a de-facto convention.
