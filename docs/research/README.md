# Research notes

Facts taken from manuals, standards and public sources, with their source. Tags: [V] verified in the source, [M] from memory, [A] assumed.
Hardware of the target chip (addresses, UART, I2C, SPI and SPMI controllers) is unknown and not described here.

| Note | Content |
|---|---|
| [boot-images.md](boot-images.md) | Boot chain and image formats: prior art and a minimal design for BL0 (16 KB ROM), BL1 and raw A/B images |
| [call-cost.md](call-cost.md) | What the call paths of the present design cost (baseline, 2026-12-24) |
| [cortex-m-arch.md](cortex-m-arch.md) | Cortex-M architecture facts for the kw-rtos port (M0 / M0+ / M3 / M4F / M7): exceptions, FPU, caches, barriers, MPU, SVC, exclusives |
| [devicetree-min.md](devicetree-min.md) | Minimal devicetree for kw-rtos: DTS subset and a build-time generator of plain const C |
| [dma250.md](dma250.md) | Arm CoreLink DMA-250 — implementation reference for a driver author |
| [dma330.md](dma330.md) | Arm CoreLink DMA-330 (PrimeCell PL330) DMA controller — implementation reference |
| [dw-mshc.md](dw-mshc.md) | Synopsys DesignWare Mobile Storage Host Controller (DW MSHC, "dw_mmc") — implementation reference for a driver author |
| [dwc-mshc-sdhci.md](dwc-mshc-sdhci.md) | SDHCI standard register set + Synopsys DWC_mshc (SDHCI-compatible host) - implementation reference |
| [emmc-jedec.md](emmc-jedec.md) | eMMC device protocol (JEDEC JESD84-B51, e.MMC 5.1) - implementation reference |
| [linux-driver-model.md](linux-driver-model.md) | Linux driver model and subsystem interfaces: reference for a very light re-implementation (kw-rtos) |
| [mutex-no-atomics.md](mutex-no-atomics.md) | Mutual exclusion between CPU cores without atomic read-modify-write instructions (kw-rtos) |
| [pl080.md](pl080.md) | Arm PrimeCell DMA Controller PL080 (DMAC) and PL081: implementation reference |
| [posix-minimal.md](posix-minimal.md) | A very light POSIX-like layer for user-executable modules (kw-rtos) |
| [riscv-port.md](riscv-port.md) | RISC-V (RV32, machine mode, microcontroller class): facts for the kw-rtos port and for relocatable loadable modules |
| [spi-nor-extended.md](spi-nor-extended.md) | SPI NOR: quad, protection, security registers, per maker |
| [spmi.md](spmi.md) | MIPI SPMI (System Power Management Interface) v2.0: protocol reference from public sources, and a minimal RTOS abstraction |
| [thin-layers.md](thin-layers.md) | Thin layers: what a call through the layers costs, and how to make it short |
| [zephyr-structure.md](zephyr-structure.md) | Zephyr source tree, architecture layering, LLEXT symbol tables and register helpers: reference for kw-rtos |
