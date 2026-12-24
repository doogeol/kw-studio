# Design: loadable modules, load-time symbol linking, export table, packer, SDK

> **ORDER OF THE OWNER, 2026-12-24 08:30, wins over everything below:** ROM code (BL0), BL1 and firmware (kw-rtos) are three completely separate projects in
> separate folders and share NOTHING: no source, header, driver, build file, script or test. Read `SEPARATION.md` first. Every
> statement below about image kinds `bl0` / `bl1`, "kernel-less" or "boot-safe" drivers, `--model none`, a shared slot selection, `boot/common`, or about reusing
> kw-rtos code in a boot loader is VOID.

> **ORDER OF THE OWNER, 2026-12-24 11:20 (thin-layers):** a module calls the firmware through its own literal and `BLX`; exports are marked by a line
> beside the function, in groups. `thin-layers.md` (3, 4) wins over this document; its section 12 is carried in here and every changed place is marked
> "(thin-layers)". `EXP` and `CHIEF` hold the form before this order (veneers for every import, `*.exp` manifests, class tokens): where a marked place and
> a listing differ, the marked place is what gets built. The changes of `stubs`, `pack` and `table` have not been run as code. The module-call half (package TL3b: `-mlong-calls`,
> `stubs`, `pack`) goes ahead: N1 of thin-layers.md 15 is accepted (`decisions/shared.md` 21, entry 13:25, whose decisions are marked "(13:25)" here). Files of either form load. "(INT-n)" marks the corrections of the integration review of 2026-12-24 (drivers and storage),
> "(IP-n)" those of its part about modules, programs, POSIX and isolation, "(OP-n)" those for start, update and operation; they win over `CHIEF` and `EXP` too.

Area `modules-symbols`. Binding inputs: `decisions/shared.md`, `decisions/modules-symbols.md` ("record"; M1..M23 are its
items). Paths are relative to `kw-rtos` unless they start with `/`.

`EXP` = `design/tmp-judge-modules-symbols/final`: the tested reference
implementation. Every listing headed **File** is copied from it by a script and is complete unless it says otherwise; copy
from there while the directory exists. If a file and this document differ, the document wins. `EXP/tree`, `EXP/cm`
(private copies of kernel, shell and build prototype with stand-ins for other areas) are not deliverables.

`CHIEF` = `design/tmp-judge-modules-symbols/chief`: the design review
changed files and ran them there. Take these from `CHIEF`, not from `EXP`: `scripts/kwmod.py`, `include/kw/kw_module.h`,
`subsys/module/kw_module.c`, `subsys/module/kw_module_shell.c`, `cmake/module.cmake`, `samples/modhost/CMakeLists.txt`,
`samples/modules/CMakeLists.txt`, `tree/kernel/kernel.exp`, `tree/lib/libgcc64.exp`, `tree/lib/libgcc64s.exp`,
`test/test_module.c` (two rows and the POSIX stand-in), `test/test_kwmod.py` (one case). The listings below are these files; the one exception
is two lines of `samples/modhost/CMakeLists.txt` (3.9).
`CHIEF/review_patch.py` holds every code change next to the finding that caused it; section 11 is the summary.
`ADV` = `design/tmp-judge-modules-symbols/adv`: the experiments of the check
that produced the findings MS-1 to MS-19 (programs, logs); cited where a number comes from there.

Tags: [USER] owner decision; [M] measured or executed in `EXP` (arm-none-eabi-gcc 13.3.1 `-Os`, project warnings, Python
3.12, cmake 3.30 with Unix Makefiles); [C] the same in `CHIEF`, by the design review; [P] measured by an earlier note; [A] argued, not measured. "x / y" = Cortex-M0 /
Cortex-M3 bytes. **OPEN POINT n**: section 1.2. "Program" = user executable module, "driver module" = resident module.

How it works in ten lines (thin-layers): the firmware build reads the export lines beside its functions and makes a sorted table `{32-bit key, address}` and a key
file. A key is a hash of the symbol's name and of its C declaration with the structures it uses. A module is compiled
against headers and key file, never against the firmware ELF; every function that calls an import holds a literal word with its address, and the
first literal of an import is its *slot*, the word that holds the key in the file (only a branch from assembly needs an 8-byte veneer). `kwmod.py pack` writes a flat image plus a list of words to patch. The
loader streams the file into one memory block, replaces every key by the address from the table, adds the load address to
internal pointers, checks the CRC, registers the module and starts it. Rebuilt firmware moves addresses, not keys: the
same file keeps loading. A changed prototype or structure changes the key of exactly the symbols that use it, and the
module is refused with `KW_ENOSYM` instead of crashing. What no key can see is listed in 4.1.4.

## 1. Decisions

### 1.1 List

**D1 (M1, M2; replaced by thin-layers.md 3.1). On Arm an import is a word fix-up like data and address-of: modules are compiled with `-mlong-calls -mword-relocations`, a call is
`ldr r3,[pc,#n]; blx r3`, and the loader writes the function's address into the literal of the caller.** Cost per call: + 1 cycle on M0 and + 2 on M3 [T] instead of + 18 and + 5
through a veneer; RAM 4 B per function that calls the import instead of 8 B per import and 12 B once. Nine modules: import RAM 516 -> 324 B on M0, 376 -> 320 B on M3 [T]. Loader engine and file format
are unchanged. **A veneer with its slot (D2) remains** for an import that is the target of a branch relocation (hand-written assembly; the switch helpers `__gnu_thumb1_case_*`, which find their
table through LR) and for RISC-V until something is compiled for it. Rejected: patching the `BL` in place (0 cycles, but + 226 / 216 B of loader, a reach of 16 MB, and a veneer behind it all the same; N1, accepted: 13:25).

*The former decision, for its numbers (void on Arm):* one veneer and one slot per import, call sites plain `BL`. Seven modules, bytes of all images / all files [P]:

| | M0 image | M0 file | M3 image | M3 file |
|---|---|---|---|---|
| per-site fix-ups, `-mlong-calls`, slot per import | 3,624 | 4,416 | 3,624 | 4,404 |
| per-site fix-ups, smallest variant (no slot) | 3,392 | 4,068 | 3,400 | 4,068 |
| veneers (chosen until thin-layers) | **3,472** | **4,040** | **3,388** | **3,950** |

A call costs 4 B either way. Per-site: + 4 B literal and 2 file bytes per *function* that calls the import. Veneer: 8 B
+ 2 file bytes per *import*, + 12 B once on ARMv6-M. A function with one imported call: 16 against 10 B, with two calls 24
against 20, a tail call on M3 8 against 4 [P]. Reason: equal size, and (1) RISC-V has no literal-word call for RV32, so a
per-site scheme needs instruction patching in the loader; (2) compiler helpers reached with `BL` whatever the flags (the
M0 switch helpers, which find their table through LR) can be imported; (3) calls between the files of one module stay
branches; (4) the loader has one primitive, "add a value to an aligned 32-bit word", on every CPU. Rejected: per-site
fix-ups (reasons 1 to 3; on average 11 B per module smaller on M0); patching `BL` instructions (encoders in the loader, range
limit); `-fPIC` with a GOT, `-shared` with a PLT (more code, internal calls through the PLT). Cost: 8 B RAM per imported
function, one generated assembly file per module build. On RISC-V 16 B per import [A].

**D2 (M1). Veneer, only for the imports that D1 leaves to it (thin-layers): ARMv6-M `mov ip, pc; b tail` + slot with one shared 10-byte tail (8n + 12 B, 250 veneers per tail);
ARMv7-M `ldr.w pc, [pc]` + slot (8n B).** Reason: smallest from 4 imports on (19 imports: 164 B); r12 is free by the
procedure call standard and in GCC's switch-helper pattern. Rejected: self-contained 12 B veneer (228 B), grouped slots
(196 B). Cost: + 18 cycles per call on M0. The ARMv7-M veneer has never been executed (section 6.6).

**D3 (M2). The key sits in the slot; one stream of 16-bit units patches the image.** Bit 15 set: "this word holds a key:
look it up, make the result the current addend"; clear: "add the current addend". Reason: 80 / 76 B of loader code, 2
file bytes per import and per address word. Rejected: named relocation records (206 / 204 B, 8 file bytes per import);
import table at a fixed offset (348 / 302 B). Cost: image limit 128 KiB; the order of units carries meaning, `kwmod.py
info` prints it readably.

**D4 (M3). Container of 44 B: 24 B header, 16 B name, CRC-32 trailer.** `cpu` = `KW_CPU_KIND_*` with exact match; `prio`
0xFF = the firmware's default; `align` = 8, 16 or 32 B (cache-line aligned DMA buffers of driver modules); `flags` must be
0 (an old firmware must not accept a new-style file), bit 0 is reserved for a relocation table that holds only
`R_RISCV_RELATIVE` entries. Rejected: header CRC (a damaged size gives `KW_ENOMEM` or `KW_ENOEXEC`, nothing worse [M
fuzz]), private heap size. Cost: 44 file bytes, 0 B RAM.

**D5 (M4). Four small files: loader + registry, table lookup, shell commands, shared CRC.** Reason: size; the whole loader
is reached on the host with stand-ins for heap, lock and threads, so no kernel-free core (one indirect call, 30 B) is
needed for fuzzing. Budget lines: module support <= 2,368 B of code on M0 (measured 2,324 with all hooks on and the
shell's purge function [C]), kernel additions <= 600 B (**OPEN POINT 13**; amended 2026-12-24, cross-area). Rejected: separate core and registry (3.0 to 3.4 KB [P]).

**D6 (M5). The CRC decides first, then the imports.** Damaged = `KW_ENOEXEC`; intact but a strong import is unknown =
`KW_ENOSYM`; other CPU kind, ABI byte or flags = `KW_EVERSION`. The missing key is kept for the message. Reason: 31 of 32
bit flips in a slot would otherwise read "firmware lacks a symbol" [P]. Rejected: stop at the first unknown import; one
code for both. Cost: 8 / 16 B code, 4 B loader state. A damaged slot is detected *only* because the CRC is checked first.

**D7 (M6). The ABI tag is a digest of the compiler's own type dump** (`-fdump-go-spec`), with two rules for driver
operation tables (4.1). Reason: no bookkeeping, resolves typedefs and sizes with the image's real flags, fewest false
refusals of the compared schemes. Rejected: hashing the spelling of declarations (keys change with a C library update);
hand-written declarations in the manifest (misses callbacks inside structs and swapped members); one digest over all
options (one changed option refuses every module). Cost: 0 B on the target; needs GCC (host builds use `--no-digest`);
what it cannot see is listed in 4.1.4.

**D8 (M7). File-wide compatibility is two bytes, `abi` and `cpu`.** The packer compares the ELF's build attributes with
the CPU kind and refuses `softfp`. Rejected: 32-bit version word, option hash. Cost: M0 / M0+ and soft-float M4 / M7 firmware
refuse each other's files although the code could run (section 10).

**D9 (M8; replaced by thin-layers.md 4). An export is a line beside its function, `KW_EXPORT(group, name);`, in groups by purpose; an image takes all its groups, a list, or exactly what named
modules import.** `KW_EXPORT_AS(posix, open, kw_posix_open)` is an alias; a generated static assertion compares the two prototypes, and the module-facing one is hashed. The line grammar of the former
`*.exp` files (3.5) stays as the tool's internal form. The reason that spoke against lines in C (exports of a component this image does not link give undefined references) is gone: the tool
preprocesses only the sources of the image's own set with its own options, so a line that the image does not compile does not exist [T]. No `*.exp` file, no automatic class manifest (R-TB-2) and no `EXPORTS_IF`
(CR-TB-2) remain. Cost: 8 B per export; an export that nothing else uses pins its code (75.8 B on average [P]), unless `EXPORTS_FOR` leaves it out.

**D10 (M9). The export step writes `exports.keys` and a readable `exports.abi`; a product's key file is a mandatory
gate.** When `boards/<board>/abi/<image>.keys` exists, a removed or changed export fails the firmware build until its line
gets a higher `v=N` or the baseline is replaced on purpose (**OPEN POINT 3**). This also reveals a changed tag algorithm
or dump syntax: every key changes at once. Rejected: optional gate. Cost: one committed file per product image.

**D11 (M10). `kwmod.py stubs` emits exactly the imports a module uses, as strong symbols; `-lgcc` stands behind them.** A
misspelt import is an `undefined reference` at the module link; a helper the firmware does not export is copied from
libgcc. A manifest that exports part of a libgcc member is refused (**OPEN POINT 4**); the tool also follows what the
linked libgcc members need (**OPEN POINT 7**). (thin-layers: read "export lines that name" for "a manifest that exports".) Rejected: one import library with every export (needs `--gc-sections`, 4 to
16 B padding per module). Cost: one tool run per module.

**D12 (M11). A weak import is an ordinary `__attribute__((weak))` declaration.** The key's bit 0 is clear in the slot;
absent = address 0; `KW_IMPORTED(fn)` is the portable test. `stubs` and `pack` warn when a weak name is in no key file.
Rejected: a special macro (the plain idiom would silently become mandatory). Cost: 8 B in the loader.

**D13 (M12). Registry: a spinlock for the list and the pin counts, three states, nothing of a module called with the lock
held.** `init()`, `exit()`, joins and purges run unlocked. `kw_mod_ref(addr, +1 / -1)` pins the module that owns an
address from any context. `kw_mod_wait()` returns the exit code of a program. `kw_mod_list()` shows four states: live,
exited, stuck, busy. No background reaper: an ended program stays
until its code was read, or, if it was started detached, until `kw_mod_reap()` (`kw_mod_load()`, `kw_fs_load_module()`, every shell prompt; a firmware without a shell calls it itself: 3.1, IP-10). Rejected:
recursive mutex held across `init()` (stalls every pin); automatic reaping (the code vanishes before anybody reads it); a
loader-wide interrupt barrier (unbounded). Cost: +296 / +260 B against the smallest variant [P], 36 B bss.

**D14 (M13). What a module leaves behind is found by address range.** Drivers, shell commands, descriptors, timers, work
items and threads whose objects or code lie in the block are removed before it is freed; if something still runs after
`KW_CFG_MOD_KILL_WAIT_MS`, the block is kept (STUCK) and tried again later. `exit()` must stop timers and work items; the
purges are the net for forgotten ones. Rejected: notifier chain (8 B RAM per subsystem), owner fields in kernel objects.

**D15 (M14). Programs are written as plain `int main(int argc, char **argv)`** [USER: POSIX-like]; name, stack, priority,
version are arguments of `kw_add_module()`. `KW_APP()` stays for existing sources. `argv[0]` is the module name, strings
are copied to the top of the program's stack. Killed or faulted: exit code -128. Rejected: cooperative stop request,
loader-supplied heap. Cost: 0 B on the target.

**D16 (M15). Driver modules keep `KW_MODULE(name, version, init, exit)`;** `exit` 0 = permanent module. `exit()` is
`void`: the driver core can refuse before it is called. `init()` > 0 is `KW_EINVAL`. Build flag `KW_MODULE_BUILD`.

**D17 (M16). `kw_add_module(<name> FIRMWARE <image> | SDK <dir> ...)`: one code path for both forms.** `FIRMWARE x` means
the SDK directory of `x` plus a dependency on it. The SDK is a copied directory, so nothing outside it can leak in.
Rejected: `@file` for compiler arguments (strips quotes). Cost: host only.

**D18 (M17). One script, `scripts/kwmod.py`:** `exports`, `table` (new, thin-layers), `stubs`, `pack`, `info`, `check`, `abidiff`.

**D19 (M18). One arena passed by the application, one heap block per module:** `[struct kw_mod][kw_thread_t, programs
only][padding][image][bss][stack]`. Everything the kernel owns is in front of the image. The packer accepts every address
word that refers to a symbol of the module, also when its value lies outside the part (text or data) of that symbol:
compilers form pointers one past the end and one before the start of an object. A file is therefore not guaranteed to
be splittable into text and data (4.6; **OPEN POINT 6**). Rejected: an
arena array in the firmware (24 KB of zeros in the load image [P]). Cost: 48 B per driver, 208 B per program beyond
image, bss and stack; one block means memory fragments by module.

**D20 (M19). `kw_arch_code_sync(addr, len)` once, after the last patch and before the first call, for all cores.** It is
called between `kw_mod_load_end()`'s checks and the registration. Owner: architecture area.

**D21 (M20). `insmod`, `rmmod`, `lsmod`, `load`, `run` live in `subsys/module/kw_module_shell.c`.** One static loader state,
taken by compare-and-swap: a second transfer at the same time gets `KW_EBUSY`. `kw_shell_t` loses its loader. The shell
gets `kw_shell_purge()`, the duplicate check and a pin around commands that live in modules. Rejected: a loader state per
shell (48 B each); a run counter in the shell. Cost: 1,682 / 1,710 B with the commands, 173 B RAM [C].

**D22 (M21). RISC-V, written but not compiled:** `-mcmodel=medany -mno-relax -msmall-data-limit=0`, static link at 0 with
`-q --no-relax`, veneer through t1. Imported data through `KW_IMPORT_DATA()` / `KW_DATA()`, the address of an imported
function in code through `KW_IMPORT_ADDR()`; the packer refuses the plain forms, so one function has one address inside a
module. libgcc is linked; members with absolute addressing are refused.

**D23 (M22). Few default exports;** 64-bit division is not exported by default; it has two parts: unsigned
( 564 / 752 B of firmware if nothing else uses it) and signed (616 / 160 B more)
[C] (3.6 says what is open about their lines; thin-layers). A module that divides 64-bit numbers without them carries its own copy: `hello_drv` 1,632 / 1,330 B
instead of 466 / 436 [M].

**D24 (M23). Isolation hook:** with `KW_CFG_USERSPACE` the imports of a *program* are looked up in a second table of
system-call gates; driver modules get function addresses. One macro at one call site; 0 B when off, 8 B when on.

**D25 (FRAME 8a, newer than the record). Derived chips and boards** [USER requirement]. A module file names a CPU kind and
keys, never a chip or board: the same files run on every derivative whose firmware exports what they use [M: 6.4, firmware
D: other code and data addresses, four cores, one export less]. Of today's options only `KW_CFG_TICK_HZ` (and by rule
`KW_CFG_PRIO_LEVELS`) enters keys; core count, tickless mode, shell sizes and optional subsystems do not [M]. An M3 -> M4
derivative needs its own files (exact kind). A driver module binds by `compatible` through the driver core, so moved
addresses and interrupts are the devicetree's matter. The ABI baseline follows the derivation chain: the nearest
`abi/<image>.keys` of the board or its bases counts, a base of another CPU kind is skipped (**OPEN POINT 12**). One file
for several derivatives: build against one SDK, then run `kwmod.py check` with the key file of each derivative; use weak
imports for what some of them lack. Rule for such sources: no `KW_DT_*` macro and no `KW_CFG_*` value that is not in a
`const` line, because no key covers it (**OPEN POINT 14**). The SDK holds no header of a chip or board directory, so such
a header cannot be included by accident (3.9). Cost: 0 B.

### 1.2 Open points (all settled by the design review)

The records conflicted here, could not be carried out literally or left a gap. Every point is decided now; "record
changed" means that `decisions/shared.md` or `decisions/modules-symbols.md` was corrected with it. The names "OPEN POINT
n" stay as references.

1. **`kw_timer_purge_range()` also waits for a running callback.** Decided; `shared.md` 16 changed. Callbacks run without
   the kernel lock, in tickless builds on whichever core sees the deadline first. Contract: on return no timer of the
   range is armed and no callback of the range runs on any core (section 8).
2. **"Holds no mutex" means any mutex, contended or not.** Decided; `shared.md` 16 changed: `kern/k1.c` is not the
   reference any more, because it tests `t->owned`, which lists only mutexes that have waiters. The kernel counts the
   mutexes a thread holds, and `kw_thread_scan_range()` never aborts a thread while the count is not zero; `kw_thread_abort()` and the
   removal of a thread that faulted stay as they are (section 8; amended 2026-12-24, cross-area).
3. **The key file has an optional fourth field `v=N`.** Decided; record M9 changed. A changed key passes the baseline
   gate only with a higher `v` than the baseline's.
4. **Names at one address are one symbol** for the rule about libgcc members (`__divsi3` is a second name of
   `__aeabi_idiv`). Decided; record M10 changed.
5. **SDK contents.** Decided; `shared.md` 15 changed. `kwelf.py` and `module.cmake` are shipped. `include/` holds three
   directories as a whole (public headers, generated public headers, the header directory of the architecture) and
   every other header that the headers of the `KW_EXPORT_HEADER` lines (thin-layers; before: of the manifests) include; the export step copies those from the compiler's own
   dependency list. Headers of `soc/` and `boards/` directories are never copied (3.9).
6. **Address words outside the part of their symbol are legal; nothing is refused.** Decided; record M18 changed. The
   record's rule ("refuse a word equal to the end of text") and the wider reading of the first version of this document
   refused ordinary C: on Cortex-M0 with `-Os` GCC compares a running pointer with the address one past a constant table,
   which is the end of the text part when the table is the last constant (30 of 64 register-table loops, `ADV/pk`); a
   backward loop forms `array - 1`. Today's loader adds one base to every word, so both are harmless. What is given up:
   the promise that every file can later be split without a format change (4.6).
7. **`kwmod.py stubs --libgcc FILE` is part of the tool.** Decided; records M10 and M17 changed. Without it an M0 module
   that divides doubles and imports only `__aeabi_uidiv` fails with "multiple definition" [M].
8. **A program, or a failed `init()`, whose driver cannot be unregistered:** the block stays STUCK and every retry calls
   `kw_driver_unregister_range()` again. Decided; `shared.md` 16 changed.
9. **`const` rules of the group `kernel`** (thin-layers) name `KW_CFG_TICK_HZ`, `KW_CFG_PRIO_LEVELS` (compiled into modules by
   `KW_PRIO_LOWEST`) and the constants of `kw/kw.h` that modules pass or compare. Decided; record M6 changed. Price:
   firmware with another number of priority levels refuses every module that imports a function of the group `kernel`. That
   is the safe side (a priority number of another scale is at best a wrong priority); question 10 of section 10.
10. **Two kernel groups** (thin-layers; before: three manifests): threads and synchronisation in `kernel`; `ipc` (with pools and heap) beside it for the
    images that want it. Decided; record M8 changed.
11. **Names.** Header `kw/crc.h`; component `crc` with the one source `lib/utils/kw_crc.c`, usable in every kind of image
    (the name that `tree-build.md` gives BL0; the first version said `utils`); refused stored modules reach the console
    through a callback (3.1); the command lines of `kwlint.py` and `kwsize.py module` are those of `tree-build.md` 3.3.3 and 3.3.4.
    Decided.
12. **The derivation chain** is `KW_BOARD_DIRS` of `tree-build.md` 3.5 (absolute directories, the board first, then its
    bases); budgets come from `KW_BUDGETS`. `cmake/module.cmake` uses both; without `KW_BOARD_DIRS` (a build outside
    the tree) only `boards/<board>` counts. Decided [C: `ref_m3_r2`, derived from `ref_m3`].
13. **Kernel budget: 600 B on M0** (amended 2026-12-24, cross-area: raised from 576 by the design review of arch-locks, because the scan also counts woken
    waiters; measured there: 472 B with one core, 586 B with several). Decided; record M4 changed. The test versions of the three functions take 428 B on M0
    and 408 B on M3 [C]; the contracts of section 8 add the record of a handed-over work item, the removal of work
    queues, a callback record per core and the count of held mutexes [A: about 100 B]. The kernel package states its
    measured number and lowers the line if it can.
14. **Chip facts in modules: a documented rule, no tool.** Decided. `kw_autoconf.h` of the SDK includes
    `devicetree_facts.h` (`shared.md` 5, 15), and option values can depend on facts, so the facts cannot be taken away
    from a module build without giving it other structure layouts than the firmware has. What is enforced: no header
    of a chip or board directory is in the SDK (OPEN POINT 5). What stays a rule: a module's own source uses no
    `KW_DT_*` macro and no `KW_CFG_*` value outside a `const` line (D25, 4.1.4). A detector is possible (4.6) and not
    built; question 11 of section 10.
15. **Thread commands of the shell against unload.** Decided; record M20 changed. `kill`, `suspend`, `resume`, `prio`,
    `taskset` pin the module that owns the thread, look the thread up again, act, unpin (3.11; + 94 B on M0). The
    basic cases are tested; the race itself is argued [A].

## 2. Files

C = create, R = replace the content, E = edit, D = delete. "(I)" = shared file, merged by the integrator.

| | Path | Content |
|---|---|---|
| R | `include/kw/kw_module.h` | file format, macros for module sources, loader API (3.1) |
| C | `include/kw/kw_export.h` | export table type and lookup; the groups and the `KW_EXPORT*()` lines (3.2; thin-layers) |
| C | `include/kw/crc.h`, `lib/utils/kw_crc.c` | shared CRC-32 with zlib's result; component `crc`, every kind of image (3.2, 4.4) |
| R | `subsys/module/kw_module.c` | loader, registry, program threads (4.4) |
| C | `subsys/module/kw_export.c` | binary search (4.4) |
| C | `subsys/module/kw_module_shell.c` | file loading, commands `insmod rmmod lsmod load run` (4.7) |
| E | `subsys/module/CMakeLists.txt` | `kw_component(module SOURCES kw_module.c kw_export.c kw_module_shell.c ENABLE KW_CFG_MODULES KINDS firmware host)` |
| R | `scripts/kwmod.py` | the tool (4.3); `buildid` is gone |
| R | `scripts/kwmod.ld` | module linker script, all CPU kinds (3.8) |
| C | `scripts/kwid.py` | `id32()` of `shared.md` 8 |
| E (I) | `scripts/kwelf.py` (tree-build) | three additions (3.10) |
| R | `cmake/module.cmake` | `kw_image_exports()`, `kw_add_module()` (3.9) |
| D | `cmake/script/build_id.cmake`, `cmake/script/file_sizes.cmake` | no build ID, no second firmware link; `kwsize.py module` prints the sizes |
| E | the C sources of `kernel/`, `lib/libc/`, `lib/libgcc`, `subsys/shell/`, `samples/modhost/` (group `app`); D the `*.exp` files that exist already | the first export lines (3.6; thin-layers). Those of `drivers/`, `lib/posix/`, `subsys/fs/`, storage, boot and diag belong to their areas |
| E | `include/kw/kw_shell.h`, `subsys/shell/kw_shell.c` | 3.11: no module header, no loader state; purge, duplicate check, pins |
| E | `include/kw/kw_fs.h`, `subsys/fs/kw_fs_shell.c` | `kw_fs_load_module()`, `kw_fs_load_modules()` and the command `load` leave (now 3.1, 4.7) |
| E | `samples/modhost/main.c`, `CMakeLists.txt`; D `link.ld` | arena = unused code RAM (`__kw_code_free_start`, `__kw_code_free_end`), `EXPORTS ALL`, one link; lines keep the entry points of the emulator test (thin-layers; 3.6) |
| E | `samples/modules/*` | `kw_add_module()`; `counter_app.c` becomes a plain `main()`; C `twofile_a.c`, `twofile_b.c`, `twofile.h` (module in two files with a weak import); targets `modules`, `test-modules`, `test-modules-unicorn` (3.9) |
| C | `tests/subsys/module/test_module.c` | loader, registry, shell on the simulated kernel (6.1) |
| C | `tests/harness/kw_test_modstub.c` | weak stand-ins `kw_export_table[1]`, `kw_export_count = 0`, `kw_mod_host_fn()`: every host test links the component `module`, only `test_module.c` brings a real table (6.1) |
| E (I) | `cmake/kw_test.cmake` (tree-build) | `crc` joins `KW_TEST_COMPONENTS` |
| C | `tests/subsys/module/kwm_model.py`, `fuzz_harness.c`, `test_fuzz.py` | Python model and differential fuzz (6.2) |
| C | `tests/subsys/module/test_kwmod.py` | tool tests, RISC-V with hand-made ELF files (6.3) |
| C | `tests/emu/test_modules_m0.py`, `tests/emu/modules/*` | real Cortex-M0 modules on `kwemu` (6.4) |
| E | `tests/emu/emu_modules.py` | optional Cortex-M3 test with `unicorn`, new API (6.4) |
| E (I) | `tests/test_main.c` (after F2 `tests/subsys/...`), `tests/check-inventory.removed` | `test_module_validation` (12 rows) removed; its cases are rows of 6.1. `test_shell` (after F2 `tests/subsys/shell/test_shell.c`): `kw_mod_init(arena, size)` has two arguments and `kw_mod_shell_init(NULL)` follows it; no row changes [C] |
| E (I) | `include/kw/kw_config.h` | option blocks of section 5 under `/* ==== modules-symbols ==== */` (amended 2026-12-24, cross-area; `shared.md` 4) |
| C | `boards/<board>/abi/<image>.keys` | only for products: copy of the released `exports.keys` |
| E | `doc/DESIGN.md`, `README.md` | module chapters: 1.1, 3.1, 3.4, 3.9 of this document |

## 3. Interfaces

### 3.1 `include/kw/kw_module.h`

**File `include/kw/kw_module.h`**

```c
/* kw-rtos loadable modules: file format 2, macros for module sources, loader API.
 *
 * A module file (.kwm) is a small relocatable binary, not an ELF. It is linked at address 0, runs at
 * any address, and names the firmware symbols it uses by 32-bit keys that the loader looks up in the
 * firmware's export table (kw/kw_export.h). A key covers the symbol's name and its C declaration with
 * the structs it uses, so a module keeps loading into rebuilt firmware as long as what it uses is
 * unchanged.
 *
 *   KW_MOD_DRIVER  resident module: init() at load, exit() at unload.
 *   KW_MOD_APP     program: main(argc, argv) runs in its own thread.
 *
 * Modules are built with kw_add_module() (cmake/module.cmake). */
#ifndef KW_MODULE_H
#define KW_MODULE_H

#include "kw/kw.h"
#include "kw/cpu_kind.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- file format (little endian) --------------------------------------- */
#define KW_MOD_ABI          2u          /* byte 2 of the file */
#define KW_MOD_NAME_LEN     16          /* 15 characters and a NUL */
#define KW_MOD_HDR_SIZE     24u
#define KW_MOD_MAX_WORDS    0x8000u     /* image limit: 128 KiB */
#define KW_MOD_NO_EXIT      0xFFFFu
#define KW_MOD_PRIO_DEFAULT 0xFFu       /* program: KW_CFG_MOD_APP_PRIO of the firmware */
#define KW_MOD_MIN_STACK    256u        /* bytes */
#define KW_MOD_CRC_GOOD     0x2144DF1Cu /* zlib CRC-32 of a whole valid file */

enum { KW_MOD_DRIVER = 1, KW_MOD_APP = 2 };
/* kw_mod_status_t.state. EXITED: a loaded program whose main thread has ended. STUCK: unloaded, but
 * something of it may still run: the memory is kept until kw_mod_reap() or kw_mod_unload() can free
 * it. BUSY: some thread is loading or unloading it right now. */
enum { KW_MOD_STATE_LIVE = 1, KW_MOD_STATE_EXITED = 2, KW_MOD_STATE_STUCK = 3, KW_MOD_STATE_BUSY = 4 };

/* Exit code of a program whose main thread ended without returning from main() or calling exit(). */
#define KW_MOD_KILLED       (-128)

typedef struct kw_mod_header {
    uint8_t  magic[2];      /* 'K', 'W' */
    uint8_t  abi;           /* KW_MOD_ABI */
    uint8_t  cpu;           /* KW_CPU_KIND_xxx of kw/cpu_kind.h */
    uint16_t image_words;   /* image size / 4: 1 .. KW_MOD_MAX_WORDS */
    uint16_t text_words;    /* leading part that is not written after loading */
    uint16_t bss_words;     /* zero-filled words after the image in memory */
    uint16_t unit_count;    /* 16-bit fix-up units after the image */
    uint16_t entry;         /* init() or main(): offset in the image / 2 */
    uint16_t exit;          /* driver exit(): offset / 2, or KW_MOD_NO_EXIT */
    uint16_t stack_words;   /* program: stack size / 4, a multiple of 4; driver: 0 */
    uint8_t  type;          /* KW_MOD_DRIVER / KW_MOD_APP */
    uint8_t  prio;          /* program: thread priority or KW_MOD_PRIO_DEFAULT; driver: 0 */
    uint16_t version;       /* reported by kw_mod_list() */
    uint8_t  align;         /* log2 of the alignment of image word 0: 3, 4 or 5 */
    uint8_t  flags;         /* 0; bit 0 reserved for another relocation table */
} kw_mod_header_t;          /* 24 bytes; followed by char name[16], the image, the units and the
                             * CRC-32 of all of that */

/* ---- for module sources ------------------------------------------------ */
/* Read by the packer from section .kwm.info; not part of the loaded image. A program may also be
 * written without it: plain main(), with name, stack, priority and version given to kw_add_module(). */
typedef struct kw_mod_info {
    char name[KW_MOD_NAME_LEN];             /* 1..15 characters */
    uint32_t version;                       /* 0..65535 */
    uint16_t type;
    uint16_t prio;
    uint32_t stack_size;                    /* bytes: multiple of 16, >= 256 */
    int (*init)(void);                      /* driver: 0 = ok, else the load fails */
    void (*exit)(void);                     /* driver: 0 = cannot be unloaded */
    int (*main)(int argc, char **argv);     /* program: argv[0] is the module name */
} kw_mod_info_t;

#define KW_MODULE(name_, version_, init_, exit_) \
    const kw_mod_info_t kwm_info \
    __attribute__((used, section(".kwm.info"))) = { \
        name_, version_, KW_MOD_DRIVER, 0, 0, init_, exit_, 0 }

#define KW_APP(name_, version_, main_, stack_size_, prio_) \
    const kw_mod_info_t kwm_info \
    __attribute__((used, section(".kwm.info"))) = { \
        name_, version_, KW_MOD_APP, prio_, stack_size_, 0, 0, main_ }

/* Non-zero if the firmware provides `fn`. `fn` must be declared __attribute__((weak)); the module
 * then loads without it. The portable form of `if (fn)`. */
#define KW_IMPORTED(fn) \
    (__extension__({ extern void *const __kwi_##fn __attribute__((weak)); \
                     __kwi_##fn != (void *)0; }))

/* Portable access to a firmware variable: KW_IMPORT_DATA(int, fw_var); at file scope, then
 * KW_DATA(fw_var) wherever `fw_var` would be written. On Arm a plain `extern int fw_var;` works as
 * well; on RISC-V the packer refuses it. */
#define KW_IMPORT_DATA(type, sym)   extern type *const __kwi_##sym
#define KW_DATA(sym)                (*__kwi_##sym)

/* The firmware's own address of the imported function `fn`, for use in code. In an initialiser
 * write plain `fn`. On RISC-V the packer refuses plain `&fn` in code. */
#if defined(__riscv)
#define KW_IMPORT_ADDR(fn) \
    (__extension__({ extern void *const __kwi_##fn; (__typeof__(&fn))(uintptr_t)__kwi_##fn; }))
#else
#define KW_IMPORT_ADDR(fn)          (&(fn))
#endif

/* ---- firmware side ----------------------------------------------------- */
typedef struct kw_mod_status {
    char name[KW_MOD_NAME_LEN];
    void *base;             /* address of the image */
    uint32_t size;          /* RAM of the module's block: registry entry, image, bss; for a program
                             * also its thread object and stack */
    int32_t exit_code;      /* program: result of main() or exit(), else KW_MOD_KILLED */
    uint16_t version;
    uint16_t refs;
    uint8_t type;           /* KW_MOD_DRIVER / KW_MOD_APP */
    uint8_t state;          /* KW_MOD_STATE_xxx */
} kw_mod_status_t;          /* 36 bytes on a 32-bit target */

/* Give the loader its RAM: modules, program stacks and bookkeeping live there. The region must be
 * writable and executable. Boot or thread context, after kw_kernel_init(), while no load is in
 * progress. KW_EBUSY if modules are loaded; KW_EINVAL if the region is too small. */
int kw_mod_init(void *mem, uint32_t size);

/* Streaming load, for files that arrive in pieces: the file is never stored, every byte goes to its
 * final place. State of one load; the caller owns it and reads at most `miss`: */
struct kw_mod;
typedef struct kw_mod_loader {
    kw_mod_header_t hdr;
    struct kw_mod *mod;     /* block being filled; NULL before the header is complete */
    uint32_t pos;           /* file bytes consumed */
    uint32_t crc;
    uint32_t cur;           /* value that fix-up units add */
    uint32_t miss;          /* key of the first import this firmware does not have, or 0 */
    int16_t error;          /* sticky */
    uint8_t half;           /* low byte of a unit that is split over two writes */
} kw_mod_loader_t;          /* 48 bytes on a 32-bit target */

/* flags of kw_mod_load_end() */
#define KW_MOD_COMMIT   1u  /* start the module; without it the load is abandoned */
#define KW_MOD_DETACH   2u  /* program: nobody will call kw_mod_wait(); kw_mod_reap() releases it */

/* Call kw_mod_reap() first if programs that have ended are to make room: these three calls do not (IP-11). */
void kw_mod_load_begin(kw_mod_loader_t *ld);
/* Any chunk size. Returns KW_OK or the (sticky) error; after an error the data is ignored.
 * kw_mod_load_end() must still be called. */
int kw_mod_load_write(kw_mod_loader_t *ld, const void *data, uint32_t len);
/* Finish. argc/argv: arguments of a program after its name (copied; argv may be NULL when argc is
 * 0). KW_OK, or an error; then nothing stays loaded, except as noted for init():
 *   KW_ENOEXEC   not a module, truncated or damaged
 *   KW_EVERSION  built for another CPU kind or module ABI
 *   KW_ENOSYM    intact, but it needs a symbol that this firmware does not export with that
 *                declaration (ld->miss: its key)
 *   KW_ENOMEM    KW_EEXIST (name already loaded)
 *   KW_EINVAL    abandoned; arguments do not fit the stack; priority out of range; init() returned
 *                a positive value
 *   the negative value init() returned. If something the failed init() started cannot be ended, the
 *                block stays listed until kw_mod_reap() or kw_mod_unload() can release it. */
int kw_mod_load_end(kw_mod_loader_t *ld, uint32_t flags, int argc, char *const argv[]);
/* kw_mod_reap(), then the three calls above for a complete file in memory, with KW_MOD_COMMIT. */
int kw_mod_load(const void *file, uint32_t size, int argc, char *const argv[]);

/* rmmod. A driver module: its drivers are unregistered, exit() is called; a program: its threads are
 * aborted. Then everything that still points into the block is removed and the block is freed.
 * KW_EINVAL: no such module, or called by a thread of the module. KW_EBUSY: pinned, being loaded or
 * unloaded, a driver module without exit(), or one of its devices is in use; nothing has changed.
 * KW_ETIMEOUT: a thread or work handler of the module did not end within KW_CFG_MOD_KILL_WAIT_MS;
 * the block is kept, call again later. */
int kw_mod_unload(const char *name);
/* The same for the module whose block starts at `base` (kw_mod_base()). For the recovery of systems.md 4.4: the caller
 * has pinned the module once with kw_mod_ref(base, 1), so that the block cannot be released and used again meanwhile;
 * this call gives the pin back, whatever the result. A program is ended although somebody waits for it: its threads
 * are aborted, and kw_mod_wait() returns KW_MOD_KILLED. Results of kw_mod_unload(); KW_EBUSY also if another pin
 * was not given back within KW_CFG_MOD_KILL_WAIT_MS. Thread (IP-3). */
int kw_mod_unload_base(const void *base);
/* Wait until the program `name` has ended, store its exit code and release it. KW_EINVAL: no such
 * program, or the caller is one of its threads. KW_ETIMEOUT, KW_EAGAIN (timeout KW_NO_WAIT). While
 * somebody waits the program is pinned. */
int kw_mod_wait(const char *name, int *code, uint32_t timeout);
/* lsmod: snapshot, newest first; returns the number of entries written. */
uint32_t kw_mod_list(kw_mod_status_t *buf, uint32_t max);
/* Release detached programs that have ended, and try again to release blocks that an unload had to
 * keep. A block that holds the calling thread is left alone. Called by kw_mod_load(), by kw_fs_load_module()
 * before it opens the file, and by the shell before each prompt. Nobody else releases an ended detached program: a firmware
 * that starts such programs and has no shell calls it itself, from the thread that loads, for example once a second.
 * Until then the program keeps its block, its process slot and, when it was killed, its open files, and its threads of
 * pthread_create() go on (IP-10). It closes files of the ended program: stack as posix-isolation D13. */
void kw_mod_reap(void);
/* Pin (delta +1) or unpin (-1) the module whose memory holds `addr`: a pinned module is neither
 * unloaded nor released. KW_OK; KW_EINVAL: `addr` is not in module memory, or unpin without pin;
 * KW_EBUSY: that module is starting or going. Any context. */
int kw_mod_ref(const void *addr, int delta);
/* Start of the module block whose memory holds `addr`, or NULL if `addr` is not in module memory. The
 * identity of a module for other subsystems: the purge functions get the same value as `lo`. Any
 * context. */
const void *kw_mod_base(const void *addr);
/* Start of the block of the module that the thread belongs to: its thread object or its stack lies in the block, or it was
 * made by pthread_create() in that program. NULL: a thread of the firmware. (The entry function does not tell: the main thread of
 * a program starts in the loader, a pthread in the POSIX layer.) Contexts of kw_mod_base() (IP-3). */
const void *kw_mod_thread_base(const kw_thread_t *t);
/* End the calling thread and record the exit code of its program. Exported as exit(). A program ends
 * with its main thread: exit() in another thread of it ends only that thread. Does not return. */
void kw_mod_exit(int code);
uint32_t kw_mod_free_bytes(void);

/* ---- subsys/module/kw_module_shell.c ----------------------------------- */
struct kw_fs;
/* Called for a file that could not be loaded; `key`: missing import if error is KW_ENOSYM, else 0. */
typedef void (*kw_mod_report_fn)(void *ctx, const char *path, int error, uint32_t key);
/* insmod / run a .kwm file. flags as for kw_mod_load_end(); key may be NULL. */
int kw_fs_load_module(struct kw_fs *fs, const char *path, uint32_t flags, int argc,
                      char *const argv[], uint32_t *key);
/* Load every *.kwm of a directory, programs detached. A refused file does not stop the others:
 * report(ctx, ...) is called for it (report may be NULL). Returns the number of files refused, or a
 * negative error if the directory cannot be read. */
int kw_fs_load_modules(struct kw_fs *fs, const char *dir, kw_mod_report_fn report, void *ctx);
/* Register the shell commands insmod, rmmod, lsmod and, with a file system, load and run.
 * fs: where `load` and `run` look, or NULL. May be called again with the file system once it is
 * mounted: only the missing commands are added. Thread or boot context, one caller at a time. */
int kw_mod_shell_init(struct kw_fs *fs);

#ifdef __cplusplus
}
#endif
#endif /* KW_MODULE_H */
```


Context rules:

| Function | Context | Blocks | Remarks |
|---|---|---|---|
| `kw_mod_init` | boot, thread | no | once; before any other call |
| `kw_mod_load_begin` | any | no | touches only the caller's object |
| `kw_mod_load_write` | thread | no | not reentrant per loader object; several loads at once are legal; it releases nothing (IP-11) |
| `kw_mod_load_end`, `kw_mod_load` | thread | `init()` of the module; kill wait when it fails; `kw_mod_load` first reaps | a start-up thread loads stored modules, not `main()` before `kw_kernel_start()` |
| `kw_mod_unload`, `kw_mod_unload_base` | thread, not of that module | `exit()`, then at most `KW_CFG_MOD_KILL_WAIT_MS` (`_base`: once more for foreign pins) | closes files: stack as posix-isolation D13 |
| `kw_mod_wait` | thread, not of that module | `timeout` | |
| `kw_mod_reap` | thread | at most the kill wait per ended program | |
| `kw_mod_ref`, `kw_mod_base`, `kw_mod_thread_base`, `kw_mod_list`, `kw_mod_free_bytes` | any | no | take the registry's spinlock |
| `kw_mod_exit` | thread | does not return | |
| `init()`, `exit()` | the thread that loads / unloads | allowed | no lock is held; must not unload or wait for their own module |
| `main()` | its own thread | allowed | return value or `exit(n)` = exit code |

Of these functions a module can import `kw_mod_ref`, `kw_mod_list`, `kw_mod_free_bytes` and, without POSIX, `exit`; no thread of a module is ever inside the loader (3.6, 4.5 item 6; IP-6).

### 3.2 `include/kw/kw_export.h`, `include/kw/crc.h` (name: OPEN POINT 11)

**File `include/kw/kw_export.h`**

```c
/* kw-rtos: the firmware's export table (generated by scripts/kwmod.py exports). */
#ifndef KW_EXPORT_H
#define KW_EXPORT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kw_export {
    uint32_t key;           /* bit 0 is always 1; ascending order in the table */
    const void *addr;       /* as the linker gives it: bit 0 set for Thumb code */
} kw_export_t;

extern const kw_export_t kw_export_table[];
extern const uint32_t kw_export_count;

/* Address of the export with this key (bit 0 set), truncated to 32 bits, or 0 if the firmware does
 * not export it. Any context. */
uint32_t kw_export_find(uint32_t key);

/* ---- export lines (thin-layers): at file scope directly behind the function, inside the same #if ---- */
enum {                                  /* the groups; the comment is the owner that the report prints */
    KW_XG_kernel = 1,                   /* arch-locks */
    KW_XG_ipc,                          /* arch-locks */
    KW_XG_libc, KW_XG_libgcc,           /* tree-build */
    KW_XG_libgcc64, KW_XG_libgcc64s,    /* tree-build: 64-bit division, unsigned and signed; not in EXPORTS ALL (13:25) */
    KW_XG_device, KW_XG_device_drv,     /* dt-driver-model */
    KW_XG_clock, KW_XG_clock_drv, KW_XG_timer, KW_XG_timer_drv, KW_XG_serial, KW_XG_serial_drv,     /* the class's area */
    KW_XG_i2c, KW_XG_i2c_drv, KW_XG_spi, KW_XG_spi_drv, KW_XG_spmi, KW_XG_spmi_drv,
    KW_XG_dma, KW_XG_dma_drv, KW_XG_mmc, KW_XG_mmc_drv, KW_XG_flash, KW_XG_flash_drv,
    KW_XG_block, KW_XG_block_drv, KW_XG_watchdog, KW_XG_watchdog_drv, KW_XG_hwlock, KW_XG_hwlock_drv,
    KW_XG_storage,                      /* bus-class */
    KW_XG_fs,                           /* file system */
    KW_XG_shell,                        /* shell */
    KW_XG_module,                       /* modules-symbols */
    KW_XG_boot, KW_XG_diag,             /* boot-firmware, systems */
    KW_XG_posix,                        /* posix-isolation */
    KW_XG_app                           /* the application of the firmware: its own functions for its modules (13:25) */
};
#ifdef KW_EXPORT_SCAN                   /* set by the export step when it preprocesses the sources of an image */
#define KW_EXPORT(group, sym)                   __kw_export__ __FILE__ __LINE__ #group " " #sym ;
#define KW_EXPORT_AS(group, name, sym)          __kw_export__ __FILE__ __LINE__ #group " " #name " = " #sym ;
#define KW_EXPORT_ATTR(group, name, sym, attr)  __kw_export__ __FILE__ __LINE__ #group " " #name " = " #sym " " attr ;
#define KW_EXPORT_THIN(group, sym)              __kw_export__ __FILE__ __LINE__ #group " " #sym ;
#define KW_EXPORT_HEADER(group, file)           __kw_export__ __FILE__ __LINE__ #group " include " file ;
#define KW_EXPORT_RULE(group, text)             __kw_export__ __FILE__ __LINE__ #group " " text ;
#else                                   /* every normal compile: 0 bytes */
#define KW_EXPORT(group, sym)                   _Static_assert(sizeof(&sym) != 0 && KW_XG_##group != 0, "export")
#define KW_EXPORT_AS(group, name, sym)          KW_EXPORT(group, sym)
#define KW_EXPORT_ATTR(group, name, sym, attr)  _Static_assert(KW_XG_##group != 0, "export")
#define KW_EXPORT_THIN(group, sym)              extern inline __typeof__(sym) sym; KW_EXPORT(group, sym)
#define KW_EXPORT_HEADER(group, file)           _Static_assert(KW_XG_##group != 0, "export")
#define KW_EXPORT_RULE(group, text)             _Static_assert(KW_XG_##group != 0, "export")
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_EXPORT_H */
```

**File `include/kw/crc.h`**

```c
/* kw-rtos: CRC-32 as computed by zlib. */
#ifndef KW_CRC_H
#define KW_CRC_H
#include <stdint.h>
/* Same result as zlib.crc32(data, crc); start with crc = 0. Any context. */
uint32_t kw_crc32(uint32_t crc, const void *data, uint32_t len);
#endif /* KW_CRC_H */
```


### 3.3 Generated `kw_exports.c`

```c
/* Generated by kwmod.py table from exports.json, groups: kernel libc (thin-layers). Do not edit. */
#include "kw/kw_export.h"
#include "string.h"                                     /* only headers of groups that contain an alias */
#include "stdlib.h"
#include "kw/kw_module.h"
#define KW_EXP_STR2(x) #x
#define KW_EXP_STR(x) KW_EXP_STR2(x)
#define KW_EXP(n, sym) \
    extern const char kw_exp_##n[] __asm__(KW_EXP_STR(__USER_LABEL_PREFIX__) sym)

_Static_assert(__builtin_types_compatible_p(__typeof__(exit), __typeof__(kw_mod_exit)),
               "export exit: prototype differs from kw_mod_exit");
KW_EXP(0, "kw_thread_sleep");                           /* one line per export, in key order */

const kw_export_t kw_export_table[] = {
    { 0x0257b8a9u, kw_exp_0 },      /* kw_thread_sleep */
};
const uint32_t kw_export_count = 1u;
```

`__asm__` gives each reference a private C name, so the table needs no prototype and cannot conflict with one; the
linker supplies bit 0 for Thumb functions. The references keep the functions through `--gc-sections`: no section name, no
`KEEP`, no second link. The table itself is kept by `kw_export_find()`. An empty table gets one dummy entry and count 0.

### 3.4 Module file (`.kwm`), format 2

Little endian. Total size = 44 + 4 x `image_words` + 2 x `unit_count`.

| Offset | Size | Field | Content | Otherwise |
|---|---|---|---|---|
| 0 | 2 | `magic` | `'K'`, `'W'` | `KW_ENOEXEC` |
| 2 | 1 | `abi` | 2 | `KW_EVERSION` |
| 3 | 1 | `cpu` | `KW_CPU_KIND_*` of the firmware, exact | `KW_EVERSION` |
| 4 | 2 | `image_words` | N = image bytes / 4, 1 .. 0x8000 | `KW_ENOEXEC` |
| 6 | 2 | `text_words` | leading part not written after loading (code with its literals, veneers, slots, constants), <= N | `KW_ENOEXEC` |
| 8 | 2 | `bss_words` | zeroed words behind the image | - |
| 10 | 2 | `unit_count` | U = number of fix-up units | - |
| 12 | 2 | `entry` | `init()` or `main()`: offset / 2 without Thumb bit, < 2 x `text_words` | `KW_ENOEXEC` |
| 14 | 2 | `exit` | driver `exit()`: offset / 2, or 0xFFFF; programs 0xFFFF (not checked) | `KW_ENOEXEC` |
| 16 | 2 | `stack_words` | program: stack bytes / 4, multiple of 4, >= 64; driver 0 (not checked) | `KW_ENOEXEC` |
| 18 | 1 | `type` | 1 driver, 2 program | `KW_ENOEXEC` |
| 19 | 1 | `prio` | program: 0xFF = `KW_CFG_MOD_APP_PRIO`, else < `KW_CFG_PRIO_LEVELS`; driver 0 (not checked) | `KW_EINVAL` |
| 20 | 2 | `version` | shown by `lsmod` | - |
| 22 | 1 | `align` | log2 of the alignment of image word 0: 3, 4, 5 | `KW_ENOEXEC` |
| 23 | 1 | `flags` | 0 | `KW_EVERSION` |
| 24 | 16 | name | 1 to 15 characters, NUL padded | `KW_ENOEXEC` |
| 40 | 4N | image | linked at address 0 | - |
| 40 + 4N | 2U | units | see below | `KW_ENOEXEC` (index >= N) |
| 40 + 4N + 2U | 4 | CRC-32 | zlib CRC of all bytes before it; the CRC of the whole file is then 0x2144DF1C | `KW_ENOEXEC` |

A **unit** is a word index (bits 0 to 14) and a flag (bit 15). The loader keeps a *current addend*, at first the load
address of the image:

```
flag 0:  image[index] += current
flag 1:  key = image[index];  current = address of the export with key (key | 1), or 0;  image[index] = current
         no such export and bit 0 of the key set: remember the key, the load fails with KW_ENOSYM at the end
         no such export and bit 0 clear (weak import): 0 is the result
```

The packer writes first every internal address word (ascending), then per import, in slot order: the slot (flag 1), then
the words that hold the address of that import (flag 0; the image holds their addend). On Arm the slot is normally the first literal of the import itself (3.7; thin-layers): the format does not change. No word has two units. Limits:
image 128 KiB, bss 256 KiB - 4, 65,535 units, stack 262,128 B.

Example, a complete Cortex-M0 driver module of 96 bytes [M] (`init()` calls `fw_present(100)` and `fw_report()`), in the form with veneers; such a file still loads. With literals (thin-layers) the same module has no tail
and no veneer, two literals behind `init()`, and the two units 0x8000 + their word index:

```
00  4b57 02 01                   magic, abi 2, cpu 0x01 (cortex-m0)
04  0c00 0c00 0000 0200          image 12 words, all text; no bss; 2 units
0c  0100 0000 0000 01 00         entry 1 (offset 2); exit 0; no stack; driver; prio 0
14  0100 03 00                   version 1; align 8; flags 0
18  746f 7468 6572 00..          "tother"
28  7047 10b5 6420 00f0 0bf8     exit: bx lr | init: push {r4, lr}; movs r0, #100; bl fw_present
32  00f0 0df8 0020 10bd 0000     bl fw_report; movs r0, #0; pop {r4, pc}; padding
3c  03b4 6046 0068 0190 01bd c046   tail: push {r0, r1}; mov r0, ip; ldr r0, [r0]; str r0, [sp, #4]; pop {r0, pc}
48  fc46 f7e7 a3ae c059          fw_present: mov ip, pc; b tail; slot = key 0x59c0aea3
50  fc46 f3e7 b3b7 f456          fw_report:  mov ip, pc; b tail; slot = key 0x56f4b7b3
58  0980 0b80                    units 0x8009, 0x800b: words 9 and 11 are slots
5c  ab27 88f1                    CRC-32
```

### 3.5 Export lines, key file, ABI text file

**In the sources (thin-layers).** The macros of 3.2: `KW_EXPORT(group, sym)`; `KW_EXPORT_AS(group, name, sym)` for an alias (the same address under a standard name: 8 B, 0 cycles);
`KW_EXPORT_ATTR(group, name, sym, attr)` with the attributes below; `KW_EXPORT_THIN(group, sym)` for a one-jump function (it also makes the file hold the real function); `KW_EXPORT_HEADER(group, file)` and
`KW_EXPORT_RULE(group, text)` for the directives. A line stands directly behind its function or in the block at the end of a class core, inside the same `#if`; functions in assembly and compiler
helpers get their lines in a C file of their component. Refused: by the compiler, also on the host, a group that does not exist and a name that is not declared; by the tool a name exported twice in the image, an alias whose
prototype differs, a line in a header or in a driver's source, a name the probe does not find in the module's view, a group that the enum does not have; by the linker a one-jump function exported without
`KW_EXPORT_THIN`; by `kwcheck.py sources --rule export-place` a line at another place.

**Groups:** `kernel ipc libc libgcc libgcc64 libgcc64s device device_drv`, per class `<class>` and `<class>_drv`, `storage fs shell module boot diag posix app`. A group is in an image exactly when its code is. An image chooses with
`kw_add_image(<name> ... EXPORTS ALL | <group>... [EXPORTS_FOR <module>...])`: `ALL` = every group it has except `libgcc64` and `libgcc64s` (an image that must take unknown modules later; the two are
added by name, `EXPORTS ALL libgcc64`: 13:25); a list (a group of the list that this image does not have is
a note, a word that is no group an error); `EXPORTS_FOR` = the table holds exactly the keys that these modules import, the SDK still lists every key.

**The tool's internal form** (one manifest per group, made from the markers of the scan, 4.2; no such file is in the tree): one item per line.

```
include HEADER            declares the exports of this file; written as in #include "..."
opaque NAME...            struct / union tags or typedef names whose layout modules do not see; for all manifests of the image
nofollow NAME...          struct tags or typedef names that other structures point to and modules never follow (firmware
                          bookkeeping); for all manifests of the image. Answers the note abi-link
const NAME...             integer constants (macros, enumerators); their values enter every key of THIS group
NAME [= TARGET] {attr}    an export. NAME: what modules import; TARGET: the firmware symbol (default NAME)
  data                    a variable (default: a function)
  nodecl                  no declaration is looked for: assembly, compiler helpers, functions with a va_list
  v=N                     manual version, default 0
  uses=TYPE[,TYPE...]     the key also covers these types (struct tag or typedef name): tables behind `const void *`
```

`exports.json` (new, thin-layers): per export its name, target, group, owner, source file and line, key, `v`, kind; every export that the image has, whatever it chooses. Input of `table` and of `kwsize.py exports`.

Errors stop the firmware build with `kwmod: <file>:<line>: ...`: unknown word, NAME exported twice in the image, not
declared, `data` on a function or the reverse, unknown type in `uses=`, not an integer constant, two exports with one key
("add v=1 to one of them"), a libgcc member exported in part (`__aeabi_idiv is exported without __aeabi_idivmod (same
libgcc member _divsi3.o): export both or neither`). A TARGET nobody defines is an undefined reference at the firmware
link. `abi-blind: <type>` on standard output: the type is reachable from an export and holds a union or bit-field that the
tag cannot see; bump `v=` by hand when it changes. Public headers for modules should have neither.

`abi-link: <type> (a pointer member leads to it; first in the declaration of <export>)` on standard output: a structure
that an export handles has a pointer member that leads to this fully defined structure, and no key covers its layout
(4.1.3). Decide once per type: if modules fill or read it (the messages of a transfer, a nested configuration), put
`uses=<type>` on the exports that take the outer structure; if it is bookkeeping that modules never follow, name it in a
`nofollow` line. Never use `opaque` for this: it would also hide the type where modules allocate it. A declaration that
GCC leaves out of its dump is an error that names the cause (4.1.4); `nodecl` is not the remedy for it [C].

`exports.keys` (input of `stubs`, `info`, `check`, `abidiff`, `--baseline`; sorted by name):

```
kwkeys 1 cpu=cortex-m0 tagalg=1
<key, 8 hex digits> func|data <NAME> [v=N]
```

`tagalg` = version of the tag text (4.1), 0 when the keys were made with `--no-digest`. Files with different `cpu` or
`tagalg` are never compared. `exports.abi`: one line per export, `<NAME> <key> <tag>`, for people and for `diff`:

```
kw_shell_register f1f8bd4b v=0;func;func(*kw_shell_cmd{name *uint8;help *uint8;fn func(*kw_shell,int32,**uint8)int32;next *kw_shell_cmd;}#16)int32;
```

### 3.6 First export lines (thin-layers: they replace `kernel.exp`, `ipc.exp`, `mem.exp`, `libc.exp`, `libgcc*.exp`, `shell.exp`)

Every line costs 8 bytes and keeps its function in an image that exports its group. Each line stands behind its function; shown per group:

**Group `kernel`** (`kernel/*.c`; `KW_CFG_TICK_HZ` and `KW_CFG_PRIO_LEVELS` are compiled into modules by `KW_MS()` and `KW_PRIO_LOWEST`; the `nofollow` types are kernel bookkeeping inside public objects):

```c
KW_EXPORT_HEADER(kernel, "kw/kw.h");
KW_EXPORT_HEADER(kernel, "kw/kw_atomic.h");
KW_EXPORT_RULE(kernel, "nofollow kw_thread kw_mutex kw_node");
KW_EXPORT_RULE(kernel, "const KW_CFG_TICK_HZ KW_CFG_PRIO_LEVELS");
KW_EXPORT_RULE(kernel, "const KW_NO_WAIT KW_FOREVER KW_AFFINITY_ANY KW_EVT_ANY KW_EVT_ALL KW_EVT_CLEAR");
KW_EXPORT_RULE(kernel, "const KW_ETIMEOUT KW_EAGAIN KW_EINVAL KW_EISR KW_EPERM KW_ENOMEM KW_EBUSY KW_EEXIST");
KW_EXPORT(kernel, kw_tick_get);
KW_EXPORT(kernel, kw_uptime_ms);
KW_EXPORT(kernel, kw_thread_create);
KW_EXPORT(kernel, kw_thread_self);
KW_EXPORT(kernel, kw_thread_yield);
KW_EXPORT(kernel, kw_thread_sleep);
KW_EXPORT(kernel, kw_thread_join);
KW_EXPORT(kernel, kw_thread_exit);
KW_EXPORT(kernel, kw_irq_lock);
KW_EXPORT(kernel, kw_irq_unlock);
KW_EXPORT(kernel, kw_is_in_isr);
KW_EXPORT(kernel, kw_spin_lock);
KW_EXPORT(kernel, kw_spin_unlock);
KW_EXPORT(kernel, kw_mutex_init);
KW_EXPORT(kernel, kw_mutex_lock);
KW_EXPORT(kernel, kw_mutex_unlock);
KW_EXPORT(kernel, kw_sem_init);
KW_EXPORT(kernel, kw_sem_take);
KW_EXPORT(kernel, kw_sem_give);
KW_EXPORT(kernel, kw_cond_init);
KW_EXPORT(kernel, kw_cond_wait);
KW_EXPORT(kernel, kw_cond_signal);
KW_EXPORT(kernel, kw_cond_broadcast);
KW_EXPORT(kernel, kw_evt_init);
KW_EXPORT(kernel, kw_evt_set);
KW_EXPORT(kernel, kw_evt_clear);
KW_EXPORT(kernel, kw_evt_wait);
KW_EXPORT(kernel, kw_atomic_load);
KW_EXPORT(kernel, kw_atomic_rmw);
KW_EXPORT(kernel, kw_atomic_cas_val);
KW_EXPORT(kernel, kw_thread_notify);            /* new: no manifest had these two */
KW_EXPORT(kernel, kw_thread_notify_wait);
```

The spinlock and interrupt-lock functions (`kw_spin_lock kw_spin_unlock kw_irq_lock kw_irq_unlock`) and `kw_thread_self`, `kw_is_in_isr` are `KW_EXPORT_THIN` lines where the image has their inline one-core form (thin-layers.md 7, K1
and K2), and so are the three atomic functions on the lock backend `KW_ATOMIC_UP` (K2a); plain `KW_EXPORT` otherwise. A module sees a plain prototype in every case, so its keys do not depend on the number of cores.

**Group `ipc`**: `KW_EXPORT_HEADER(ipc, "kw/kw.h")`, `KW_EXPORT_RULE(ipc, "const KW_CFG_TICK_HZ")`, then every `kw_msgq_*`, `kw_queue_*`, `kw_pipe_*` (16) and `kw_pool_*`, `kw_heap_*` (6) function of `kw/kw.h`.

**Groups `libc`, `libgcc`, `shell`, `module`:**

```c
KW_EXPORT_HEADER(libc, "string.h");
KW_EXPORT(libc, memcpy);
KW_EXPORT(libc, memset);
KW_EXPORT(libc, memmove);
KW_EXPORT(libc, memcmp);
KW_EXPORT(libc, strlen);
KW_EXPORT(libc, strcmp);
KW_EXPORT(libc, strncmp);

/* a C file of the libgcc component, only when KW_CPU_ISA is v6m: helpers that an image contains anyway */
KW_EXPORT_ATTR(libgcc, __aeabi_uidiv, __aeabi_uidiv, "nodecl");
KW_EXPORT_ATTR(libgcc, __aeabi_uidivmod, __aeabi_uidivmod, "nodecl");
KW_EXPORT_ATTR(libgcc, __aeabi_idiv, __aeabi_idiv, "nodecl");
KW_EXPORT_ATTR(libgcc, __aeabi_idivmod, __aeabi_idivmod, "nodecl");
KW_EXPORT_ATTR(libgcc, __aeabi_lmul, __aeabi_lmul, "nodecl");
KW_EXPORT_ATTR(libgcc, __gnu_thumb1_case_sqi, __gnu_thumb1_case_sqi, "nodecl");
KW_EXPORT_ATTR(libgcc, __gnu_thumb1_case_uqi, __gnu_thumb1_case_uqi, "nodecl");
KW_EXPORT_ATTR(libgcc, __gnu_thumb1_case_shi, __gnu_thumb1_case_shi, "nodecl");
KW_EXPORT_ATTR(libgcc, __gnu_thumb1_case_uhi, __gnu_thumb1_case_uhi, "nodecl");
KW_EXPORT_ATTR(libgcc, __gnu_thumb1_case_si, __gnu_thumb1_case_si, "nodecl");

KW_EXPORT_HEADER(shell, "kw/kw_shell.h");
KW_EXPORT_RULE(shell, "opaque kw_shell");
KW_EXPORT(shell, kw_shell_register);
KW_EXPORT(shell, kw_shell_unregister);
KW_EXPORT(shell, kw_shell_printf);
KW_EXPORT(shell, kw_shell_puts);

/* subsys/module/kw_module.c, in an image without POSIX (posix exports exit otherwise) */
#if !KW_CFG_POSIX
KW_EXPORT_HEADER(module, "stdlib.h");
KW_EXPORT_HEADER(module, "kw/kw_module.h");     /* the alias check needs both prototypes */
KW_EXPORT_AS(module, exit, kw_mod_exit);
#endif
```

Group `kernel` also takes the `kw_timer_*` functions; group `module` also has `kw_mod_ref`, `kw_mod_list` and `kw_mod_free_bytes` (thin-layers.md 4.1). No line stands behind `kw_mod_init`, `kw_mod_load_begin`, `_write`, `_end`,
`kw_mod_load`, `kw_mod_unload`, `kw_mod_unload_base`, `kw_mod_wait`, `kw_mod_reap`, `kw_mod_base`, `kw_mod_thread_base`, `kw_fs_load_module`, `kw_fs_load_modules`, `kw_mod_shell_init`: a thread of a program inside one of them would be aborted when its own program is unloaded,
and the other module would be lost (4.5 item 6). An application that lets a program start others exports a function of its own in group `app` that hands the load to a thread of the firmware (IP-6).

**Group `app`** (13:25) is for the functions of a firmware application that its own modules call. `samples/modhost`: `KW_EXPORT(app, demo_dev_register);`, `demo_dev_unregister`, `demo_report` and the entry points of the emulator test, each
behind its function. `ALL` contains the group.
ARMv7-M and ARMv7E-M divide and switch inline. **OPEN POINTS 9, 10.** 64-bit division, not exported by default (D23): `__aeabi_uldivmod` "nodecl" (unsigned: 564 bytes on Cortex-M0, 752 on Cortex-M3 if nothing else in the image divides
64-bit numbers) and `__aeabi_ldivmod` "nodecl" (signed: 616 bytes more on Cortex-M0, it brings `__gnu_ldivmod_helper` and `__divdi3`; 160 more on Cortex-M3). They are groups of their own that `ALL` does not contain (13:25):

```c
/* lib/libgcc/kw_libgcc64.c */
KW_EXPORT_ATTR(libgcc64, __aeabi_uldivmod, __aeabi_uldivmod, "nodecl");
/* lib/libgcc/kw_libgcc64s.c */
KW_EXPORT_ATTR(libgcc64s, __aeabi_ldivmod, __aeabi_ldivmod, "nodecl");
```

An image asks for them by name, also beside `ALL`: `EXPORTS ALL libgcc64 libgcc64s`. `kw_add_image()` compiles each of the two files into the set only when the group is named, so the general rule holds ("a group is in an image exactly when its
code is"): in any other image the name is in no key file, and a module takes the helper from libgcc instead of importing something the table lacks. The `libgcc` lines hold Arm names. An RV32 image needs helper lines of its own (`__udivdi3`, `__divdi3` and their like); their
names and libgcc members are unchecked, because no RISC-V compiler is installed here [A]. The `nofollow` line is the
answer to the three `abi-link` notes that the kernel headers cause [C]; a group that brings a new note must answer it.

### 3.7 `scripts/kwmod.py`: command lines and checks

```
kwmod.py exports --cpu KIND --json OUT.json --keys OUT.keys [--abi-text OUT.abi] [--depfile FILE]           (thin-layers)
                 ( --cc COMPILER --cflags-file FILE | --no-digest ) [--libgcc FILE]
                 [--sdk-include DIR [--sdk-skip DIR]...] [--baseline OLD.keys [--strict]] --sources LIST
kwmod.py table   --json exports.json --groups ALL[,g1]|g1,g2 [--for a.kwm,b.kwm] -o kw_exports.c           (new, thin-layers; ALL: 3.5)
kwmod.py stubs   --cpu KIND --keys FILE.keys [--libgcc FILE] -o STUBS.S OBJECT...
kwmod.py pack    --cpu KIND -o OUT.kwm [--type app --name N --stack BYTES [--prio P] [--version V]] MODULE.elf
kwmod.py info    [--keys FILE.keys] FILE.kwm
kwmod.py check   --keys FILE.keys FILE.kwm       would the firmware that wrote the key file load it?
kwmod.py abidiff OLD.keys NEW.keys               exit status 1 if an export was removed or changed
```

KIND: `cortex-m0 cortex-m0plus cortex-m3 cortex-m4 cortex-m4f cortex-m7 cortex-m7f cortex-m7fd rv32imc host` (`host` only
for `exports --no-digest`). `--cflags-file`: one argument per line, read by the tool. Standard library only; the same input
gives the same bytes. Key files are written only when they change; `kw_exports.c`, `OUT.kwm` always. `--sources LIST` (thin-layers): a file with the C sources of the set of the image, one path per line; the tool does not know what the image chooses.
`--for`: the table holds only the keys that these module files import. `--sdk-include DIR`
(needs `--cc` and `--depfile`): every header that the probe read through an include directory of the compile line is
copied to `DIR/<its path below that directory>`, except headers of the compiler and everything below a `--sdk-skip`
directory; a copy is written only when its content changes [C].

What `pack` refuses, besides the relocations below: another CPU than `--cpu` (ELF machine, float ABI flag, build
attributes 6 `CPU_arch`, 7 profile, 10 `FP_arch`, 27, 28; so `softfp` too); no section at address 0; bss inside the image;
alignment above 32; image or bss above the limits; a word with two fix-ups; no or more than one `KW_MODULE()` / `KW_APP()`
unless `--type app` and a `main()` are given; both together; a name that is empty, longer than 15 characters or not
printable; a stack that is not a multiple of 16 from 256 to 262,128; entry points outside the text part; imported
functions as entry points.

Relocation records of loaded sections (numbers in `RELOC` of 4.3; S = the symbol):

| Class | Arm (`SHT_REL`) | RISC-V (`SHT_RELA`) [A] | S in the module | S an import | S undefined / absolute |
|---|---|---|---|---|---|
| word | `ABS32`, `TARGET1` | `32` | internal address word; error if unaligned or outside the image | word := addend; site of that import; the first site with addend 0 is the slot when the import has none (thin-layers) | error; **but** a name that has a `__kwk_NAME` symbol is an import (thin-layers) |
| branch | `THM_CALL`, `THM_JUMP24 / 19 / 11 / 8` | `BRANCH JAL CALL CALL_PLT RVC_BRANCH RVC_JUMP` | nothing | nothing: the target is the veneer (no C call of an Arm module is one; thin-layers) | error |
| pcrel | `REL32 PREL31 THM_PC8 THM_ALU_PREL_11_0 THM_PC12` | `PCREL_HI20 32_PCREL PLT32` | nothing | error: use `KW_IMPORT_ADDR()`, `KW_DATA()` | error |
| none | `NONE V4BX` | `NONE RELAX ALIGN PCREL_LO12_I / S`, `ADD SUB SET` types | - | - | - |
| anything else | e.g. `THM_MOVW_ABS_NC` | `HI20 LO12_*`, results of relaxation, GOT, TLS | error with the compiler option that avoids it | same | same |

Arm records carry the addend in the word: `S + A`, with bit 0 set for a function. For an import the packer therefore
stores `(word & ~1) - (S & ~1)` if S is a function, `word - S` otherwise; the export table supplies bit 0 again.

### 3.8 Import stubs, linker script, compiler arguments

**Who gets what on Arm (thin-layers).** With `-mlong-calls` every C call of an import is an `R_ARM_ABS32` word of the caller. An import that is used and is no branch target gets NO word from `stubs`: the file defines `NAME` as the
absolute value 0 and hands the key over in an absolute symbol, `.global __kwk_NAME` / `.set __kwk_NAME, key` (bit 0 clear for a weak import). `pack` accepts an `R_ARM_ABS32` against a name that has a `__kwk_` symbol; per import, the first such word
with addend 0 becomes the slot (it receives the key; unit with flag 1), every other word is a unit with flag 0 and keeps its addend. An import whose words all carry an addend (imported data, `&table[1]`) gets a slot word appended to the
text part. An import that is a branch target (hand-written assembly, `__gnu_thumb1_case_*`) gets a veneer with its slot `__kwi_NAME`, and its literals are units with flag 0. An import that an object names through `__kwi_NAME` (the macros
`KW_IMPORTED()` and `KW_IMPORT_DATA()` of 3.1) keeps a slot word under that symbol, because the code reads it (accepted: 13:25). Saves 4 B per import against `-mlong-calls` alone. With the option the generated file normally holds no code. RISC-V: every import as before.

`stubs` writes one section `.kwm.imp` (text: `stub_text()` in 4.3). Every veneer starts at a multiple of 4:

| | Veneer | Bytes | Why it works |
|---|---|---|---|
| ARMv6-M | `mov ip, pc` / `b __kwm_tailN` / slot | 46FC E7xx key | reading `pc` gives this address + 4 = the slot |
| tail, before veneer 0, 250, ... | `push {r0, r1}` / `mov r0, ip` / `ldr r0, [r0]` / `str r0, [sp, #4]` / `pop {r0, pc}` | B403 4660 6800 9001 BD01 | the address replaces the saved r1; r0 to r3, sp and lr reach the function unchanged; `pop` to `pc` honours bit 0 |
| ARMv7-M, ARMv7E-M | `ldr.w pc, [pc]` / slot | F8DF F000 key | literal load from this address + 4 |
| RV32 [A] | `auipc t1` / `lw t1` / `jr t1` / slot | 00000317 00C32303 00030067 key | t1 is free at a call; `.option norvc` in the stub file keeps `jr` at 4 bytes |

A veneer is only ever the target of a branch: every use of the *address* of an import is a word fix-up and yields the
firmware's own address. On RISC-V imports without a branch (variables, `&fn` only, `KW_IMPORTED()`) get a slot without veneer (Arm: above). A
name that an object mentions but nothing uses (GCC's stray `.global __aeabi_ldivmod`) is defined as 0.

**File `scripts/kwmod.ld`**

```ld
/* kw-rtos module (.kwm), all CPU kinds. Linked at address 0; the loader adds the load address to every
 * address word. Link with -q -e 0. The input patterns of the other architecture match nothing. */
SECTIONS
{
    . = 0;
    .text :
    {
        __kwm_self = .;                             /* image word 0: how the module names itself to the firmware (kw/device.h; IP-1) */
        *(.text .text.*)
        *(.glue_7) *(.glue_7t) *(.vfp11_veneer) *(.v4_bx)
        *(.kwm.imp)                                 /* generated: veneers and import slots */
        *(.rodata .rodata.* .srodata .srodata.*)
        . = ALIGN(4);
        __kwm_text_end = .;                         /* nothing before this point is written after loading */
    }
    .data :
    {
        *(.data .data.* .sdata .sdata.*)
        . = ALIGN(4);
    }
    .bss (NOLOAD) :
    {
        *(.bss .bss.* .sbss .sbss.* .scommon)
        *(COMMON)
        . = ALIGN(4);
    }
    .kwm.info 0xF0000000 (INFO) :                   /* read by the packer, not part of the image */
    {
        KEEP(*(.kwm.info))
    }
    .kwm.reject 0xF1000000 (INFO) :
    {
        KEEP(*(.init_array* .fini_array* .preinit_array* .ctors* .dtors*))
        *(.got* .plt* .iplt* .rel.iplt* .rela.iplt* .tdata* .tbss*)
    }
    ASSERT(SIZEOF(.kwm.reject) == 0,
           "a module cannot have constructors, a GOT, a PLT or thread-local data")
    ASSERT(SIZEOF(.kwm.info) == 0 || SIZEOF(.kwm.info) == 40,
           "a module has at most one KW_MODULE() or KW_APP()")
    /DISCARD/ :
    {
        *(.ARM.exidx* .ARM.extab* .eh_frame* .comment .note* .riscv.attributes)
    }
}
```


Module arguments besides the image's own flags (without `-flto`, paths and forced headers), as `kw_add_module()` passes
them:

| | Compile | Link |
|---|---|---|
| all | `-DKW_MODULE_BUILD=1 -fno-common -fno-pic -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-function-sections -fno-data-sections -include <sdk>/kw_autoconf.h -I<sdk>/include -I<sdk>` | `-nostdlib -nostartfiles -Wl,-q -Wl,-e,0 -Wl,-T<sdk>/kwmod.ld -Wl,--no-warn-rwx-segments -Wl,--fatal-warnings <objects> <stubs> -lgcc` |
| Arm | `-mlong-calls -mword-relocations` (thin-layers) | |
| RV32 [A] | `-mcmodel=medany -mno-relax -msmall-data-limit=0` | `-Wl,--no-relax` |

`-fno-function-sections`: a section per function costs 4 to 16 B of padding per module and removes nothing that is used [P].
No `-fno-optimize-sibling-calls` (IP-1 replaces INT-05, which had added it): the driver core does not look at a return address any more; a module names itself with `__kwm_self` (thin-layers.md 3.4 item 3). The option could not have helped where a
function of the FIRMWARE ends in `kw_dev_put()` for the module that called it (`b.w kw_dev_put` on ARMv7-M [compiled]).

### 3.9 CMake: `cmake/module.cmake`

The file is included by the top-level file and copied into every SDK.

**File `cmake/module.cmake`**

```cmake
# Loadable modules: the export step of a firmware image, its module SDK, and kw_add_module().
#
# The build tree includes this file, and every SDK directory holds a copy of it. A project outside the tree
# needs only the SDK and a toolchain file:
#   include(<sdk>/module.cmake)
#   kw_add_module(my_driver SDK <sdk> SOURCES my_driver.c)

if(NOT KW_PYTHON)
  set(KW_PYTHON python3)
endif()

# kw_image_exports(<image> <dir> "<groups>" "<modules>" <objects-var>)                        (thin-layers; not run)
#
# Called by kw_add_image() of an image with EXPORTS, after it has written <dir>/cflags.txt (the exact C compile
# line of the image, one argument per line) and <dir>/sources.txt (the C sources of its set, one per line).
# <groups>: ALL, the groups of EXPORTS, or ALL with libgcc64 / libgcc64s beside it (13:25); <modules>: the targets of EXPORTS_FOR, or empty.
# Two commands, so that the build graph has no cycle: (1) "exports" makes keys, SDK and exports.json from the sources;
# modules are built from its keys; (2) "table" makes kw_exports.c from exports.json and, with EXPORTS_FOR, from the
# module files. Appends the object of the table to <objects-var> and creates the target <image>.sdk:
# <dir>/sdk/, all that a module build needs.
function(kw_image_exports image dir groups modules objects_var)
  get_property(flags GLOBAL PROPERTY KW_SET_${image}_FLAGS)
  get_property(includes GLOBAL PROPERTY KW_SET_${image}_INCLUDES)
  set(sdk ${dir}/sdk)
  set(scripts ${KW_ROOT}/scripts)
  get_property(files GLOBAL PROPERTY KW_SET_${image}_SOURCES)     # the text of sources.txt, which CMake writes at its generate step (13:25)

  # 1. the keys. They are written only when they change, so that modules are not rebuilt for nothing;
  #    they are BYPRODUCTS because the Makefile generator touches every OUTPUT.
  # The SDK gets three directories as a whole (step 2): the public headers, the generated public headers and
  # the header directory of the architecture. The export step adds every other header that the headers of
  # the KW_EXPORT_HEADER lines include (application, C library, third party). The directories of chips and boards stay
  # out: no key covers what a module would compile in from there.
  set(roots ${KW_ROOT}/include ${CMAKE_BINARY_DIR}/gen/include ${KW_ROOT}/arch/${KW_ARCH}/include)
  set(options --cc ${CMAKE_C_COMPILER} --cflags-file ${dir}/cflags.txt --sdk-include ${sdk}/include)
  foreach(skip ${roots} ${dir} ${KW_SOC_DIRS} ${KW_BOARD_DIRS})
    list(APPEND options --sdk-skip ${skip})
  endforeach()
  foreach(root ${KW_ROOTS})
    list(APPEND options --sdk-skip ${root}/soc --sdk-skip ${root}/boards)
  endforeach()
  if(NOT CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set(options --no-digest)
  endif()
  # The baseline of the board, or else of the nearest board it is derived from (KW_BOARD_DIRS of the top-level
  # file: the directories of the board and of its bases, the board first). A base with another CPU kind has
  # nothing to say: its module files do not load here anyway.
  set(baseline)
  set(board_dirs ${KW_BOARD_DIRS})
  if(NOT board_dirs)
    set(board_dirs ${KW_ROOT}/boards/${KW_BOARD})
  endif()
  list(GET board_dirs 0 own)
  foreach(board_dir ${board_dirs})
    file(GLOB file CONFIGURE_DEPENDS ${board_dir}/abi/${image}.keys)
    if(file)
      file(STRINGS ${file} line LIMIT_COUNT 1)
      if(board_dir STREQUAL own OR line MATCHES " cpu=${KW_CPU} ")
        set(baseline ${file})
        list(APPEND options --baseline ${baseline} --strict)
      else()
        message(STATUS "kw-rtos: ${image}: ${file} is for another CPU kind: no ABI gate")
      endif()
      break()
    endif()
  endforeach()
  file(MAKE_DIRECTORY ${sdk})
  # The depfile names the public headers of the probe and every header of the scan, private ones included:
  # a changed option test in one of them may switch a line on or off.
  add_custom_command(OUTPUT ${dir}/exports.json
    BYPRODUCTS ${sdk}/exports.keys ${sdk}/exports.abi
    COMMAND ${KW_PYTHON} -B ${scripts}/kwmod.py exports --cpu ${KW_CPU} --json ${dir}/exports.json
            --keys ${sdk}/exports.keys --abi-text ${sdk}/exports.abi --depfile ${dir}/exports.d
            ${options} --sources ${dir}/sources.txt
    DEPENDS ${files} ${baseline} ${dir}/cflags.txt ${dir}/sources.txt
            ${scripts}/kwmod.py ${scripts}/kwid.py ${scripts}/kwelf.py
    DEPFILE ${dir}/exports.d
    COMMENT "Exports of ${image}" VERBATIM)

  # 2. the SDK: copies, so that nothing outside the directory can leak into a module build
  set(copies kw_autoconf.h=${dir}/kw_autoconf.h devicetree_facts.h=${dir}/gen/devicetree_facts.h
             module.cmake=${KW_ROOT}/cmake/module.cmake)
  foreach(file kwmod.py kwid.py kwelf.py kwmod.ld)
    list(APPEND copies ${file}=${scripts}/${file})
  endforeach()
  foreach(root ${roots})                               # whole directories, see above
    file(GLOB_RECURSE headers RELATIVE ${root} CONFIGURE_DEPENDS ${root}/*.h)
    foreach(header ${headers})
      list(APPEND copies include/${header}=${root}/${header})
    endforeach()
  endforeach()
  set(outputs)
  foreach(copy ${copies})
    string(REGEX MATCH "^([^=]*)=(.*)$" copy "${copy}")
    set(to ${sdk}/${CMAKE_MATCH_1})
    set(from ${CMAKE_MATCH_2})
    add_custom_command(OUTPUT ${to} COMMAND ${CMAKE_COMMAND} -E copy ${from} ${to} DEPENDS ${from} VERBATIM)
    list(APPEND outputs ${to})
  endforeach()
  # The flags of the image without paths, link-time optimisation and the forced header. Read by
  # kw_add_module() while it configures, therefore written now.
  set(module_flags ${flags})
  list(FILTER module_flags EXCLUDE REGEX "^(-include|/.*|-f[a-z]+-prefix-map=.*|-flto.*)$")
  list(JOIN module_flags "\n" text)
  file(CONFIGURE OUTPUT ${sdk}/cflags.txt CONTENT "${text}\n" @ONLY)
  add_custom_target(${image}.sdk ALL DEPENDS ${dir}/exports.json ${outputs})

  # 3. the table: the chosen groups; with EXPORTS_FOR only the keys that these module files import
  string(REPLACE ";" "," groups "${groups}")
  set(for)
  set(kwms)
  foreach(module ${modules})                           # their directory: property KW_MODULE_FILE of kw_add_module()
    list(APPEND kwms $<TARGET_PROPERTY:${module},KW_MODULE_FILE>)
  endforeach()
  if(kwms)
    set(for --for "$<JOIN:${kwms},$<COMMA>>")
  endif()
  add_custom_command(OUTPUT ${dir}/kw_exports.c
    COMMAND ${KW_PYTHON} -B ${scripts}/kwmod.py table --json ${dir}/exports.json --groups ${groups} ${for}
            -o ${dir}/kw_exports.c
    DEPENDS ${dir}/exports.json ${kwms} ${modules} ${scripts}/kwmod.py
    COMMENT "Export table of ${image}" VERBATIM)
  # 3b. isolation: the gate tables, for the same choice of names (kw_user_gates(): posix-isolation 3.9; IP-5, not run)
  kw_get_config(${image} KW_CFG_USERSPACE isolated)
  if(isolated)
    kw_user_gates(${image} ${dir} "${groups}" "${kwms}" ${objects_var})
  endif()

  # 4. the object of the table: flags of the image, never LTO (the linker must see its references)
  list(FILTER flags EXCLUDE REGEX "^-flto")
  add_library(${image}.exports OBJECT ${dir}/kw_exports.c)
  add_dependencies(${image}.exports ${image}.sdk)
  target_include_directories(${image}.exports PRIVATE ${includes})
  target_compile_options(${image}.exports PRIVATE ${flags})
  set(${objects_var} ${${objects_var}} $<TARGET_OBJECTS:${image}.exports> PARENT_SCOPE)
endfunction()

# kw_add_module(<name> FIRMWARE <image> | SDK <directory>
#               SOURCES <file>...
#               [KIND <driver|app>] [STACK <bytes>] [PRIO <n>] [VERSION <n>])
#
# Target <name> (part of all): ${CMAKE_CURRENT_BINARY_DIR}/<name>.kwm, <name>.elf, <name>.map.
# FIRMWARE: an image of this build with EXPORTS. SDK: the sdk directory of any firmware build.
# KIND app: a program with a plain main(); its name is <name>, STACK is mandatory, PRIO defaults to the
# firmware's KW_CFG_MOD_APP_PRIO, VERSION to 0. Without KIND (or KIND driver) the source holds KW_MODULE() or
# KW_APP(), which says all this itself.
function(kw_add_module name)
  cmake_parse_arguments(PARSE_ARGV 1 A "" "FIRMWARE;SDK;KIND;STACK;PRIO;VERSION" "SOURCES")
  if(A_UNPARSED_ARGUMENTS OR NOT A_SOURCES OR (A_FIRMWARE AND A_SDK) OR NOT (A_FIRMWARE OR A_SDK))
    message(FATAL_ERROR "kw_add_module(${name}): expected FIRMWARE <image> or SDK <directory>, and SOURCES <file>...")
  endif()
  if(A_KIND STREQUAL "app")
    if(NOT A_STACK)
      message(FATAL_ERROR "kw_add_module(${name}): KIND app needs STACK <bytes>")
    endif()
    set(pack --type app --name ${name} --stack ${A_STACK})
    if(DEFINED A_PRIO)
      list(APPEND pack --prio ${A_PRIO})
    endif()
    if(DEFINED A_VERSION)
      list(APPEND pack --version ${A_VERSION})
    endif()
  elseif((A_KIND AND NOT A_KIND STREQUAL "driver") OR DEFINED A_STACK OR DEFINED A_PRIO OR DEFINED A_VERSION)
    message(FATAL_ERROR "kw_add_module(${name}): KIND is driver or app; STACK, PRIO and VERSION belong to KIND app")
  endif()

  if(A_FIRMWARE)
    if(A_FIRMWARE IN_LIST KW_BOARD_SKIP_IMAGES)
      message(STATUS "kw-rtos: module ${name} is not built: board ${KW_BOARD} skips ${A_FIRMWARE}")
      return()
    endif()
    if(NOT TARGET ${A_FIRMWARE}.sdk)
      message(FATAL_ERROR "kw_add_module(${name}): ${A_FIRMWARE} is not an image with EXPORTS")
    endif()
    get_property(sdk GLOBAL PROPERTY KW_SET_${A_FIRMWARE}_DIR)
    string(APPEND sdk /sdk)
    set(cpu ${KW_CPU})
    set(after ${A_FIRMWARE}.sdk)
  else()
    get_filename_component(sdk "${A_SDK}" ABSOLUTE)
    if(NOT EXISTS ${sdk}/exports.keys OR NOT EXISTS ${sdk}/cflags.txt)
      message(FATAL_ERROR "kw_add_module(${name}): ${sdk} is not a module SDK")
    endif()
    file(STRINGS ${sdk}/exports.keys line LIMIT_COUNT 1)
    string(REGEX REPLACE "^.* cpu=([^ ]+).*$" "\\1" cpu "${line}")
    set(after)
  endif()
  file(STRINGS ${sdk}/cflags.txt flags)

  # A module is one relocatable block: no sections per function (they only add padding), addresses in whole
  # 32-bit words (Arm) or formed PC-relatively (RISC-V), no linker relaxation.
  set(compile -DKW_MODULE_BUILD=1 -fno-function-sections -fno-data-sections -fno-common -fno-pic
              -fno-unwind-tables -fno-asynchronous-unwind-tables)
  set(link -nostdlib -nostartfiles -Wl,-q -Wl,-e,0 -Wl,-T${sdk}/kwmod.ld -Wl,--no-warn-rwx-segments
           -Wl,--fatal-warnings)
  if(cpu MATCHES "^rv32")
    list(APPEND compile -mcmodel=medany -mno-relax -msmall-data-limit=0)
    list(APPEND link -Wl,--no-relax)
  else()
    list(APPEND compile -mlong-calls -mword-relocations)       # an import is a literal of the caller (thin-layers)
  endif()
  add_library(${name}.obj OBJECT ${A_SOURCES})
  target_compile_options(${name}.obj PRIVATE ${flags} ${compile} "SHELL:-include \"${sdk}/kw_autoconf.h\"")
  target_include_directories(${name}.obj PRIVATE ${sdk}/include ${sdk})
  if(after)
    add_dependencies(${name}.obj ${after})
  endif()

  execute_process(COMMAND ${CMAKE_C_COMPILER} ${flags} -print-libgcc-file-name
                  OUTPUT_VARIABLE libgcc OUTPUT_STRIP_TRAILING_WHITESPACE)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/${name})
  set(kwmod ${KW_PYTHON} -B ${sdk}/kwmod.py)
  add_custom_command(OUTPUT ${out}.kwm
    BYPRODUCTS ${out}.stubs.S ${out}.elf ${out}.map
    COMMAND ${kwmod} stubs --cpu ${cpu} --keys ${sdk}/exports.keys --libgcc ${libgcc} -o ${out}.stubs.S
            $<TARGET_OBJECTS:${name}.obj>
    COMMAND ${CMAKE_C_COMPILER} ${flags} ${link} -Wl,-Map=${out}.map $<TARGET_OBJECTS:${name}.obj>
            ${out}.stubs.S -lgcc -o ${out}.elf
    COMMAND ${kwmod} pack --cpu ${cpu} ${pack} -o ${out}.kwm ${out}.elf
    DEPENDS ${name}.obj $<TARGET_OBJECTS:${name}.obj> ${after} ${sdk}/exports.keys ${sdk}/kwmod.ld
            ${sdk}/kwmod.py ${sdk}/kwelf.py
    COMMENT "Module ${name}" COMMAND_EXPAND_LISTS VERBATIM)
  set(files ${out}.kwm)

  # In the tree: the same gates as for an image (scripts/kwlint.py, scripts/kwsize.py).
  if(DEFINED KW_CPU_ISA AND EXISTS "${KW_ROOT}/scripts/kwlint.py")
    set(tool ${KW_PYTHON} -B ${KW_ROOT}/scripts)
    set(budgets ${KW_BUDGETS})                         # of the board and of its bases (tree-build)
    add_custom_command(OUTPUT ${out}.lint.txt
      COMMAND ${tool}/kwlint.py ${out}.elf --isa ${KW_CPU_ISA} --cpu ${KW_CPU} -o ${out}.lint.txt
      DEPENDS ${out}.kwm ${KW_ROOT}/scripts/kwlint.py
      COMMENT "Instructions of module ${name}" VERBATIM)
    add_custom_command(OUTPUT ${out}.size.json
      COMMAND ${tool}/kwsize.py module ${out}.kwm --name ${name} --board ${KW_BOARD} --budgets ${budgets}
              -o ${out}.size.json
      DEPENDS ${out}.kwm ${budgets} ${KW_ROOT}/scripts/kwsize.py
      COMMENT "Size of module ${name}" VERBATIM)
    list(APPEND files ${out}.lint.txt ${out}.size.json)
  endif()
  add_custom_target(${name} ALL DEPENDS ${files})
  set_target_properties(${name} PROPERTIES KW_MODULE_FILE ${out}.kwm)       # for EXPORTS_FOR (thin-layers)
  set_property(GLOBAL APPEND PROPERTY KW_MODULES ${name})
endfunction()
```


Use in the tree:

**File `samples/modhost/CMakeLists.txt`**

```cmake
# modhost: a one-core firmware that accepts modules.
kw_component(modhost_api SOURCES main.c INCLUDES . KINDS firmware)
kw_add_image(modhost KIND firmware
  COMPONENTS modhost_api kernel work fw fs littlefs module shell boot crc arch arch_kernel arch_common soc board libc   # arch_common: amended 2026-12-24, cross-area; boot: OP-03
  PIN        ${KW_PINS_ONE_CORE}
  CONFIG     KW_CFG_FW=1 KW_CFG_FS=1 KW_CFG_MODULES=1 KW_CFG_SHELL=1      # off by default: an image says what it uses (section 5; IP-9, OP-06)
  EXPORTS    ALL)                                     # every group it has: it must take unknown modules (thin-layers)
```

**File `samples/modules/CMakeLists.txt`**

```cmake
# Example modules of the firmware modhost: two drivers, a program with a plain main(), a driver in two files.
kw_add_module(hello_drv    FIRMWARE modhost SOURCES hello_drv.c)
kw_add_module(shellcmd_drv FIRMWARE modhost SOURCES shellcmd_drv.c)
kw_add_module(counter_app  FIRMWARE modhost SOURCES counter_app.c KIND app STACK 1024)
kw_add_module(twofile      FIRMWARE modhost SOURCES twofile_a.c twofile_b.c)
add_custom_target(modules)
get_property(built GLOBAL PROPERTY KW_MODULES)
if(built)                               # none on a board that skips modhost
  add_dependencies(modules ${built})
endif()

# test-modules (boards of the emu_m0 family): the module tests on the simulator scripts/kwemu; with the image
# modhost of this tree they also load the sample modules into it. test-modules-unicorn (Cortex-M3 boards): the
# samples in the emulator of tests/emu/emu_modules.py, which needs the Python package unicorn.
if("emu_m0" IN_LIST KW_SOC_CHAIN)
  set(args)
  if(built)
    set(args --modhost $<TARGET_FILE:modhost.elf> --modules ${CMAKE_CURRENT_BINARY_DIR})
  endif()
  add_custom_target(test-modules
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/test_modules_m0.py ${args}
    USES_TERMINAL VERBATIM)
  add_dependencies(test-modules modules)
elseif(built AND KW_CPU STREQUAL "cortex-m3")
  add_custom_target(test-modules-unicorn
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/emu_modules.py $<TARGET_FILE:modhost.elf> ${CMAKE_CURRENT_BINARY_DIR}
    USES_TERMINAL VERBATIM)
  add_dependencies(test-modules-unicorn modules)
endif()
```

A one-core firmware of a multi-core chip pins the whole list `KW_PINS_ONE_CORE` of tree-build (`KW_CFG_NUM_CORES=1
KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP KW_CFG_TICK_CORE=0`; `tree-build.md` 1.2 point 8): with the core count alone the SoC's
choice `KW_ATOMIC_SWLOCK` stays, and the architecture layer refuses that for one core. `arch_kernel` is the kernel port,
which tree-build's review split from `arch`; `arch_common` holds the three atomic functions that modules call (arch-locks 3.12; amended 2026-12-24, cross-area).
These two lines differ from the file in `CHIEF`, which was built with the
older build prototype: there the list ends `crc arch soc board libc` and the pins are `KW_CFG_NUM_CORES=1
KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP` [C]. `test-modules` and `test-modules-unicorn` are the targets that the host tree and `check-all` forward to
(`tree-build.md` 3.2.5): the first exists in the tree of every board of the `emu_m0` family, the second in the trees of
Cortex-M3 boards. `$<TARGET_FILE:modhost.elf>` is the linked image of tree-build's `kw_add_image()`.

**SDK directory** `<build>/images/<image>/sdk/`: `include/`, `kw_autoconf.h`, `devicetree_facts.h`, `cflags.txt`,
`exports.keys`, `exports.abi`, `kwmod.py`, `kwid.py`, `kwelf.py`, `kwmod.ld`, `module.cmake` (**OPEN POINT 5**).
`include/` holds:

| Content | Copied by | Why |
|---|---|---|
| all of `include/` and of `<build>/gen/include` | CMake, step 2 | public headers, also those that no `KW_EXPORT_HEADER` line names (inline-only ones such as `kw/reg.h`) |
| all of `arch/<arch>/include` (`kw_arch_cpu.h`) | CMake, step 2 | `kw/kw_arch.h` includes it; it depends on the CPU kind only (requirement to arch-locks, section 8) |
| every other header that the headers of the `KW_EXPORT_HEADER` lines include: application (`modhost.h` and what it includes), C library, third party (`lfs.h` through `kw/kw_fs.h`) | the export step, `--sdk-include`, from the compiler's dependency list | a module that may call an export can also compile its header |
| nothing from `soc/`, `boards/`, `KW_SOC_DIRS`, `KW_BOARD_DIRS` | `--sdk-skip` | a module must not compile in what differs on a derived chip or board; a header that needs `kw_soc.h` in a module build fails to compile, which is the wanted signal |

Copied elsewhere the SDK builds modules with a five-line `CMakeLists.txt` and a toolchain file that names the compiler
[M]. In-tree modules are built through the SDK as well, so a missing header shows in the first build of the samples.
[C, board `ref_m3_r2`: a module that includes `kw/kw_arch.h`, `kw/kw_fs.h` and an application header that includes a
second one builds; the three builds failed before.]

Rebuild rules [M] (thin-layers: a changed source, or a header that decides an `#if` around a line, runs `exports` too; `table` runs when `exports.json` or a module of `EXPORTS_FOR` changes): a changed header runs the export step; the keys are rewritten only if a key changed; modules are rebuilt
only if a header they include or the key file changed. A failing baseline gate leaves no `exports.json` and so no `kw_exports.c`; the next build
fails again. A header that the firmware stops including stays in the SDK until the build directory is cleaned.

### 3.10 `scripts/kwid.py`; additions to `scripts/kwelf.py`

**File `scripts/kwid.py`**

```python
"""The one 32-bit id function of kw-rtos (export keys, compatible ids). Build host only."""
import hashlib


def id32(text: bytes) -> int:
    """First four bytes of SHA-256, little endian."""
    return int.from_bytes(hashlib.sha256(text).digest()[:4], "little")
```


`kwelf.py` of tree-build gets an optional second argument (`Elf(path, data=None)`: use `data` instead of reading the
file), the constants `SHT_RELA, SHT_REL = 4, 9`, `SHN_UNDEF, SHN_ABS = 0, 0xFFF1`, and:

```python
    # class Elf
    def relocations(self):
        """(target Section, r_offset, type, Symbol, addend or None) of every SHT_REL / SHT_RELA record;
        addend is None for SHT_REL (it is in the place)."""
        for s in self.sections:
            if s.type in (SHT_REL, SHT_RELA):
                step = 12 if s.type == SHT_RELA else 8
                for at in range(s.offset, s.offset + s.size, step):
                    off, info = struct.unpack_from("<II", self.data, at)
                    add = struct.unpack_from("<i", self.data, at + 8)[0] if step == 12 else None
                    yield self.sections[s.info], off, info & 0xFF, self.symbols[info >> 8], add


def read_archive(path):
    """[(member name, Elf)] of the ELF members of a GNU ar archive."""
    d, out, names, at = open(path, "rb").read(), [], b"", 8
    if d[:8] != b"!<arch>\n":
        raise ElfError(f"{path}: not an archive")
    while at + 60 <= len(d):
        name, size = d[at:at + 16].rstrip(), int(d[at + 48:at + 58])
        body, at = d[at + 60:at + 60 + size], at + 60 + size + (size & 1)
        if name == b"//":
            names = body
        elif name[:1] == b"/" and name[1:].isdigit():
            name = names[int(name[1:]):].split(b"\n")[0]
        if body[:4] == b"\x7fELF":
            name = name.rstrip(b"/").decode("latin-1")
            out.append((name, Elf(f"{path}({name})", body)))
    return out
```

### 3.11 Shell: `include/kw/kw_shell.h`, `subsys/shell/kw_shell.c`

Header: the includes of `kw_module.h` and the members `raw_arg` and `loader` of `kw_shell_t` go; the declaration of
`kw_shell_register()` gets the comment below; two functions are new.

```c
/* Add / remove a command (shared by all shells). KW_EEXIST: the node is registered already, or its
 * name is taken by another command, built-in ones included. */
int kw_shell_register(kw_shell_cmd_t *cmd);
int kw_shell_unregister(kw_shell_cmd_t *cmd);
/* Drop every registered command whose node or handler lies in [lo, hi). Called by the module loader. */
void kw_shell_purge(uintptr_t lo, uintptr_t hi);
/* Text of a KW_E... result. */
const char *kw_shell_strerror(int r);
```

Source: the module commands and the module header leave (`#if KW_CFG_MODULES` it includes `kw/kw_module.h` for the pins);
`prompt()` replaces every `kw_shell_puts(sh, PROMPT)`; `err_name()` becomes `kw_shell_strerror()` with texts for
`KW_EVERSION` ("built for another CPU or module ABI"), `KW_ENOENT`, `KW_ENOSPC`, `KW_EIO`, `KW_ENODEV`, `KW_ENOTSUP`,
`KW_ENOSYM` ("module needs a symbol this firmware does not have"). `cmd_help` pins each command while it prints it.
`find_thread()` is renamed to `look_up_thread()` without its message; `kill`, `suspend`, `resume`, `prio`, `taskset` call the new
`find_thread()` and `unpin()` after the operation (**OPEN POINT 15**). `kw_shell_exec()` ends with `r = fn(sh, argc, argv);
unpin(pinned); return r;`.

```c
#if KW_CFG_MODULES
/* A command or a thread may live in a loadable module, which must not go while the shell uses it.
 * Lock order: cmd_lock, then the registry's lock. Returns 0 if the module is going: what lives in it
 * then counts as gone. */
static int pin(const void *obj, const void **pinned)
{
    int r = kw_mod_ref(obj, 1);
    *pinned = r == KW_OK ? obj : NULL;      /* KW_EINVAL: it belongs to the firmware */
    return r != KW_EBUSY;
}
static void unpin(const void *pinned)
{
    if (pinned)
        (void)kw_mod_ref(pinned, -1);
}
#else
#define pin(obj, pinned) ((void)(obj), *(pinned) = NULL, 1)
#define unpin(pinned)  ((void)(pinned))
#endif

static void prompt(kw_shell_t *sh)
{
#if KW_CFG_MODULES
    kw_mod_reap();                          /* programs that ended in the background */
#endif
    kw_shell_puts(sh, PROMPT);
}

/* The same, with the module that owns the thread pinned: call unpin(*pinned) after the operation.
 * The second look shows that the thread still existed when the pin was taken. */
static kw_thread_t *find_thread(kw_shell_t *sh, const char *arg, const void **pinned)
{
    kw_thread_t *t = look_up_thread(sh, arg);

    *pinned = NULL;
    if (t && pin(t, pinned) && look_up_thread(sh, arg) == t)
        return t;
    unpin(*pinned);
    kw_shell_printf(sh, "no such thread: %s\n", arg);
    return NULL;
}

int kw_shell_register(kw_shell_cmd_t *cmd)
{
    uint32_t key, i;
    kw_shell_cmd_t **pp;

    if (!cmd || !cmd->name || !cmd->fn)
        return KW_EINVAL;
    for (i = 0; i < NBUILTIN; i++)
        if (strcmp(builtins[i].name, cmd->name) == 0)
            return KW_EEXIST;
    key = kw_spin_lock(&cmd_lock);
    for (pp = &extra_cmds; *pp; pp = &(*pp)->next)
        if (*pp == cmd || strcmp((*pp)->name, cmd->name) == 0) {    /* the same node, or the same name */
            kw_spin_unlock(&cmd_lock, key);
            return KW_EEXIST;
        }
    cmd->next = NULL;
    *pp = cmd;
    kw_spin_unlock(&cmd_lock, key);
    return KW_OK;
}

void kw_shell_purge(uintptr_t lo, uintptr_t hi)
{
    uint32_t key = kw_spin_lock(&cmd_lock);
    kw_shell_cmd_t **pp = &extra_cmds;

    while (*pp) {
        if ((uintptr_t)*pp - lo < hi - lo || (uintptr_t)(*pp)->fn - lo < hi - lo)
            *pp = (*pp)->next;
        else
            pp = &(*pp)->next;
    }
    kw_spin_unlock(&cmd_lock, key);
}

/* The handler of a command, or NULL. A command that lives in a module comes back pinned: call
 * unpin(*pinned) when the handler has returned. */
static kw_shell_fn lookup(const char *name, const void **pinned)
{
    kw_shell_fn fn = NULL;
    kw_shell_cmd_t *c;
    uint32_t i, key;

    *pinned = NULL;
    for (i = 0; i < NBUILTIN; i++)
        if (strcmp(builtins[i].name, name) == 0)
            return builtins[i].fn;
    key = kw_spin_lock(&cmd_lock);
    for (c = extra_cmds; c; c = c->next)
        if (strcmp(c->name, name) == 0) {
            if (pin(c, pinned))
                fn = c->fn;
            break;
        }
    kw_spin_unlock(&cmd_lock, key);
    return fn;
}
```

## 4. Algorithms

### 4.1 Keys and the ABI text

#### 4.1.1 Key

```
key = id32(NAME + "\0" + tag) | 1                     id32: shared.md 8; NAME is what modules import, never TARGET
tag = "v=" N ";" ("func" | "data") ";" text ";" consts
      N       manual version of the line, 0 if absent
      text    4.1.3; empty for nodecl and with --no-digest
      consts  NAME "=" decimal value ","  for each name of the const rules of the same group, in the order of the lines
```

A weak import stores `key & ~1`; the loader looks up `slot | 1`. Two exports with one key, or the key 1 (reserved for weak
imports that no key file knows), stop the firmware build. Test vectors:

| NAME | tag | key |
|---|---|---|
| `kw_tick_get` | `v=0;func;;` | `0x584ae8f9` |
| `kw_tick_get` | `v=0;func;func()uint64;KW_CFG_TICK_HZ=1000,` | `0x53abfde9` |
| `kw_tick_get` | `v=1;func;func()uint64;KW_CFG_TICK_HZ=1000,` | `0xdc6eaa2d` |
| `fw_var` | `v=0;data;var int32;` | `0x37312ff3` |
| `__aeabi_uldivmod` | `v=0;func;;` | `0xcc3a1c07` |

#### 4.1.2 Probe

`exports` first scans the sources of the image for export lines (4.2; thin-layers), then writes `kwabi_probe.c`: every `KW_EXPORT_HEADER` in order, then `enum { kwabi_c0 = (NAME), ... };` for the
constants. It runs the image's own compiler line (`--cflags-file`) plus `-DKW_MODULE_BUILD=1` (the declarations are taken in the module's view: no inline form of the firmware, no table access of a class and no one-core lock enters a key; thin-layers) and `-fno-lto -w -x c -S -fdump-go-spec=FILE -MD`: a
real compile, because `-fsyntax-only` leaves the types out [P]. A second run with `-E -P` feeds the scan for unions and
bit-fields. Used lines of the dump: `type _N TYPE`, `const _sizeof_N = S`, `func _F (PARAMS) RESULT __asm__("S")`,
`var _V TYPE`, `const _kwabi_cI = VALUE`.

#### 4.1.3 Canonical text C(t, direct)

`direct` = the module itself handles objects of this type: true for parameters and results, false inside a struct.

| Type t | C(t, direct) |
|---|---|
| base type | its name (`int32`, `uint8`, `byte` ...) |
| `*U`, direct, or U unnamed | `"*" + C(U, direct)` |
| `*U`, not direct, U names an **operation table** (all members are pointers to functions) that is neither opaque nor being expanded | `"*" + C(U, true)` |
| `*U`, not direct, otherwise | `"*" + name`: a link. The layout of U is NOT in the text: right for firmware bookkeeping, wrong when modules fill or read U (then `uses=U`, 4.1.4) |
| `[n]U` | `"[n]" + C(U, direct)` |
| `func(P...) R` | `"func(" + C(Pi, true) joined by "," + ")" + C(R, true)`; variadic marker `...` |
| struct | `"{" + member " " C(T, false) ";" ... + "}"` |
| name N, opaque or already being expanded | N |
| name N of a struct | `N + C(struct) + "#" + sizeof(N)` |
| name N, typedef of something else | C(that type, direct) |

Text of an export: a function: C of its type, direct; a variable: `"var " + C(type, false)`; then `";" + C(T, true)` for each T
of `uses=`. The declaration of NAME is used, not that of TARGET: the generated assertion proves that they agree. Why the
rules: a parameter of pointer type points at an object that the module allocates or reads (`kw_mutex_t`), so its layout is
part of the contract; a pointer stored inside such an object (`owner`) is not; a callback stored in it is called with
arguments that the module handles, so `direct` is true again inside `func(...)`.

**Driver tables (thin-layers).** `struct kw_driver` reaches the class operations through `const void *api`, which says nothing. Therefore
each class core exports `kw_<class>_driver_register()` with `KW_EXPORT_ATTR(<class>_drv, ..., "uses=kw_driver,kw_<class>_ops,<class part>")`; the class part is the structure that a driver embeds first in its data
(`kw_serial_port`, `kw_i2c_bus`, `kw_spi_bus`, `kw_spmi_bus`, `kw_dma_ctlr`, `kw_mmc_host`; none for a class without one). A changed I2C table, driver object or bus structure refuses I2C driver modules and nothing else. Without the class part a
serial driver module built for another ring size had the same key and its members lay over the rings of the firmware [T].

**Class clients (thin-layers).** A module that *uses* a device class calls real functions of the class core, also for a one-jump function: it compiles no table layout, so a class may append an operation
without refusing the programs that use the class, and the class tokens `kw_<class>_abi` are gone. No token remains (IP-2): `kw_dev_is_ready()`, `kw_dev_state()` and `kw_dev_error()` are real functions for a module (`KW_EXPORT_THIN`),
`kw_dev_abi` and `KW_MODULE_NEEDS()` are deleted. `struct kw_device` is part of the key of every function with a device parameter (direct pointer: rule 2 of the table above), also of `kw_<class>_driver_register()`, where it stands in the
callbacks of `uses=kw_driver` [run with the tool: `kw_device{api ..;drv ..;}#20` in the text]; `struct kw_devstate` is compiled into no module. What a module may have inline at all: compositions of exported calls
(`kw_dev_find()`, `kw_dev_get()`, `kw_clk_enable()`, `kw_spi_write_then_read()`, `kw_drv_mutex_lock()`); arithmetic on public structures and constants, and register access `kw_reg_*`. Never: anything that reads `dev->api` or `dev->state`, the firmware's one-core spinlock,
`kw_thread_self()`, atomics.

**Links.** The text of an export stops at a pointer member. That is wanted for `kw_mutex_t.owner` and wrong for a
structure that the module fills and hands over inside another one: `struct xfer { struct msg *msgs; int n; }` keeps its
key when `struct msg` is reordered [MS-7]. The tool cannot know which case it is, so it reports every link target that is
a fully defined structure, neither opaque nor being expanded nor named by `uses=` of that export, as `abi-link` (3.5),
until a `uses=` or a `nofollow` line answers it [C].

#### 4.1.4 What the tag sees

| Change | Old module | Tag |
|---|---|---|
| parameter added, widened, narrowed; result changed | breaks | caught [M] |
| public struct grows, member type or order changes, embedded struct or typedef changes | breaks | caught, exactly the exports that use it [M] |
| callback prototype inside a struct; operation added to a table (`const struct ops *`, or `uses=`) | breaks | caught [M] |
| value of a constant named in `const`; `KW_CFG_TICK_HZ` | breaks | caught, every key of that group |
| struct member renamed | works | key changes: refused although harmless |
| parameter renamed, `const` added to a pointee, `uint32_t` written as `unsigned long`, opaque struct resized, core count | works | same key [M] |
| struct reached only through a link that modules never follow (`owner`; `nofollow`) | works | same key |
| **struct that modules fill or read, reached only through a pointer member** (messages of a transfer, nested configuration, a table that also holds a name) | breaks | **not seen** unless the export says `uses=TYPE`; the build prints `abi-link: <type>` until `uses=` or `nofollow` answers it [C] |
| ops table or `struct kw_driver` changed, module only USES the class (thin-layers) | works | same key: it compiles neither |
| ops table, `struct kw_driver` or the class part changed, module is a DRIVER of the class (thin-layers) | breaks | caught by the key of `kw_<class>_driver_register()` |
| `struct kw_device` changed, module imports a function with a device parameter | a driver breaks | caught by the key of each such function (4.1.3; IP-2) |
| `struct kw_devstate` changed | works | same key: no module compiles it (IP-2) |
| number of cores, lock backend, an option that changes no declaration the module uses | works | same key (the module's view) |
| **`KW_CFG_*` or `KW_DT_*` value that the module's own source compiles in** | breaks on firmware where it differs | **not seen** (OPEN POINT 14); only values in a `const` line are |
| **union or bit-field rearranged** | breaks | **not seen**; the build prints `abi-blind: <type>`; bump `v=` |
| **`#define` or enumerator that no `const` line names; body of an inline function in a header** | breaks | **not seen**; name the constant, bump `v=` for inline bodies |
| **meaning changed, declaration unchanged** | breaks | **not seen**; bump `v=` |

Float ABI: the CPU kind byte (hard- and soft-float kinds differ); the keys are the same [M]. Structure sizes that depend on
options (footprint trap 1): the text holds the compiled size, so the module is refused instead of corrupting memory. Caller-
allocated public structs are therefore *not* frozen: they may change, at the price of rebuilding the modules that use them.
Without a digest (`--no-digest`, hosts without GCC) only name, kind and `v=` count; such keys are never compared with
target keys.

Two kinds of valid declarations cannot be exported with a digest, because GCC leaves them out of its dump: a function
with a parameter or result whose type is a struct with an alignment attribute (`struct s { ... }
__attribute__((aligned(32)))`, as for DMA descriptors on Cortex-M7), and a function whose types use a typedef of a
function type (`typedef int fn_t(int);`). The tool says `GCC cannot describe a type in the declaration of f` [C]. Rule for
public headers: put the alignment on the variable or on a member, and write typedefs of pointers to functions. `nodecl`
would switch the ABI check off for that export. All 183 functions of today's seven public headers export without it.

### 4.2 Exports, stubs, pack: order of work

```
exports: scan: every listed source that contains the text KW_EXPORT is preprocessed with the compile line of the image plus
         -E -P -DKW_EXPORT_SCAN=1 -MD -MF <file>.d; the markers (each with __FILE__ and __LINE__) become manifest lines per group
         -> probe with -DKW_MODULE_BUILD=1 (-> headers into the SDK) -> Dump -> tag, key, collision per export -> libgcc members
         -> notes abi-blind, abi-link -> key file, ABI text -> baseline (an error leaves exports.json unwritten) -> exports.json
         -> ONE depfile: the probe's (public headers) and those of the scan (also private headers)              (thin-layers)
table:   exports.json -> the chosen groups; with --for only the keys that these module files import -> kw_exports.c sorted by key
stubs:   scan the objects: what is defined, what is undefined, weak, branched to, used by any loaded relocation;
         names the key file does not have: follow the libgcc member that defines them and scan it as well;
         undefined and exported: branched to -> veneer + slot; used -> Arm: NAME = 0 and __kwk_NAME = key, no word (3.8;
         thin-layers), RISC-V or named through __kwi_NAME: slot; only mentioned -> NAME = 0
         undefined and unknown: weak and used -> warning, key 0 (always absent);
                                strong -> left to libgcc or to the linker's "undefined reference"
link:    objects + stubs + -lgcc at address 0, -q keeps the relocation records
pack:    check CPU -> image from the loaded sections -> classify every relocation (3.7) -> first literal of an import without
         slot = its slot (3.8; thin-layers) -> units -> header, CRC
```

Invariants: a name is resolved by the *linker* against the key file, so a misspelt import cannot reach the target; the
packer never has to know which symbols are imports beyond "a symbol `__kwi_X` or `__kwk_X` exists" (thin-layers); nothing in the output depends on
the order of dictionaries or on paths.

### 4.3 `scripts/kwmod.py`

**What differs from the listing (thin-layers; the listing is the tested tool before that order, the points below win and are repeated in it as comments; none of them has been run as code):**

| Part | Change |
|---|---|
| `Manifests` | built from the markers of the scan (4.2), one manifest per group; `where` = file and line of the marker. Parser, checks and key code stay. New refusals: a line in a header or in a source that a binding lists; a group that the enum of `kw_export.h` does not have |
| `probe` | `cflags` plus `-DKW_MODULE_BUILD=1` |
| `cmd_exports`, `write_table` | arguments of 3.7; writes `exports.json` last instead of the table; `write_table` becomes `cmd_table`, which reads it and filters by `--groups` and `--for` (the keys are the slots of the module files, bit 0 set) |
| `cmd_stubs`, `stub_text` | the list `slots` on Arm: `.global NAME` / `.set NAME, 0` and `.global __kwk_NAME` / `.set __kwk_NAME, 0x<key>` instead of a word, except for a name with `u.slot` (named through `__kwi_NAME`), which keeps the word |
| `cmd_pack`, `relocate` | `__kwk_NAME` symbols are read beside `__kwi_NAME`; an `ABS32` against an absolute symbol is accepted when its name has one; first word with addend 0 = slot and receives the key; an import whose words all carry an addend gets a slot word appended to the text part |
| `main` | the sub-command `table`; `exports --json --sources` |

**File `scripts/kwmod.py`**

```python
#!/usr/bin/env python3
"""kwmod.py - export tables of firmware images, import stubs and files of loadable modules.

  exports   export lines in the sources of one firmware image -> exports.json, exports.keys, exports.abi     (thin-layers)
  table     exports.json, chosen groups or modules -> kw_exports.c                                            (thin-layers)
  stubs     objects of a module + exports.keys -> assembly file with veneers and import slots
  pack      linked module ELF -> .kwm file
  info      print a .kwm file
  check     would the firmware that wrote this key file load this .kwm file?
  abidiff   compare two key files

Every message is one line "kwmod: <file>[:<line>]: <text>" on standard error; exit status 1 on errors.
The same input gives byte-identical output. Python standard library only."""
import argparse
import os
import re
import struct
import subprocess
import sys
import zlib

from kwelf import (EM_ARM, EM_RISCV, SHF_ALLOC, SHN_ABS, SHN_UNDEF, SHT_NOBITS, SHT_REL, SHT_RELA, Elf,
                   ElfError, read_archive)
from kwid import id32

ABI = 2                         # KW_MOD_ABI
TAGALG = 1                      # version of the tag text below; 0 = no digests
CRC_GOOD = 0x2144DF1C
HEADER = struct.Struct("<2sBBHHHHHHHBBHBB")
INFO = struct.Struct("<16sIHHIIII")                     # kw_mod_info_t
VENEERS_PER_TAIL = 250

# kind: number of kw/cpu_kind.h, machine, veneer, ELF flags (mask, value), build attributes (None = absent)
SOFT, HARD = (0x600, 0x200), (0x600, 0x400)
KINDS = {
    "cortex-m0":     (0x01, EM_ARM, "v6m", SOFT, {6: (11, 12), 10: None}),
    "cortex-m0plus": (0x02, EM_ARM, "v6m", SOFT, {6: (11, 12), 10: None}),
    "cortex-m3":     (0x03, EM_ARM, "v7m", SOFT, {6: (10,), 7: (77,), 10: None}),
    "cortex-m4":     (0x04, EM_ARM, "v7m", SOFT, {6: (13,), 10: None}),
    "cortex-m4f":    (0x05, EM_ARM, "v7m", HARD, {6: (13,), 10: (6,), 27: (1,), 28: (1,)}),
    "cortex-m7":     (0x06, EM_ARM, "v7m", SOFT, {6: (13,), 10: None}),
    "cortex-m7f":    (0x07, EM_ARM, "v7m", HARD, {6: (13,), 10: (8,), 27: (1,), 28: (1,)}),
    "cortex-m7fd":   (0x08, EM_ARM, "v7m", HARD, {6: (13,), 10: (8,), 27: None, 28: (1,)}),
    "rv32imc":       (0x10, EM_RISCV, "rv32", (0x0F, 0x01), {}),
    "host":          (0x7F, None, None, None, {}),
}

# relocation classes: "word", "branch", "pcrel", "low" (second half of a pcrel pair), "none"; others: refused
RELOC = {
    EM_ARM: {2: "word", 38: "word", 10: "branch", 30: "branch", 51: "branch", 102: "branch", 103: "branch",
             3: "pcrel", 42: "pcrel", 11: "pcrel", 53: "pcrel", 54: "pcrel", 0: "none", 40: "none"},
    EM_RISCV: {1: "word", 16: "branch", 17: "branch", 18: "branch", 19: "branch", 44: "branch", 45: "branch",
               23: "pcrel", 57: "pcrel", 59: "pcrel", 24: "low", 25: "low", 0: "none", 43: "none", 51: "none",
               52: "none", 60: "none", 61: "none", **{n: "none" for n in (*range(33, 41), *range(53, 57))}},
}
REFUSED = {
    EM_ARM: "compile with -mlong-calls -mword-relocations and without -fPIC",
    EM_RISCV: "compile with -mcmodel=medany -fno-pic -mno-relax and link with --no-relax",
}


class Fail(Exception):
    pass


def warn(text):
    print(f"kwmod: warning: {text}", file=sys.stderr)


def write(path, data):
    with open(path, "wb") as f:
        f.write(data if isinstance(data, bytes) else data.encode())


def write_if_changed(path, data):
    if not os.path.exists(path) or open(path, "rb").read() != data.encode():
        write(path, data)


# ---- key files --------------------------------------------------------------------------------------------
class Keys:
    """exports.keys: {name: (key, "func" | "data", v)}"""

    def __init__(self, path):
        lines = open(path, encoding="utf-8").read().splitlines()
        head = re.fullmatch(r"kwkeys 1 cpu=(\S+) tagalg=(\d+)", lines[0] if lines else "")
        if not head:
            raise Fail(f"{path}: not a key file of version 1")
        self.path, self.cpu, self.tagalg, self.names = path, head[1], int(head[2]), {}
        for n, line in enumerate(lines[1:], 2):
            f = line.split("#")[0].split()
            if f:
                if len(f) not in (3, 4) or f[1] not in ("func", "data"):
                    raise Fail(f"{path}:{n}: malformed line")
                self.names[f[2]] = (int(f[0], 16), f[1], int(f[3][2:]) if len(f) == 4 else 0)

    def need_cpu(self, cpu):
        if self.cpu != cpu:
            raise Fail(f"{self.path}: made for CPU kind {self.cpu}, not {cpu}")


def compare_keys(old, new):
    """-> [(problem text, name)]; a changed key is accepted if the manifest line got a higher v=."""
    if old.cpu != new.cpu or old.tagalg != new.tagalg:
        raise Fail(f"{old.path}: cpu={old.cpu} tagalg={old.tagalg}, but {new.path} has cpu={new.cpu} "
                   f"tagalg={new.tagalg}: not comparable")
    out = [("removed", n) for n in sorted(old.names) if n not in new.names]
    changed = [n for n in sorted(old.names) if n in new.names and old.names[n][0] != new.names[n][0]]
    if changed and len(changed) == len([n for n in old.names if n in new.names]) > 8:
        warn(f"every key differs from {old.path}: has the compiler's dump format changed?")
    return out + [("changed", n) for n in changed if new.names[n][2] <= old.names[n][2]]


# ---- manifests -------------------------------------------------------------------------------------------
class Export:
    def __init__(self, name, target, where):
        self.name, self.target, self.where = name, target, where
        self.kind, self.nodecl, self.v, self.uses, self.consts = "func", False, 0, [], []


class Manifests:        # thin-layers: fed by the markers of the scan, one manifest per group; see the table above
    IDENT = re.compile(r"[A-Za-z_]\w*\Z")

    def __init__(self, paths):
        self.exports, self.opaque, self.nofollow, self.files, self.alias_headers = [], set(), set(), [], []
        seen = {}
        for path in paths:
            headers, consts, mine = [], [], []
            for n, line in enumerate(open(path, encoding="utf-8"), 1):
                w = line.split("#")[0].replace("=", " = ").split()
                where = f"{path}:{n}"
                if not w:
                    continue
                if w[0] == "include" and len(w) == 2:
                    headers.append(w[1])
                elif w[0] in ("opaque", "nofollow") and len(w) > 1 and w[1] != "=":
                    (self.opaque if w[0] == "opaque" else self.nofollow).update(w[1:])
                elif w[0] == "const" and len(w) > 1 and w[1] != "=":
                    consts.extend(w[1:])
                else:
                    mine.append(self.export(w, where))
                    if mine[-1].name in seen:
                        raise Fail(f"{where}: {mine[-1].name} is exported already ({seen[mine[-1].name]})")
                    seen[mine[-1].name] = where
            for e in mine:
                e.consts = consts
            self.exports += mine
            self.files.append((path, headers, consts))
            if any(e.name != e.target and not e.nodecl for e in mine):
                self.alias_headers += [h for h in headers if h not in self.alias_headers]

    def export(self, w, where):
        e = Export(w[0], w[0], where)
        w = w[1:]
        if len(w) > 1 and w[0] == "=" and not (len(w) > 2 and w[2] == "="):
            e.target, w = w[1], w[2:]
        while w:
            if len(w) > 2 and w[1] == "=" and w[0] == "v" and w[2].isdigit():
                e.v, w = int(w[2]), w[3:]
            elif len(w) > 2 and w[1] == "=" and w[0] == "uses":
                e.uses, w = w[2].split(","), w[3:]
            elif w[0] == "data":
                e.kind, w = "data", w[1:]
            elif w[0] == "nodecl":
                e.nodecl, w = True, w[1:]
            else:
                raise Fail(f"{where}: unknown word '{w[0]}'")
        for name in (e.name, e.target, *e.uses):
            if not self.IDENT.match(name):
                raise Fail(f"{where}: '{name}' is not a C identifier")
        return e


# ---- ABI text from GCC's -fdump-go-spec ------------------------------------------------------------------
class Dump:
    TOKEN = re.compile(r"\s*(\.\.\.interface\{\}|[A-Za-z_][A-Za-z0-9_.\-]*|\d+|[*\[\]{}(),;+])")
    BASE = re.compile(r"(u?int(8|16|32|64)?|uintptr|float(32|64)|complex(64|128)|bool|byte)\Z")

    def __init__(self, text, opaque=(), blind=(), nofollow=()):
        self.types, self.funcs, self.vars, self.sizes, self.consts = {}, {}, {}, {}, {}
        self.opaque, self.blind, self.blind_seen, self.trees = set(opaque), set(blind), set(), {}
        self.nofollow, self.links, self.found, self.unsaid = set(nofollow), {}, set(), set()
        for line in text.splitlines():
            m = re.match(r'(// )?func _(\w+) (\(.*?)(?: __asm__\("(\w+)"\))?$', line)
            if m and m[1]:
                self.unsaid.add(m[4] or m[2])   # commented out: GCC cannot express one of its types
            elif m:
                self.funcs[m[4] or m[2]] = "func" + m[3]
            elif line.startswith("// var _"):
                self.unsaid.add(line[8:].split(" ", 1)[0])
            elif line.startswith("type _"):
                name, self.types[name] = line[6:].split(" ", 1)[0], line[6:].split(" ", 1)[1]
            elif line.startswith("var _"):
                name, self.vars[name] = line[5:].split(" ", 1)[0], line[5:].split(" ", 1)[1]
            elif line.startswith("const _sizeof_"):
                name, value = line[14:].split(" = ")
                self.sizes[name] = int(value)
            elif line.startswith("const _kwabi_c"):
                name, value = line[7:].split(" = ", 1)
                self.consts[name] = value

    def parse(self, text):
        """TYPE text -> tree: ("base", b) ("named", N) ("ptr", t) ("array", n, t) ("struct", [(f, t)])
        ("func", [t], t | None)"""
        if text not in self.trees:
            tok = self.TOKEN.findall(text)
            if "".join(tok) != text.replace(" ", ""):
                raise Fail(f"cannot read '{text[:60]}'")
            tok.append(None)
            tree = self._type(tok)
            if tok != [None]:
                raise Fail(f"cannot read '{text[:60]}'")
            self.trees[text] = tree
        return self.trees[text]

    def _type(self, tok):
        t = tok.pop(0)
        if t == "*":
            return "ptr", self._type(tok)
        if t == "[":
            n = 0
            while tok[0] != "]":
                x = tok.pop(0)
                n += int(x) if x != "+" else 0
            tok.pop(0)
            return "array", n, self._type(tok)
        if t == "struct" and tok[0] == "{":
            tok.pop(0)
            fields = []
            while tok[0] != "}":
                name = tok.pop(0)
                fields.append((name, self._type(tok)))
                if tok.pop(0) != ";":
                    raise Fail("';' expected in a struct")
            tok.pop(0)
            return "struct", fields
        if t == "func" and tok[0] == "(":
            tok.pop(0)
            params = []
            while tok[0] != ")":
                params.append(("base", "...") if tok[0] == "...interface{}" and tok.pop(0) else self._type(tok))
                if tok[0] == ",":
                    tok.pop(0)
            tok.pop(0)
            return "func", params, None if tok[0] in (None, ";", ",", ")", "}") else self._type(tok)
        if t and t[0] == "_" and t[1:] in self.types:
            return "named", t[1:]
        if t and self.BASE.match(t):
            return "base", t
        raise Fail(f"a type that the dump cannot express ('{t}')")

    def resolve(self, t):
        """Follow typedefs of typedefs: -> (last name or None, tree)."""
        name = None
        while t[0] == "named":
            name, t = t[1], self.parse(self.types[t[1]])
        return name, t

    def op_table(self, t):
        """A named struct whose members are all function pointers."""
        name, s = self.resolve(t)
        def fn(m):
            m = self.resolve(m)[1]
            return m[0] == "func" or m[0] == "ptr" and fn(m[1])
        return name is not None and s[0] == "struct" and bool(s[1]) and all(fn(m) for _, m in s[1])

    def canon(self, t, direct, stack=()):
        kind = t[0]
        if kind == "base":
            return t[1]
        if kind == "ptr":
            u = t[1]
            if direct or u[0] != "named":
                return "*" + self.canon(u, direct, stack)
            if self.op_table(u) and not self.opaque & {u[1], self.resolve(u)[0]} and \
                    self.resolve(u)[0] not in stack:
                return "*" + self.canon(u, True, stack)
            name, tree = self.resolve(u)
            if tree[0] == "struct" and tree[1] and not {u[1], name} & (self.opaque | self.nofollow | set(stack)):
                self.found.add(name)            # a link to a complete struct: this text does not cover it
            return "*" + u[1]
        if kind == "array":
            return f"[{t[1]}]" + self.canon(t[2], direct, stack)
        if kind == "func":
            return "func(" + ",".join(self.canon(p, True, stack) for p in t[1]) + ")" + \
                (self.canon(t[2], True, stack) if t[2] else "")
        if kind == "struct":
            return "{" + "".join(f"{n} {self.canon(m, False, stack)};" for n, m in t[1]) + "}"
        name = t[1]
        if name in self.opaque or name in stack:
            return name
        if name in self.blind:
            self.blind_seen.add(name)
        tree = self.parse(self.types[name])
        if tree[0] == "struct":
            return f"{name}{self.canon(tree, False, stack + (name,))}#{self.sizes.get(name, '?')}"
        return self.canon(tree, direct, stack + (name,))

    def text(self, e):
        """Canonical text of an export: its module-facing declaration, then the types of uses=."""
        table = self.vars if e.kind == "data" else self.funcs
        other = self.funcs if e.kind == "data" else self.vars
        try:
            if e.name not in table:
                raise Fail(f"{e.name} is declared as a {'function' if e.kind == 'data' else 'variable'}"
                           if e.name in other else
                           f"GCC cannot describe a type in the declaration of {e.name} (a struct with an "
                           "alignment attribute, or a typedef of a function type): change the type"
                           if e.name in self.unsaid else f"no included header declares {e.name}")
            self.found = set()
            text = self.canon(self.parse(table[e.name]), e.kind == "func")
            for u in e.uses:
                if u not in self.types:
                    raise Fail(f"no included header defines the type {u}")
                text += ";" + self.canon(("named", u), True)
            for name in self.found - {self.resolve(("named", u))[0] for u in e.uses}:
                self.links.setdefault(name, e.name)
        except Fail as x:
            raise Fail(f"{e.where}: {x}; or mark the export nodecl") from None
        return ("var " if e.kind == "data" else "") + text


def blind_types(source):
    """Names of the types in preprocessed C whose definition holds a union or a bit-field: the dump shows
    neither. -> set of struct / union tags and typedef names"""
    source = re.sub(r"__attribute__\s*\(\((?:[^()]|\((?:[^()]|\([^()]*\))*\))*\)\)", "",
                    re.sub(r"(?m)^#.*$", "", source))
    tok = re.findall(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|[A-Za-z_]\w*|\d[\w.]*|\S', source)
    blind, frames = set(), []                   # frame: [is struct or union, tag, blind, paren depth]
    for i, t in enumerate(tok):
        if t == "{":
            j, tag = i - 1, None
            if tok[j] not in ("struct", "union"):
                j, tag = i - 2, tok[i - 1]
            is_type = tok[j] in ("struct", "union")
            frames.append([is_type, tag if is_type else None, is_type and tok[j] == "union", 0])
        elif t == "}" and frames:
            is_type, tag, bad, _ = frames.pop()
            if is_type and bad:
                if tag:
                    blind.add(tag)
                elif not frames:                # typedef struct { ... } name, *name2;
                    blind.update(n for n in tok[i + 1:tok.index(";", i)] if re.match(r"[A-Za-z_]", n))
                if frames:                      # the struct around it is blind, too
                    frames[-1][2] = True
        elif frames and frames[-1][0]:
            f = frames[-1]
            f[3] += (t in ("(", "[")) - (t in (")", "]"))
            if f[3] == 0 and t in (":", "union"):
                f[2] = True
    return blind


# ---- exports ---------------------------------------------------------------------------------------------
def probe(man, args, cflags):
    """Compile the headers of the manifests with the image's own compiler line -> Dump"""
    base = os.path.join(os.path.dirname(os.path.abspath(args.output)), "kwabi_probe")
    consts = [c for _, _, cs in man.files for c in cs]
    consts = list(dict.fromkeys(consts))
    lines, seen = ["/* generated by kwmod.py exports */"], set()
    for _, headers, _ in man.files:
        lines += [f'#include "{h}"' for h in headers if h not in seen]
        seen.update(headers)
    if consts:
        lines += ["enum {"] + [f"    kwabi_c{i} = ({c})," for i, c in enumerate(consts)] + ["};"]
    write_if_changed(base + ".c", "\n".join(lines) + "\n")
    cc = [args.cc, *cflags, "-DKW_MODULE_BUILD=1", "-fno-lto", "-w", "-x", "c"]       # the module's view (thin-layers)
    dep = ["-MD", "-MF", args.depfile, "-MT", args.output] if args.depfile else []
    for extra in (["-S", "-o", base + ".s", f"-fdump-go-spec={base}.go", *dep], ["-E", "-P", "-o", base + ".i"]):
        r = subprocess.run([*cc, *extra, base + ".c"], capture_output=True, text=True)
        if r.returncode:
            raise Fail(f"{base}.c: the probe does not compile:\n{r.stderr.strip()}")
    if args.sdk_include:
        sdk_headers(args, cflags)
    dump = Dump(open(base + ".go").read(), man.opaque, blind_types(open(base + ".i").read()), man.nofollow)
    for i, c in enumerate(consts):
        if not re.fullmatch(r"-?(\d+|0x[0-9a-fA-F]+)", dump.consts.get(f"kwabi_c{i}", "")):
            raise Fail(f"{c} (const) is not an integer constant")
        dump.consts[c] = int(dump.consts[f"kwabi_c{i}"], 0)
    return dump


def sdk_headers(args, cflags):
    """Copy every header that the probe read through an include directory of the image to
    --sdk-include/<its path below that directory>: the SDK then holds what the headers of the manifests
    include, public or not. Headers of the compiler stay out, and so does everything below a directory of
    --sdk-skip (what the build copies itself; chip and board headers, which no key covers)."""
    roots = []
    for a, b in zip(cflags, cflags[1:] + [""]):
        if a in ("-I", "-isystem", "-iquote"):
            roots.append(os.path.realpath(b))
        elif a.startswith("-I"):
            roots.append(os.path.realpath(a[2:]))
    skip = tuple(os.path.realpath(d) + os.sep for d in args.sdk_skip or ())
    deps = re.findall(r"(?:\\.|\S)+", open(args.depfile).read().split(":", 1)[1].replace("\\\n", " "))
    for path in sorted({os.path.realpath(d.replace("\\ ", " ")) for d in deps}):
        for root in roots if not path.startswith(skip) else ():
            if path.startswith(root + os.sep):          # under every root: the name used is not known
                to = os.path.join(args.sdk_include, os.path.relpath(path, root))
                data = open(path, "rb").read()
                if not os.path.exists(to) or open(to, "rb").read() != data:
                    os.makedirs(os.path.dirname(to), exist_ok=True)
                    write(to, data)


def check_libgcc(man, path):
    """A libgcc member that is exported in part would be linked into a module next to its own imports."""
    names = {e.name: e for e in man.exports}
    for member, elf in read_archive(path):
        at = {}                                  # strong global definitions by address: aliases are one function
        for y in elf.symbols:
            if y.bind == 1 and y.shndx not in (SHN_UNDEF, SHN_ABS) and y.name:
                at.setdefault((y.shndx, y.value), []).append(y.name)
        have = [n for group in at.values() for n in group if n in names]
        lack = [group[0] for group in at.values() if not any(n in names for n in group)]
        if have and lack:
            raise Fail(f"{names[have[0]].where}: {have[0]} is exported without {', '.join(sorted(lack))} "
                       f"(same libgcc member {member}): export both or neither")


def cmd_exports(args):  # thin-layers: --sources, --json; the table is written by the new cmd_table (table above)
    man = Manifests(args.manifest)
    cflags = [a for a in open(args.cflags_file).read().splitlines() if a] if args.cflags_file else []
    dump = None if args.no_digest else probe(man, args, cflags)
    tags, by_key = {}, {}
    for e in man.exports:
        text = dump.text(e) if dump and not e.nodecl else ""
        consts = "".join(f"{c}={dump.consts[c]}," for c in e.consts) if dump else ""
        tags[e.name] = f"v={e.v};{e.kind};{text};{consts}"
        e.key = id32(f"{e.name}\0{tags[e.name]}".encode()) | 1
        if e.key == 1 or e.key in by_key:
            raise Fail(f"{e.where}: {e.name} has the key of {by_key.get(e.key, 'no symbol')}: "
                       f"add v={e.v + 1} to one of them")
        by_key[e.key] = e.name
    libgcc = args.libgcc
    if not libgcc and args.cc:
        libgcc = subprocess.run([args.cc, *cflags, "-print-libgcc-file-name"], capture_output=True,
                                text=True).stdout.strip()
    if libgcc:
        check_libgcc(man, libgcc)
    for name in sorted(dump.blind_seen) if dump else ():
        print(f"abi-blind: {name}")
    for name in sorted(dump.links) if dump else ():
        print(f"abi-link: {name} (a pointer member leads to it; first in the declaration of {dump.links[name]})")
    write_if_changed(args.keys, f"kwkeys 1 cpu={args.cpu} tagalg={TAGALG if dump else 0}\n" + "".join(
        f"{e.key:08x} {e.kind} {e.name}{f' v={e.v}' if e.v else ''}\n"
        for e in sorted(man.exports, key=lambda e: e.name)))
    if args.depfile and not dump:
        write(args.depfile, f"{args.output}:\n")
    if args.abi_text:
        write_if_changed(args.abi_text, "".join(f"{e.name} {e.key:08x} {tags[e.name]}\n"
                                                for e in sorted(man.exports, key=lambda e: e.name)))
    if args.baseline:
        problems = compare_keys(Keys(args.baseline), Keys(args.keys))
        for what, name in problems:
            print(f"kwmod: {args.baseline}: {what}: {name}", file=sys.stderr)
        if problems and args.strict:
            raise Fail(f"{args.baseline}: {len(problems)} exports break modules in the field: raise v= in the "
                       "manifest, or replace the baseline on purpose")
    write_table(man, args)
    print(f"exports: {len(man.exports)} symbols, {8 * max(1, len(man.exports)) + 4} bytes of table")


def write_table(man, args):     # thin-layers: becomes cmd_table, from exports.json with --groups and --for
    out = ["/* Generated by kwmod.py exports from: " + " ".join(os.path.basename(p) for p, _, _ in man.files) +
           ". Do not edit. */", '#include "kw/kw_export.h"']
    out += [f'#include "{h}"' for h in man.alias_headers]
    out += ["#define KW_EXP_STR2(x) #x", "#define KW_EXP_STR(x) KW_EXP_STR2(x)", "#define KW_EXP(n, sym) \\",
            "    extern const char kw_exp_##n[] __asm__(KW_EXP_STR(__USER_LABEL_PREFIX__) sym)", ""]
    out += [f'_Static_assert(__builtin_types_compatible_p(__typeof__({e.name}), __typeof__({e.target})),\n'
            f'               "export {e.name}: prototype differs from {e.target}");'
            for e in man.exports if e.name != e.target and not e.nodecl]
    order = sorted(man.exports, key=lambda e: e.key)
    out += [f'KW_EXP({n}, "{e.target}");' for n, e in enumerate(order)]
    out += ["", "const kw_export_t kw_export_table[] = {"]
    out += [f"    {{ 0x{e.key:08x}u, kw_exp_{n} }},      /* {e.name}" +
            (f" = {e.target}" if e.target != e.name else "") + " */" for n, e in enumerate(order)]
    out += [] if order else ["    { 0u, 0 }                         /* C has no empty arrays */"]
    out += ["};", f"const uint32_t kw_export_count = {len(order)}u;", ""]
    write(args.output, "\n".join(out))          # always: a build tool compares its time stamp


# ---- stubs -----------------------------------------------------------------------------------------------
class Use:
    def __init__(self):
        self.weak, self.branch, self.used, self.slot = True, False, False, False


def scan(elf, cpu, defined, und):
    """Add what one object defines and leaves undefined; -> names it refers to strongly"""
    number, machine = KINDS[cpu][:2]
    if elf.machine != machine:
        raise Fail(f"{elf.path}: not an object for {cpu}")
    classes, branch, used, strong = RELOC[machine], set(), set(), set()
    for sec, _, rtype, sym, _ in elf.relocations():
        if sec.flags & SHF_ALLOC:
            used.add(sym.name)
            if classes.get(rtype) == "branch":
                branch.add(sym.name)
    for y in elf.symbols:
        if not y.name or y.bind == 0:
            continue
        if y.shndx != SHN_UNDEF:
            defined.add(y.name)
            continue
        via_slot = y.name.startswith("__kwi_")
        u = und.setdefault(y.name[6:] if via_slot else y.name, Use())
        u.weak &= y.bind == 2
        u.branch |= not via_slot and y.name in branch
        u.used |= via_slot or y.name in used
        u.slot |= via_slot
        if y.bind != 2 and y.name in used:
            strong.add(y.name)
    return strong


def cmd_stubs(args):
    keys = Keys(args.keys)
    keys.need_cpu(args.cpu)
    veneer = KINDS[args.cpu][2]
    if not veneer:
        raise Fail(f"modules cannot be built for {args.cpu}")
    defined, und, todo = set(), {}, set()
    for path in args.object:
        todo |= scan(Elf(path), args.cpu, defined, und)
    if args.libgcc:                 # what the linker will take from libgcc may use exported helpers, too
        members = read_archive(args.libgcc)
        index = {}
        for n, (_, elf) in enumerate(members):
            for y in elf.symbols:
                if y.bind and y.shndx != SHN_UNDEF:
                    index.setdefault(y.name, n)
        taken = set()
        while todo:
            name = todo.pop()
            if name not in keys.names and name not in defined and index.get(name, -1) not in taken | {-1}:
                taken.add(index[name])
                todo |= scan(members[index[name]][1], args.cpu, defined, und)
    calls, slots, parked = [], [], []
    for name in sorted(set(und) - defined):
        u = und[name]
        if name not in keys.names:
            if u.weak and u.used:
                warn(f"weak reference to '{name}', which {keys.path} does not have: always absent")
                keys.names[name] = (1, "func" if u.branch else "data", 0)
            elif u.slot:
                raise Fail(f"{name} is not exported by this firmware ({keys.path})")
            else:
                continue            # from libgcc, or "undefined reference" at the link
        key, kind, _ = keys.names[name]
        if u.branch and kind == "data":
            raise Fail(f"{name} is exported as data but called as a function")
        (calls if u.branch else slots if u.used else parked).append((name, key & ~1 if u.weak else key))
    write_if_changed(args.output, stub_text(veneer, calls, slots, parked))
    print(f"stubs: {len(calls)} veneers, {len(slots)} slots")


def stub_text(veneer, calls, slots, parked):
    arm = veneer != "rv32"
    fn, at = ("%function", "%progbits") if arm else ("@function", "@progbits")
    out = ["/* generated by kwmod.py stubs: do not edit */"]
    out += ["\t.syntax unified", "\t.thumb"] if arm else ["\t.option norelax", "\t.option norvc"]
    out += [f'\t.section .kwm.imp, "ax", {at}']
    for i, (name, key) in enumerate(calls):
        tail = i // VENEERS_PER_TAIL
        if veneer == "v6m" and i % VENEERS_PER_TAIL == 0:
            out += ["\t.balign 4", "\t.thumb_func", f"__kwm_tail{tail}:", "\tpush\t{r0, r1}", "\tmov\tr0, ip",
                    "\tldr\tr0, [r0]", "\tstr\tr0, [sp, #4]", "\tpop\t{r0, pc}"]
        out += ["\t.balign 4", f"\t.global {name}"] + ["\t.thumb_func"] * arm + [f"\t.type {name}, {fn}", f"{name}:"]
        out += {"v6m": ["\tmov\tip, pc", f"\tb\t__kwm_tail{tail}"], "v7m": ["\tldr.w\tpc, [pc]"],
                "rv32": [f"1:\tauipc\tt1, %pcrel_hi(__kwi_{name})", "\tlw\tt1, %pcrel_lo(1b)(t1)", "\tjr\tt1",
                         "\t.balign 4"]}[veneer]
        out += [f"\t.global __kwi_{name}", f"__kwi_{name}:", f"\t.word 0x{key:08x}"]
    # thin-layers: on Arm only the names with Use.slot get this word; every other one gets
    #   .global NAME, .set NAME, 0, .global __kwk_NAME, .set __kwk_NAME, <key>      (3.8)
    for name, key in slots:
        out += ["\t.balign 4", f"\t.global {name}", f"\t.global __kwi_{name}", f"{name}:", f"__kwi_{name}:",
                f"\t.word 0x{key:08x}"]
    for name, _ in parked:                      # mentioned by the compiler, used by nothing
        out += [f"\t.global {name}", f"\t.set {name}, 0"]
    return "\n".join(out) + "\n"


# ---- pack ------------------------------------------------------------------------------------------------
def check_target(elf, cpu):
    number, machine, _, (mask, value), tags = KINDS[cpu]
    if elf.machine != machine or elf.type != 2:
        raise Fail(f"{elf.path}: not a linked module for {cpu}")
    if elf.flags & mask != value:
        raise Fail(f"{elf.path}: ELF flags 0x{elf.flags:x} do not fit {cpu} (float ABI)")
    have = elf.attributes() or {}
    for tag, want in tags.items():
        if want is None and have.get(tag, 0) or want is not None and have.get(tag) not in want:
            raise Fail(f"{elf.path}: compiled for another CPU than {cpu} (build attribute {tag} = {have.get(tag)})")
    return number


def cmd_pack(args):
    if not KINDS[args.cpu][1]:
        raise Fail(f"modules cannot be built for {args.cpu}")
    elf = Elf(args.elf)
    cpu = check_target(elf, args.cpu)
    fail = lambda text: Fail(f"{args.elf}: {text}")
    alloc = [s for s in elf.sections if s.flags & SHF_ALLOC and s.size]
    loaded = [s for s in alloc if s.type != SHT_NOBITS]
    zeroed = [s for s in alloc if s.type == SHT_NOBITS]
    if not any(s.addr == 0 for s in loaded):
        raise fail("the image does not start at address 0")
    image_size = max(s.addr + s.size for s in loaded) + 3 & ~3
    if any(s.addr < image_size for s in zeroed):
        raise fail("a zero-filled section lies inside the image")
    align = max([8] + [s.align for s in alloc])
    if align > 32:
        raise fail(f"alignment {align} is not supported (at most 32)")
    bss_size = (max([image_size] + [s.addr + s.size for s in zeroed]) + 3 & ~3) - image_size
    text_size = elf.symbol("__kwm_text_end")
    if text_size is None:
        raise fail("not linked with kwmod.ld")
    if image_size > 0x20000 or bss_size > 0x3FFFC:
        raise fail(f"image {image_size} bytes, bss {bss_size} bytes: more than 128 KiB or 256 KiB")
    image = bytearray(image_size)
    for s in loaded:
        image[s.addr:s.addr + s.size] = elf.contents(s)
    slot = {y.name[6:]: y.value for y in elf.symbols if y.name.startswith("__kwi_")}
    for name in slot:
        if not struct.unpack_from("<I", image, slot[name])[0]:
            warn(f"{args.elf}: weak import '{name}' is in no key file: always absent")
    base, site = relocate(elf, image, slot, image_size, fail)
    units = [off // 4 for off in base]
    for name in sorted(slot, key=slot.get):
        units.append(0x8000 | slot[name] // 4)
        units += [off // 4 for off in sorted(site[name])]
    if len(units) != len(set(u & 0x7FFF for u in units)):
        raise fail("a word has two fix-ups")
    if len(units) > 0xFFFF:
        raise fail("more than 65,535 fix-ups")
    name, version, mtype, prio, stack, entry, exit_ = describe(elf, args, slot, text_size, fail)
    body = HEADER.pack(b"KW", ABI, cpu, image_size // 4, text_size // 4, bss_size // 4, len(units), entry // 2,
                       exit_, stack // 4, mtype, prio, version, align.bit_length() - 1, 0)
    body += name.ljust(16, b"\0") + image + struct.pack(f"<{len(units)}H", *units)
    write(args.output, body + struct.pack("<I", zlib.crc32(body)))
    print(f"{args.output}: {len(body) + 4} bytes, image {image_size} (text {text_size}), bss {bss_size}, "
          f"{len(slot)} imports, {len(units)} fix-ups")


# thin-layers: before the test for SHN_UNDEF / SHN_ABS below, a name with a __kwk_ symbol is an import; its first word with
# addend 0 becomes slot[name] and receives the key (3.8)
def relocate(elf, image, slot, image_size, fail):
    """Classify every relocation record of a loaded section -> (offsets of internal address words, ascending;
    {import: [offsets of the words that hold its address]}); the words of the latter become the addend."""
    base, site, classes = set(), {n: [] for n in slot}, RELOC[elf.machine]
    kind_ok = SHT_REL if elf.machine == EM_ARM else SHT_RELA
    if any(s.type in (SHT_REL, SHT_RELA) and s.type != kind_ok for s in elf.sections):
        raise fail("relocation records of the wrong form (REL / RELA)")
    for sec, off, rtype, sym, addend in elf.relocations():
        cls = classes.get(rtype, "refused")
        if not sec.flags & SHF_ALLOC or cls in ("none", "low"):
            continue
        target = sym.name or (elf.sections[sym.shndx].name if sym.shndx < len(elf.sections) else "")
        where = f"{sec.name}+0x{off - sec.addr:x}, symbol '{target}'"
        if cls == "refused":
            raise fail(f"unsupported relocation type {rtype} at {where}: {REFUSED[elf.machine]}")
        if sym.shndx in (SHN_UNDEF, SHN_ABS):
            raise fail(f"reference to something outside the module at {where}")
        if cls == "branch":
            continue
        if cls == "pcrel":
            if sym.name in slot:
                raise fail(f"address of an import formed by code at {where}: use KW_IMPORT_ADDR() for a "
                           "function, KW_IMPORT_DATA() and KW_DATA() for a variable")
            continue
        if off & 3 or off + 4 > image_size:
            raise fail(f"address word that is not aligned, or outside the image, at {where}")
        word, = struct.unpack_from("<I", image, off)
        if sym.name in slot:
            if addend is None:              # REL: the linker has stored S + A, with the Thumb bit of a function
                addend = (word & ~1) - (sym.value & ~1) if sym.type == 2 else word - sym.value
            struct.pack_into("<I", image, off, addend & 0xFFFFFFFF)
            site[sym.name].append(off)
        else:
            base.add(off)
    return sorted(base), site


def describe(elf, args, slot, text_size, fail):
    """Name, entry points and so on, from .kwm.info or from the command line."""
    given = [o for o in ("type", "name", "stack", "prio", "version") if getattr(args, o) is not None]
    sec = next((s for s in elf.sections if s.name == ".kwm.info" and s.size), None)
    if sec is None:
        main = next((y for y in elf.symbols if y.name == "main" and y.shndx not in (SHN_UNDEF, SHN_ABS)), None)
        if args.type != "app" or not args.name or args.stack is None:
            raise fail("no KW_MODULE() or KW_APP(); a plain main() needs --type app --name NAME --stack BYTES")
        if main is None:
            raise fail("no main()")
        name, version, mtype, stack = args.name.encode(), args.version or 0, 2, args.stack
        prio, entry, exit_ = 0xFF if args.prio is None else args.prio, main.value & ~1, None
    else:
        if given:
            raise fail(f"--{given[0]}: the module describes itself with KW_MODULE() or KW_APP()")
        if sec.size != INFO.size:
            raise fail("more than one KW_MODULE() or KW_APP()")
        data = elf.contents(sec)
        name, version, mtype, prio, stack = INFO.unpack(data)[:5]
        name, fn = name.split(b"\0")[0] if name[15] == 0 else name, {}
        for rsec, off, _, sym, addend in elf.relocations():
            if rsec.index == sec.index:
                at = off - sec.addr
                if sym.name in slot:
                    raise fail("init(), exit() and main() must be functions of the module, not imports")
                fn[at] = (struct.unpack_from("<I", data, at)[0] if addend is None else sym.value + addend) & ~1
        entry, exit_ = fn.get(28 if mtype == 1 else 36), fn.get(32) if mtype == 1 else None
        if mtype == 1 and (prio or stack):
            raise fail("a driver module has no stack and no priority")
    if not re.fullmatch(rb"[\x21-\x7e]{1,15}", name):
        raise fail("the module name needs 1 to 15 printable characters without blanks")
    if mtype not in (1, 2) or entry is None:
        raise fail("no init() or main()")
    if mtype == 2 and (stack % 16 or not 256 <= stack <= 262128):
        raise fail(f"stack size {stack}: a multiple of 16 from 256 to 262128 is needed")
    if version > 0xFFFF or prio > 0xFF:
        raise fail("version above 65535 or priority above 255")
    for what, at in (("entry point", entry), ("exit()", exit_)):
        if at is not None and not 0 <= at < text_size:
            raise fail(f"{what} is not in the code of the module")
    return name, version, mtype, prio, stack, entry, 0xFFFF if exit_ is None else exit_ // 2


# ---- info, check, abidiff --------------------------------------------------------------------------------
class Kwm:
    def __init__(self, path):
        d = self.data = open(path, "rb").read()
        if len(d) < 44 or d[:2] != b"KW":
            raise Fail(f"{path}: not a module file")
        (_, self.abi, self.cpu, iw, tw, bw, nu, entry, exit_, sw, self.type, self.prio, self.version, self.align,
         self.flags) = HEADER.unpack_from(d)
        self.name = d[24:40].split(b"\0")[0].decode("latin-1")
        self.image, self.text, self.bss, self.stack = 4 * iw, 4 * tw, 4 * bw, 4 * sw
        self.entry, self.exit = 2 * entry, None if exit_ == 0xFFFF else 2 * exit_
        self.intact = len(d) == 44 + self.image + 2 * nu and zlib.crc32(d) == CRC_GOOD
        self.base, self.imports = [], []            # imports: [slot offset, key, [site offsets]]
        if self.intact:
            for u in struct.unpack_from(f"<{nu}H", d, 40 + self.image):
                off = 4 * (u & 0x7FFF)
                word = struct.unpack_from("<I", d, 40 + off)[0]
                if u & 0x8000:
                    self.imports.append((off, word, []))
                else:
                    (self.imports[-1][2] if self.imports else self.base).append((off, word))


def cmd_info(args):
    m = Kwm(args.kwm)
    names = {k: n for n, (k, _, _) in Keys(args.keys).names.items()} if args.keys else {}
    kind = next((k for k, v in KINDS.items() if v[0] == m.cpu), "unknown")
    print(f"{m.name}: {'driver' if m.type == 1 else 'program'}, version {m.version}, abi {m.abi}, "
          f"cpu 0x{m.cpu:02x} ({kind}), flags {m.flags}, CRC and length {'ok' if m.intact else 'BAD'}")
    print(f"  file {len(m.data)}  image {m.image} (text {m.text})  bss {m.bss}  align {1 << m.align}  stack {m.stack}"
          f"  prio {m.prio}  entry 0x{m.entry:x}  exit {'none' if m.exit is None else hex(m.exit)}")
    print(f"  {len(m.base)} internal address words: " + " ".join(f"0x{o:x}" for o, _ in m.base))
    for off, key, sites in m.imports:
        name = names.get(key | 1, "?") if key else "in no key file"
        print(f"  import 0x{key | 1:08x} {name}{'' if key & 1 else ' (weak)'}: slot 0x{off:x}"
              + (", address words " + " ".join(f"0x{o:x}+{w}" for o, w in sites) if sites else ""))


def cmd_check(args):
    m, keys, bad = Kwm(args.kwm), Keys(args.keys), []
    number = KINDS.get(keys.cpu, (None,))[0]
    if m.abi != ABI or m.cpu != number or m.flags:
        bad.append(f"abi {m.abi}, cpu 0x{m.cpu:02x}, flags {m.flags}: the firmware has abi {ABI}, cpu {keys.cpu}")
    if not m.intact:
        bad.append("damaged or truncated")
    known = {k for k, _, _ in keys.names.values()}
    bad += [f"import 0x{key:08x} is not exported" for _, key, _ in m.imports if key & 1 and key not in known]
    for text in bad:
        print(f"kwmod: {args.kwm}: {text}", file=sys.stderr)
    if bad:
        raise Fail(f"{args.kwm}: would not load")
    print(f"{args.kwm}: ok")


def cmd_abidiff(args):
    problems = compare_keys(Keys(args.old), Keys(args.new))
    for what, name in problems:
        print(f"{what}: {name}")
    if problems:
        raise Fail(f"{args.new}: {len(problems)} exports break modules built against {args.old}")


# ---- command line ----------------------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(prog="kwmod.py", description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    cpu = dict(required=True, choices=list(KINDS), metavar="KIND")
    p = sub.add_parser("exports")
    p.add_argument("--cpu", **cpu)
    p.add_argument("-o", dest="output", required=True, metavar="TABLE.c")
    p.add_argument("--keys", required=True)
    p.add_argument("--abi-text")
    p.add_argument("--depfile")
    p.add_argument("--cc")
    p.add_argument("--cflags-file")
    p.add_argument("--no-digest", action="store_true")
    p.add_argument("--libgcc")
    p.add_argument("--sdk-include")
    p.add_argument("--sdk-skip", action="append")
    p.add_argument("--baseline")
    p.add_argument("--strict", action="store_true")
    p.add_argument("manifest", nargs="*")
    p = sub.add_parser("stubs")
    p.add_argument("--cpu", **cpu)
    p.add_argument("--keys", required=True)
    p.add_argument("--libgcc")
    p.add_argument("-o", dest="output", required=True, metavar="STUBS.S")
    p.add_argument("object", nargs="+")
    p = sub.add_parser("pack")
    p.add_argument("--cpu", **cpu)
    p.add_argument("-o", dest="output", required=True, metavar="OUT.kwm")
    p.add_argument("--type", choices=["app"])
    p.add_argument("--name")
    for o in ("--stack", "--prio", "--version"):
        p.add_argument(o, type=int)
    p.add_argument("elf")
    p = sub.add_parser("info")
    p.add_argument("--keys")
    p.add_argument("kwm")
    p = sub.add_parser("check")
    p.add_argument("--keys", required=True)
    p.add_argument("kwm")
    p = sub.add_parser("abidiff")
    p.add_argument("old")
    p.add_argument("new")
    args = ap.parse_args()
    if args.cmd == "exports" and args.no_digest == bool(args.cc):
        ap.error("exports needs either --cc with --cflags-file, or --no-digest")
    if args.cmd == "exports" and args.sdk_include and not (args.cc and args.depfile):
        ap.error("--sdk-include needs --cc and --depfile")
    try:
        {"exports": cmd_exports, "stubs": cmd_stubs, "pack": cmd_pack, "info": cmd_info, "check": cmd_check,
         "abidiff": cmd_abidiff}[args.cmd](args)
    except (Fail, ElfError, OSError) as x:
        print(f"kwmod: {x}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
```


### 4.4 Loader and registry

**File `subsys/module/kw_module.c`**

```c
/* kw-rtos loadable modules: streaming loader, fix-up units, registry (insmod / rmmod / lsmod) and
 * program threads. See kw/kw_module.h. */
#include <string.h>
#include "kw/kw_module.h"
#include "kw/kw_export.h"
#include "kw/kw_arch.h"             /* kw_arch_code_sync() */
#include "kw/crc.h"
#if KW_CFG_SHELL
#include "kw/kw_shell.h"            /* kw_shell_purge() */
#endif
#if KW_CFG_WORKQ
#include "kw/kw_work.h"             /* kw_work_purge_range() */
#endif
#if KW_CFG_DRIVER_MODEL
#include "kw/device.h"              /* kw_driver_unregister_range(), kw_dev_cb_purge(), kw_dev_purge() (thin-layers) */
#endif
#if KW_CFG_FS
#include "kw/kw_fs.h"               /* kw_fs_purge() (thin-layers) */
#endif
#if KW_CFG_SUPERVISE                /* the blocks of these two options (default 0) come into kw_config.h with this file at the latest (OP-08) */
#include "kw/supervise.h"           /* kw_sup_purge_range() */
#endif
#if KW_CFG_LOG_LEVEL > 0
#include "kw/log.h"                 /* kw_log_purge_range() */
#endif
#if KW_CFG_POSIX
#include "kw/posix_proc.h"          /* kw_posix_purge(); kw_px_procs[] for kw_mod_thread_base() (IP-3) */
#endif

#define MAGIC ((uint32_t)'K' | (uint32_t)'W' << 8 | (uint32_t)KW_MOD_ABI << 16 | \
               (uint32_t)KW_CPU_KIND << 24)
#define APP_PRIO   (KW_CFG_MOD_APP_PRIO == 255 ? KW_PRIO_LOWEST - 2 : KW_CFG_MOD_APP_PRIO)
#define KILL_TICKS KW_MS(KW_CFG_MOD_KILL_WAIT_MS)
#define ARGS_LEAVE 128u             /* stack bytes the arguments must leave */

_Static_assert(APP_PRIO >= 0 && APP_PRIO < KW_CFG_PRIO_LEVELS, "KW_CFG_MOD_APP_PRIO");
_Static_assert(sizeof(kw_mod_header_t) == KW_MOD_HDR_SIZE, "file header");
_Static_assert(sizeof(kw_thread_t) % 8u == 0, "the image follows the thread object");

/* With user-space isolation the imports of a program resolve to system-call gates (isolation area). */
#if KW_CFG_USERSPACE
uint32_t kw_syscall_gate_find(uint32_t key);
#define RESOLVE(ld, key) \
    ((ld)->hdr.type == KW_MOD_APP ? kw_syscall_gate_find(key) : kw_export_find(key))
#else
#define RESOLVE(ld, key) kw_export_find(key)
#endif

#if KW_CPU_KIND == KW_CPU_KIND_HOST
uintptr_t kw_mod_host_fn(uint32_t index);       /* supplied by the test: no code in the image */
#endif

/* One block of the arena per module:
 *   [struct kw_mod][kw_thread_t, programs only][padding to 1 << align][image][bss][stack] */
struct kw_mod {
    struct kw_mod *next;
    uintptr_t fn;                   /* driver: exit() or 0; program: main() */
    uint32_t size;                  /* of the whole block */
    int32_t exit_code;
    uint16_t version;
    uint16_t refs;
    uint8_t type;
    uint8_t state;                  /* ST_xxx */
    uint8_t flags;                  /* F_xxx */
    uint8_t align;
    char name[KW_MOD_NAME_LEN];
};
_Static_assert(sizeof(struct kw_mod) % 8u == 0, "the thread object follows");

/* BUSY: one thread is loading or releasing the module and owns the block. LIVE: loaded; a program
 * may have ended. STUCK: unloaded, but something of it may still run: the block is kept. */
enum {                              /* the values of kw_mod_status_t.state: kw_mod_list() copies them */
    ST_LIVE = KW_MOD_STATE_LIVE, ST_STUCK = KW_MOD_STATE_STUCK, ST_BUSY = KW_MOD_STATE_BUSY
};
#define F_DETACH 1u                 /* kw_mod_reap() releases it when its main thread has ended */
#define F_RETRY  2u                 /* STUCK: the current kw_mod_reap() has still to try it */

struct app_args {                   /* at the top of a program's stack */
    int argc;
    char *argv[];                   /* argc + 1 entries, the last one NULL */
};

static struct {
    struct kw_mod *list;            /* newest first */
    kw_spinlock_t lock;             /* list, and state, refs, flags, exit_code of its entries */
    uint32_t key;                   /* of the current holder of the lock */
    kw_heap_t heap;
} g;

#define THREAD(m)   ((kw_thread_t *)(void *)((m) + 1))
#define MEM(h)      ((4u * ((uint32_t)(h)->image_words + (h)->bss_words) + 7u) & ~7u)

static __attribute__((noinline)) void lock(void)
{
    uint32_t key = kw_spin_lock(&g.lock);
    g.key = key;
}

static __attribute__((noinline)) void unlock(void) { kw_spin_unlock(&g.lock, g.key); }

static uint32_t head_size(uint32_t type)
{
    return (uint32_t)(sizeof(struct kw_mod) + (type == KW_MOD_APP ? sizeof(kw_thread_t) : 0u));
}

static uint8_t *image(const struct kw_mod *m)
{
    uintptr_t a = (uintptr_t)1 << m->align;
    return (uint8_t *)(((uintptr_t)m + head_size(m->type) + a - 1u) & ~(a - 1u));
}

int kw_mod_init(void *mem, uint32_t size)
{
    return g.list ? KW_EBUSY : kw_heap_init(&g.heap, mem, size);
}

uint32_t kw_mod_free_bytes(void) { return g.heap.free_bytes; }

/* ---- registry ---------------------------------------------------------- */
static struct kw_mod *find(const char *name)            /* lock held */
{
    struct kw_mod *m;
    for (m = g.list; m; m = m->next)
        if (strncmp(m->name, name, KW_MOD_NAME_LEN) == 0)
            break;
    return m;
}

static int inside(const struct kw_mod *m, const void *addr)
{
    return (uintptr_t)addr - (uintptr_t)m < m->size;
}

static struct kw_mod *by_addr(const void *addr)         /* lock held */
{
    struct kw_mod *m;
    for (m = g.list; m && !inside(m, addr); m = m->next) { }
    return m;
}

static void set_state(struct kw_mod *m, uint8_t state)
{
    lock();
    m->state = state;
    unlock();
}

/* A program whose main thread is dead. It may still be on its core: release() makes sure. */
static int ended(struct kw_mod *m)
{
    return m->type == KW_MOD_APP && THREAD(m)->state == KW_THREAD_DEAD;
}

/* Remove what points into the block and end its threads. Non-zero while something of it may run. */
static uint32_t purge(uintptr_t lo, uintptr_t hi)
{
    uint32_t busy = 0;

#if KW_CFG_SUPERVISE
    (void)kw_sup_purge_range(lo, hi);   /* before the threads end: a client that is gone would be reported missing and reset the system (OP-08) */
#endif
#if KW_CFG_DRIVER_MODEL
    busy += kw_driver_unregister_range((const void *)lo, (const void *)hi) != KW_OK;
    busy += kw_dev_cb_purge(lo, hi);    /* callbacks of the classes, timer alarms; one cancelled counts as alive (thin-layers) */
#endif
#if KW_CFG_SHELL
    kw_shell_purge(lo, hi);
#endif
#if KW_CFG_POSIX
    busy += kw_posix_purge(lo, hi);
#endif
    (void)kw_timer_purge_range(lo, hi);
#if KW_CFG_WORKQ
    busy += kw_work_purge_range(lo, hi) < 0;
#endif
    return busy + kw_thread_scan_range(lo, hi, 1u);
}

/* `m` is BUSY and belongs to this thread; no lock is held. Free the block, or keep it (STUCK) if
 * something of it still runs after `ticks`. A pass that found nothing alive is followed by another
 * one: what a thread registered just before it ended must not stay behind. */
static int release(struct kw_mod *m, uint32_t ticks)
{
    uint32_t busy = 1, before;
    struct kw_mod **pp;

    do {
        before = busy;
        busy = purge((uintptr_t)m, (uintptr_t)m + m->size);
        if (busy) {
            if (!ticks--) {
                set_state(m, ST_STUCK);
                return KW_ETIMEOUT;
            }
            (void)kw_thread_sleep(1);
        }
    } while (busy | before);
    /* No thread of the block is left (thin-layers): references and open files it did not give back. */
#if KW_CFG_DRIVER_MODEL
    (void)kw_dev_purge((uintptr_t)m, (uintptr_t)m + m->size);
#endif
#if KW_CFG_FS
    (void)kw_fs_purge((uintptr_t)m, (uintptr_t)m + m->size);
#endif
#if KW_CFG_SUPERVISE                    /* what a thread registered just before it ended (OP-08) */
    (void)kw_sup_purge_range((uintptr_t)m, (uintptr_t)m + m->size);
#endif
#if KW_CFG_LOG_LEVEL > 0                /* last: nobody of the block logs any more, and on return nobody reads a string of it */
    kw_log_purge_range((uintptr_t)m, (uintptr_t)m + m->size);
#endif
    lock();
    for (pp = &g.list; *pp != m; pp = &(*pp)->next) { }
    *pp = m->next;
    unlock();
    kw_heap_free(&g.heap, m);
    return KW_OK;
}

void kw_mod_reap(void)
{
    const void *self = kw_thread_self();    /* a thread must not release the block it lives in */
    struct kw_mod *m;
    int stuck;

    lock();
    for (m = g.list; m; m = m->next)
        if (m->state == ST_STUCK)
            m->flags |= F_RETRY;
    do {                                                /* lock held */
        stuck = 0;
        for (m = g.list; m; m = m->next) {
            stuck = m->state == ST_STUCK;
            if (!inside(m, self) &&
                (stuck ? m->flags & F_RETRY
                       : m->state == ST_LIVE && (m->flags & F_DETACH) && !m->refs && ended(m)))
                break;
        }
        if (m) {
            m->flags &= (uint8_t)~F_RETRY;
            m->state = ST_BUSY;
            unlock();
            (void)release(m, stuck ? 0u : KILL_TICKS);
            lock();
        }
    } while (m);
    unlock();
}

/* ---- streaming loader -------------------------------------------------- */
void kw_mod_load_begin(kw_mod_loader_t *ld)
{
    memset(ld, 0, sizeof(*ld));
}

static int header_done(kw_mod_loader_t *ld)
{
    const kw_mod_header_t *h = &ld->hdr;
    uint32_t magic, size = 0;
    struct kw_mod *m;

    memcpy(&magic, h, 4);
    if (magic != MAGIC || h->flags)
        return (uint16_t)magic == (uint16_t)MAGIC ? KW_EVERSION : KW_ENOEXEC;
    if (h->image_words == 0 || h->image_words > KW_MOD_MAX_WORDS ||
        h->text_words > h->image_words || h->entry >= 2u * h->text_words ||
        h->align < 3u || h->align > 5u)
        return KW_ENOEXEC;
    if (h->type == KW_MOD_APP) {
        if (h->stack_words < KW_MOD_MIN_STACK / 4u || (h->stack_words & 3u))
            return KW_ENOEXEC;
        if (h->prio != KW_MOD_PRIO_DEFAULT && h->prio >= KW_CFG_PRIO_LEVELS)
            return KW_EINVAL;
        size = 4u * h->stack_words;
    } else if (h->type != KW_MOD_DRIVER ||
               (h->exit != KW_MOD_NO_EXIT && h->exit >= 2u * h->text_words)) {
        return KW_ENOEXEC;
    }
    size += head_size(h->type) + (1u << h->align) - 8u + MEM(h);
    m = (struct kw_mod *)kw_heap_alloc(&g.heap, size, KW_NO_WAIT);
    if (!m)
        return KW_ENOMEM;
    memset(m, 0, head_size(h->type));
    m->size = size;
    m->type = h->type;
    m->align = h->align;
    m->state = ST_BUSY;
    ld->mod = m;
    ld->cur = (uint32_t)(uintptr_t)image(m);
    return KW_OK;
}

/* One fix-up unit. */
static int unit(kw_mod_loader_t *ld, uint32_t u)
{
    uint32_t idx = u & 0x7FFFu, w;
    uint32_t *p;

    if (idx >= ld->hdr.image_words)
        return KW_ENOEXEC;
    p = (uint32_t *)(void *)image(ld->mod) + idx;
    w = *p;
    if (u & 0x8000u) {                  /* import: the word holds the key */
        ld->cur = RESOLVE(ld, w | 1u);
        if (!ld->cur && (w & 1u) && !ld->miss)
            ld->miss = w;               /* reported at the end, after the CRC */
        w = 0;
    }
    *p = w + ld->cur;
    return KW_OK;
}

int kw_mod_load_write(kw_mod_loader_t *ld, const void *data, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)data;

    if (ld->error)
        return ld->error;
    ld->crc = kw_crc32(ld->crc, p, len);
    while (len) {
        uint32_t pos = ld->pos, n = 1, end = KW_MOD_HDR_SIZE;
        uint8_t *dst = (uint8_t *)&ld->hdr;             /* where file byte `start` goes */
        uint32_t start = 0;

        if (pos >= end) {                               /* the name goes to the registry entry */
            start = end;
            end += KW_MOD_NAME_LEN;
            dst = (uint8_t *)ld->mod->name;
        }
        if (pos >= end) {                               /* the image to its place */
            start = end;
            end += 4u * ld->hdr.image_words;
            dst = image(ld->mod);
        }
        if (pos < end) {
            n = end - pos < len ? end - pos : len;
            memcpy(dst + (pos - start), p, n);
            if (pos + n == KW_MOD_HDR_SIZE && (ld->error = (int16_t)header_done(ld)) != KW_OK)
                break;
        } else if (pos < (end += 2u * ld->hdr.unit_count)) {
            if (!(pos & 1u))
                ld->half = *p;
            else if ((ld->error = (int16_t)unit(ld, ld->half | (uint32_t)*p << 8)) != KW_OK)
                break;
        } else if (pos >= end + 4u) {
            ld->error = KW_ENOEXEC;                     /* longer than it claims */
            break;
        }
        ld->pos = pos + n;
        p += n;
        len -= n;
    }
    return ld->error;
}

static uintptr_t fn_addr(const struct kw_mod *m, uint32_t halfwords)
{
#if KW_CPU_KIND == KW_CPU_KIND_HOST
    (void)m;
    return kw_mod_host_fn(halfwords);
#else
    return (uintptr_t)(image(m) + 2u * halfwords) + KW_CPU_KIND_IS_THUMB(KW_CPU_KIND);
#endif
}

static void app_entry(void *arg)
{
    struct app_args *a = (struct app_args *)arg;
    struct kw_mod *m = (struct kw_mod *)(void *)(a->argv[0] - offsetof(struct kw_mod, name));

    kw_mod_exit(((int (*)(int, char **))m->fn)(a->argc, a->argv));
}

/* Run the module: `m` is listed and BUSY, no lock is held. */
static int start(struct kw_mod *m, const kw_mod_header_t *h, int argc, char *const argv[])
{
    uint8_t *stack = image(m) + MEM(h), *p;
    uint32_t avail = 4u * h->stack_words, need, n;
    struct app_args *a;

    if (h->type == KW_MOD_DRIVER) {
        int r = ((int (*)(void))fn_addr(m, h->entry))();
        return r > 0 ? KW_EINVAL : r;
    }
    /* The argument vector sits at the top of the stack, the strings below it. */
    need = (uint32_t)(sizeof(*a) + ((uint32_t)argc + 2u) * sizeof(char *));
    if ((uint32_t)argc >= avail || need + 15u + ARGS_LEAVE > avail)
        return KW_EINVAL;               /* arguments do not fit */
    p = (uint8_t *)(((uintptr_t)stack + avail - need) & ~(uintptr_t)15);
    a = (struct app_args *)(void *)p;
    a->argc = argc + 1;
    a->argv[0] = m->name;
    a->argv[argc + 1] = NULL;
    for (; argc > 0; argc--) {
        n = (uint32_t)strlen(argv[argc - 1]) + 1u;
        if ((uint32_t)(p - stack) < n + ARGS_LEAVE)
            return KW_EINVAL;
        p -= n;
        a->argv[argc] = (char *)memcpy(p, argv[argc - 1], n);
    }
    n = (uint32_t)(((uintptr_t)p & ~(uintptr_t)15) - (uintptr_t)stack);
    return kw_thread_create(THREAD(m), m->name, app_entry, a, stack, n,
                            h->prio == KW_MOD_PRIO_DEFAULT ? (uint8_t)APP_PRIO : h->prio,
                            KW_AFFINITY_ANY);
}

int kw_mod_load_end(kw_mod_loader_t *ld, uint32_t flags, int argc, char *const argv[])
{
    const kw_mod_header_t *h = &ld->hdr;
    struct kw_mod *m = ld->mod;
    int r = ld->error;

    if (r == KW_OK && !(flags & KW_MOD_COMMIT))
        r = KW_EINVAL;
    if (r == KW_OK && (!m || ld->crc != KW_MOD_CRC_GOOD ||
                       ld->pos != KW_MOD_HDR_SIZE + KW_MOD_NAME_LEN + 4u * h->image_words +
                                  2u * h->unit_count + 4u ||
                       m->name[KW_MOD_NAME_LEN - 1] || !m->name[0]))
        r = KW_ENOEXEC;                 /* truncated or damaged */
    if (r == KW_OK && ld->miss)
        r = KW_ENOSYM;
    if (r == KW_OK) {
        memset(image(m) + 4u * h->image_words, 0, 4u * h->bss_words);
        m->version = h->version;
        m->exit_code = KW_MOD_KILLED;
        m->flags = flags & KW_MOD_DETACH ? F_DETACH : 0u;
        m->fn = h->type == KW_MOD_APP ? fn_addr(m, h->entry) :
                h->exit != KW_MOD_NO_EXIT ? fn_addr(m, h->exit) : 0u;
        kw_arch_code_sync(image(m), 4u * h->image_words);
        lock();                         /* m->state is ST_BUSY since the allocation */
        if (find(m->name)) {
            r = KW_EEXIST;
        } else {
            m->next = g.list;
            g.list = m;
            ld->mod = NULL;             /* owned by the registry now */
        }
        unlock();
        if (r == KW_OK) {
            r = start(m, h, argc, argv);
            if (r == KW_OK)
                set_state(m, ST_LIVE);
            else
                (void)release(m, KILL_TICKS);
        }
    }
    kw_heap_free(&g.heap, ld->mod);
    ld->mod = NULL;
    ld->error = (int16_t)(r ? r : KW_EINVAL);   /* the loader is used up */
    return r;
}

int kw_mod_load(const void *file, uint32_t size, int argc, char *const argv[])
{
    kw_mod_loader_t ld;

    kw_mod_reap();                  /* what has ended must not cause KW_ENOMEM */
    kw_mod_load_begin(&ld);
    (void)kw_mod_load_write(&ld, file, size);
    return kw_mod_load_end(&ld, KW_MOD_COMMIT, argc, argv);
}

/* ---- unload, wait, pin, list ------------------------------------------- */
/* m: what the caller has found under the lock, which it still holds; this function gives the lock back. */
static int unload(struct kw_mod *m)
{
    uint8_t was = ST_BUSY;
    int r = KW_OK;

    if (!m || inside(m, kw_thread_self())) {
        r = KW_EINVAL;
    } else if (m->refs || m->state == ST_BUSY ||
               (m->state == ST_LIVE && m->type == KW_MOD_DRIVER && !m->fn)) {
        r = KW_EBUSY;
    } else {
        was = m->state;
        m->state = ST_BUSY;             /* new pins fail from here on */
    }
    unlock();
    if (r != KW_OK)
        return r;
    if (was == ST_LIVE) {
#if KW_CFG_DRIVER_MODEL
        r = kw_driver_unregister_range(m, (const uint8_t *)m + m->size);
        if (r != KW_OK) {               /* a device is in use: nothing has changed */
            set_state(m, ST_LIVE);
            return KW_EBUSY;
        }
#endif
        if (m->type == KW_MOD_DRIVER)
            ((void (*)(void))m->fn)();
    }
    return release(m, KILL_TICKS);
}

int kw_mod_unload(const char *name)
{
    lock();
    return unload(find(name));
}

int kw_mod_unload_base(const void *base)        /* (IP-3) */
{
    struct kw_mod *m = (struct kw_mod *)(uintptr_t)base;        /* the pin of the caller keeps it */
    uint32_t ticks = KILL_TICKS;

    for (;;) {
        if (m->type == KW_MOD_APP)      /* who waits for the program pins it, too, and lets go when its main thread is dead */
            (void)kw_thread_scan_range((uintptr_t)m, (uintptr_t)m + m->size, 1u);
        lock();
        if (m->refs == 1u) {
            m->refs = 0;
            return unload(m);
        }
        if (!ticks--) {
            m->refs--;
            unlock();
            return KW_EBUSY;
        }
        unlock();
        (void)kw_thread_sleep(1);
    }
}

int kw_mod_wait(const char *name, int *code, uint32_t timeout)
{
    struct kw_mod *m;
    int r = KW_EINVAL;

    lock();
    m = find(name);
    if (m && m->type == KW_MOD_APP && m->state == ST_LIVE && !inside(m, kw_thread_self())) {
        m->refs++;
        r = KW_OK;
    }
    unlock();
    if (r != KW_OK)
        return r;
    r = kw_thread_join(THREAD(m), timeout);
    lock();
    m->refs--;
    if (r == KW_OK) {
        if (code)
            *code = m->exit_code;
        m->flags |= F_DETACH;           /* its code has been read */
    }
    unlock();
    if (r == KW_OK)
        kw_mod_reap();
    return r;
}

int kw_mod_ref(const void *addr, int delta)
{
    struct kw_mod *m;
    int r = KW_EINVAL;

    lock();
    m = by_addr(addr);
    if (m && delta > 0 && m->state != ST_LIVE) {
        r = KW_EBUSY;
    } else if (m && (delta > 0 || m->refs)) {
        m->refs = (uint16_t)(m->refs + delta);
        r = KW_OK;
    }
    unlock();
    return r;
}

/* In every context, and for an entry in every state, from before init() to the free of the block: the driver
 * core asks it whose reference kw_dev_get_from() takes and kw_dev_put_from() gives back (thin-layers; IP-1). */
const void *kw_mod_base(const void *addr)
{
    const struct kw_mod *m;

    lock();
    m = by_addr(addr);
    unlock();
    return m;
}

const void *kw_mod_thread_base(const kw_thread_t *t)            /* (IP-3) */
{
    const struct kw_mod *m;

    lock();
    m = by_addr(t);
    if (!m)
        m = by_addr(t->stack_base);
    unlock();
#if KW_CFG_POSIX
    if (!m && t->px_proc)
        return kw_px_procs[t->px_proc - 1u].base;
#endif
    return m;
}

void kw_mod_exit(int code)
{
    struct kw_mod *m;

    lock();
    m = by_addr(kw_thread_self());
    if (m)
        m->exit_code = code;
    unlock();
    kw_thread_exit();
}

uint32_t kw_mod_list(kw_mod_status_t *buf, uint32_t max)
{
    struct kw_mod *m;
    uint32_t n = 0;

    lock();
    for (m = g.list; m && n < max; m = m->next, n++) {
        memcpy(buf[n].name, m->name, KW_MOD_NAME_LEN);
        buf[n].base = image(m);
        buf[n].size = m->size;
        buf[n].exit_code = m->exit_code;
        buf[n].version = m->version;
        buf[n].refs = m->refs;
        buf[n].type = m->type;
        buf[n].state = m->state == ST_LIVE && ended(m) ? KW_MOD_STATE_EXITED : m->state;
    }
    unlock();
    return n;
}
```

**File `subsys/module/kw_export.c`**

```c
/* kw-rtos: lookup in the generated export table. See kw/kw_export.h. */
#include "kw/kw_export.h"

uint32_t kw_export_find(uint32_t key)
{
    uint32_t lo = 0, hi = kw_export_count;

    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2u;
        if (kw_export_table[mid].key < key)
            lo = mid + 1u;
        else
            hi = mid;
    }
    if (lo < kw_export_count && kw_export_table[lo].key == key)
        return (uint32_t)(uintptr_t)kw_export_table[lo].addr;
    return 0;
}
```

**File `lib/utils/kw_crc.c`**

```c
/* kw-rtos: CRC-32 (polynomial 0xEDB88320), bit by bit: small, not fast. */
#include "kw/crc.h"

uint32_t kw_crc32(uint32_t crc, const void *data, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    int k;

    crc = ~crc;
    while (len--) {
        crc ^= *p++;
        for (k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
```


### 4.5 Why it is correct

**Streaming.** `ld->pos` alone says what the next byte is: header, name, image, units, CRC, excess. Header and copy phases
take as many bytes as the chunk has; units take one byte per turn, and their start offset 40 + 4N is even, so bit 0 of `pos`
tells low from high byte whatever the chunk size.

1. **Private until complete.** From the allocation in `header_done()` to `g.list = m` only `ld->mod` reaches the block.
   Fix-ups before the CRC is known change that block only. Every way out of a load ends in `kw_heap_free(ld->mod)` or, once
   listed, in `release()`; `ld->mod` is NULL and `ld->error` non-zero afterwards. No code of the module has run unless its own
   `init()` returned the error.
2. **Order of checks.** Magic -> ABI, CPU, flags -> header fields -> memory -> unit indices -> excess bytes; at the end:
   abandoned, length, CRC, name -> imports -> duplicate name -> `init()` / thread. A missing import does not stop the stream,
   so a damaged file never reports a missing symbol.
3. **Bounds.** Every quantity of the header is 16 bit: the largest block is 200 + 24 + 393,216 + 262,128 bytes, no
   sum overflows. The copy phase writes N words that the block holds by construction; a unit index is < N; the bss lies
   inside `MEM(h)`; strings are copied only while 128 bytes of stack stay free below them.
4. **Alignment.** The heap returns 8-aligned blocks; entry and thread object are multiples of 8 (static assertions); the
   block has `(1 << align) - 8` spare bytes, so `image()` stays inside. Every patched word is an aligned `uint32_t`
   (ARMv6-M faults on others).
5. **Registry states.** One thread owns a BUSY entry; only it may change or free the block. Every retry of a STUCK block
   repeats the whole purge, `kw_driver_unregister_range()` included (**OPEN POINT 8**). A thread never releases the block
   it lives in: `kw_mod_unload()` and `kw_mod_wait()` answer `KW_EINVAL`, `kw_mod_reap()` skips such a block (before the
   review a surviving thread of an ended program that loaded a module aborted itself inside the reaper and lost the
   block [C: `CHIEF/t/t_owner.c`]).
6. **The owner of an entry dies: not repaired.** A thread that is killed or faults while it loads or unloads a module
   (inside `init()`, `exit()` or the kill wait) leaves the entry BUSY; a thread that is killed inside `kw_mod_wait()`
   leaves its pin. The name stays taken and the memory is lost until reboot. `kw_mod_list()` shows such an entry as busy,
   or as live with a reference. Rule for threads of the firmware: never kill one that loads, unloads or waits for a module; a shell thread is
   one. Threads of a module, which the scan and a fault under isolation do abort, are never there: none of these calls is exported (3.6; IP-6). Repairing it needs an owner per entry and per pin, which was not judged worth its bytes.

```
 allocated (BUSY, private) -> listed (BUSY) -> init() / thread created -> LIVE
 LIVE  --unload, reap--> BUSY --driver core refuses--> LIVE
 BUSY  --release(): two passes in a row find nothing--> unlinked, freed
       --release(): time is up--> STUCK --reap, unload--> BUSY
 pins: only LIVE entries can be pinned; an entry with pins cannot leave LIVE
```

**Races**, each covered by a row of 6.1 unless marked [A]:

1. *Two unloads, unload against reap:* the state changes under the spinlock; the loser gets `KW_EBUSY` or `KW_EINVAL`.
2. *Unload or pin while the module starts:* BUSY refuses both.
3. *Pin against unload:* `refs++` needs LIVE, LIVE -> BUSY needs `refs == 0`, both under one lock. The shell pins while it
   holds `cmd_lock` (lock order: `cmd_lock`, registry; `kw_shell_purge()` runs without the registry lock).
4. *`exit()` twice:* it is called only on the way out of LIVE; a retry from STUCK starts behind it.
5. *A thread of the module lives:* `kw_thread_scan_range()` counts, under the kernel lock, every thread whose control
   block or stack lies in the block until it is both dead and off its core, and every other thread that is inside a blocking call on an
   object in the block, from the start of its wait to the kernel's last access to the object: a waiter that was woken or timed out counts
   until then, also while it has not run yet (such a thread is counted, never aborted). The scan does not see a thread that owns a mutex or
   read-write lock of the block, that calls an object of the block without waiting on it, or that flushes a work queue of the block (it waits
   on a semaphore of its own, and its marker is cancelled with the queue): those users hold a pin, `kw_mod_ref()` (amended 2026-12-24, cross-area). Module code has no other memory for a
   thread object, so threads it created are found without an owner field.
6. *A dying thread registers something behind the purge:* a pass that found nothing alive is followed by another pass;
   the block is freed only after two clean passes in a row.
7. *A callback runs or is about to run:* `kw_timer_purge_range()` waits for it. `kw_work_purge_range()` answers -1 from
   the moment an item of the block leaves its queue until its handler has returned, and takes a work queue that lies
   in the block out of the kernel's list. Interrupt lines are off and synchronised when `kw_driver_unregister_range()`
   returns. **The kernel test versions in `EXP/tree` do not meet this** (section 8): with them a work item that had been
   handed to the waiting worker ran in freed memory after 330 of 400 unloads on one core, although `exit()` had
   cancelled it [MS-1, `ADV/t/t_dwork.c`]. The loader is correct only on kernel functions that keep the contracts.
8. *The thread holds a firmware mutex,* contended or not: the scan does not abort it; the block stays STUCK until the thread lets
   go (OPEN POINT 2).
9. *Wait against unload:* the waiter holds a pin while it sleeps, so `rmmod` answers `KW_EBUSY`; several waiters all read
   the code; the entry is marked detached only after the first of them has read it.
9a. *Uses of devices and files* (thin-layers.md 3.4): a driver of a class with a core lock is entered only under that lock; the user of a one-jump class holds a reference, noted by the module that names
    itself with `__kwm_self` (IP-1), and the unload drops what is left in step 6 (`kw_dev_purge()`). Callbacks into a module (serial receive, DMA, timer alarm, I2C target) are cancelled by range (`kw_dev_cb_purge()`): no class function pins a module.
    A `kw_file_t` or `kw_dir_t` in module memory is closed by `kw_fs_purge()` before the block is freed.
9b. *Supervision and log* (systems.md; OP-08): `kw_sup_purge_range()` is the first call of every pass, before the scan ends the threads, because an unload may last 100 ms and a STUCK block for ever; it runs once more in step 6.
    `kw_log_purge_range()` runs last in step 6: only then has the last thread of the block logged its last record, and the call returns when no output reads a string of the block.
10. *Two loads of one name:* both stream; the second finds the name when it wants to be listed: `KW_EEXIST`, none of its code
    has run.
11. *A lost abort* (a defect of today's kernel that arch-locks removes): the scan repeats the abort every tick; at worst the
    block is STUCK, never freed too early [A].

What stays the duty of the module: `exit()` stops its timers, work items and hardware, and wakes firmware threads that
wait on its objects (they are counted, and the block is STUCK while they wait); an object of the module that firmware
uses without waiting on it and without a registry (a semaphore that a firmware interrupt handler gives); memory it got
from a firmware allocator. What stays the duty of the firmware (amended 2026-12-24, cross-area): whoever owns a mutex or read-write lock of a module (every caller that comes back
from `kw_cond_wait()` with such a mutex included), calls an object of the module without waiting, or flushes its work queue keeps the module pinned meanwhile.

### 4.6 Extension paths (nothing of it is built)

- *Text and data in different RAMs* (Arm): allocate `[0, text_words)` from a second heap and add the text base or the
  data base to each internal address word. The loader cannot tell from the value of a word which base it needs: a
  pointer one past the last constant has the value of the first data address, and `array - 1` of the first data
  object lies in the text part (OPEN POINT 6). The packer can: it has the symbol of each relocation record. A split
  therefore needs a format step: the packer writes the units of the two bases as two groups and sets a `flags` bit;
  firmware that splits accepts only such files, and older files are packed again from their ELF. Impossible with
  RISC-V `medany`, where code reaches data PC-relatively.
- *Detector for chip facts in module sources* (OPEN POINT 14) [A]: GCC's `-E -dU` prints every macro that a translation
  unit really uses, with the place of the use; a build step could refuse `KW_DT_*` and uncovered `KW_CFG_*` names that
  are used by the module's own files.
- *Isolation:* the block has one boundary between kernel data (entry, thread object) and the program's own regions
  [image][bss][stack]; the slots and literals are in the part that the program may only read. Region alignment is the isolation area's
  change to `image()`.
- *RISC-V fallback:* a static-PIE module with `R_RISCV_RELATIVE` records only gets `flags` bit 0 and a second reader.

### 4.7 `subsys/module/kw_module_shell.c`

**File `subsys/module/kw_module_shell.c`**

```c
/* kw-rtos modules: files (*.kwm in a file system) and shell commands. */
#include <string.h>
#include "kw/kw_module.h"
#if KW_CFG_FS
#include "kw/kw_fs.h"
#endif
#if KW_CFG_SHELL
#include "kw/kw_atomic.h"
#include "kw/kw_shell.h"
#endif

#if KW_CFG_FS
/* ---- modules stored as files ------------------------------------------- */
/* name (may be NULL) receives the module name: bytes 24..39 of the file. */
static int load_file(kw_fs_t *fs, const char *path, uint32_t flags, int argc, char *const argv[],
                     uint32_t *key, char *name)
{
    kw_file_t file;
    kw_mod_loader_t ld;
    uint8_t buf[64];
    int n, r;

    if (key)
        *key = 0;
    kw_mod_reap();          /* makes room, and closes the files of what it releases: before this file is open (IP-11) */
    r = kw_fs_open(fs, &file, path, KW_FS_O_RDONLY);
    if (r != KW_OK)
        return r;
    kw_mod_load_begin(&ld);
    while ((n = kw_fs_read(&file, buf, sizeof(buf))) > 0) {
        if (name && ld.pos == 0 && n >= (int)(KW_MOD_HDR_SIZE + KW_MOD_NAME_LEN))
            memcpy(name, buf + KW_MOD_HDR_SIZE, KW_MOD_NAME_LEN);
        (void)kw_mod_load_write(&ld, buf, (uint32_t)n);
    }
    (void)kw_fs_close(&file);
    /* A read error abandons the load; otherwise the loader decides. */
    r = kw_mod_load_end(&ld, n == 0 ? flags : 0u, argc, argv);
    if (key && r == KW_ENOSYM)
        *key = ld.miss;
    return n < 0 ? n : r;
}

int kw_fs_load_module(kw_fs_t *fs, const char *path, uint32_t flags, int argc, char *const argv[],
                      uint32_t *key)
{
    return load_file(fs, path, flags, argc, argv, key, NULL);
}

int kw_fs_load_modules(kw_fs_t *fs, const char *dir, kw_mod_report_fn report, void *ctx)
{
    kw_dir_t d;
    kw_fs_dirent_t e;
    char path[2 * LFS_NAME_MAX + 4];
    uint32_t key;
    int refused = 0, r = kw_fs_opendir(fs, &d, dir);

    if (r)
        return r;
    while (kw_fs_readdir(&d, &e) == 1) {
        size_t len = strlen(e.name), dl = strlen(dir);
        if (e.is_dir || len < 5 || strcmp(e.name + len - 4, ".kwm") != 0 ||
            dl + len + 2 > sizeof(path))
            continue;
        memcpy(path, dir, dl);
        path[dl] = '/';
        memcpy(path + dl + 1, e.name, len + 1);
        r = kw_fs_load_module(fs, path, KW_MOD_COMMIT | KW_MOD_DETACH, 0, NULL, &key);
        if (r != KW_OK) {               /* go on with the next file */
            refused++;
            if (report)
                report(ctx, path, r, key);
        }
    }
    (void)kw_fs_closedir(&d);
    return refused;
}
#endif /* KW_CFG_FS */

#if KW_CFG_SHELL
/* ---- shell commands ---------------------------------------------------- */
/* The last line of a command, in the form of the other shell commands; a missing import by its key. */
static int result(kw_shell_t *sh, int r, uint32_t key)
{
    if (r == KW_OK)
        kw_shell_puts(sh, "ok\n");
    else
        kw_shell_printf(sh, "error: %s (%d)", kw_shell_strerror(r), r);
    if (r == KW_ENOSYM)
        kw_shell_printf(sh, " import 0x%08x", key);
    if (r != KW_OK)
        kw_shell_puts(sh, "\n");
    return r;
}

static int cmd_lsmod(kw_shell_t *sh, int argc, char **argv)
{
    kw_mod_status_t st[8];
    uint32_t n = kw_mod_list(st, 8), i;

    (void)argc;
    (void)argv;
    kw_shell_puts(sh, "NAME            VER TYPE   STATE   REFS ADDRESS  SIZE\n");
    for (i = 0; i < n; i++) {
        kw_shell_printf(sh, "%-15s %3u %-6s ", st[i].name, st[i].version,
                        st[i].type == KW_MOD_APP ? "app" : "driver");
        if (st[i].state == KW_MOD_STATE_EXITED)
            kw_shell_printf(sh, "exit=%-2d", st[i].exit_code);
        else                            /* 8 bytes per name: LIVE, (EXITED), STUCK, BUSY */
            kw_shell_puts(sh, &"live   \0       \0stuck  \0busy   "[8u * (st[i].state - 1u)]);
        kw_shell_printf(sh, " %4u %p %u\n", st[i].refs, st[i].base, st[i].size);
    }
    kw_shell_printf(sh, "%u bytes free for modules\n", kw_mod_free_bytes());
    return KW_OK;
}

static int cmd_rmmod(kw_shell_t *sh, int argc, char **argv)
{
    if (argc != 2) {
        kw_shell_puts(sh, "usage: rmmod <module>\n");
        return KW_EINVAL;
    }
    return result(sh, kw_mod_unload(argv[1]), 0);
}

/* insmod: the file follows the command line as raw bytes on the same stream. One transfer at a
 * time in the whole system; `busy` is the owner's flag. The argument strings stay in the line
 * buffer of the shell, which a raw transfer does not touch. */
static struct {
    kw_atomic_t busy;
    kw_mod_loader_t ld;
    int argc;
    char *argv[KW_CFG_SHELL_ARGS];
} ins;

static int ins_write(void *ctx, const void *data, uint32_t len)
{
    (void)ctx;
    return kw_mod_load_write(&ins.ld, data, len);
}

static int ins_end(void *ctx, int complete)
{
    int r = kw_mod_load_end(&ins.ld, complete ? KW_MOD_COMMIT | KW_MOD_DETACH : 0u, ins.argc,
                            ins.argv);
    if (r == KW_ENOSYM)
        kw_shell_printf((kw_shell_t *)ctx, "unresolved import 0x%08x\n", ins.ld.miss);
    kw_atomic_set(&ins.busy, 0);
    return r;
}

static int cmd_insmod(kw_shell_t *sh, int argc, char **argv)
{
    uint32_t size = 0;
    const char *p = argc > 1 ? argv[1] : "";
    int i;

    for (; *p >= '0' && *p <= '9'; p++)
        size = size * 10u + (uint32_t)(*p - '0');
    if (*p || size < KW_MOD_HDR_SIZE + KW_MOD_NAME_LEN) {   /* not even a header and a name */
        kw_shell_puts(sh, "usage: insmod <file size in bytes> [argument]...\n");
        return KW_EINVAL;
    }
    if (!kw_atomic_cas(&ins.busy, 0, 1))
        return result(sh, KW_EBUSY, 0);
    ins.argc = argc - 2;
    for (i = 0; i < ins.argc; i++)
        ins.argv[i] = argv[i + 2];
    kw_mod_load_begin(&ins.ld);
    kw_shell_receive(sh, size, ins_write, ins_end, sh);
    return KW_OK;
}

#if KW_CFG_FS
static kw_fs_t *sh_fs;

/* load: insmod, or start a program in the background. run: start a program and wait for it. */
static int load_or_run(kw_shell_t *sh, int argc, char **argv, uint32_t flags)
{
    char name[KW_MOD_NAME_LEN];
    uint32_t key;
    int r, code = 0;

    if (argc < 2) {
        kw_shell_printf(sh, "usage: %s <file.kwm> [argument]...\n", argv[0]);
        return KW_EINVAL;
    }
    r = load_file(sh_fs, argv[1], flags, argc - 2, argv + 2, &key, name);
    if (r != KW_OK || (flags & KW_MOD_DETACH))
        return result(sh, r, key);
    if (kw_mod_wait(name, &code, KW_FOREVER) == KW_OK)      /* KW_EINVAL: a driver module */
        kw_shell_printf(sh, "%s: exit code %d\n", name, code);
    return code;
}

static int cmd_load(kw_shell_t *sh, int argc, char **argv)
{
    return load_or_run(sh, argc, argv, KW_MOD_COMMIT | KW_MOD_DETACH);
}

static int cmd_run(kw_shell_t *sh, int argc, char **argv)
{
    return load_or_run(sh, argc, argv, KW_MOD_COMMIT);
}
#endif

static kw_shell_cmd_t cmds[] = {
    { "lsmod",  "list loaded modules",                         cmd_lsmod,  NULL },
    { "insmod", "<size> [arg]...  receive and load a module",  cmd_insmod, NULL },
    { "rmmod",  "<module>  unload a module / stop a program",  cmd_rmmod,  NULL },
#if KW_CFG_FS
    { "load",   "<file.kwm> [arg]...  insmod from a file",     cmd_load,   NULL },
    { "run",    "<file.kwm> [arg]...  run a program and wait", cmd_run,    NULL },
#endif
};

int kw_mod_shell_init(struct kw_fs *fs)
{
    static uint8_t have;                /* commands that earlier calls have registered */
    uint32_t n = sizeof(cmds) / sizeof(cmds[0]);
    int r = KW_OK;

#if KW_CFG_FS
    if (fs)
        sh_fs = fs;
    else
        n -= 2u;                        /* no `load`, no `run` yet */
#else
    (void)fs;
#endif
    while (have < n && (r = kw_shell_register(&cmds[have])) == KW_OK)
        have++;
    return r;
}
#endif /* KW_CFG_SHELL */
```


`run` keeps the shell waiting and the program pinned; from another shell `kill` on its thread ends both (exit code -128),
`rmmod` answers `KW_EBUSY`. `load` starts a program in the background, detached: nobody reads its exit code. Stored modules
that a new firmware refuses do not stop the others; the application's `report` callback prints one line per file, and may
skip the whole list. The list is skipped when `(kw_boot_request_bits() & KW_BOOT_REQ_NO_MODULES) != 0 || kw_recovery_level() != KW_RECOVERY_NORMAL`
(OP-20): the bit is for an application that wants one start without modules; the level (systems.md 3.1, an empty inline 0 without
`KW_CFG_RECOVERY`) comes from the ledger of abnormal starts, also after resets of the hardware watchdog, where nobody could write a bit.

### 4.8 Known weaknesses of the old loader

| Weakness (`understand/modules.md`) | Now | Test |
|---|---|---|
| caller-allocated public structs become module ABI, sizes depend on options (footprint trap 1) | fixed: not frozen; a changed layout changes the keys of its users | 6.3, 6.4 C |
| T11 program that ends without returning from `main()` is never reaped | fixed: "ended" = main thread dead; code -128 unless `exit(n)` was called | 6.1 |
| T12 no background reaper | kept on purpose: reaped at the next `kw_mod_load()`, `kw_fs_load_module()`, `kw_mod_reap()` or prompt; no `KW_ENOMEM` because of ended programs (IP-10, IP-11) | 6.1 |
| T13 `init()` / `exit()` under the loader lock; unload joins for ever holding it | fixed: no lock held; bounded by `KW_CFG_MOD_KILL_WAIT_MS`, then STUCK | 6.1 |
| T13 nothing unregisters what a module registered | fixed for drivers, commands, descriptors, timers, work items, threads; the rest documented (4.5). Work items and work queues: only with kernel functions that keep the contracts of section 8 (MS-1) | 6.1 |
| T13 an aborted program keeps firmware mutexes | fixed: a thread that holds a mutex is not aborted (needs OPEN POINT 2) | 6.1 |
| one shell command node registered twice: endless loop with interrupts masked | fixed: `KW_EEXIST`, also for a taken or built-in name | 6.1 |
| a command runs while its module is unloaded | fixed: pinned around the call | 6.1 |
| T14 every driver pays for a thread object | fixed: 48 B instead of 256 B beyond image and bss | size check |
| T15 positive `init()` result: unloaded, but `load` prints "ok" | fixed: `KW_EINVAL` | 6.1 |
| T16 second `kw_mod_init()` forgets loaded modules | fixed: `KW_EBUSY` | 6.1 |
| T10 section alignment above 8 ignored | fixed up to 32; more is a packer error | 6.1, 6.3 |
| T9 one block, one arena | documented, path in 4.6 | - |
| T6 a missing import binds to a wrong function if hashes collide | names are resolved at build time; the residual risk is a changed firmware: N / 2^31 per missing import (bit 0 of a key is fixed) | - |
| T7 every export pins code | documented; small manifests | size report |
| T19 no signature, only a CRC | documented (section 10): the loader runs whatever passes the CRC | - |

## 5. Configuration

Options in `include/kw/kw_config.h`, banner `/* ==== modules-symbols ==== */` (amended 2026-12-24, cross-area; `shared.md` 4):

```c
/* @kwopt KW_CFG_MODULES bool
 * Loadable modules: loader, registry, export table (component module). An image that hosts modules sets it. */
#ifndef KW_CFG_MODULES
#define KW_CFG_MODULES 0
#endif

/* @kwopt KW_CFG_MOD_KILL_WAIT_MS int 1..10000
 * Longest time kw_mod_unload() waits for threads and work handlers of a module to end, milliseconds. */
#ifndef KW_CFG_MOD_KILL_WAIT_MS
#define KW_CFG_MOD_KILL_WAIT_MS 100
#endif

/* @kwopt KW_CFG_MOD_APP_PRIO int 0..255
 * Priority of a program whose file names none. 255: KW_PRIO_LOWEST - 2. */
#ifndef KW_CFG_MOD_APP_PRIO
#define KW_CFG_MOD_APP_PRIO 255
#endif
```

| Option | Default | On / effect | Off |
|---|---|---|---|
| `KW_CFG_MODULES` | 0 (IP-9; additional features are off). Images that host modules set it in their `CONFIG`: `samples/modhost`, the module tests, a board whose firmware takes modules. `KW_CFG_DRIVER_MODULES` is a second option with default 0 (dt-driver-model 5). The default changes together with those of `KW_CFG_SHELL`, `_FS` and `_FW` (OP-06), in the commit that gives the images their `CONFIG`; with both at 0 the rule "`KW_CFG_SHELL` needs `KW_CFG_MODULES`" does not stand in the way and may stay until the loader half of F6 | 2.3 KB code, 36 B bss, 8 B per export, about 0.5 KB of kernel helpers (budget 600 B), 150 B in the shell | 0 B: the component is not compiled, the kernel helpers neither |
| `KW_CFG_MOD_KILL_WAIT_MS` | 100 | bound of an unload; after it the block is STUCK | - |
| `KW_CFG_MOD_APP_PRIO` | 255 | must be below `KW_CFG_PRIO_LEVELS` (static assertion) | - |
| `KW_CFG_USERSPACE` (isolation area) | 0 | programs resolve through `kw_syscall_gate_find()`, + 8 B here | 0 B |
| read, not owned: `KW_CFG_SHELL`, `KW_CFG_FS`, `KW_CFG_WORKQ`, `KW_CFG_DRIVER_MODEL`, `KW_CFG_POSIX` | - | each adds its purge calls (all together 88 / 82 B in the loader, `kw_mod_base()` for the POSIX layer included [C]; with `kw_dev_cb_purge()`, `kw_dev_purge()`, `kw_fs_purge()` about 40 B more [E], thin-layers); shell commands need `KW_CFG_SHELL`, file loading `KW_CFG_FS` | their code is compiled out |

`KW_MODULE_BUILD` (defined as 1 by the module compile line, never an option) selects the out-of-line atomics in
`kw/kw_atomic.h`: inline atomics do not work in modules (LDREX / STREX of one chip's backend on M3, unresolved
`__atomic_*` calls on M0). CMake: arguments of `kw_add_module()`, `EXPORTS` and `EXPORTS_FOR` of `kw_add_image()` (3.5, 3.9; thin-layers); `KW_PYTHON`
(default `python3` outside the tree). Fixed constants: `KW_MOD_ABI` 2, limits of 3.4, 250 veneers per tail, 128 B of stack
that arguments must leave free.

## 6. Test plan

All host tests run through `scripts/kwtest.py` with the label `area-module` (`shared.md` 18; the area is named after `tests/subsys/module`). Status today: everything in
6.1 to 6.5 marked [M] passes in `EXP`; the runner scripts there show the exact command lines. Run again in `CHIEF` with
the files of the design review [C]: 6.1 (113 checks on 1, 2 and 4 cores), 6.2 with 20,000 cases, 6.3 (26 test functions),
the old host suites (7,057 checks on one core) and the CMake cases of 6.5 on `ref_m3` and `ref_m3_r2`: all pass. Not
run again: ASan / UBSan, the 430,000 fuzz cases, 6.4.

### 6.1 Loader, registry, shell on the simulated kernel: `test_module.c`, `module.c01`, `.c02`, `.c04`, `.c04t`

Files are built in memory; `entry` and `exit` are indices that `kw_mod_host_fn()` maps to host functions (CPU kind
`host`). Heap: 64 KB. After every case the free bytes must equal the value before it. 113 checks per run, 0 failures on 1, 2,
4 cores; clean under ASan / UBSan [M].

| Group | Cases -> expected |
|---|---|
| fix-ups | internal words, imports, weak present / absent, address words with addend; chunks of 1, 2, 3, 7, 64, all bytes -> same image |
| damaged files | every single bit flipped, every prefix, one byte more -> an error, never `KW_OK`, never `KW_ENOSYM` with a bad CRC, nothing runs |
| header | every field out of range -> code of table 3.4; align 8, 16, 32 -> address of word 0; `prio` 0xFF -> `KW_CFG_MOD_APP_PRIO` |
| order | unknown import + damage -> `KW_ENOEXEC`; unknown import alone -> `KW_ENOSYM` and the key |
| drivers | `init()` returns 0, -5, 3 -> LIVE, -5, `KW_EINVAL`; no `exit()` -> unload `KW_EBUSY`; duplicate name -> `KW_EEXIST` |
| programs | arguments, too long arguments, exit by return / `exit(n)` / `kw_thread_exit()` / abort -> code or -128; second thread of the program ends with it |
| waiting | wait, wait without time, two waiters, wait on a driver, wait from inside; detached program -> reaped, never before its end |
| reaping (IP-11) | an ended detached program that keeps the arena full: `kw_mod_load()` and `kw_fs_load_module()` succeed; `kw_mod_load_begin()` / `_write()` answer `KW_ENOMEM` and release nothing until `kw_mod_reap()` was called; at the reap inside `kw_fs_load_module()` no file of the loader is open (wrapper) |
| owner of a thread, unload by base (IP-3) | `kw_mod_thread_base()`: main thread, a thread made with `kw_thread_create()` in module memory, one of `pthread_create()` -> the block; a thread of the firmware -> NULL. `kw_mod_unload_base()` with the caller's pin: a program that somebody waits for -> `KW_OK`, the waiter gets -128; a second pin that stays -> `KW_EBUSY`, state LIVE, the caller's pin is gone; a driver whose device is in use -> `KW_EBUSY` |
| pins | pin from an interrupt handler, unpin without pin, pin during `init()` and unload; no lock during a slow `init()` (another module is pinned within 20 ticks) |
| leftovers | forgotten timer, work item (waiting and running), shell command; failed `init()` after registering; driver core refuses -> `KW_EBUSY`, module stays LIVE |
| STUCK | thread holds a mutex with a waiter; work handler that does not return; refused unregister after a failed `init()` -> kept, later released by `kw_mod_reap()` |
| shell | node twice, name twice, built-in name -> `KW_EEXIST`; unload while its command runs -> `KW_EBUSY`; `kill prio suspend resume` of a program's thread; second transfer -> "busy"; unresolved import message |
| supervision and log (OP-08) | systems.md 6.2, row LG8: a supervised module that logs in a loop is unloaded 200 times | no supervision record, no reset, no address of the freed block in the log ring |
| files | `load`, `run` (prints the exit code), `kw_fs_load_modules()`: two of four files refused -> two reports, the others loaded |
| stress | 4,000 ticks, 4 threads: load, unload, wait, pin, list, reap on five names -> 33,000 to 39,000 operations, no leak |
| **work items, to add (MS-1)** | an item that was handed to the waiting worker when the unload starts; a delayed work that re-arms itself and is cancelled by `exit()`, 400 unloads at random times; a module with a work queue of its own -> after `KW_OK` no handler of the module runs and no queue of the block is in the kernel's list (`ADV/t/t_work.c`, `t_dwork.c`, `t_wq.c`). These rows FAIL with the kernel test versions of `EXP/tree`: they are the acceptance test of `kw_work_purge_range()` |
| owners | a surviving thread of an ended program calls `kw_mod_reap()` -> it returns, another thread releases the block [C]; loader killed in `init()` -> listed as busy for ever (4.5 item 6) [C]; to add: a kept block is listed as stuck |
| shell init | `kw_mod_shell_init(NULL)`, later with a file system -> `load` and `run` exist; the same call twice -> `KW_OK`, no node twice [C] |

Rows to add with their areas: descriptors of a program (`kw_posix_purge`, POSIX), a busy core during unload and a device
referenced (`kw_dev_get()`) during unload on the real driver core (step F5), a program killed with a reference, with an open `kw_file_t` in its memory, with a receive callback and with a timer alarm set (thin-layers), an uncontended mutex held at unload (OPEN POINT 2), a timer
callback that runs on another core in a tickless build (OPEN POINT 1).

The existing suites link the component `module` as well. With the stand-ins of `tests/harness/kw_test_modstub.c` and the
two statements of `test_shell` (section 2) they pass without a changed row: 7,057 checks on one core, 0 failures [C].
With the first version of this document four rows of `test_shell` failed (MS-2); that is why `result()` prints the
shell's usual line `error: <text> (<code>)` and why `insmod` answers a size below 40 bytes with its usage.

### 6.2 Differential fuzz: `test_fuzz.py`, `fuzz_harness.c`, `kwm_model.py`, test `module.fuzz`

The harness is the unchanged loader with stand-ins (heap of exact-size blocks that alternate between 8 and 16 byte
alignment, limit 256 KiB). The model shares no code with loader or packer. Random files with a valid CRC, one broken
field, bit flips, truncation, excess, noise; chunks of 1 to 4,096 bytes. Compared: result, missing key, every byte of
image and bss, number of live blocks. 430,000 cases, 0 differences, all six results reached [M]. In CTest: 20,000 cases,
one fixed seed. The model (70 lines, `EXP/test/kwm_model.py`) is table 3.4 and the unit rules written down as one function
`load(data, exports, base) -> (result, missing key, image + bss)`, plus `build()` that makes files, valid or not.

### 6.3 Tool: `test_kwmod.py`, test `module.tool` (26 test functions, pass [M]; with the reviewed tool [C])

- Keys: vectors of 4.1.1; canonical text of a header with links, callbacks, operation tables, opaque types, cycles; every
  row of 4.1.4 as "change the header, compare the keys"; `uses=`, `const` (negative values too), `v=`, `nodecl`.
- Errors with file and line: unknown word, duplicate, undeclared, wrong kind, unknown type, partial libgcc member,
  collision (id function replaced by a constant), alias with another prototype (the generated file does not compile).
- Baseline: added export passes, removed / changed fails, changed with a higher `v=` passes; other CPU kind not comparable.
- Same input twice -> same bytes. Table: ascending keys, compiles without warning for host and target, also with 0 exports.
- **New (thin-layers).** Literals: one; two in two functions; veneer and literal for one name; an import with only words that carry an addend; an absolute symbol without a key (refused); an import named through
  `__kwi_NAME`; a file packed the old way still loads. Scan: a line whose option is off is absent; twice exported; a line in a header and in a driver's source; an unknown group; a changed option test in a private header
  runs the step again. `table`: `ALL`, `ALL,libgcc64` (without the second word the two 64-bit helpers are in neither key file nor table; 13:25), a list with a group the image does not have (note), a word that is no group (error), `--for` with two module files. The tests on manifest text run on the internal form.
- **A module names itself (IP-1; it replaces the row of INT-05).** A module source `int f(const struct kw_device *d) { return kw_dev_get(d); }` and `void g(const struct kw_device *d) { kw_dev_put(d); }` built with the arguments of `kw_add_module()` for cortex-m0, cortex-m3 and cortex-m7:
  the object holds a word for `__kwm_self` and one for `kw_dev_get_from` / `kw_dev_put_from`; on cortex-m3 both functions end in `bx r3` (allowed); `pack` makes the first word an internal address word. Run on the simulated Cortex-M3 as soon as it exists (`shared.md` 21, 15:50).
- **Derivatives (thin-layers).** The key files of `emu_m0` (two cores) and `emu_m0_s` (one core, inline locks) are equal in every common name, and one program file built for `emu_m0` loads and runs on both; `ref_m3_s` with `EXPORTS ALL` builds
  without an edit and has no group `watchdog`, and `kwmod.py check` refuses a module that imports `kw_wdt_feed`; a serial driver module built with `KW_CFG_SERIAL_RX_RING=0` does not load into a firmware with ring 64.
- Modules for all eight Arm kinds with float code: header, veneer bytes; `pack` for another kind is refused (except the
  pairs that attributes cannot tell apart: M0 / M0+, soft M4 / M7); `softfp` is refused.
- 520 imports (three veneer tails); weak known / unknown; addends; plain `main()` and its options; M0 module with double
  and unsigned division against partly exported libgcc.
- Refused: MOVW / MOVT addresses, unaligned address word, alignment 64, import as
  `init()`, bad name, stack 100, version 70,000, constructor (link error), misspelt import (link error), data called.
- RISC-V: ELF files written by the test: every accepted class, every refused type, symbol at address 0, `REL` form, float
  ABI flag, text of the veneer. This checks the classification, not a compiler's output.
- Accepted (OPEN POINT 6): a pointer one past the last constant, whose value is the first data address [C]. To add: the
  table loop of `ADV/pk/t1.c` for Cortex-M0 with `-Os` [C: packs] and a backward loop, loaded and run in 6.4.
- To add as test functions; run by hand in `CHIEF/pk` and `CHIEF/cls` [C]: `abi-link` for a struct behind a pointer
  member, answered by `uses=` and by `nofollow`, keys unchanged by `nofollow`; the message for a declaration that GCC
  leaves out (aligned struct, typedef of a function type); a module that calls a function with a device parameter is refused after a
  change of `struct kw_device` and loads after one of `struct kw_devstate` (IP-2); an old driver module after a change of the ops table, of `struct kw_driver` and of the class part; an old client still loads after the first two; `--sdk-include` with `--sdk-skip`; firmware that exports only the
  unsigned or only the signed 64-bit division, and a module that uses both.

### 6.4 Real machine code: `tests/emu/test_modules_m0.py` on `scripts/kwemu`, test `module.emu_m0` (1,769 checks, pass [M])

Five modules are compiled **once** against the SDK of firmware X and never rebuilt: `tmod` (two files; six arguments,
64-bit results, 32- and 64-bit division, switch helper, imported and written variables, pointers with addend, weak
imports present / absent / unknown, `&fn` identity, struct copies, 32-byte aligned object), `tapp` (`KW_APP`), `tmain` (plain
`main`), `tobj` (uses a firmware structure), `tother`.

| Firmware | Differs from X by | Expected |
|---|---|---|
| A | fewer exports, `-Os` | all load and run at arena offsets 0, 8, 1000, 4112, chunks 1, 7, 64, all |
| B | `-O2`, `--gc-sections`, every address moved | the same files, the same results |
| C | one structure and one prototype changed | `tobj`, `tmod` -> `KW_ENOSYM` with the right key, nothing left; the others load |
| D | derived chip: code RAM and data RAM elsewhere, arena in code RAM, four cores, one export less | `tmod` -> `KW_ENOSYM`; the others run |

On A and B also: 18 damaged or foreign files -> code of table 3.4, no code ran, no byte lost; one call of the code-sync hook
with address and length of the image; pins, unload, exit codes, detached programs. `kwmod.py check` must agree with the
loader for every firmware. Firmware = real loader and generated table with stand-ins for the kernel; with F4 the sample
`modhost` on `emu_m0` replaces them. `tests/emu/emu_modules.py` (Cortex-M3, package `unicorn`, optional, exit status 77
without it) gets the same cases; it cannot run on this machine.

Command lines: `test_modules_m0.py` without arguments runs the cases above with its own firmware. With `--modhost ELF
--modules DIR` (the target `test-modules` passes them when the board builds `modhost`; needs the kernel on `emu_m0`, that
is step F4) it also starts the image `modhost` of the tree in the simulator, sends every `.kwm` of DIR through `insmod`
and checks what the samples report. `emu_modules.py ELF DIR` keeps today's arguments for `test-modules-unicorn`.

### 6.5 Build and cross-compilation

- `kw_module.c`, `kw_export.c`, `kw_crc.c`, `kw_module_shell.c` for the seven Arm kinds in three configurations and for the
  host with `-Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wundef -Wmissing-prototypes`: no warning [M].
- CMake [M, board `ref_m3`, build prototype of tree-build]: `modhost` and four modules; second build does nothing; touched
  header; grown `kw_mutex_t` changes exactly four keys (`kw_mutex_init / lock / unlock`, `kw_cond_wait`), the old `hello_drv`
  is refused by `check`, the old `shellcmd_drv` passes; baseline gate, `v=1`, baseline of a base board, base of another CPU
  kind; SDK copied elsewhere builds a driver and a program; five wrong calls give a one-line error.
- Derived boards [C; joined with the newer build prototype of tree-build, which has the derivation chain]: `modhost`
  and the modules build on `ref_m3_r2`, whose directory holds only a `board.cmake` (before the review: "No rule to make
  target '.../boards/ref_m3_r2/budgets.conf'", MS-3); the baseline of the base `ref_m3` gates `ref_m3_r2`; an own
  baseline for another CPU kind stops the build with "not comparable". To add: a board outside the tree.
- SDK [C]: the builds of the table in 3.9.
- Targets: `modules` in every target tree; `test-modules` in the trees of the `emu_m0` family [C: the target exists; not
  run]; `test-modules-unicorn` in the trees of Cortex-M3 boards.
- Acceptance of step F6: the four sample modules, built once, pass `kwmod.py check` against `modhost` of two different
  commits; 6.1 to 6.4 pass; every existing host test passes; the modules build on every board of the tree, derived
  ones included.

### 6.6 Not verifiable without hardware

- The ARMv7-M veneer (`F8DF F000`; since thin-layers only for branches from assembly): only its bytes are checked; no Cortex-M3 / M4 / M7 emulator is installed.
- `kw_arch_code_sync()` with real caches (Cortex-M7) and on several real cores.
- Whether unused code RAM is writable and executable while the firmware runs from it.
- Everything RISC-V: compiler output, linker script, veneer, relocation forms.
- Timing of a load (the bit-wise CRC takes about 8 loop turns per byte).

## 7. Sizes

Target code, text bytes, all hooks on, files of the design review [C]:

| | M0 | M3 | M4 / M4F | M7 / M7F | RV32 [A] |
|---|---|---|---|---|---|
| `kw_module.c` (36 B bss); of it `kw_mod_base()` 24, called by the POSIX layer and by the driver core (thin-layers); the two functions of IP-3 (`kw_mod_thread_base()` 64, `kw_mod_unload_base()` 78 on M0, compiled) are linked only with `KW_CFG_RECOVERY` | 2,140 | 2,058 | 2,060 | 2,058 | 2.2 KB |
| `kw_export.c` | 68 | 68 | 68 | 68 | 70 |
| `kw_crc.c` (used by the loader and the update writer of kw-rtos; IP-9) | 48 | 44 | 44 | 48 | 50 |
| `kw_shell_purge()` | 68 | 68 | | | |
| **module support, budget 2,368 on M0** | **2,324** | **2,238** | | | |
| `kw_module.c` without shell, files, drivers, POSIX, work queues | 2,028 | 1,952 | 1,954 | 1,952 | |
| `kw_module_shell.c` (80 data, 93 bss), only with the shell | 1,682 | 1,710 | 1,714 | 1,718 | |
| kernel helpers, test versions, which do not yet keep the contracts of section 8 (budget 600 on M0) | 428 | 408 | | | |
| old loader, for comparison | 1,576 | 1,576 | | | |

`kw_shell.c` shrinks from 5,022 to 4,713 B on M0 although it gains purge, pins and the thread check: the module commands left.
Largest functions on M0: `kw_mod_load_end` 540, `kw_mod_load_write` 488. Firmware code for modules is therefore about 2.3 KB
plus about 0.5 KB of kernel functions. The review added 68 / 52 B to `kw_module.c` (states in the list, the reaper's own
block, `kw_mod_base()`, the result of the POSIX purge) and 31 / 27 B to `kw_module_shell.c`.

Export table: 8 B per export + 4 (with `EXPORTS_FOR` only what the named modules import; thin-layers). Kernel + libc + shell + sample manifests: 55 exports, 444 B on M0 (with the ten libgcc
helpers); 45, 364 B on M3. libgcc members pulled in if nothing else uses them, M0: `_udivsi3` 276, `_divsi3` 468, five
switch helpers 104 [P]; 64-bit division on top of these: unsigned 564, signed 616 more (it brings `__gnu_ldivmod_helper` and
`__divdi3`); M3: unsigned 752, signed 160 more [C].

| Image | Cost |
|---|---|
| firmware without modules (the default; IP-9) | 0 B |
| firmware with modules | table above + export table + the exported functions nothing else uses |
| `samples/modhost` (kernel, shell, littlefs, modules; M3, one core) | load 36,476 B of 114,688; RAM 33,700 B [C] |

Per module:

| | M0 | M3 / M4 / M7 | RV32 [A] |
|---|---|---|---|
| file: header, name, CRC | 44 | 44 | 44 |
| RAM beyond image and bss, driver (entry 40, heap header 8); before: 256 | 48 | 48 | 48 |
| RAM beyond image, bss, stack, program (+ thread object 160); before: 264 | 208 | 208 | port |
| alignment 16 / 32: extra RAM | 8 / 24 | 8 / 24 | 8 / 24 |
| imported function (thin-layers) | 4 + 2 file per function that calls it | same | 16 + 2 file |
| import that is a branch target of assembly: veneer with slot; tail once per 250 | 8 + 2 file; 12 | 8 + 2 file; 0 | - |
| imported variable, address-only function | 4 + 2 file per literal (no slot of its own; thin-layers) | same | 4 + 2 file, 2 file per use |
| internal address word | 2 file | 2 file | 2 file |
| call site of `kw_dev_get()` / `kw_dev_put()`: the word `__kwm_self` (IP-1) | 4 + 2 file per function | same | - |

Samples in the form with veneers, file / image bytes [M]: `counter_app` 128 / 80 on M0, 120 / 72 on M3; `shellcmd_drv` 274 / 208, 254 / 188; `twofile`
184 / 124, 160 / 100; `hello_drv` 1,632 / 1,536, 1,330 / 1,236 with its own 64-bit division, 466 / 368, 436 / 340 when the
firmware exports it. Loader state 48 B (caller's); `lsmod` needs 288 B of stack for 8 entries. Budget lines: `module:*
file=16384 ram=16384`.

## 8. Requires from other areas

The three kernel functions are contracts, not code: their test versions in `EXP/tree` served the tests of 6.1 and do
not keep them (MS-1, OPEN POINTS 1 and 2). `decisions/shared.md` 16 has the same text.

| From | Needed | If missing |
|---|---|---|
| arch-locks, kernel | `uint32_t kw_thread_scan_range(uintptr_t lo, uintptr_t hi, uint32_t flags);` Returns the number of (a) threads whose control block or stack lies in the range and that are not yet both dead and off their core, plus (b) other threads inside a blocking call on an object in the range: from the start of their wait to the kernel's last access to the object in that call, also when they were woken or timed out and have not run yet. `flags` bit 0: abort the threads of (a) that hold no mutex. A thread of (b) is a firmware thread: counted, never aborted. "No mutex" includes uncontended ones (OPEN POINT 2): the kernel counts the mutexes a thread holds, and THIS function never aborts a thread whose count is not zero; `kw_thread_abort()` and the removal of a thread that faulted are as before. Not seen: a thread that owns a mutex or read-write lock of the range, that calls an object of the range without waiting, or that flushes a work queue of the range; such users hold a pin (amended 2026-12-24, cross-area). An uncontended mutex is taken without the kernel lock, so the test must be made where it cannot race with that, for example by the victim's own core, which drops the request while the count is not zero [A]; the loader repeats the call every tick. Thread context. Test version: `EXP/tree/kernel/kw_kernel.c`; it does (a) and (b) but tests only `t->owned`, the mutexes with waiters | programs cannot be unloaded safely |
| | `uint32_t kw_timer_purge_range(uintptr_t lo, uintptr_t hi);` On return no timer whose object or callback lies in the range is armed, and no callback of the range runs on any core (OPEN POINT 1). Returns the number of timers it stopped. Thread context; it may spin, with the kernel lock released, while such a callback runs. In a tickless build callbacks run on the core that sees the deadline first, so the single "running callback" record of the test version is not enough: one per core, or, as arch-locks 4.11 does it, a wait until no timer callback at all runs on another core (amended 2026-12-24, cross-area) | a forgotten timer crashes |
| | `int kw_work_purge_range(uintptr_t lo, uintptr_t hi);` (1) Cancels, on every work queue, the queued items whose object or handler lies in the range. (2) Takes every `kw_workq_t` that lies in the range out of the kernel's list of queues and cancels what is still queued on it; its worker thread lies in the range as well and is ended by the thread scan. (3) Returns the number of items cancelled, or -1 if an item of the range has left its queue and its handler has not returned yet. "Left its queue" includes the hand-over of `kw_queue_append()` to a worker that waits: such an item is neither queued nor running. Either the worker records the item it serves in the critical section that gives it the item, or the function answers -1 for every queue whose worker is neither waiting with empty hands nor has recorded its item [A]. Thread context, does not block. The test version (`EXP/tree/kernel/kw_work.c`) records after the hand-over and leaves queues in the list | a work item of an unloaded module runs in freed memory (MS-1) |
| | `kw_thread_list()`, `kw_core_get_info()` copy names into the result under the kernel lock: `kw_thread_info_t.name` and `kw_core_info_t.current_name` become arrays of 16 characters (15 and a NUL, the length of a module name; longer names are cut). RAM: 12 B more per entry, 288 B per shell with `KW_CFG_SHELL_THREADS` = 24. The same commit adapts `kw_shell.c`, where `t->name ? t->name : "?"` no longer compiles (`-Werror=address`). The fault record `kw_last_fault` copies the name of its thread and never follows its thread pointer afterwards: the pointer may lead into a released block (MS-17) | `ps`, `cores` and the fault report read freed memory |
| | the functions above together: at most 600 B on M0 (OPEN POINT 13; amended 2026-12-24, cross-area); 0 B without `KW_CFG_MODULES` | - |
| | unchanged: `kw_heap_*` (8-byte alignment, NULL is legal in `kw_heap_free`), `kw_spin_lock/unlock` from any context, `kw_thread_create/join/self/sleep/exit`; `sizeof(kw_thread_t)` a multiple of 8; the lost-abort fix | static assertion |
| | `void kw_arch_code_sync(const void *addr, uint32_t len);` all cores, thread context (`shared.md` 12) | stale instructions on M7 |
| | `kw_atomic_load`, `kw_atomic_rmw`, `kw_atomic_cas_val`: plain prototypes in `kw/kw_atomic.h` when `KW_MODULE_BUILD` is defined, with the prototypes of `shared.md` 12, and real functions for every backend, NATIVE included. The firmware itself may have them inline (`KW_THIN` with `KW_EXPORT_THIN` on `KW_ATOMIC_UP`), because the export step reads the declarations in the module's view (thin-layers.md 7, K2a; it replaces "extern whenever `KW_CFG_MODULES` is 1", MS-16). In a module build the public operations call these three | leave the three lines out of the group `kernel` until F4 |
| | In a module build (`KW_MODULE_BUILD`) `kw/kw_arch.h` and `kw_arch_cpu.h` include no header of a chip or board (`kw_soc.h`) and offer only what follows from the CPU kind: the types that public structures embed, `kw_arch_mb()`, the barrier. The SDK holds `arch/<arch>/include` and no chip or board header (3.9) | every module build stops with "kw_soc.h: No such file" |
| dt-driver-model | `int kw_driver_unregister_range(const void *lo, const void *hi);` all or nothing, `KW_OK` / `KW_EBUSY`; exists whenever `KW_CFG_DRIVER_MODEL` is 1 (an empty inline without `KW_CFG_DRIVER_MODULES`) | stub returning `KW_OK` until F5 |
| | `uint32_t kw_dev_cb_purge(uintptr_t lo, uintptr_t hi);` (step 4, behind the function above; other than 0 counts as alive) and `uint32_t kw_dev_purge(uintptr_t lo, uintptr_t hi);` (step 6), with `KW_CFG_MODULES`; every purge call of the loader stands inside the `#if` of its option (13:25) (its document: 3.7.2, 4.2; thin-layers) | a callback or a reference of an unloaded module stays |
| file system | `uint32_t kw_fs_purge(uintptr_t lo, uintptr_t hi);` closes every file and directory object that lies in the range, returns their number; step 6, before the block is freed (thin-layers.md 3.4 item 5, R-FS-3) | the next file call follows littlefs' list into freed memory |
| dt-driver-model | per class `kw_<class>_driver_register()` and its line with `uses=kw_driver,kw_<class>_ops,<class part>` (thin-layers); `kw/class.h`, `kw/dtcfg/*.h` under `<build>/gen/include` | a changed ops table is not noticed by driver modules |
| | no token (IP-2): `kw_dev_state()`, `_is_ready()`, `_error()` as `KW_EXPORT_THIN` functions of `kw_device.c`; `kw_dev_get_from()` / `kw_dev_put_from()` with `__kwm_self` (IP-1). `nofollow` or `uses=` for the `abi-link` notes of its headers | an isolated program that asks for the state of a device is killed; a reference is noted under nobody |
| POSIX | `uint32_t kw_posix_purge(uintptr_t lo, uintptr_t hi);` (thin-layers.md 5) counts the threads of the program (`kw_thread_scan_range(lo, hi, 0)` and its pool threads). While one lives it closes nothing and returns their number plus the busy file slots; with none left it calls `kw_fs_close()` on every slot of the process, frees slots, synchronisation objects and directories, and returns 0. Thread context; called once in every pass of an unload, so possibly many times, before the threads of the range are aborted in that pass; it may wait for the file system's mutex. A thread that is inside a file call holds that mutex, finishes the call first and is not aborted in it. Owner of a slot = the process number in `kw_thread_self()->px_proc`, given to the block whose address `kw_mod_base()` gives; `lo` of the purge is the same address (MS-13) (posix-isolation 4.2) | files stay open |
| | alias lines of the group `posix` (`KW_EXPORT_AS(posix, open, kw_posix_open)`), `exit` included (thin-layers); headers with the standard names; a program gets `main(argc, argv)`, nothing else, from the loader | - |
| systems | uses `kw_mod_thread_base()` and `kw_mod_unload_base()` (3.1, 4.4; its R-MS-1; IP-3) | - |
| isolation | `uint32_t kw_syscall_gate_find(uint32_t key);` (`key` with bit 0 set; 0 = no gate) | only with `KW_CFG_USERSPACE` |
| systems (OP-08) | with their options: `uint32_t kw_sup_purge_range(uintptr_t lo, uintptr_t hi);` first in step 4 and again in step 6, its result does not count as alive; `void kw_log_purge_range(uintptr_t lo, uintptr_t hi);` last in step 6, may sleep; `uint32_t kw_recovery_level(void);` for the start list | an ordinary unload resets the system; the log prints from a freed block |
| boot | request bit `KW_BOOT_REQ_NO_MODULES`; the component `crc` with the same `kw_crc32()` | application loads always |
| tree-build | `kw_add_image(... EXPORTS ALL \| <group>... [EXPORTS_FOR <module>...])` compiles `lib/libgcc/kw_libgcc64.c` / `kw_libgcc64s.c` into the set when `EXPORTS` names the group (13:25), and calls `kw_image_exports(<name> <dir> "<groups>" "<modules>" <objects-var>)` after writing `cflags.txt` and `sources.txt` (the C sources of the set; thin-layers); properties `KW_SET_<set>_{DIR,FLAGS,INCLUDES,SOURCES}`; the executable target `<image>.elf`; `KW_CPU` (kind name), `KW_CPU_ISA`, `KW_ARCH`, `KW_PYTHON`, `KW_ROOT`, `KW_ROOTS`, `KW_BOARD`, `KW_BOARD_SKIP_IMAGES`; the chain: `KW_BOARD_DIRS`, `KW_SOC_DIRS`, `KW_SOC_CHAIN`, `KW_BUDGETS` (OPEN POINT 12); `KW_PINS_ONE_CORE` and the components `arch_kernel`, `arch_common` for `modhost` (3.9); component `crc` (OPEN POINT 11), also in `KW_TEST_COMPONENTS`, and the weak stand-ins of section 2 in the test harness; the test area `module` with the variants `c01 c02 c04 c04t`; linker symbols `__kw_code_free_start/_end`; `KW_CPU_KIND` in `kw_autoconf.h`; `scripts/kwelf.py` additions (3.10); `kwlint.py FILE.elf --isa I --cpu K -o F`, `kwsize.py module FILE.kwm --name N --board B --budgets F... -o J` | gates are skipped when the scripts are absent |
| simulator | `Machine`, `map_ram`, `load_elf`, `read_bytes`, `write_bytes`, `write32`, `cores[0].call(addr, *args, sp=)`, `Elf.symbol()` as today | - |

## 9. Work packages

Step F6 of `shared.md` 19. The fixed format (3.4), the test vectors (4.1.1) and the example file join packages 1 and 2.

| WP | Files (only these) | Needs | Done when |
|---|---|---|---|
| 1 Tool (thin-layers: TL3a = scan, `exports`, `table`, the groups of `kw_export.h`, `module.cmake`, the existing `*.exp` turned into lines, the key test of 6.3; TL3b = `-mlong-calls`, `stubs`, `pack`; both now: 13:25) | `scripts/kwmod.py`, `kwmod.ld`, `kwid.py`, `tests/subsys/module/test_kwmod.py` | `kwelf.py` with the additions; starts after F2, beside F3 and F4 | 6.3 |
| 2 Loader + shell | own: `include/kw/kw_module.h`, `kw_export.h`, `crc.h`, `lib/utils/kw_crc.c`, `subsys/module/*`, `tests/subsys/module/` `test_module.c`, `fuzz_harness.c`, `test_fuzz.py`, `kwm_model.py`, `tests/harness/kw_test_modstub.c`. With the integrator, because package F of dt-driver-model edits them in F3: `include/kw/kw_shell.h`, `subsys/shell/kw_shell.c`, `include/kw/kw_fs.h`, `subsys/fs/kw_fs_shell.c`, `tests/subsys/shell/test_shell.c`, `cmake/kw_test.cmake` | F3 (package F of dt-driver-model: `kw/kw_err.h` with `KW_ENOSYM`, `kw/device.h`, its edits of `kw_fs.h` and `kw_shell.c`) and F4 (the kernel functions of section 8 with their contracts in `kernel/kw_kernel.c`, `kw_work.c`, `kw/kw.h`, `kw/kw_work.h`; `kw_arch_code_sync()`; the name arrays). No temporary kernel functions enter the tree. 6.2 alone needs only F3: the fuzz harness has its own stand-ins | 6.1 with the rows "work items", 6.2; every existing host test passes (49 today); sizes within 5 % of 7 |
| 3 Build, export lines, samples | `cmake/module.cmake`, the lines of 3.6 (thin-layers), `samples/modhost/*`, `samples/modules/*`, delete `cmake/script/build_id.cmake` and `file_sizes.cmake` | 1, 2; `kw_add_image()` and the derivation chain of F2 | 6.5 |
| 4 Emulator tests | `tests/emu/test_modules_m0.py`, `tests/emu/modules/*`, `emu_modules.py` | 1 for the cases with its own firmware (calls compiler and tool itself, not CMake); 2, 3 and F4 for `--modhost` | 6.4 |
| 5 Join | text in `doc/DESIGN.md`, `README.md`; registration keys with the class areas (thin-layers); product baseline when a board is released | 3, 4, F5 | acceptance of 6.5; rows to add of 6.1 |

Order: F2 -> package 1 beside F3 and F4 -> package 2 -> packages 3 and 4 -> package 5. Only the tool runs beside F3 and
F4 (`shared.md` 19: "the tool half of F6"); the first version of this document let package 2 start with "nothing", which
could not work (MS-10). Loader and shell merge together: the old shell does not compile with the new header. One
integrator merges the shared files: top-level `CMakeLists.txt`, `cmake/kw_image.cmake` (call of `kw_image_exports()`),
`cmake/kw_test.cmake`, `include/kw/kw_config.h`, `include/kw/kw.h` and `kw/kw_work.h` (declarations of section 8, by the
kernel package), `include/kw/kw_fs.h`, `include/kw/kw_shell.h`, `subsys/shell/kw_shell.c`, `scripts/kwelf.py`,
`lib/CMakeLists.txt`, `tests/CMakeLists.txt`, `tests/check-inventory.*`, `boards/*/budgets.conf`.

## 10. Needs confirmation (hardware owner; default in brackets)

1. Is "exact CPU kind" the wanted rule for module files, also where two kinds could share code? [yes]
2. May a module be refused because an exported type changed although the module does not read the changed member? [yes,
   the safe side: the tag covers whole types]
3. Is the ABI key file per product board acceptable as a mandatory build gate? [yes, once a board carries
   `abi/<image>.keys`]
4. Stuck modules (a thread or work handler that does not end): keep their memory until reboot? [yes]
5. After a firmware update that refuses stored modules: go on without them and report? [yes; a boot request bit starts
   without any]
6. Who reads exit codes of background programs? [nobody: they are reaped]
7. Signature of module files (only a CRC-32 today, so anybody who can write a file can run code)? [none; same hook question
   as for boot images]
8. Module arena in code RAM or data RAM? [the unused code RAM behind the firmware; needs code RAM that is writable and
   executable at run time]
9. One module file for several derived chips or boards of the same CPU kind? [yes; checked with `kwmod.py check` against the
   key file of each]
10. May firmware with another number of priority levels (`KW_CFG_PRIO_LEVELS`) or another tick rate refuse every module
    that imports a kernel function? [yes: both numbers are compiled into modules; OPEN POINT 9]
11. Is a build step wanted that refuses chip facts and uncovered option values in the sources of a module that is meant
    for several derivatives? [no: a documented rule, and the SDK holds no chip or board header; OPEN POINT 14]
12. Is the rule acceptable that a thread which is loading, unloading or waiting for a module must not be killed (the
    entry is lost until reboot)? [yes; 4.5 item 6]

## 11. Design review: what changed, and what was run

Findings MS-1 to MS-19 of the check, and the open points. "[C]" = run in `CHIEF`. Records changed: `decisions/shared.md`
12, 15, 16, 19; `decisions/modules-symbols.md` M4, M6, M8, M9, M10, M12, M16, M17, M18, M20, M22.

| Finding | Decision | Where | Evidence |
|---|---|---|---|
| MS-1 work item runs in freed memory | accepted: contract of `kw_work_purge_range()` rewritten (hand-over, queues of the block); the EXP test versions are named as insufficient | 8, 4.5, 4.8, 6.1 | by reading `EXP/tree/kernel/kw_work.c`; the three programs of the check are rows of 6.1 |
| MS-2 existing host suites break | accepted: harness stand-ins, `crc` in the test components, two statements of `test_shell`; `result()` and `insmod` changed so that no row changes | 2, 4.7, 6.1, 9 | old suites 7,057 checks, 0 failures [C] |
| MS-3 no module on a derived board | accepted: `KW_BUDGETS` | 3.9 | `ref_m3_r2` builds [C] |
| MS-4 SDK not self-contained | accepted: architecture directory, `--sdk-include` from the dependency list, no chip or board header | 3.7, 3.9, 4.3, 8 | the three failing builds pass [C] |
| MS-5 packer refuses legal C | accepted, further than suggested: no refusal and no pad word; the split needs a format step | D19, 1.2 point 6, 3.7, 4.3, 4.6 | `ADV/pk/t1.c` packs; tool tests 26 of 26 [C] |
| MS-6 class clients unprotected | accepted: class token and `KW_MODULE_NEEDS()`; since thin-layers a client compiles no table, so the class tokens are gone, and since IP-2 `kw_dev_abi` and the macro as well | 3.1, 4.1.3, 4.1.4, 8 | old client refused after both changes [C, old form] |
| MS-7 links hide module-filled structures | accepted: note `abi-link`, directive `nofollow`, text of 4.1.4 corrected; keys unchanged | 3.5, 3.6, 4.1.3, 4.1.4, 4.3 | [C] on all seven public headers |
| MS-8 which threads are aborted | accepted: text follows the tested code | 4.5, 8 | - |
| MS-9 modhost with one pin | accepted: the file is printed in full, with tree-build's `KW_PINS_ONE_CORE` and `arch_kernel` | 3.9 | builds with both pins written out [C] |
| MS-10 package 2 cannot start | accepted: needs F3 and F4, no temporary kernel functions, integrator files named | 9 | - |
| MS-11 `test-modules` gone | accepted: both targets, `file_sizes.cmake` deleted | 2, 3.9, 6.4, 6.5 | target exists in the `emu_m0` tree [C] |
| MS-12 entry lost with its owner | accepted in part: the reaper skips its own block [C], the list shows busy and stuck; the two other cases are documented, not repaired | 3.1, 4.4, 4.5 | `CHIEF/t/t_owner.c` |
| MS-13 `kw_posix_purge()` too thin | accepted: contract, result value, `kw_mod_base()` as owner identity | 3.1, 4.4, 8 | compiles, suites pass [C] |
| MS-14 three numbers | accepted: 564 + 616 B and two manifest files; 428 B; 2^31 | D23, 3.6, 4.8, 7 | [C] |
| MS-15 two kinds of declarations | accepted: message and rule for headers | 3.5, 4.1.4, 4.3 | [C] |
| MS-16 atomics on NATIVE | accepted: requirement text | 8 | - |
| MS-17 fault record, name arrays | accepted: requirement and RAM cost | 8 | - |
| MS-18 second `kw_mod_shell_init()` | accepted: remembers what is registered | 3.1, 4.7 | `CHIEF/t/t_shinit.c` [C] |
| MS-19 small mismatches | accepted: component `crc`; "on any core"; Arm-only helper manifests; `.option norvc` | 1.2, 3.6, 3.8, 4.3, 8 | (d) not assembled: no RISC-V tools |

Not repeated after the review: ASan / UBSan runs, the 430,000-case fuzz, the emulator tests of 6.4, the builds for
`emu_m0` (its board skips `modhost` until F4). Open with other areas: the class tokens are gone again (thin-layers);
arch-locks must keep the contracts of section 8 and the 600 B line; tree-build must provide the harness stand-ins, the
component `crc` and the target `<image>.elf`.
