/* kw-rtos: accessors for the RISC-V control and status registers (extension Zicsr, RV32). For architecture, SoC and
 * board code; drivers must not include this file.
 *
 * UNVERIFIED: checked by a compiler front end only; no code made from it has been assembled or run yet.
 *
 * The number of a CSR is part of the instruction, so these are macros that take the NAME of the register as the
 * assembler knows it: mstatus, mie, mtvec, mepc, mcause, mtval, mip, mscratch, mhartid, pmpcfg0, pmpaddr0 ... Each is
 * one instruction and one atomic read-modify-write of the CSR. Values are uint32_t. All but kw_riscv_csr_read() are
 * compiler barriers. Machine mode, any context. Build with _zicsr in -march.
 *
 * Source: The RISC-V Instruction Set Manual, volume I, chapter "Zicsr" (csrrw, csrrs, csrrc); volume II for the bits. */
#ifndef KW_ARCH_RISCV_CSR_H
#define KW_ARCH_RISCV_CSR_H

#include <stdint.h>

/* Bits of mstatus. */
#define KW_RISCV_MSTATUS_MIE  0x00000008u   /* interrupts are enabled */
#define KW_RISCV_MSTATUS_MPIE 0x00000080u   /* MIE before the trap */
#define KW_RISCV_MSTATUS_MPP  0x00001800u   /* privilege mode before the trap: 3 machine, 0 user */
/* Bits of mie and mip. */
#define KW_RISCV_MIE_MSIE 0x00000008u       /* software interrupt */
#define KW_RISCV_MIE_MTIE 0x00000080u       /* timer interrupt */
#define KW_RISCV_MIE_MEIE 0x00000800u       /* external interrupt */

/* Returns the value of the CSR. */
#define kw_riscv_csr_read(csr) __extension__ ({ \
    uint32_t kw_v_; \
    __asm__ volatile("csrr %0, " #csr : "=r"(kw_v_)); \
    kw_v_; })
/* Writes the CSR. */
#define kw_riscv_csr_write(csr, value) \
    __asm__ volatile("csrw " #csr ", %0" : : "r"((uint32_t)(value)) : "memory")
/* Sets the bits that are 1 in `bits`. */
#define kw_riscv_csr_set(csr, bits) \
    __asm__ volatile("csrs " #csr ", %0" : : "r"((uint32_t)(bits)) : "memory")
/* Clears the bits that are 1 in `bits`. */
#define kw_riscv_csr_clear(csr, bits) \
    __asm__ volatile("csrc " #csr ", %0" : : "r"((uint32_t)(bits)) : "memory")
/* Writes the CSR and returns the old value. */
#define kw_riscv_csr_swap(csr, value) __extension__ ({ \
    uint32_t kw_v_; \
    __asm__ volatile("csrrw %0, " #csr ", %1" : "=r"(kw_v_) : "r"((uint32_t)(value)) : "memory"); \
    kw_v_; })
/* Clears bits and returns the old value: "mask interrupts and remember whether they were on" is
 * kw_riscv_csr_read_clear(mstatus, KW_RISCV_MSTATUS_MIE). */
#define kw_riscv_csr_read_clear(csr, bits) __extension__ ({ \
    uint32_t kw_v_; \
    __asm__ volatile("csrrc %0, " #csr ", %1" : "=r"(kw_v_) : "r"((uint32_t)(bits)) : "memory"); \
    kw_v_; })
/* Sets bits and returns the old value. */
#define kw_riscv_csr_read_set(csr, bits) __extension__ ({ \
    uint32_t kw_v_; \
    __asm__ volatile("csrrs %0, " #csr ", %1" : "=r"(kw_v_) : "r"((uint32_t)(bits)) : "memory"); \
    kw_v_; })

#endif /* KW_ARCH_RISCV_CSR_H */
