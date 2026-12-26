# Recovery request of a BL1 and the firmware's bits 31:16

Design decision, 2026-12-25. Status: decided, not implemented. Nothing in the sources or in the contract was changed by this note.

## 1 The conflict

Boot contract 1.0 (`docs/boot-contract.md`) says two things that cannot both hold:

- 5.3, table: bits 31:16 of `cmd` are "owned by the firmware"; 5.3, last bullet: "Bits 31:16 pass through the loaders."
- Example R4: "valid: recovery (a BL1 that found nothing to start writes exactly this)", that is `cmd` = 0x00000010.

`kw-bl1/subsys/boot/bl1_main.c` (lines 77..81) follows R4: a BL1 without stream that started nothing in `KW_CFG_BL1_ROUNDS` rounds
writes magic, `KW_REQ_RECOVERY`, `~KW_REQ_RECOVERY`. A valid request 0x00330000 becomes 0x00000010; the firmware that comes next
(by the ROM's stream, or from storage once the ROM returns to it) has lost its upper half. The tests pin this down:
`kw-bl1/tests/harness/bus.c` `check_block()` (line 212) demands `cmd == 0x10` after every such reset, and
`kw-bl1/tests/subsys/test_return.c` (line 47) feeds 0x00330000 into exactly that check.

## 2 Decision

**The pass-through rule holds. R4 is an example of one case, not a rule.** A BL1 that asks for recovery sets bit 4 and keeps bits
31:16 of a valid request; bits 15:0 other than bit 4 are written as 0. Only when no valid request is there does the result read R4.

    new cmd = (old request valid ? old cmd & 0xFFFF0000 : 0) | 0x00000010

## 3 Reasons

1. **Ownership.** The field table gives bits 31:16 to the firmware without an exception. A loader that zeroes them writes into a
   field it does not own. The R4 remark is a parenthesis on an example; it was written with the cold-start case in mind (no request
   in RAM), where both readings give the same bytes. The earlier design notes say the same thing everywhere else: `kw-rom.md`
   ("bits 31:16 for the firmware"), `boot-firmware.md` F8 ("which the loaders pass through"), `kw-bl1.md` 5 item 7 (BL1 "clears the
   watchdog seconds ... and writes 'recovery'": nothing about the upper half). Nobody decided that the upper half should go; it
   fell out of the three-line listing.
2. **It is the case where the bits matter most.** `KW_BOOT_REQ_TRIAL_SENT` (bit 17, `boot-firmware.md` F8) is how the result of a
   trial is known after the restart without a storage write. A trial that ends with "BL1 finds no firmware it can start" is a
   failed trial; if the recovery request erases bit 17, the firmware that arrives by stream reports "no trial", and tried[0] is
   never set. `KW_BOOT_REQ_NO_MODULES` (bit 16) is a wish for a careful start; a device that just went through recovery is the
   last one that should forget it.
3. **The firmware already does it this way.** `kw_boot_request(KW_BOOT_REQ_RECOVERY, 0)` in `kw-rtos/subsys/boot/kw_boot.c` keeps
   the other bits of a valid request. The ROM tests recovery with a mask (`rom_req & KW_REQ_RECOVERY`) and its own tests keep
   bits 31:8. BL1 is the only writer that replaces the word.
4. **No harm on the other side.** The bits cannot make a loop: no loader acts on them, the firmware clears each one when it has
   done its work, and the ROM/BL1 alternation (10 rounds stream, storage, 3 rounds, recovery again) carries the same value round
   after round. A stale but valid request needs magic and check to fit, so garbage is never "kept".
5. **Why bits 15:0 are still written, not kept.** Bits 7:0 act in one start only and the seconds were taken by this BL1 at its
   start. After a ROM they are 0 anyway; without a ROM (BL1 loaded by a debugger, no valid information block) a left-over "try
   slot" must not ride along with the recovery request. So the mask is 0xFFFF0000, not "OR in bit 4".

Cost in BL1: one validity test and one AND, a handful of instructions. Rejected: keeping R4 as the rule and telling the firmware
not to rely on its bits across a recovery (makes F8 wrong in one path and every later firmware bit conditional); letting the ROM
restore the bits (it cannot know them).

Not touched by this decision: a BL1 on trial with nothing to start still leaves the request untouched (4.1 a); a BL1 with its own
stream writes no request; the ROM and the firmware need no code change.

## 4 Change to the contract

File `docs/boot-contract.md`. The copy `kw-bl1/doc/boot-contract.md` gets the same five changes (it is an older copy, the line
numbers differ by 3; search for the text). The copy in `design/boot-contract.md` is history and stays.
The contract version stays 1.0: the general rule was already there, an example is corrected.

**4a. Section 4.1, last paragraph (line 174).** Replace

    writes the request "recovery" (5.3, example R4) after

with

    writes the request "recovery" (5.3, examples R4 and R5) after

**4b. Section 5.3, bullet "Recovery" (lines 273..275).** Append to the end of the bullet, after "A ROM without stream sets flag 1
and goes on with storage.":

    A BL1 that asks for recovery (4.1) writes cmd = bit 4 alone if no valid request is there (R4); over a valid request it sets
    bit 4, keeps bits 31:16 and writes bits 15:0 otherwise as 0 (R5).

**4c. Section 5.3, bullet "Bits 31:16" (line 276).** Replace

    - **Bits 31:16** pass through the loaders. The firmware reads

with

    - **Bits 31:16** pass through the loaders: no loader changes them in a valid request, also not a BL1 that writes the
      recovery request. The firmware reads

(the rest of the bullet is unchanged).

**4d. Section 10, requests (line 464).** Replace the line

    R4  4B 52 51 31 10 00 00 00 EF FF FF FF   valid: recovery (a BL1 that found nothing to start writes exactly this)

with the two lines

    R4  4B 52 51 31 10 00 00 00 EF FF FF FF   valid: recovery (what a BL1 that found nothing to start writes when no valid request is there)
    R5  4B 52 51 31 10 00 33 00 EF FF CC FF   valid: recovery written by a BL1 over the valid request 00 00 33 00: bits 31:16 kept

**4e. Section 11, story C6 (line 482).** Replace

    BL1 writes R4 and resets after a few rounds;

with

    BL1 writes the recovery request (R4 after power-on; R5 over a firmware's bits) and resets after a few rounds;

## 5 Instructions for the implementer

All in `kw-bl1` unless said otherwise. Order: tests first (they fail), then the code.

### 5.1 Code

`kw-bl1/include/kw/boot_share.h`, beside `KW_REQ_RECOVERY`:

    #define KW_REQ_FW_BITS   0xFFFF0000u    /* owned by the firmware: no loader changes them (contract 5.3) */

`kw-bl1/subsys/boot/bl1_main.c`, the branch `else if (!KW_DT_BOOT_STREAM && !--n)` (lines 77..81). Replace the three assignments by

    uint32_t keep = s->req_magic == KW_REQ_MAGIC && s->req_check == ~s->req_cmd ? s->req_cmd & KW_REQ_FW_BITS : 0u;

    s->req_magic = KW_REQ_MAGIC;
    s->req_cmd = keep | KW_REQ_RECOVERY;    /* R4, or R5 over the firmware's bits (contract 5.3) */
    s->req_check = ~s->req_cmd;

(declare `keep` where the style of the file wants it). Nothing else in the function changes; the handling of the seconds at the
start (lines 46..51) stays. `kw-rom` and `kw-rtos`: no code change.

### 5.2 Tests in kw-bl1

1. `tests/harness/bus.c`, `check_block()`, the branch `run_.out == OUT_RESET && was[17] != 2` (line 212): the expected word is no
   longer the constant 0x10. Compute

       want = (le32(was + 36) == 0x3151524Bu && le32(was + 44) == ~cmd ? cmd & 0xFFFF0000u : 0) | 0x10;

   and check magic, `le32(is + 40) == want`, `le32(is + 44) == ~want`. Message: "the reset does not carry the request for
   recovery with the firmware's bits: %08X after %08X". Keep the condition of the branch as it is. If a reset path turns up
   that this branch judges wrongly, report it; do not loosen the check.
2. `tests/subsys/test_return.c`, `t13_return()` (line 47): keep `request(0x00330000)`, change the comment to
   "check_block(): untouched (on trial), or recovery with 0033 kept (R5)". After `expect_reset(...)` add an explicit check for
   `how != 2`: the 12 bytes at `data_ram + 36` equal R5 (`4B 52 51 31 10 00 33 00 EF FF CC FF`), so the vector of the contract is
   in the test byte for byte and not only through the harness. Add two cases behind the loop, medium 1, EMPTY, how 1:
   - `request(0xABCD0A07)` (seconds and low bits, as after no ROM): the reset carries 0xABCD0010;
   - a request with a wrong check (magic right, cmd 0x00330000, check 0): the reset carries exactly R4.
3. `tests/subsys/test_image.c`, `recovery_vector()` (line 131) and `tests/subsys/test_info.c` (line 165): these start without a
   valid request, so R4 / 0x10 stay right. Verify that `example_block()` and `rom_block()` leave the request invalid; if one of
   them writes a valid request, fix the expectation by the rule, not the rule.
4. `tests/emu/test_start.py`, `test_7_nothing_to_start`, the `else` branch (line 245, build without stream): keep the case
   without request (R4) and add `s = go('S7', wrong, how=1, request=keep)` with
   `self.assertEqual((s.result, s.request()), ('reset', (REQ_MAGIC, 0x00050010, 0xFFFAFFEF)))`.

Run every BL1 test set afterwards (host tests of all variants, the emulator tests), Cortex-M3 first.

### 5.3 Elsewhere

- `chain-test/scenarios.py` (`stream`, `no_firmware`): cold starts, no valid request, R4 stays; no change needed. Add R5 to
  `chain-test/selftest.py` beside R4 (`c.request(c.RECOVERY | 0x00330000)` against the bytes of 4d). Worth adding, not required
  for this fix: a variant of C6 in which the running firmware writes `NO_MODULES`, both firmware slots are destroyed and a warm
  reset follows; the firmware sent by stream must read bit 16 through `kw_boot_request_bits()`.
- `kw-rom/tests/harness/vectors.h`, `kw-rtos/tests/subsys/boot/vectors.h`: add R5 as a vector if the contract examples are kept
  complete there; the ROM case: R5 at reset gives stream-only rounds and leaves `00 00 33 00` (bits 7:0 cleared).
- `docs/design/kw-bl1.md` (and nothing in `.snapshots`): the listing at lines 628..630 as in 5.1; line 658 "with the request
  `10 00 00 00` (contract example R4)" becomes "with the recovery request: R4, or R5 when the firmware's bits were set"; section 5
  item 7 (line 1415) gets "and keeps bits 31:16"; T13 row (line 1515) "with the request R4" becomes "with the request R4, or R5
  over a valid request".
