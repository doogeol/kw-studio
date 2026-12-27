/**
 * @file
 * \~english @brief kw-rtos: accessors for the RISC-V control and status registers (extension Zicsr, RV32).
 *           For architecture, SoC and board code; drivers must not include this file.
 *
 *           UNVERIFIED: checked by a compiler front end only; no code made from it has been assembled or run yet.
 *
 *           The number of a CSR is part of the instruction, so these are macros that take the NAME of the register as the
 *           assembler knows it: mstatus, mie, mtvec, mepc, mcause, mtval, mip, mscratch, mhartid, pmpcfg0, pmpaddr0 ... Each is
 *           one instruction and one atomic read-modify-write of the CSR. Values are uint32_t. All but kw_riscv_csr_read() are
 *           compiler barriers. Machine mode, any context. Build with _zicsr in -march.
 *
 *           Source: The RISC-V Instruction Set Manual, volume I, chapter "Zicsr" (csrrw, csrrs, csrrc); volume II for the bits.
 * \~korean  @brief kw-rtos의 RISC-V 제어 및 상태 레지스터 접근 매크로다(Zicsr 확장, RV32).
 *           아키텍처, SoC, 보드 코드에서 쓰며 드라이버는 이 파일을 포함하면 안 된다. 컴파일러 프런트엔드만 통과했고 생성 코드를
 *           어셈블하거나 실행해 검증하지 않았다. CSR 번호가 명령의 일부이므로 어셈블러가 아는 레지스터 이름을 매크로 인자로
 *           받는다(mstatus, mie, mtvec, mepc, mcause, mtval, mip, mscratch, mhartid, pmpcfg0, pmpaddr0 등). 각각 명령 하나로
 *           CSR을 원자적으로 읽고 수정하고 쓴다. 값의 형식은 uint32_t다. kw_riscv_csr_read()를 제외하면 모두 컴파일러 배리어다.
 *           머신 모드의 모든 문맥에서 쓸 수 있다. 빌드 시 -march에 _zicsr를 넣는다. 출처는 The RISC-V Instruction Set Manual 1권
 *           ‘Zicsr’ 장(csrrw, csrrs, csrrc)과 비트를 설명하는 2권이다.
 */
#ifndef KW_ARCH_RISCV_CSR_H
#define KW_ARCH_RISCV_CSR_H

#include <stdint.h>

/**
 * \~english @brief Bits of mstatus.
 * \~korean  @brief mstatus 비트
 */
#define KW_RISCV_MSTATUS_MIE  0x00000008u   /**<
     * \~english @brief interrupts are enabled
     * \~korean  @brief 인터럽트가 켜져 있다.
     */
#define KW_RISCV_MSTATUS_MPIE 0x00000080u   /**<
     * \~english @brief MIE before the trap
     * \~korean  @brief 트랩 전의 MIE
     */
#define KW_RISCV_MSTATUS_MPP  0x00001800u   /**<
     * \~english @brief privilege mode before the trap: 3 machine, 0 user
     * \~korean  @brief 트랩 전 특권 모드로 3은 머신, 0은 사용자다.
     */
/**
 * \~english @brief Bits of mie and mip.
 * \~korean  @brief mie와 mip 비트
 */
#define KW_RISCV_MIE_MSIE 0x00000008u       /**<
     * \~english @brief software interrupt
     * \~korean  @brief 소프트웨어 인터럽트
     */
#define KW_RISCV_MIE_MTIE 0x00000080u       /**<
     * \~english @brief timer interrupt
     * \~korean  @brief 타이머 인터럽트
     */
#define KW_RISCV_MIE_MEIE 0x00000800u       /**<
     * \~english @brief external interrupt
     * \~korean  @brief 외부 인터럽트
     */

/**
 * \~english @brief Returns the value of the CSR.
 * \~korean  @brief CSR 값을 반환한다.
 */
#define kw_riscv_csr_read(csr) __extension__ ({ \
    uint32_t kw_v_; \
    __asm__ volatile("csrr %0, " #csr : "=r"(kw_v_)); \
    kw_v_; })
/**
 * \~english @brief Writes the CSR.
 * \~korean  @brief CSR에 쓴다.
 */
#define kw_riscv_csr_write(csr, value) \
    __asm__ volatile("csrw " #csr ", %0" : : "r"((uint32_t)(value)) : "memory")
/**
 * \~english @brief Sets the bits that are 1 in `bits`.
 * \~korean  @brief `bits`에서 1인 비트를 설정한다.
 */
#define kw_riscv_csr_set(csr, bits) \
    __asm__ volatile("csrs " #csr ", %0" : : "r"((uint32_t)(bits)) : "memory")
/**
 * \~english @brief Clears the bits that are 1 in `bits`.
 * \~korean  @brief `bits`에서 1인 비트를 지운다.
 */
#define kw_riscv_csr_clear(csr, bits) \
    __asm__ volatile("csrc " #csr ", %0" : : "r"((uint32_t)(bits)) : "memory")
/**
 * \~english @brief Writes the CSR and returns the old value.
 * \~korean  @brief CSR에 쓰고 이전 값을 반환한다.
 */
#define kw_riscv_csr_swap(csr, value) __extension__ ({ \
    uint32_t kw_v_; \
    __asm__ volatile("csrrw %0, " #csr ", %1" : "=r"(kw_v_) : "r"((uint32_t)(value)) : "memory"); \
    kw_v_; })
/**
 * \~english @brief Clears bits and returns the old value: "mask interrupts and remember whether they were on" is
 *           kw_riscv_csr_read_clear(mstatus, KW_RISCV_MSTATUS_MIE).
 * \~korean  @brief 비트를 지우고 이전 값을 반환한다.
 *           인터럽트를 막고 원래 켜져 있었는지 기억하려면 kw_riscv_csr_read_clear(mstatus, KW_RISCV_MSTATUS_MIE)를 쓴다.
 */
#define kw_riscv_csr_read_clear(csr, bits) __extension__ ({ \
    uint32_t kw_v_; \
    __asm__ volatile("csrrc %0, " #csr ", %1" : "=r"(kw_v_) : "r"((uint32_t)(bits)) : "memory"); \
    kw_v_; })
/**
 * \~english @brief Sets bits and returns the old value.
 * \~korean  @brief 비트를 설정하고 이전 값을 반환한다.
 */
#define kw_riscv_csr_read_set(csr, bits) __extension__ ({ \
    uint32_t kw_v_; \
    __asm__ volatile("csrrs %0, " #csr ", %1" : "=r"(kw_v_) : "r"((uint32_t)(bits)) : "memory"); \
    kw_v_; })

#endif /* KW_ARCH_RISCV_CSR_H / KW_ARCH_RISCV_CSR_H 끝 */
