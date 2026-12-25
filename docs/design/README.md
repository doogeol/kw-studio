# Design documents

Working documents of the restructuring, in the state of the last push. They are written for the people who implement the code and are long.
Where the code and a document differ, the code that has been reviewed is right. Files named `tmp-*`, `briefs/`, `logs/` and `*.json` are
experiments and raw results that are not in the repository. The boot contract stands at [../boot-contract.md](../boot-contract.md).

Precedence: `SEPARATION.md`, then the last entry of `decisions/shared.md` section 21, then `thin-layers.md`, then the area documents.

| Document | Content |
|---|---|
| [FRAME.md](FRAME.md) | the first frame: goals and rules |
| [SEPARATION.md](SEPARATION.md) | ROM code, BL1 and firmware as three separate projects |
| [decisions/shared.md](decisions/shared.md) | decisions that bind all areas; section 21 lists the amendments, the newest wins |
| [thin-layers.md](thin-layers.md) | call paths: direct calls, one jump per driver call, exported symbols |
| [tree-build.md](tree-build.md) | tree and build system |
| [dt-driver-model.md](dt-driver-model.md) | devicetree and driver model |
| [arch-locks.md](arch-locks.md) | architecture layer, atomics, locks, start |
| [modules-symbols.md](modules-symbols.md) | loadable modules and exported symbols |
| [bus-class.md](bus-class.md) | clock, serial, I2C, SPI, flash, block, SPMI, timer, watchdog |
| [dma.md](dma.md) | DMA class, PL080, DMA-330, DMA-250 |
| [emmc.md](emmc.md) | eMMC subsystem and the two Synopsys hosts |
| [posix-isolation.md](posix-isolation.md) | POSIX layer and optional isolation |
| [systems.md](systems.md) | build front end, porting, operation |
| [boot-firmware.md](boot-firmware.md) | firmware side of booting and updating |
| [kw-rom.md](kw-rom.md) | ROM code |
| [kw-bl1.md](kw-bl1.md) | BL1 |
| [boot-structure.md](boot-structure.md) | structure of kw-rom and kw-bl1, the same as that of kw-rtos |
| [boot-chain-test.md](boot-chain-test.md) | chain test |
| [decisions/arch-locks.md](decisions/arch-locks.md) | record of the first decisions, superseded where the area document differs |
| [decisions/dt-driver-model.md](decisions/dt-driver-model.md) | record of the first decisions, superseded where the area document differs |
| [decisions/modules-symbols.md](decisions/modules-symbols.md) | record of the first decisions, superseded where the area document differs |
| [decisions/tree-build.md](decisions/tree-build.md) | record of the first decisions, superseded where the area document differs |
| [docs-plan.md](docs-plan.md) | record of the first decisions, superseded where the area document differs |
| [heap-tlsf.md](heap-tlsf.md) | record of the first decisions, superseded where the area document differs |
| [i2c-target.md](i2c-target.md) | record of the first decisions, superseded where the area document differs |
| [native-apps.md](native-apps.md) | record of the first decisions, superseded where the area document differs |
| [nor-user.md](nor-user.md) | record of the first decisions, superseded where the area document differs |
| [spi-dma.md](spi-dma.md) | record of the first decisions, superseded where the area document differs |
