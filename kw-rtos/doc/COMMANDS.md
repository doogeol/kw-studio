<!-- Generated from scripts/kwcli/commands.py: kw doc. Do not edit. -->
# Commands of `scripts/kw`

`kw` composes a command line of `kwbuild.py`, `cmake`, `ctest` or another script, prints it as `kw: $ <command>` on standard error and runs it. Everything it does for a build can be done without it.

```
kw [-C DIR] [--app DIR] [--root DIR]... [-n] [-q] <command>
```

| Option | Meaning |
|---|---|
| `-C DIR` | the kw-rtos tree; default: the one this script lies in |
| `--app DIR` | an application outside the tree (or environment variable KW_APP): its sources, its build/ |
| `--root DIR` | a directory with further boards/, soc/, dts/bindings/ or drivers/ |
| `-n` | print the commands on standard output, run none |
| `-q` | do not print the commands |

Exit status: 0 good; 1 the thing examined or built is wrong; 2 usage, or a tool or a part of kw-rtos is missing. 130: interrupted. A command marked "not built yet" is a plan: its part is not in this tree, and it ends with status 2.

`build/<board>` stands for `build/<board>-make` where Ninja is missing; the tree of board `sim` is `build/host`. With `--app` they lie in the directory of the application.

| Command | |
|---|---|
| [`doctor`](#kw-doctor) | the tools of this computer, and what does not work without the missing ones |
| [`list boards`](#kw-list-boards) | the boards |
| [`list socs`](#kw-list-socs) | the chips |
| [`list samples`](#kw-list-samples) | the samples of the tree |
| [`list options`](#kw-list-options) | configuration options with type, default and meaning |
| [`list tests`](#kw-list-tests) | the areas of the host tests; their tests are called &lt;area>.&lt;variant> |
| [`show board`](#kw-show-board) | every effective option, fact, device, budget, the identity and the runners, with the file each comes from |
| [`diff board`](#kw-diff-board) | the values in which two boards differ, with the files they come from |
| [`affected`](#kw-affected) | the boards that changed files can reach, one per line |
| [`build`](#kw-build) | build boards and print one table |
| [`test`](#kw-test) | build and run the host tests; without -L and -R all of them, those of the tools and of the build included |
| [`check`](#kw-check) | everything that must pass before a change is done |
| [`run`](#kw-run) | run an image as the board says (KW_RUNNER_RUN); the exit status is that of the program |
| [`size`](#kw-size) | the size table of images that are built |
| [`config`](#kw-config) | effective values of options, with range, layer and file |
| [`compdb`](#kw-compdb) | the compile commands of a board for an editor |
| [`clean`](#kw-clean) | remove build trees that were configured from this source directory |
| [`flash`](#kw-flash) | write an image to the chip (KW_RUNNER_FLASH) |
| [`debug`](#kw-debug) | start the debugger (KW_RUNNER_DEBUG) |
| [`console`](#kw-console) | connect to the console (KW_RUNNER_CONSOLE) |
| [`new board`](#kw-new-board) | a new board, or one derived from another (not built yet) |
| [`new soc`](#kw-new-soc) | a new chip, or one derived from another (not built yet) |
| [`new driver`](#kw-new-driver) | a driver of a class with binding, model and test (not built yet) |
| [`new arch`](#kw-new-arch) | the stubs of a port to another architecture (not built yet) |
| [`new app`](#kw-new-app) | an application outside the tree (not built yet) |
| [`new module`](#kw-new-module) | a loadable module outside the tree (not built yet) |
| [`port check`](#kw-port-check) | compare a port with the porting contract, one line per rule (not built yet) |
| [`port report`](#kw-port-report) | how far every port got, from the logs of its conformance runs (not built yet) |
| [`port doc`](#kw-port-doc) | the porting contract as a document (not built yet) |
| [`version`](#kw-version) | the version of kw-rtos, or the identity of images (not built yet) |
| [`release`](#kw-release) | build, test and pack the images of a release, twice, and compare the results (not built yet) |
| [`send`](#kw-send) | run a shell command of the device that takes a file (not built yet) |
| [`update`](#kw-update) | install an image in a slot of the device and see that it runs (not built yet) |
| [`log`](#kw-log) | the log of a device as text (not built yet) |
| [`status`](#kw-status) | threads, cores, devices and counters of a device (not built yet) |
| [`crash`](#kw-crash) | decode the crash record of a device (not built yet) |
| [`doc`](#kw-doc) | write the generated documents anew |
| [`help`](#kw-help) | this list, or everything about one command |

## kw doctor

```
kw doctor [--json] [--require BOARD,...]
```

The tools of this computer, and what does not work without the missing ones.

| Argument | Meaning |
|---|---|
| `--json` | for programs: JSON |
| `--require BOARD,...` | these boards must be buildable |

- Runs: &lt;tool> --version
- Writes: nothing
- Status 1: the host tests or a required board cannot be built

## kw list boards

```
kw list boards [--tree] [--json]
```

The boards.

| Argument | Meaning |
|---|---|
| `--tree` | families, with SoC and CPU: a base, then what is derived from it |
| `--json` | for programs: JSON |

- Runs: nothing
- Writes: nothing

## kw list socs

```
kw list socs
```

The chips.

- Runs: nothing
- Writes: nothing

## kw list samples

```
kw list samples
```

The samples of the tree.

- Runs: nothing
- Writes: nothing

## kw list options

```
kw list options [PATTERN]
```

Configuration options with type, default and meaning.

| Argument | Meaning |
|---|---|
| `PATTERN` | part of the name, or a pattern with * and ? |

- Runs: nothing
- Writes: nothing
- Status 1: no option matches

## kw list tests

```
kw list tests
```

The areas of the host tests; their tests are called &lt;area>.&lt;variant>.

- Runs: nothing
- Writes: nothing

## kw show board

```
kw show board [NAME] [--image NAME] [--json]
```

Every effective option, fact, device, budget, the identity and the runners, with the file each comes from.

| Argument | Meaning |
|---|---|
| `NAME` | board; default ref_m3 |
| `--image NAME` | this image or object set; default: the one that changes the fewest values of the board |
| `--json` | for programs: JSON |

- Runs: cmake (configure)
- Writes: build/&lt;board>
- Status 1: the board cannot be configured

## kw diff board

```
kw diff board A B [--json]
```

The values in which two boards differ, with the files they come from.

| Argument | Meaning |
|---|---|
| `A` | board |
| `B` | board |
| `--json` | for programs: JSON |

- Runs: cmake (configure), once per board
- Writes: build/&lt;board> of both
- Status 1: they differ

## kw affected

```
kw affected (--since REV | FILE...)
```

The boards that changed files can reach, one per line.

| Argument | Meaning |
|---|---|
| `--since REV` | the files that differ from this git revision, new files included |
| `FILE` | these files |

- Runs: git diff, git ls-files (with --since)
- Writes: nothing

## kw build

```
kw build [BOARD...] [--all] [--since REV] [-t TARGET]... [-D NAME=VALUE]... [-j N] [--make] [--keep-going]
```

Build boards and print one table.

| Argument | Meaning |
|---|---|
| `BOARD` | boards; none: all of them |
| `--all` | all of them, as without BOARD |
| `--since REV` | those of "kw affected --since REV" |
| `-t, --target TARGET` | CMake target, such as the name of an image; default all |
| `-D, --define NAME=VALUE` | CMake variable or option (KW_CFG_X=v) |
| `-j, --jobs N` | parallel jobs; default: CMAKE_BUILD_PARALLEL_LEVEL, else one per CPU |
| `--make` | Unix Makefiles, even where Ninja is there |
| `--keep-going` | go on with the next board after a failure |

- Runs: kwbuild.py
- Writes: build/&lt;board>, build/summary.json
- Status 1: a board failed

## kw test

```
kw test [-L LABEL]... [-R REGEX] [--list] [--make]
```

Build and run the host tests; without -L and -R all of them, those of the tools and of the build included.

| Argument | Meaning |
|---|---|
| `-L, --label LABEL` | tests with a label that matches: area-&lt;area>, cores-&lt;nn>, tickless, tool, emu |
| `-R, --regex REGEX` | tests whose name matches |
| `--list` | print the names, run none |
| `--make` | Unix Makefiles, even where Ninja is there |

- Runs: cmake (configure, build), ctest
- Writes: build/host
- Status 1: a test or the build failed, or no test matches

## kw check

```
kw check [--quick]
```

Everything that must pass before a change is done.

| Argument | Meaning |
|---|---|
| `--quick` | the host tests only |

- Runs: cmake: target check-all of the host tree, with --quick: check
- Writes: build/
- Status 1: something failed

## kw run

```
kw run BOARD [IMAGE] [--timeout SECONDS] [-- ARGS...]
```

Run an image as the board says (KW_RUNNER_RUN); the exit status is that of the program.

| Argument | Meaning |
|---|---|
| `BOARD` | board |
| `IMAGE` | image; may be left out where the board has one |
| `--timeout SECONDS` | end the program after this time (status 124); it has no keyboard then |

- Runs: the runner of the board
- Writes: nothing

## kw size

```
kw size [BOARD...] [--all] [--md] [-o FILE]
```

The size table of images that are built.

| Argument | Meaning |
|---|---|
| `BOARD` | boards; none: all of them |
| `--all` | all of them, as without BOARD |
| `--md` | as Markdown |
| `-o, --output FILE` | write to this file |

- Runs: kwsize.py report
- Writes: FILE of -o

## kw config

```
kw config BOARD [NAME...] [--image NAME] [--json]
```

Effective values of options, with range, layer and file.

| Argument | Meaning |
|---|---|
| `BOARD` | board |
| `NAME` | options; none: all of them |
| `--image NAME` | this image or object set; default: the one that changes the fewest values of the board |
| `--json` | for programs: JSON |

- Runs: cmake (configure)
- Writes: build/&lt;board>
- Status 1: no such option (the nearest name is printed)

## kw compdb

```
kw compdb [BOARD]
```

The compile commands of a board for an editor.

| Argument | Meaning |
|---|---|
| `BOARD` | board; default ref_m3 |

- Runs: cmake -E copy; cmake (configure) where the tree has none
- Writes: compile_commands.json

## kw clean

```
kw clean [BOARD...] [--all]
```

Remove build trees that were configured from this source directory.

| Argument | Meaning |
|---|---|
| `BOARD` | boards |
| `--all` | every tree below build/ |

- Runs: cmake -E rm -rf
- Writes: removes build/&lt;board>
- Status 1: a tree is in use

## kw flash

```
kw flash BOARD [IMAGE] [--port DEVICE] [--baud N] [--log FILE]
```

Write an image to the chip (KW_RUNNER_FLASH).

| Argument | Meaning |
|---|---|
| `BOARD` | board |
| `IMAGE` | image; may be left out where the board has one |
| `--port DEVICE` | serial device |
| `--baud N` | its speed; default 115200 |
| `--log FILE` | copy the output to this file |

- Runs: the runner of the board
- Writes: FILE of --log

## kw debug

```
kw debug BOARD [IMAGE] [--port DEVICE] [--baud N] [--log FILE]
```

Start the debugger (KW_RUNNER_DEBUG).

| Argument | Meaning |
|---|---|
| `BOARD` | board |
| `IMAGE` | image; may be left out where the board has one |
| `--port DEVICE` | serial device |
| `--baud N` | its speed; default 115200 |
| `--log FILE` | copy the output to this file |

- Runs: the runner of the board
- Writes: FILE of --log

## kw console

```
kw console BOARD [IMAGE] [--port DEVICE] [--baud N] [--log FILE]
```

Connect to the console (KW_RUNNER_CONSOLE).

| Argument | Meaning |
|---|---|
| `BOARD` | board |
| `IMAGE` | image; may be left out where the board has one |
| `--port DEVICE` | serial device |
| `--baud N` | its speed; default 115200 |
| `--log FILE` | copy the output to this file |

- Runs: the runner of the board
- Writes: FILE of --log

## kw new board

```
kw new board NAME [--from BASE] [--soc SOC] [--cpu KIND] [--chip-id N] [--board-id N] [--same-identity] [--dry]
```

A new board, or one derived from another.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `NAME` | name of the board |
| `--from BASE` | derive from this one: only the differences are written |
| `--soc SOC` | its chip |
| `--cpu KIND` | CPU kind of include/kw/cpu_kind.h |
| `--chip-id N` | chip id of the boot contract; default: the next free test number |
| `--board-id N` | board id of the boot contract; default: the lowest free one of the chip |
| `--same-identity` | a silicon revision on an unchanged board: it keeps the numbers of its base |
| `--dry` | print the names of the files, write nothing |

- Runs: nothing: it fills templates of scripts/kwcli/templates/
- Writes: boards/&lt;name>/
- Status 1: a file exists, the base is unknown, or the identity is taken

## kw new soc

```
kw new soc NAME [--from BASE] [--cpu KIND] [--chip-id N] [--dry]
```

A new chip, or one derived from another.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `NAME` | name of the chip |
| `--from BASE` | derive from this one: only the differences are written |
| `--cpu KIND` | CPU kind of include/kw/cpu_kind.h |
| `--chip-id N` | chip id of the boot contract; default: the next free test number |
| `--dry` | print the names of the files, write nothing |

- Runs: nothing: it fills templates of scripts/kwcli/templates/
- Writes: soc/&lt;name>/
- Status 1: a file exists, the base is unknown, or the identity is taken

## kw new driver

```
kw new driver NAME --class CLASS [--compatible NAME] [--dry]
```

A driver of a class with binding, model and test.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `NAME` | name of the driver |
| `--class CLASS` | class of dts/bindings/classes.json |
| `--compatible NAME` | devicetree name; default: made from the name |
| `--dry` | print the names of the files, write nothing |

- Runs: nothing: it fills templates of scripts/kwcli/templates/
- Writes: drivers/, dts/bindings/, tests/
- Status 1: a file exists, the base is unknown, or the identity is taken

## kw new arch

```
kw new arch NAME [--dry]
```

The stubs of a port to another architecture.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `NAME` | name of the architecture |
| `--dry` | print the names of the files, write nothing |

- Runs: nothing: it fills templates of scripts/kwcli/templates/
- Writes: arch/&lt;name>/
- Status 1: a file exists, the base is unknown, or the identity is taken

## kw new app

```
kw new app NAME [--dir DIR] [--dry]
```

An application outside the tree.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `NAME` | name of the application |
| `--dir DIR` | where; default: ./&lt;name> |
| `--dry` | print the names of the files, write nothing |

- Runs: nothing: it fills templates of scripts/kwcli/templates/
- Writes: DIR
- Status 1: a file exists, the base is unknown, or the identity is taken

## kw new module

```
kw new module NAME [--dir DIR] [--kind KIND] [--dry]
```

A loadable module outside the tree.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `NAME` | name of the module |
| `--dir DIR` | where; default: ./&lt;name> |
| `--kind KIND` | driver: called by the firmware; app: a program with main() |
| `--dry` | print the names of the files, write nothing |

- Runs: nothing: it fills templates of scripts/kwcli/templates/
- Writes: DIR
- Status 1: a file exists, the base is unknown, or the identity is taken

## kw port check

```
kw port check BOARD [--strict] [--json]
```

Compare a port with the porting contract, one line per rule.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `BOARD` | board |
| `--strict` | a placeholder is a failure |
| `--json` | for programs: JSON |

- Runs: kwbuild.py --target port_conf, kwcheck.py port
- Writes: build/&lt;board>/port-check.json
- Status 1: something is missing

## kw port report

```
kw port report [LOG...] [-o FILE]
```

How far every port got, from the logs of its conformance runs.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `LOG` | further logs |
| `-o, --output FILE` | write to this file |

- Runs: nothing
- Writes: doc/porting/STATUS.md
- Status 1: a log is damaged or claims an item that the contract does not know

## kw port doc

```
kw port doc [--check]
```

The porting contract as a document.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `--check` | compare only |

- Runs: nothing
- Writes: doc/porting/CONTRACT.md
- Status 1: the document is stale

## kw version

```
kw version [FILE...]
```

The version of kw-rtos, or the identity of images.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `FILE` | ELF, .img or .bin files |

- Runs: nothing
- Writes: nothing
- Status 1: a file holds no identity

## kw release

```
kw release (BOARD... | --family BASE) --image-version N [--image NAME]... [-o DIR] [--notes FILE] [--allow-dirty] [--allow-placeholder] [--skip-tests] [--once] [--sign-cmd COMMAND] [--sig-size N] [-j N] [--dry]
```

Build, test and pack the images of a release, twice, and compare the results.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `BOARD` | boards |
| `--family BASE` | a board and all that are derived from it |
| `--image-version N` | version in the boot header |
| `--image NAME` | image; without it all images of the application |
| `-o, --output DIR` | where the release directory goes |
| `--notes FILE` | text for NOTES.md |
| `--allow-dirty` | accept changes that are not committed |
| `--allow-placeholder` | accept placeholder hardware |
| `--skip-tests` | do not run the host tests |
| `--once` | build once, compare nothing |
| `--sign-cmd COMMAND` | program that signs {tbs} into {sig} |
| `--sig-size N` | bytes that the signature takes |
| `-j, --jobs N` | parallel jobs; default: CMAKE_BUILD_PARALLEL_LEVEL, else one per CPU |
| `--dry` | print the names of the files, write nothing |

- Runs: git archive, kwbuild.py, the tests
- Writes: the release directory
- Status 1: refused, or the two builds differ

## kw send

```
kw send (--port DEVICE | --cmd COMMAND | --emu BOARD) [--baud N] FILE -- COMMAND...
```

Run a shell command of the device that takes a file.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `--port DEVICE` | serial device |
| `--cmd COMMAND` | a program whose standard input and output are the console |
| `--emu BOARD` | the simulator with the image of this board |
| `--baud N` | its speed; default 115200 |
| `FILE` | the file |

- Runs: nothing
- Writes: nothing
- Status 1: the device refused it

## kw update

```
kw update (--port DEVICE | --cmd COMMAND | --emu BOARD) [--baud N] IMAGE [--type TYPE] [--trial SECONDS] [--confirm] [--mirror] [--raw]
```

Install an image in a slot of the device and see that it runs.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `--port DEVICE` | serial device |
| `--cmd COMMAND` | a program whose standard input and output are the console |
| `--emu BOARD` | the simulator with the image of this board |
| `--baud N` | its speed; default 115200 |
| `IMAGE` | image file (.img) |
| `--type TYPE` | default: what its header says |
| `--trial SECONDS` | watchdog of the trial start |
| `--confirm` | confirm the running trial |
| `--mirror` | afterwards the same loader in the other slot |
| `--raw` | without checked blocks |

- Runs: nothing
- Writes: nothing
- Status 1: refused, or the old image came back

## kw log

```
kw log (--port DEVICE | --cmd COMMAND | --emu BOARD | --file FILE) [--baud N] [--elf FILE]... [--release DIR]... [--history] [--json]
```

The log of a device as text.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `--port DEVICE` | serial device |
| `--cmd COMMAND` | a program whose standard input and output are the console |
| `--emu BOARD` | the simulator with the image of this board |
| `--baud N` | its speed; default 115200 |
| `--file FILE` | a captured console |
| `--elf FILE` | image whose build id is looked for |
| `--release DIR` | release directory whose images are looked through |
| `--history` | the records that are still kept |
| `--json` | for programs: JSON |

- Runs: nothing
- Writes: nothing

## kw status

```
kw status (--port DEVICE | --cmd COMMAND | --emu BOARD) [--baud N] [--watch SECONDS] [--elf FILE]... [--json]
```

Threads, cores, devices and counters of a device.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `--port DEVICE` | serial device |
| `--cmd COMMAND` | a program whose standard input and output are the console |
| `--emu BOARD` | the simulator with the image of this board |
| `--baud N` | its speed; default 115200 |
| `--watch SECONDS` | again and again, with the load in between |
| `--elf FILE` | image whose build id is looked for |
| `--json` | for programs: JSON |

- Runs: nothing
- Writes: nothing

## kw crash

```
kw crash (--port DEVICE | --cmd COMMAND | --emu BOARD | --file FILE | --area FILE) [--baud N] [--elf FILE]... [--release DIR]... [--clear] [--json]
```

Decode the crash record of a device.

**Not built yet:** this tree has no code for it. What follows is what it is going to do.

| Argument | Meaning |
|---|---|
| `--port DEVICE` | serial device |
| `--cmd COMMAND` | a program whose standard input and output are the console |
| `--emu BOARD` | the simulator with the image of this board |
| `--baud N` | its speed; default 115200 |
| `--file FILE` | a captured console |
| `--area FILE` | a memory dump of the crash area |
| `--elf FILE` | image whose build id is looked for |
| `--release DIR` | release directory whose images are looked through |
| `--clear` | remove the record from the device afterwards |
| `--json` | for programs: JSON |

- Runs: arm-none-eabi-addr2line
- Writes: nothing
- Status 1: no record, a damaged one, or no ELF with its build id

## kw doc

```
kw doc [--check]
```

Write the generated documents anew.

| Argument | Meaning |
|---|---|
| `--check` | compare only |

- Runs: kwconf.py doc
- Writes: doc/
- Status 1: with --check: a document is stale

## kw help

```
kw help [COMMAND...]
```

This list, or everything about one command.

| Argument | Meaning |
|---|---|
| `COMMAND` | command |

- Runs: nothing
- Writes: nothing
