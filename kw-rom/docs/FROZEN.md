# Frozen ROMs

The register of every ROM that went to a mask: one line each, never changed and never removed. `tools/freeze.py make` adds
the line; its files are in `release/<chip>-v<ROM version>/`. How to freeze: [GUIDE.md](GUIDE.md), section 7.

The ROM version is counted here, across all chips and silicon revisions: every new mask, of whichever chip, takes the next
number (contract 9.2). An image asks for a lowest ROM version and a later stage chooses its work-arounds by it, so a number
must mean the same ROM everywhere. The versions 1 to 3 in `chips/` belong to placeholder chips and were never frozen.

| Chip | Chip id | ROM version | Board | SHA-256 of `rom.bin` | Compiler |
|---|---|---|---|---|---|
