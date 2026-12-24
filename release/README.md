# release: the product out of finished files

Takes the finished files of the ROM code, the BL1 and the firmware, checks each against the boot contract and all of them against
each other, and writes one directory with a manifest. It also puts BL1 and firmware images together into the content of a boot
medium. It builds nothing, changes no image and signs nothing.

It belongs to none of the three projects and shares nothing with them, nor with the chain test. Its inputs are the files named on
the command line; nothing in the programs refers to a path of a project. `contract.py` is its own reader of the boot contract 1.0
(`boot-contract.md` in the `docs` folder of the repository; "[4.2]" in the sources is a section of it). "Fits" means: the CRCs are
right and the numbers agree. It says nothing about who made a file: this is not secure boot.

Needed: Python 3.10 or later, standard library only.

## Use

The files in these lines: `rom.bin` of kw-rom, `bl1.img` of kw-bl1, `firmware.img` of kw-rtos, all for the chip `kwc1`.

```
python3 kwrelease.py info bl1.img
python3 kwrelease.py assemble -o product-1 --fw firmware.img --bl1 bl1.img --rom rom.bin --rom-version 1 --chip chips/kwc1.json
python3 kwrelease.py verify product-1
python3 kwrelease.py info product-1
python3 kwrelease.py medium --layout 3 -o nor.bin --slot 1=bl1.img 2=bl1.img 3=firmware.img --chip chips/kwc1.json
```

Exit status: 0 done; 1 refused, every reason is printed and nothing was written; 2 wrong command line.

### assemble

| Option | Meaning |
|---|---|
| `-o OUT` | the release directory. It must not exist: a release is never replaced |
| `--fw DIR...` | a release directory of the firmware project (`kw release`): taken as a whole, after its own hashes and its manifest were compared with its images. Or a single `firmware.img` |
| `--bl1 FILE\|DIR...` | `bl1.img`, or the build directory it is in; then `bl1.elf` and `bl1.map` come along |
| `--rom FILE\|DIR` | `rom.bin`, or the directory of a frozen ROM (`tools/freeze.py` of kw-rom), whose `MANIFEST.txt` gives version and chip |
| `--rom-version N` | the version of the ROM when only `rom.bin` or nothing is given. With several masks in the field: the lowest |
| `--chip FILE.json` | the numbers of the chip, as in `chips/`. The product is then for this chip only |
| `--gate 'COMMAND'` | runs after the checks, may be given more than once |
| `--gate-seconds S` | the longest time of one gate, 1800 without the option |
| `--name NAME` | name of the product; without it the last part of `OUT` |

A release is refused when

- a file is damaged, cut off, of the wrong kind, or not what a packing tool writes [2.1 to 2.4];
- a firmware does not start behind **every** BL1 given for the same board. A device holds two copies of each, and any pair of them
  may meet [4.2]. So a BL1 that is too old for one of the firmware images has to stay out;
- a board named by a firmware has no BL1 here and the ROM cannot start the firmware directly [4.1];
- a BL1 is for boards that no firmware of the release runs on, or the ROM would refuse it;
- an image asks for a ROM version and none is known.

Without `--chip` the CPU kind, the RAM addresses, the loader area and the ROM's size cannot be compared with the chip, and a
release may hold several chips. The report and the manifest list what was not checked. They also carry warnings, which refuse
nothing: placeholder hardware, sources that were not committed, a ROM made as a trial, test chips.

A **gate** is a command that must end with status 0. `{rom}`, `{bl1}` and `{fw}` stand for the files in the new release; a command
that names `{bl1}` or `{fw}` runs once for every pair that meets on a board. There is no shell: `|`, `>` and `*` are ordinary
characters. Its output is shown and only its hash is kept. The intended gate is the chain test, called here from the top of the
repository:

```
python3 release/kwrelease.py assemble -o product-2 --fw firmware.img --bl1 bl1.img --rom rom.bin --rom-version 1 \
    --chip release/chips/kwc1.json \
    --gate "python3 chain-test/run.py --chip kwref_arm --rom {rom} --bl1 {bl1} --fw {fw} --scenario good trial-bl1path stream"
```

`run.py` ends with status 2, which refuses the release, when a scenario lacks a file: name the scenarios that need no other
build, or put `--fw2`, `--bl1b` and `--bl1-stream` with their files into the command.

### The release directory

```
manifest.json                       everything below, sorted; no time, no user, no path of this computer
SHA256SUMS                          for `shasum -a 256 -c SHA256SUMS`
rom/rom.bin                         or all files of the frozen ROM
bl1/<chip>-<board>-v<version>/      bl1.img, and bl1.elf and bl1.map from a build directory
firmware/<name>/                    the release directory of the firmware as it was, or
firmware/<chip>-<board>-v<version>/firmware.img
```

The same input gives the same bytes, gates excepted. A second build with the same chip, board and version gets `-2`. In
`manifest.json`: `components` (role, path, SHA-256, size and header of every file), `matrix` (each firmware with each BL1 on each
board, `"bl1": null` = started by the ROM, with the verdict), `gates`, `chip`, `rom_version`, `not_checked`, `warnings`, `files`.

`verify` hashes every file again, refuses a missing or an additional one, reads all headers again and does all contract checks
again. It does not run the gates. It finds damage and mistakes, not an attacker, who can write a new manifest too.

### medium

Files for the provisioning of a device, with the slots where the contract has them [3]:

| `--layout` | Medium | Written |
|---|---|---|
| 1 | eMMC, boot areas | `OUT.boot1` and `OUT.boot2`, 512 KiB each, to byte 0 of boot area 1 and 2 |
| 2 | eMMC, user area | `OUT`, 1 MiB, to byte **0x100000** of the user area: what lies before the slots is not touched |
| 3 | SPI NOR | `OUT`, 1 MiB, to byte 0 |

`--slot N=FILE`: slots 1 and 2 take a BL1, 3 and 4 a firmware. A slot without a file is written as erased (0xFF), so nothing old
survives in it. The images must have a board in common, and on each such board every firmware must start behind every BL1; the
other checks are those of `assemble`. A new device needs no state record: its firmware starts unconfirmed and confirms itself.
`--confirm N` writes the confirm word of a slot in advance [4.3], for a chip whose RAM does not survive a warm reset. What an eMMC
needs besides (write reliability, sector size, protection) is in section 3.1 of the contract and cannot be put into a file.

## Chips

`chips/*.json` hold the numbers a check needs. They are written by hand from the data sheet, once more than in the projects: that is
how a wrong number in one of them is noticed. Both files here are the PLACEHOLDER chips of the contract. Numbers may be written as
`16384` or `"0x4000"`; other keys are ignored.

| Key | Meaning |
|---|---|
| `name`, `id` | name for the report, chip id [9.2] |
| `cpu_kinds` | the CPU kinds the chip runs [9.1] |
| `rom`, `code_ram`, `data_ram` | base and size in bytes |
| `loader_area` | bytes at the end of code RAM where a BL1 lives [6] |

## Tests

```
python3 selftest.py
python3 selftest.py planted
python3 selftest.py --rom rom.bin --bl1 bl1.img
```

The first line takes a few seconds and needs no file. The second plants mistakes in copies of the tool, one at a time, and each must
be found; it takes a few minutes. The third adds the files that two projects really built; `--rom` and `--bl1` take directories
too, and all files must be for one of the chips in `chips/`. **The firmware in these tests is a stand-in** (a header, a vector table,
filler bytes), so a pass says nothing about kw-rtos.

`ci/product.yml` is the CI job that joins the artifacts of the three projects. It is not active; its head says what is missing.
