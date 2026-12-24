# Decision record `modules-symbols`: loadable modules, load-time linking, export table, packer, SDK

Read `shared.md` first (sections 6, 7, 8, 12, 15, 16 bind this area). S, F, R =
`proposals/modules-symbols-{small,faithful,robust}.md`; "cmp" =
`briefs/compare-modules-symbols.md`; M1..M23 = its matrix. **Base: S** (1.7 KB of firmware code
against 3.0-3.4 KB, 44 B of loader state, smallest files, complete loader text, 400,000 fuzz cases
clean) **with the judge's life-cycle hybrid**: `design/tmp-judge-modules-symbols/hyb/kw_module.c`
(615 lines) and `hyb/kw/kw_module.h`, compiled with ALL of `H_STATES H_SPIN H_SCAN H_WAIT H_DEFER
H_FLAGS` (remove the `#ifdef`s, keep the enabled branches). That file is S's loader (S:1464-1915)
plus the fixes of M5, M12, M13; it was run with 23 checks and about 30,000 random operations from
4 threads on 1, 2 and 4 cores, ASan / UBSan clean. Measured total: 1,988 / 1,936 B (M0 / M3) +
kernel thread scan 140 / 128 B.

## 1. Decisions, in the order of the comparison matrix

### M1 ARMv6-M veneer
Choice: S: `mov ip, pc; b tail` + slot per import and one shared tail, 8n + 12 bytes, up to 250
veneers per tail (S:1025-1160, executed in the simulator). ARMv7-M: `ldr.w pc, [pc]` + slot, 8 B.
Reason: smallest from 4 imports on (19 imports: 164 against 196 and 228 B); r12 is free by the
procedure call standard and by GCC's own switch-helper pattern. Price: 18 instead of 13 cycles per
call. The ARMv7-M veneer has never been executed by anybody (M-gap 7).

### M2 Import id and fix-up encoding
Choice: S: the key sits in the slot; one stream of 16-bit units, bit 15 = "this word holds a key:
look it up and make it the current addend" (S:755-817; loader engine 80 / 76 B; 2 file bytes per
imported function and per address word). Image limit 128 KiB. `kwmod.py info` prints the stream
readably. Reason: least loader code, least file size, and the FRAME form "slot holds the hash".

### M3 Header
Choice: S's 44-byte container (24 header, 16 name, 4 CRC trailer; byte table S:755-778) with:
- offset 3 `cpu`: a `KW_CPU_KIND_*` value of `shared.md` 6 (S's D10 numbers and its Thumb test
  `cpu < 0x10` are replaced by `KW_CPU_KIND_IS_THUMB()`); exact match, else `KW_EVERSION`.
- offset 19 `prio`: 0xFF = the firmware's default application priority (`KW_CFG_MOD_APP_PRIO`,
  0..255, default 255 = `KW_PRIO_LOWEST - 2` computed in C); other values must be
  `< KW_CFG_PRIO_LEVELS`, else `KW_EINVAL`.
- offset 22 `align` (1 byte, was the low byte of `flags`): log2 of the alignment of image word 0
  in memory; 3, 4 or 5 (8, 16, 32 B); other values `KW_ENOEXEC`. The packer writes the largest
  section alignment and refuses more than 32 (cache-line aligned DMA buffers of driver modules on
  Cortex-M7 need 32).
- offset 23 `flags` (1 byte): must be 0, else `KW_EVERSION` (+8 B; an old firmware must not
  accept a new-style file). Bit 0 is reserved for a future relocation table of the "static PIE,
  `R_RISCV_RELATIVE` only" kind (M-gap 8).
Not taken: header CRC (R), private heap size (F, R).

### M4 Loader structure and code budget
Choice: `subsys/module/kw_module.c` (loader and registry, the hybrid), `subsys/module/kw_export.c`
(binary search, 68 B), shared CRC-32 from `lib/utils` (44 / 40 B), `subsys/module/kw_module_shell.c`
(M20). Host fuzzing uses S's way: the whole loader on the host with stub heap, mutex and thread
functions (`design/tmp-judge-modules-symbols/fz/fz.c`), plus a Python reference loader of about 80
lines as oracle for differential fuzzing (idea of R's `model.py`, written for this format, in
`tests/subsys/module/kwm_model.py`). Size-report budget lines: module support at most 2,368 B of
code on M0 (measured 2,324 with all hooks after the design review), kernel additions at most 576 B (the test
versions take 428 B before they keep the contracts of `shared.md` 16). [Changed by the design review: were
2,304 and 384.]

### M5 Order of checks, error codes
Choice: CRC first, then imports (`H_DEFER`): a damaged file is `KW_ENOEXEC`, an intact file with
an unknown strong import is `KW_ENOSYM` (-16 from `kw/kw_err.h`; the hybrid's local `#define
KW_ENOSYM (-14)` at `hyb/kw/kw_module.h:177-179` is deleted), wrong CPU kind / ABI byte / flags is
`KW_EVERSION`. The failing key is kept in the loader state for the shell message
(`unresolved import 0x1e6cd387`; `kwmod.py info --keys` or `check` turns it into a name).

### M6 ABI tag
Choice: S's digest of the compiler's own type dump (`-fdump-go-spec`, S:1268-1378; 154 lines of
Python; zero bookkeeping; least false refusals in the mutation test). Changes:
1. Rule added at S:1350 (tested by the judge, `log/mut_plus.log`): in the case "pointer to U, not
   direct", if U is a named struct whose members are all function pointers and U is not already
   being expanded, the text is `"*" + C(U, true)`. This covers operation tables reached through
   `const struct ops *`.
2. New export attribute `uses=TYPE[,TYPE...]` (struct tag or typedef name): appends
   `";" + C(T, true)` for each T to the symbol's text. This covers tables behind `const void *`.
   Contract with the driver model: each class core exports
   `int kw_<class>_driver_register(const struct kw_driver *drv, uint32_t compat)` (a tail call to
   `kw_driver_register`, compiled when `KW_CFG_DRIVER_MODULES`), its manifest line is
   `kw_<class>_driver_register uses=kw_<class>_ops`, and a loadable driver of the class registers
   through it; so a changed I2C table refuses I2C driver modules only.
3. Enumerators and `#define`d numbers a module compiles in are named with the existing `const`
   directive (first uses: `const KW_CFG_TICK_HZ` in the kernel manifest for `KW_MS()`, the state
   and error enumerators of public headers; also `KW_CFG_PRIO_LEVELS`, which `KW_PRIO_LOWEST` compiles
   into modules, so firmware with another number of levels refuses modules that use kernel functions).
4. Unions and bit-fields stay invisible to the dump: when a type reachable from an export has
   such a member the tool prints `abi-blind: <type>` once; its exports need a manual `v=` bump when
   the type changes. Rule for public headers: no bit-fields, no unions in types modules see.
5. Alias check: for every `NAME = TARGET` line the generated `kw_exports.c` contains
   `_Static_assert(__builtin_types_compatible_p(__typeof__(NAME), __typeof__(TARGET)), "export
   NAME: prototype differs from TARGET");` with both headers included, and the hashed declaration
   is the module-facing one (NAME).
6. Functions with `va_list` and assembly routines use `nodecl`.
7. Host builds (compiler is not GCC): `--no-digest` (keys from name, kind and `v=`); host keys are
   never compared with target keys.
Not taken: F's spelling hash (ids change with the C library's header text), R's hand-written
declarations and its `abi_base` (one changed config macro refuses every module).

### M7 File-wide compatibility
Choice: S: two bytes, `abi` (`KW_MOD_ABI` = 2) and `cpu`. The packer checks the ELF's build
attributes against the kind (S:1003-1017) and refuses `softfp`. No option hash, no `vermagic`.

### M8 Manifest syntax
Choice: S's `*.exp` (S:819-842): `NAME [= TARGET] {attr}`, attributes `data`, `nodecl`, `v=N` and
the new `uses=`; directives `include`, `opaque`, `const`. One manifest per component, beside its
sources (`kernel/kernel.exp`, `lib/libc/libc.exp`, `lib/posix/posix.exp`, `drivers/core/core.exp`,
`drivers/<class>/<class>.exp`, `subsys/<x>/<x>.exp`); an image lists the files it wants in
`EXPORTS`. First contents S:844-930. The kernel has three files (`kernel.exp`: threads and synchronisation,
`ipc.exp`, `mem.exp`), so that M22 holds. Directive added by the design review: `nofollow NAME...`
(see M6, 8).

### M9 Build-time ABI gate
Choice: key file `exports.keys` (S; first line `kwkeys 1 cpu=<kind> tagalg=1`; lines `<key> func|data
<NAME> [v=N]`: the optional `v` is needed by the gate, a changed key passes only with a higher `v`) + readable
`exports.abi` (one line per export: name, key, canonical text; the form of F:926-937) +
`--baseline OLD.keys --strict`. **For a product the gate is mandatory**: when
`boards/<board>/abi/<image>.keys` exists it is the baseline and a removed or changed export fails
the build until the manifest line gets `v=N` or the baseline is replaced on purpose; the baseline
also reveals a changed tag algorithm or dump syntax (every key changes at once; M-gap 12).

### M10 Import stubs, libgcc members
Choice: S: `kwmod.py stubs` reads the module's objects and emits exactly the used imports as strong
symbols; `-lgcc` stands behind them. Repair: `kwmod.py exports --libgcc <file>` reads the archive
(`scripts/kwelf.py`) and refuses a manifest that exports one global symbol of a libgcc member but
not all of them (names at one address count as one symbol: `__divsi3` is `__aeabi_idiv`; `kwmod.py stubs`
takes `--libgcc` too and follows the members that the link will take): `kwmod: <file>:<line>: __aeabi_idiv is exported without __aeabi_idivmod (same
libgcc member _divsi3.o): export both or neither`. The stray `.global __aeabi_ldivmod` is defined
as 0 (S).

### M11 Weak imports
Choice: S: the ordinary `__attribute__((weak))` declaration; key bit 0 clear in the slot; absent =
0; `KW_IMPORTED(fn)` is the portable test (8 B of loader). The packer and `stubs` must warn when a
weak reference resolves to a symbol missing from the key file.

### M12 Registry: locking and states (the hybrid)
- Internal states `ST_BUSY`, `ST_LIVE`, `ST_STUCK`; public `KW_MOD_STATE_LIVE`, `_EXITED`.
- A spinlock protects the list and the pin counts (`H_SPIN`; bss 36 B); `init()`, `exit()`, joins
  and purges run with no lock held (`H_STATES`), so a slow `init()` no longer stalls every pin.
- `int kw_mod_ref(const void *addr, int delta)` works from any context, interrupt handlers
  included; it fails for an address outside module memory and for a module that is going. The
  shell pins a module command around its call (closes S's documented window).
- `int kw_mod_wait(const char *name, int *code, uint32_t timeout)` (`H_WAIT`, +120 / +112 B).
- Unload: `shared.md` 16. Changes to the hybrid: (1) call `kw_driver_unregister_range()` BEFORE
  `exit()` and return `KW_EBUSY` with the entry back in `ST_LIVE` when it refuses; (2)
  `purge_free()` (`hyb/kw_module.c:118-142`) calls, under `#if KW_CFG_SHELL` / `KW_CFG_POSIX` /
  `KW_CFG_WORKQ`, `kw_shell_purge`, `kw_posix_purge`, `kw_timer_purge_range`,
  `kw_work_purge_range` and no longer `kw_driver_purge`; options `KW_CFG_MOD_PURGE_SHELL` and
  `KW_CFG_MOD_PURGE_DRIVER` are removed; (3) `kw_arch_sync_code()` (line 414) becomes
  `kw_arch_code_sync()`; (4) a block stays (`ST_STUCK`) while `kw_thread_scan_range()` is non-zero
  or `kw_work_purge_range()` returns -1.
- No auto-reap. `kw_mod_load_end(ld, flags, argc, argv)`: `flags` 0 = discard, `KW_MOD_COMMIT` (1),
  `KW_MOD_COMMIT | KW_MOD_DETACH` (3). The entry and block of an ended program stay until
  `kw_mod_wait()` has returned its code, `kw_mod_unload()` is called, or, for detached programs
  and stuck blocks that became free, `kw_mod_reap()` runs (the shell calls it before each prompt).
- Not taken: R's interrupt barrier (unbounded), R's stop request and force flag, F's notifier chain.

### M13 What is cleaned up
Choice: range purges of `shared.md` 16; drivers disconnect their lines through the driver core
(unregister turns lines off and syncs), so no loader-wide interrupt barrier exists. Threads of a
program, also those it created itself, are found by `kw_thread_scan_range()` (this closes S's
"block freed while the second thread runs"). A module must stop its timers and work items in
`exit()`; the purges are the net for forgotten ones.

### M14 User executables
Choice: both source forms, one file format. (a) POSIX form [USER]: plain
`int main(int argc, char **argv)`, no kw line in the source; name, version, stack and priority
come from `kw_add_module(... KIND app STACK <bytes> [PRIO <n>] [VERSION <n>])` and are written into
the header by `kwmod.py pack --type app --name N --stack B [--prio P] [--version V]`. (b)
`KW_APP(name, version, main, stack, prio)` stays for existing sources; when its `.kwm.info` record
is present the pack options must be absent. `argv[0]` = module name, added by the loader;
arguments are copied to the top of the program's stack (S:1718-1752); limits = stack size. Exit
code of a killed or faulted program: `KW_MOD_KILLED` (-128). No cooperative stop, no loader heap (a
heap in the program's own `.bss` is the POSIX area's matter).

### M15 Driver modules
Choice: `KW_MODULE(name, version, init, exit)` stays (`exit` = 0 or NULL: permanent module, header
field 0xFFFF). `exit()` is `void`. Build flag `KW_MODULE_BUILD`. `init()` > 0 becomes `KW_EINVAL`.

### M16 CMake and SDK
Choice: export step and SDK of `shared.md` 15. `cmake/module.cmake`:
`kw_add_module(<name> FIRMWARE <image> | SDK <dir> SOURCES <file>... [KIND driver|app]
[STACK <bytes>] [PRIO <n>] [VERSION <n>])`: compiles with the SDK's `cflags.txt` plus
`-DKW_MODULE_BUILD=1`, the module flags of S:1025-1160 (`-mword-relocations`, no `-mlong-calls`),
runs `kwmod.py stubs`, links with `scripts/kwmod.ld` and `-lgcc`, runs `kwmod.py pack`,
`kwlint.py`, `kwsize.py module`; the ELF is `<name>.elf`, the file `<name>.kwm`. A module sees the
image's whole `kw_autoconf.h`. Argument files are "one argument per line, read by the tool",
never `@file`.

### M17 Tool
Choice: one script `scripts/kwmod.py` (S:947-971): `exports`, `stubs`, `pack`, `info`, `abidiff`,
plus `check FILE.kwm --keys FILE.keys` ("would this firmware load it?": header, CPU kind, CRC,
every import; idea of F:1134-1136). New options: `exports --abi-text FILE --libgcc FILE`,
`pack --type --name --stack --prio --version`. `--cpu` takes the kind names of `shared.md` 6.

### M18 Placement and later split
Choice: one arena; the application passes memory: `kw_mod_init(void *mem, uint32_t size)`; ONE
heap block per module. Block layout (changed from S for M23): `[struct kw_mod][kw_thread_t, apps
only][padding to 1 << align][image][bss][stack]`: everything the kernel owns is in front of the
image. [Changed by the design review, MS-5: the packer refuses NO address word because of its value. The
rule "refuse a word whose link value equals the end of the text part" refused ordinary C: a pointer one
past the last constant table, formed by GCC for 30 of 64 table loops on Cortex-M0 with `-Os`. A later split
into text and data needs a format step: units grouped by base, and a `flags` bit.]

### M19 Code synchronisation
`kw_arch_code_sync(addr, len)`, all cores, called once after the last patch and before the first
call (`shared.md` 12).

### M20 Shell and file-system commands
Choice: F's move: `insmod`, `rmmod`, `lsmod`, `load`, `run` live in
`subsys/module/kw_module_shell.c` and register themselves as shell commands; `kw_shell.h` no
longer includes the module header and `kw_shell_t` has no loader state. ONE static loader state
(48 B) with a busy flag taken by compare-and-swap: a second transfer at the same time gets
`KW_EBUSY`. `kw_shell_purge()` and the double-registration check (`KW_EEXIST`, also for built-in
names) are taken from R:2030-2072, with a pin (`kw_mod_ref`) instead of R's run counter.

### M21 RISC-V (written, not compiled)
Choice: S's recipe (S:990-1001: `medany`, `-mno-relax`, `-msmall-data-limit=0`, static link at 0
with `-q --no-relax`, veneer through t1) with: imported data by `KW_IMPORT_DATA(type, sym)` +
`KW_DATA(sym)` (S); taking the address of an imported function in code is refused by the packer
unless written `KW_IMPORT_ADDR(fn)`, which yields the firmware's address (R), so one function has
one address inside a module; libgcc is linked and members with absolute addressing are rejected.
Relocation table R:1551-1563.

### M22 Default export groups
Choice: S's small manifests chosen per image; 64-bit division in files of its own, not exported by
default: `lib/libgcc64.exp` (unsigned: 564 B on M0, 752 on M3 when nothing else uses it) and
`lib/libgcc64s.exp` (signed: 616 / 160 B more). [Changed by the design review, MS-14: was one file and
"480 + 72 B".]

### M23 Isolation (`KW_CFG_USERSPACE`, default off, 0 bytes when off)
Choice: the lookup is picked by module kind at ONE call site (S:1498-1506): driver modules get
function addresses, user programs get gate addresses from a second generated table. Block layout
of M18 gives one boundary between kernel data and the program's regions.

## 2. Wrong claims: what the final document must say instead

- A damaged import slot is reported as `KW_ENOEXEC` only because the CRC is checked first (M5).
- "Nothing left behind" holds for threads only through the kernel range scan (M13).
- The ABI tag does not see enumerator values, `#define`s, inline bodies, unions, bit-fields:
  `const`, `v=` and the rules of M6 are the answer; list them.
- A partly exported libgcc member is refused when the firmware is built (M10).
- Firmware code for modules is about 2.3 KB + about 0.5 KB of kernel functions, not 1.7 KB.
- Inline atomics do not work in modules: `kw_atomic.h` is out of line there (`shared.md` 12).
- F's arena macro `KW_MODULE_ARENA_DEFINE` (24,576 zero bytes in the load image) is not used; the
  arena is unused RAM that the application passes to `kw_mod_init()`.

## 3. Gaps closed

1. Threads, timers, work items, handlers at unload: `shared.md` 16, M12, M13.
2. ABI coverage of driver tables: M6 changes 1 and 2.
3. One id function: `shared.md` 8.
4. Build flag and atomics: `KW_MODULE_BUILD`; exported `kw_atomic_load`, `kw_atomic_rmw`,
   `kw_atomic_cas_val` in `kernel/kernel.exp`.
5. CPU kinds: `shared.md` 6.
6. CMake bodies: M16, `shared.md` 15; they are written in step F6 and proven by building the
   three sample modules against two different firmware images.
7. ARMv7-M veneer: stays unexecuted until a board or emulator exists; the packer test compares its
   bytes with the documented encoding.
8. RISC-V fallback: `flags` bit 0 reserved (M3).
9. Stored modules refused after a firmware update: whoever loads a stored list goes on with the
   next file, prints `<file>: <error name> [import 0x<key>]` per refusal and returns the number
   refused; a boot request bit of the boot area (`KW_BOOT_REQ_NO_MODULES`) lets the application
   skip the list ("safe mode").
10. `ps` against unload: `kw_thread_list()` copies under the kernel lock (`shared.md` 16); the
    registry frees a program block only after the scan returned 0.
11. Exit code life time: M12.
12. Tag algorithm version: M9.

## 4. Options (S:1963-1990 with these names)

`KW_CFG_MODULES` (bool), `KW_CFG_MOD_KILL_WAIT_MS` (1..10000, default 100), `KW_CFG_MOD_APP_PRIO`
(0..255, default 255), `KW_CFG_USERSPACE` (0). `KW_CFG_MODULE` is not a name.

## 5. Source map and work order

| Design section | Take from | Apply |
|---|---|---|
| Files | S:435-467 | M4, M20 |
| Header, API | `hyb/kw/kw_module.h` (S:478-640 + wait); context rules S:642-650 | M3, M5, M12, M14 |
| File format | S:755-817 | M3 |
| Export header, table | S:652-710; zero exports must give a one-entry dummy array (F:798) | - |
| Manifest, keys | S:819-945 | M6, M8, M9 |
| Tool | S:947-971 | M17 |
| Relocations | Arm S:973-988; RISC-V R:1551-1563 | M18 rule |
| Veneers, linker script | S:1025-1160 | - |
| ABI text | S:1268-1378 | M6 |
| Import discovery, packing | S:1380-1446 | attribute checks, `.kwm.info`, M10 |
| Loader, registry | `hyb/kw_module.c` | M12 changes |
| Race checklist, tests | R:1973-2004; tests R:2165-2266, streaming cases S:2003-2022; add: program with a second thread, busy core during unload, bit flips in slots, the weak idiom, partial libgcc export, two transfers at once | - |
| Sizes | S:2106-2160 and cmp M4 | section 2 |
Work packages: S:2181-2203 (loader and tool in parallel, joined by the fixed format and S's test
vectors) as step F6 of `shared.md` 19; shell and loader merge together.

## 6. Needs confirmation (default in brackets)

1. Is "exact CPU kind" the wanted rule for module files? [yes.]
2. May a module be refused because an exported type changed although the module does not read the
   changed member (the tag covers whole types)? [yes; safe side.]
3. Is the ABI baseline file per product board acceptable as a mandatory build gate? [yes, once a
   board directory carries `abi/<image>.keys`.]
4. Stuck modules (a thread or work handler that does not end): keep the memory until reboot? [yes.]
5. After a firmware update with refused stored modules: go on without them and report? [yes; "safe
   mode" through a boot request bit.]
6. Who reads exit codes of background programs? [nobody: detached programs are reaped.]
7. Signature of module files (only a CRC-32 today)? [none; same hook question as for boot images.]
8. Module arena in code RAM or data RAM? [unused code RAM behind the firmware.]

## 7. Changes by the design review (2026-12-24)

Made while the design document was reviewed against the findings MS-1 to MS-19; the document
(`design/modules-symbols.md`, sections 1.2 and 11) has the reasons and the tests. Changed in place above: M4
(budgets), M6 item 3, M8, M9, M10, M18, M22, section 2. Added:

- M6, 8: a pointer member that leads to a fully defined structure is reported as `abi-link: <type>` until an
  export covers the type with `uses=` or a manifest names it in a `nofollow` line (firmware bookkeeping that
  modules never follow). Keys do not change. A declaration that GCC leaves out of its dump (struct with an
  alignment attribute, typedef of a function type) is an error that names the cause.
- M6, 9: class clients are tied to `kw_device`, `kw_driver` and the ops table by a token per class
  (`shared.md` 15); macro `KW_MODULE_NEEDS(sym)` in `kw/kw_module.h`.
- M12: public states `KW_MOD_STATE_LIVE`, `_EXITED`, `_STUCK`, `_BUSY`; `kw_mod_reap()` skips a block that holds
  the calling thread; `const void *kw_mod_base(const void *addr)` gives other subsystems the identity of a
  module; an entry whose owning thread is killed stays lost until reboot (documented, not repaired).
- M16, M17: `kwmod.py exports --sdk-include DIR [--sdk-skip DIR]...` fills the SDK from the compiler's
  dependency list; `kw_add_module()` reads the budgets of the whole board chain (`KW_BUDGETS`) and the
  baseline along `KW_BOARD_DIRS`.
- M20: the module commands end with the shell's usual line `error: <text> (<code>)`; `insmod` answers a
  size below 40 bytes with its usage; `kw_mod_shell_init()` may be called again when a file system exists;
  `kill`, `suspend`, `resume`, `prio`, `taskset` pin the module that owns the thread and look it up again.
- Work order: only the tool starts after F2; loader and shell need F3 and F4 (`shared.md` 19).
- Component of the CRC: `crc` (`lib/utils/kw_crc.c`), not `utils`.
