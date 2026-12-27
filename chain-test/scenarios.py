"""The scenarios: section 4 of the design of this test and the stories C1 to C11 of contract section 11.

A scenario is a function with one argument, a `Test`. It builds a bench, puts images into slots, resets, and says what has to happen.
It returns a short text for the report, or raises `Failed` (something is wrong) or `NotRun` (an image file it needs was not given).

What has to happen is said twice. The scenario names the images that start, how, and the reject codes, as the design's table has them.
`Test.expect()` also computes the complete start with contract.predict() and compares every field of the information block. If the
two disagree with each other, the test itself is wrong, and says so.
"""
from dataclasses import replace

import contract as c
from bench import Bench, Run

BL1, FW = "bl1", "fw"
SCENARIOS = {}                                           # name -> (function, story, title)
                                                         # 이름별 (함수, 시나리오 설명, 제목)


class Failed(Exception):
    pass


class NotRun(Exception):
    pass


def scenario(name, story="", own_drivers=False, emmc_only=False):
    """own_drivers: the scenario needs a firmware that writes more than the stand-in does. emmc_only: SPI NOR cannot get into it."""
    def add(function):
        SCENARIOS[name] = function
        function.story, function.own_drivers, function.emmc_only = story, own_drivers, emmc_only
        return function
    return add


def names_for(chip, medium):
    """The whole list for a chip and a medium: where a stand-in may run, without the scenarios that it cannot do."""
    return [name for name, function in SCENARIOS.items()
            if not (function.own_drivers and chip.test_port or function.emmc_only and medium == c.NOR)]


class Test:
    """The images of one call of run.py, and the comparisons all scenarios need."""

    def __init__(self, chip, medium, rom, bl1=None, fw=None, bl1b=(), fw2=None, bl1_stream=None, confirm_line="update confirm",
                 trial_bits=0x2, trials=1, verbose=False, board=None, trial_line="update trial {slot} {seconds}",
                 put_line="update put {kind} {size}"):
        self.board = chip.boards[board] if board else None
        self.chip, self.medium, self.rom, self.verbose = chip, medium, rom, verbose
        self._bl1, self._fw, self._fw2, self._bl1_stream, self._bl1b = bl1, fw, fw2, bl1_stream, bl1b
        self.trial_line, self.put_line = trial_line, put_line
        self.confirm_line, self.trial_bits, self.trials, self.benches = confirm_line, trial_bits, trials, []

    # -- images
    # 이미지

    def _need(self, image, option):
        if image is None:
            raise NotRun(f"needs {option}")
        return image

    @property
    def bl1(self):
        return self._need(self._bl1, "--bl1")

    @property
    def fw(self):
        return self._need(self._fw, "--fw")

    @property
    def bl1_stream(self):
        return self._need(self._bl1_stream, "--bl1-stream, a BL1 with a stream of its own")

    @property
    def bl1_board(self):
        return self.bl1.header.ids[0][1]

    @property
    def bl1_other_board(self):
        """The --bl1b that was built for another board of the same chip."""
        for image in self._bl1b:
            if all(chip == self.chip.id and board not in (0, self.bl1_board) for chip, board in image.header.ids):
                return image
        raise NotRun("needs --bl1b, a BL1 of the same chip built for another board")

    @property
    def bl1_other_build(self):
        """The --bl1b that was built for the same board from another state of the sources, with a higher version."""
        for image in self._bl1b:
            if image.header.ids == self.bl1.header.ids and image.header.version > self.bl1.header.version:
                return image
        raise NotRun("needs --bl1b, a BL1 for the same board with a higher version")

    @property
    def fw2(self):
        image = self._need(self._fw2, "--fw2")
        if image.header.version <= self.fw.header.version:
            raise NotRun("needs an --fw2 with a higher version than --fw")
        return image

    def newer(self, image, by=1, **changes):
        """The same program as a later release: only its header is another one."""
        return c.reheader(image, version=image.header.version + by, **changes)

    # -- comparisons
    # 비교

    def bench(self, **options):
        bench = Bench(self.chip, self.rom, self.medium, self.verbose, board=self.board, **options)
        self.benches.append(bench)
        return bench

    def check(self, good, text):
        if not good:
            raise Failed(text)

    def finish(self):
        faults = [fault for bench in self.benches for fault in bench.faults]
        if faults:
            raise Failed("; ".join(dict.fromkeys(faults)))

    def expect(self, bench, starts, rejects=None, cmd=None, cold=False, end=FW, by_stream=(), settle=True) -> Run:
        """Reset and compare. starts: [(stage, slot, how), ...] over all resets of this run. rejects: the four codes at the last start
        (None = not looked at). cmd: write this request first. by_stream: images that somebody offers on the UART."""
        if bench.faults:                                 # what follows would only be a consequence
                                                         # 이후의 결과는 앞선 문제의 여파일 뿐이다.
            raise Failed("; ".join(bench.faults))
        for image in by_stream:
            bench.offer(image)
        if cmd is not None:
            bench.write_request(cmd)
        found = c.request_cmd(bench.block()[c.REQUEST_AT:c.REQUEST_AT + 12]) if not cold else None
        before = bench.block()[c.REQUEST_AT:c.REQUEST_AT + 12]
        predicted = self._predict(bench, found, list(by_stream))
        run = bench.power_cycle() if cold else bench.reset()
        got = [(e.stage, e.slot, e.how) for e in run.entries]
        self.check(got == list(starts) and run.end == end, f"expected {self._names(starts, end)}, got {run}"
                   + "".join(f"; {fault}" for fault in bench.faults))
        self.check([(s.stage, s.slot, s.how) for s in predicted] == list(starts),
                   f"THE TEST IS WRONG: contract.predict() says {[(s.stage, s.slot, s.how) for s in predicted]}, the scenario {starts}")
        for entry, start in zip(run.entries, predicted):
            self._compare(entry, start, cold)
        if rejects is not None:
            self.check(run.info.reject == tuple(rejects), "rejects " + self._codes(run.info.reject) + ", expected " + self._codes(rejects))
        if not cold and run.first_request is not None:
            self._compare_request("at the first access to a medium", run.first_request, c.request_after_rom(before))
        if run.entries and run.entries[-1].stage == FW and not run.resets and not cold:
            wanted = c.request_after_rom(before)
            if run.entries[0].stage == BL1:
                wanted = c.request_after_bl1(wanted)
            self._compare_request("at the start of the firmware", run.entries[-1].request, wanted)
        if settle and end == FW and run.entries[-1].stage == FW and not run.entries[-1].image.hangs:
            self.check(bench.settle(), "core 1 did not enter the firmware through the gate"
                       + "".join(f"; {fault}" for fault in bench.faults))
            left = c.request_cmd(bench.block()[c.REQUEST_AT:c.REQUEST_AT + 12])
            self.check(not (left or 0) & 0xFFFF, f"the firmware left bits 15:0 of the request of the last start: {left or 0:08X}")
        return run

    def _compare_request(self, when, got, wanted):
        """[5.3] Without a valid request only the magic counts: nobody may read the other two words."""
        size = 12 if c.request_cmd(wanted) is not None else 4
        self.check(got[:size] == wanted[:size], f"request {when} {got.hex(' ')}, expected {wanted[:size].hex(' ')}")

    def _predict(self, bench, cmd, stream):
        """All starts up to the end of the run, over the resets a BL1 asks for."""
        starts, board = [], self._bl1.header.ids[0][1] if self._bl1 else 0
        media, files = bench.media(), [i for i in stream if i.header.type == c.BL1 or i.header.min_bl1 == 0]
        for _ in range(6):
            found = c.predict(self.chip, media, cmd, board, self.trials)
            if found.starts and found.starts[0].stage == BL1:         # the BL1 that runs decides which board it is for
                # 실행 중인 BL1이 대상 보드를 결정한다.
                image = c.Image(bench.content(found.starts[0].slot))
                if image.hangs:
                    return starts + found.starts[:1]
                found = c.predict(self.chip, media, cmd, image.header.ids[0][1], self.trials)
            starts += found.starts
            if found.end == FW:
                break
            if found.end == "bl1-reset":
                cmd = None if starts[-1].how == c.HOW_TRIAL else c.RECOVERY
                continue
            if not files:
                break
            image, info = files.pop(0), found.info
            if image.header.type == c.FIRMWARE:
                info = replace(info, medium=c.STREAM, fw_how=c.HOW_STREAM)
                starts.append(c.Start(FW, 0, c.HOW_STREAM, image.header.version, info))
                break
            info = replace(info, medium=c.STREAM, bl1_how=c.HOW_STREAM, bl1_version=image.header.version)
            starts.append(c.Start(BL1, 0, c.HOW_STREAM, image.header.version, info))
            after = c.predict_bl1(self.chip, image, lambda slot: bench.content(slot), info, image.header.ids[0][1], self.trials)
            if after.starts:
                after.starts[0].info = replace(after.starts[0].info, medium=self.medium)
                starts += after.starts
                break
            cmd = c.RECOVERY
        return starts

    def _compare(self, entry, start, cold):
        """Every field of the information block against the prediction [5.2]."""
        got, want, wrong = entry.info, start.info, []
        names = ["rom", "medium", "cores", "flags", "bl1_slot", "bl1_how", "fw_slot", "fw_how", "bl1_version"]
        streamed = start.how == c.HOW_STREAM or want.bl1_how == c.HOW_STREAM
        if not streamed:                                 # after a stream predict() does not know which medium was opened last [5.2]
                                                         # 스트림 사용 후 predict()는 마지막에 연 매체를 알 수 없다 [5.2].
            names.append("reject")
        for name in names:
            if getattr(got, name) != getattr(want, name):
                wrong.append(f"{name} {getattr(got, name)} instead of {getattr(want, name)}")
        if got.reset not in ((0, 1) if cold else (0, 2, 3, 4)):
            wrong.append(f"reset reason {got.reset}")
        if got.clk_hz not in (0, self.chip.clock_hz):
            wrong.append(f"clk_hz {got.clk_hz} without flag 5")
        self.check(not wrong, f"information block at the start of {entry}: " + ", ".join(wrong))

    @staticmethod
    def _names(starts, end):
        return " -> ".join(["rom"] + [f"{stage} slot {slot} how {how}" for stage, slot, how in starts] + ([] if end == FW else [end]))

    @staticmethod
    def _codes(codes):
        return " ".join(f"{code:02X}" for code in codes)


# ---- which image starts --------------------------------------------------------------------------------------------------------------
# 시작할 이미지

@scenario("good")
def good(t):
    """BL1 and firmware in all four slots, confirmed: slot 1, slot 3."""
    for sector in (True, False) if t.medium != c.NOR else (True,):
        b = t.bench(sector=sector)                       # sector addressing, then a device of at most 2 GB with byte addressing
                                                         # 섹터 주소 지정 후 최대 2 GB의 바이트 주소 지정 장치
        for slot, image in ((1, t.bl1), (2, t.bl1), (3, t.fw), (4, t.fw)):
            b.place(slot, image, confirm=True)
        t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 2, 1, 2), cold=True)
        t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 2, 1, 2))
        t.check(not b.state_writes, "a state word was written")
    return "ROM, BL1 slot 1, firmware slot 3; " + ("core 1 released" if t.chip.cores > 1 else "one core")


@scenario("direct")
def direct(t):
    """No BL1: the ROM starts the firmware itself."""
    b = t.bench()
    for slot in (3, 4):
        b.place(slot, t.fw, confirm=True)
    run = t.expect(b, [(FW, 3, 1)], (0x11, 0x11, 1, 2), cold=True)
    t.check(run.info.bl1_slot == 0 and run.info.bl1_how == 0, "a BL1 is named")
    return "ROM, firmware slot 3, bl1_slot 0"


@scenario("direct-refused")
def direct_refused(t):
    """No BL1, and a firmware that needs one: nothing starts, the ROM asks."""
    b = t.bench()
    for slot in (3, 4):
        b.place(slot, c.reheader(t.fw, min_bl1=1), confirm=True)
    run = t.expect(b, [], cold=True, end="ask")
    # The codes can be seen only when something starts: a third image shows them.
    # 코드는 뭔가 시작해야만 볼 수 있어 세 번째 이미지로 확인한다.
    b.place(4, c.reheader(t.fw, min_bl1=1, version=t.fw.header.version + 1), confirm=True)
    b.place(3, t.fw, confirm=True)
    t.expect(b, [(FW, 3, 1)], (0x11, 0x11, 1, 0x1A))
    t.check(run.transfers[0] == (1, []), f"on the UART: {run.transfers[0]}")
    return "nothing starts, `?` on the UART; reject 1A"


@scenario("bl1-payload")
def bl1_payload(t):
    """The newer BL1 has a wrong payload bit."""
    b = t.bench()
    b.place(1, t.bl1, confirm=True)
    b.place(2, c.flip(c.slot_bytes(t.newer(t.bl1), confirm=True), c.PAYLOAD_AT + t.bl1.header.payload_size - 1, 7))
    b.place(3, t.fw, confirm=True)
    t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 0x21, 1, 0x11), cold=True)
    return "BL1 slot 1 starts, reject of slot 2 = 21"


@scenario("bl1-both-bad")
def bl1_both_bad(t):
    """Both BL1 payloads are damaged."""
    b = t.bench()
    for slot in (1, 2):
        b.place(slot, c.flip(c.slot_bytes(t.bl1, confirm=True), c.PAYLOAD_AT + 512 * slot, slot))
    b.place(3, t.fw, confirm=True)
    t.expect(b, [(FW, 3, 1)], (0x21, 0x21, 1, 0x11), cold=True)
    b.place(3, c.reheader(t.fw, min_bl1=1), confirm=True)
    t.expect(b, [], end="ask")
    return "firmware slot 3 directly; one that needs a BL1: `?`"


def _both_paths(t):
    """A bench with a confirmed BL1, then one without."""
    for with_bl1 in (True, False):
        b = t.bench()
        if with_bl1:
            b.place(1, t.bl1, confirm=True)
        yield b, [(BL1, 1, 1)] if with_bl1 else [], (1, 0x11) if with_bl1 else (0x11, 0x11)


@scenario("fw-header")
def fw_header(t):
    """The newer firmware has a wrong header bit."""
    for b, first, codes in _both_paths(t):
        b.place(3, t.fw, confirm=True)
        b.place(4, c.flip(c.slot_bytes(t.newer(t.fw), confirm=True), 0x18, 0))
        t.expect(b, first + [(FW, 3, 1)], codes + (1, 0x13), cold=True)
    return "slot 3 starts, reject of slot 4 = 13, on both paths"


@scenario("fw-torn")
def fw_torn(t):
    """Slot 4 has a complete header and half a payload."""
    for b, first, codes in _both_paths(t):
        b.place(3, t.fw, confirm=True)
        b.place(4, c.torn_payload(c.slot_bytes(t.newer(t.fw), confirm=True)))
        t.expect(b, first + [(FW, 3, 1)], codes + (1, 0x21), cold=True)
    return "slot 3 starts, reject of slot 4 = 21, on both paths"


@scenario("last-resort")
def last_resort(t):
    """No state word anywhere: the higher versions start."""
    b = t.bench()
    for slot, image in ((1, t.bl1), (2, t.newer(t.bl1)), (3, t.fw), (4, t.newer(t.fw))):
        b.place(slot, image)
    t.expect(b, [(BL1, 2, 3), (FW, 4, 3)], (2, 1, 2, 1), cold=True)
    return "the higher versions, how 3 / 3"


@scenario("versions")
def versions(t):
    """min_bl1 and min_rom around the version of the loader. The refused image is the newer one, so that its code can be seen."""
    own, rom = t.bl1.header.version, t.chip.rom_version
    b = t.bench()
    b.place(1, t.bl1, confirm=True)
    b.place(3, t.fw, confirm=True)
    for need in (own - 1, own, own + 1):
        b.place(4, t.newer(t.fw, min_bl1=need), confirm=True)
        t.expect(b, [(BL1, 1, 1), (FW, 3 if need > own else 4, 1)], (1, 0x11) + ((1, 0x1A) if need > own else (2, 1)), cold=need < own)
    for need in (rom - 1, rom, rom + 1):
        fits = need <= rom
        b.place(4, t.newer(t.fw, min_rom=need), confirm=True)
        t.expect(b, [(BL1, 1, 1), (FW, 4 if fits else 3, 1)], (1, 0x11) + ((2, 1) if fits else (1, 0x19)))
        b.destroy(4)
        b.place(2, t.newer(t.bl1, min_rom=need), confirm=True)
        t.expect(b, [(BL1, 2 if fits else 1, 1), (FW, 3, 1)], ((2, 1) if fits else (1, 0x19)) + (1, 0x11))
        b.destroy(2)
    b.destroy(1)
    for need in (rom, rom + 1):
        b.place(4, t.newer(t.fw, min_rom=need), confirm=True)
        t.expect(b, [(FW, 4 if need <= rom else 3, 1)], (0x11, 0x11) + ((2, 1) if need <= rom else (1, 0x19)))
    return f"min_bl1 {own - 1}..{own + 1} at BL1 {own}, min_rom {rom - 1}..{rom + 1} at ROM {rom}"


@scenario("identity")
def identity(t):
    """An image for another chip, and one for another board."""
    other_chip = ((0x4B7F, 0),)
    other_board = ((t.chip.id, 0x7FFE),)
    for b, first, codes in _both_paths(t):
        b.place(3, t.fw, confirm=True)
        b.place(4, t.newer(t.fw, ids=other_chip), confirm=True)
        t.expect(b, first + [(FW, 3, 1)], codes + (1, 0x17), cold=True)
        b.place(4, t.newer(t.fw, ids=other_board), confirm=True)
        refused = t.bl1_board if first else t.chip.rom_board
        t.expect(b, first + [(FW, 3 if refused else 4, 1)], codes + ((1, 0x17) if refused else (2, 1)))
        b.place(4, t.newer(t.fw, ids=other_chip + ((t.chip.id, t.bl1_board),)), confirm=True)      # the second entry fits
            # 두 번째 항목이 맞는다.
        t.expect(b, first + [(FW, 4, 1)], codes + (2, 1))
    b = t.bench()
    b.place(1, t.bl1, confirm=True)
    b.place(2, t.newer(t.bl1, ids=other_chip), confirm=True)
    b.place(3, t.fw, confirm=True)
    t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 0x17, 1, 0x11), cold=True)
    return "another chip: 17 on both paths; another board: " + ("17 from the BL1" if t.bl1_board else "a BL1 for every board takes it") \
        + ", the ROM knows no board"


# ---- trials --------------------------------------------------------------------------------------------------------------------------
# 시험 시작

@scenario("trial-bl1path")
def trial_bl1path(t):
    """A newer firmware with the trial word, behind a BL1."""
    for confirmed in (False, True):
        b = t.bench()
        b.place(1, t.bl1, confirm=True)
        b.place(3, t.fw, confirm=True)
        t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 0x11, 1, 0x11), cold=True)
        b.place(4, t.newer(t.fw), trial=True)
        run = t.expect(b, [(BL1, 1, 1), (FW, 4, 2)], (1, 0x11, 2, 1), cmd=c.try_slot(4, 10), settle=False)
        t.check(run.entries[-1].info.flags & 1, "flag 0 is not set")
        written = [w[:3] for w in b.state_writes]
        t.check(written == [(BL1, 4, c.TRIED_AT[0])], f"state words written before the start: {b.state_writes}")
        if confirmed:
            t.check(b.confirm(t.confirm_line, [4]) is True, "the firmware did not confirm slot 4")
            t.expect(b, [(BL1, 1, 1), (FW, 4, 1)], (1, 0x11, 2, 1))
        else:
            for n in range(1, t.trials):
                t.expect(b, [(BL1, 1, 1), (FW, 4, 2)], (1, 0x11, 2, 1), settle=False)
                t.check(b.word_set(4, c.TRIED_AT[n], c.TRIED_XOR), f"tried[{n}] is not set before start {n + 1}")
            t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 0x11, 1, 2))
            t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 0x11, 1, 2), cold=True)
    return f"slot 4 {_times(t.trials)} with how 2, a tried word before each; back to slot 3, or confirmed and how 1"


def _times(n):
    return "once" if n == 1 else f"{n} times"


@scenario("trial-request")
def trial_request(t):
    """The direct path: request R1 of the contract."""
    b = t.bench()
    b.place(3, t.fw, confirm=True)
    t.expect(b, [(FW, 3, 1)], (0x11, 0x11, 1, 0x11), cold=True)
    b.place(4, t.newer(t.fw), trial=True)
    run = t.expect(b, [(FW, 4, 2)], (0x11, 0x11, 2, 1), cmd=0x0A08)
    t.check(run.first_request == bytes.fromhex("4B525131000A0000FFF5FFFF"), "the request does not read `R1 after the ROM`")
    t.check(run.entries[-1].info.flags & 1, "flag 0 is not set")
    t.expect(b, [(FW, 3, 1)], (0x11, 0x11, 1, 2))
    return "slot 4 once with how 2, flag 0; seconds kept; then slot 3"


@scenario("trial-by-firmware", own_drivers=True)
def trial_by_firmware(t):
    """The firmware itself sets the trial word, writes the request and resets the chip, on both paths."""
    for b, first, codes in _both_paths(t):
        b.place(3, t.fw, confirm=True)
        t.expect(b, first + [(FW, 3, 1)], codes + (1, 0x11), cold=True)
        b.place(4, t.newer(t.fw))
        t.check(b.ask_for_trial(t.trial_line.format(slot=4, seconds=10), 4), "the firmware did not ask for a reset, or cut a byte off")
        t.check(b.word_set(4, c.TRIAL_AT, c.TRIAL_XOR), "the firmware did not set the trial word of slot 4")
        asked = c.request_cmd(b.block()[c.REQUEST_AT:c.REQUEST_AT + 12])
        t.check(asked == c.try_slot(4, 10, t.trial_bits), f"request at the reset: {asked if asked is None else hex(asked)}")
        t.expect(b, first + [(FW, 4, 2)], codes + (2, 1))
        t.check(b.confirm(t.confirm_line, [4]) is True, "the new firmware did not confirm slot 4")
        t.expect(b, first + [(FW, 4, 1)], codes + (2, 1))
    return "trial word, request with 10 s, reset; slot 4 once with how 2; confirmed, how 1; on both paths"


@scenario("install", own_drivers=True)
def install(t):
    """[4.2, 4.3] The firmware takes a newer firmware and a newer BL1 over the UART at the pace of the line, tries and confirms each."""
    for kind, image, slot in (("fw", t.newer(t.fw), 4), ("bl1", t.newer(t.bl1), 2)):
        b = t.bench()
        for other, old in ((1, t.bl1), (2, t.bl1), (3, t.fw), (4, t.fw)):
            b.place(other, old, confirm=True)
        starts = {2: [(BL1, 2, 2), (FW, 3, 1)], 4: [(BL1, 1, 1), (FW, 4, 2)]}[slot]
        t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 2, 1, 2), cold=True)
        _install(t, b, kind, image, slot)
        if slot == 2:                                    # the ROM goes by the request alone: installed is not started
                                                         # ROM은 요청만 따른다. 설치한 것이 시작된 것은 아니다.
            t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], cold=True)
            t.check(c.state(b.content(2)) == (False, True, 0), "the state words of slot 2 are not what the installation left")
        written = len(b.state_writes)
        t.check(b.ask_for_trial(t.trial_line.format(slot=slot, seconds=10), slot), "the firmware did not ask for a reset")
        t.check(len(b.state_writes) == written, f"the trial word was there, and yet: {b.state_writes[written:]}")
        t.expect(b, starts)
        t.check(b.confirm(t.confirm_line, [slot]) is True, f"the firmware did not confirm slot {slot}")
        t.expect(b, [(stage, n, 1) for stage, n, _ in starts], cold=True)
    return f"{len(t.fw.data)} and {len(t.bl1.data)} bytes without a pause; tried, confirmed, how 1"


def _install(t, b, kind, image, slot):
    wrong = b.install(t.put_line.format(kind=kind, size=len(image.data)), image, slot)
    t.check(wrong is None, f"the firmware did not install the {kind} image: {wrong}" + "".join(f"; {fault}" for fault in b.faults))
    data = b.content(slot)
    t.check(data[:128] == image.data[:128] and data[c.PAYLOAD_AT:] == image.data[c.PAYLOAD_AT:], f"slot {slot} is not the file")
    t.check(c.state(data) == (False, True, 0), f"slot {slot} does not have the trial word alone right after the installation")


@scenario("install-cut", own_drivers=True)
def install_cut(t):
    """[4.2, 4.4] The power fails behind and inside of every write of an installation. The file is a short one that hangs if it
    starts. A complete new header has its trial word, always: behind a BL1 the next start is the trial, on the direct path none is."""
    count = tried = 0
    for b, first, codes in _both_paths(t):
        image = c.hanging(c.FIRMWARE, t.chip, t.fw.header.version + 1)
        for slot in (3, 4):
            b.place(slot, t.fw, confirm=True)
        t.expect(b, first + [(FW, 3, 1)], codes + (1, 2), cold=True)
        _install(t, b, "fw", image, 4)
        loader = c.Loader("bl1", t.chip, t.bl1_board, t.chip.window(t.bl1), t.bl1.header.version)
        for n, (inside, area, offset, old, new, stored) in enumerate(b.cuts):
            for keep in (len(new), len(new) // 2, len(new) // 4):
                after = t.bench()
                after.restore(stored, (area, offset, new[:keep] + old[keep:]))
                where = f"power cut at write {n + 1} (slot offset {inside:X}), {keep} of {len(new)} bytes done"
                data = after.content(4)
                if not loader.reject(data, c.FIRMWARE, c.SLOT_SIZE[4]):   # a loader takes this header, the old one or the new one
                    # 로더는 이 헤더, 이전 헤더 또는 새 헤더를 받아들인다.
                    t.check(not loader.load(data), f"{where}: there is a header without its payload")
                complete = data[:128] == image.data[:128]
                if n + 1 == len(b.cuts) and keep == len(new):
                    t.check(complete, f"{where}: the last write of an installation is not that of the header")
                t.check(not complete or c.state(data) == (False, True, 0), f"{where}: a complete header without its trial word")
                if complete and first:
                    for start in range(t.trials):
                        t.expect(after, first + [(FW, 4, 2)], codes + (2, 1), cold=True, end="hang")
                        t.check([w[:3] for w in after.state_writes] == [(BL1, 4, at) for at in c.TRIED_AT[:start + 1]],
                                f"{where}: state words written up to trial start {start + 1}: {after.state_writes}")
                    tried += 1
                run = t.expect(after, first + [(FW, 3, 1)], cold=True, settle=False)
                t.check(run.info.reject[2] == 1 and (not complete or run.info.reject[3] == 2), where)
                count += 1
        _install(t, after, "fw", image, 4)               # behind the last cut: the same file once more
                                                         # 마지막 중단 지점 뒤에 같은 파일을 한 번 더 쓴다.
    return f"{count} cuts on both paths: never a header without its payload or its trial word; after {tried} of them the BL1 tries the " \
        f"new image {_times(t.trials)}; then, and after all others at once, slot 3; a second installation works"


@scenario("trial-bl1")
def trial_bl1(t):
    """A newer BL1 in slot 2, started through the request."""
    for confirmed in (False, True):
        b = t.bench()
        b.place(1, t.bl1, confirm=True)
        b.place(3, t.fw, confirm=True)
        t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], cold=True)
        b.place(2, t.newer(t.bl1), trial=True)
        t.expect(b, [(BL1, 2, 2), (FW, 3, 1)], (2, 1, 1, 0x11), cmd=c.try_slot(2, 10, t.trial_bits))
        if confirmed:
            t.check(b.confirm(t.confirm_line, [2]) is True, "the firmware did not confirm BL1 slot 2")
            t.expect(b, [(BL1, 2, 1), (FW, 3, 1)], (2, 1, 1, 0x11))
        else:
            t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 2, 1, 0x11))
    return "slot 2 once with how 2; back to slot 1, or confirmed and how 1"


@scenario("power-cycle")
def power_cycle(t):
    """A request does not survive a power cycle; a damaged request is none."""
    b = t.bench()
    b.place(3, t.fw, confirm=True)
    b.place(4, t.newer(t.fw))
    b.write_request(c.try_slot(4, 10))
    t.expect(b, [(FW, 3, 1)], (0x11, 0x11, 1, 2), cold=True)
    b.machine.write_bytes(t.chip.data_ram[0] + c.REQUEST_AT, bytes.fromhex("4B525131080A0000F6F5FFFF"))       # R2 of the contract
        # 계약의 R2
    run = t.expect(b, [(FW, 3, 1)], (0x11, 0x11, 1, 2))
    t.check(run.first_request[:4] == bytes(4), "the magic of an invalid request was not cleared")
    return "request ignored after a power cycle, and with a wrong check word (R2)"


# ---- the stream -----------------------------------------------------------------------------------------------------------------------
# 스트림

@scenario("stream")
def stream(t):
    """Nothing on the media: the BL1 comes over the UART."""
    b = t.bench()
    run = t.expect(b, [(BL1, 0, 4)], cold=True, end="ask", by_stream=[t.bl1])
    blocks = len(t.bl1.data) // 512
    t.check(run.transfers[0] == (blocks, ["K"]), f"{run.transfers[0][0]} `?` and {run.transfers[0][1]} for {blocks} blocks")
    t.check(run.resets == [c.request(c.RECOVERY)], "the BL1 found nothing and did not ask for the recovery with R4")
    return f"{blocks} blocks, one `?` each, then `K`; BL1 how 4"


@scenario("stream-bl1", "C8")
def stream_bl1(t):
    """BL1 by stream, the firmware (which needs a BL1) in slot 3."""
    b = t.bench()
    b.place(3, c.reheader(t.fw, min_bl1=t.bl1.header.version), confirm=True)
    run = t.expect(b, [(BL1, 0, 4), (FW, 3, 1)], cold=True, by_stream=[t.bl1])
    i = run.info
    t.check((i.medium, i.bl1_slot, i.bl1_how, i.fw_slot) == (t.medium, 0, 4, 3), f"the firmware reads: {i}")
    return f"medium {i.medium}, bl1_how 4, fw_slot 3"


@scenario("no-firmware", "C6")
def no_firmware(t):
    """A confirmed BL1 and no firmware: recovery over the stream of the ROM."""
    recovery = c.request(c.RECOVERY)
    parts = ["R4, `?`, firmware by stream with how 4"]
    for image, starts, end in ((t.fw, [(FW, 0, 4)], FW), (c.reheader(t.fw, min_bl1=1), [], "ask")):
        b = t.bench()
        b.place(1, t.bl1, confirm=True)
        for slot in (3, 4):
            b.place(slot, t.fw, confirm=True)
            b.destroy(slot)
        run = t.expect(b, [(BL1, 1, 1)] + starts, cold=True, end=end, by_stream=[image])
        t.check(run.resets == [recovery], f"at the reset the request reads {[r.hex(' ') for r in run.resets]}, not R4")
        t.check(not b.state_writes, "a state word was written")
        if not starts:
            t.check(run.transfers[-1][1][:1] == ["E1A"], f"the ROM answered {run.transfers[-1][1]}")
            parts.append("one that needs a BL1: E 1A")
    if t._bl1_stream:
        b = t.bench()
        b.place(1, t.bl1, confirm=True)
        ids, board = t.fw.header.ids, t._bl1_stream.header.ids[0]
        if board not in ids and (board[0], 0) not in ids:   # the BL1 that is sent may be one for another board of the chip: a firmware
                                                            # 전송하는 BL1이 같은 칩의 다른 보드용일 수 있어
            ids += board,                                   # that lists both boards
                                                            # 두 보드를 모두 나열한 펌웨어를 쓴다.
        run = _through_bl1_stream(t, b, c.reheader(t.fw, min_bl1=1, ids=ids))
        parts.append("and through the stream of a BL1 sent first")
    else:
        parts.append("(--bl1-stream not given: the way through a BL1 with its own stream was not run)")
    return "; ".join(parts)


def _through_bl1_stream(t, b, image):
    """[C6] A BL1 with a stream of its own is sent first, the firmware that needs a BL1 goes through it."""
    b.offer(t.bl1_stream)
    b.offer(image)
    run = b.power_cycle()
    got = [(e.stage, e.slot, e.how) for e in run.entries]
    t.check(got == [(BL1, 1, 1), (BL1, 0, 4), (FW, 0, 4)], f"through the stream of a BL1: {run}")
    t.check(run.info.medium == c.STREAM and run.info.bl1_how == 4, f"the firmware reads: {run.info}")
    t.check(b.settle(), "core 1 did not enter the firmware through the gate")
    return run


# ---- builds and accidents --------------------------------------------------------------------------------------------------------------
# 빌드와 예기치 않은 상황

@scenario("mixed-builds")
def mixed_builds(t):
    """BL1 and firmware of two source states side by side."""
    b = t.bench()
    for slot, image in ((1, t.bl1), (2, t.bl1_other_build), (3, t.fw), (4, t.fw2)):
        b.place(slot, image, confirm=True)
    run = t.expect(b, [(BL1, 2, 1), (FW, 4, 1)], (2, 1, 2, 1), cold=True)
    b.destroy(2)
    t.expect(b, [(BL1, 1, 1), (FW, 4, 1)], (1, 0x11, 2, 1))
    b.destroy(4)
    b.place(2, t.bl1_other_build, confirm=True)
    t.expect(b, [(BL1, 2, 1), (FW, 3, 1)], (2, 1, 1, 0x11))
    return f"BL1 {run.info.bl1_version} over {t.bl1.header.version}, firmware {t.fw2.header.version:#x} over {t.fw.header.version:#x}"


@scenario("fresh-device", "C1")
def fresh_device(t):
    """BL1 in slot 1, firmware in slot 3, no state record."""
    b = t.bench()
    b.place(1, t.bl1)
    b.place(3, t.fw)
    t.expect(b, [(BL1, 1, 3), (FW, 3, 3)], (1, 0x11, 1, 0x11), cold=True)
    t.check(b.confirm(t.confirm_line, [1, 3]) is True, "the firmware did not confirm both slots")
    t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 0x11, 1, 0x11))
    return "how 3 / 3, after the confirmation 1 / 1"


@scenario("first-bl1", "C2")
def first_bl1(t):
    """A device of the direct path gets its first BL1, and that BL1 hangs."""
    b = t.bench()
    b.place(3, t.fw, confirm=True)
    t.expect(b, [(FW, 3, 1)], (0x11, 0x11, 1, 0x11), cold=True)
    b.place(1, c.hanging(c.BL1, t.chip, 1), trial=True)
    t.expect(b, [(BL1, 1, 2)], cmd=c.try_slot(1, 10, t.trial_bits), end="hang")
    for cold in (False, False, False, True):
        t.expect(b, [(FW, 3, 1)], (2, 0x11, 1, 0x11), cold=cold)
    return "BL1 once with how 2; after 3 resets and a power cycle the firmware directly"


@scenario("bl1-trial-no-fw", "C3")
def bl1_trial_no_fw(t):
    """The BL1 on trial is built for another board and accepts no firmware."""
    b = t.bench()
    b.place(1, t.bl1, confirm=True)
    own_board = c.reheader(t.fw, ids=((t.chip.id, t.bl1_board),))
    b.place(3, own_board, confirm=True)
    t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], cold=True)
    b.place(2, t.newer(t.bl1_other_board), trial=True)
    run = t.expect(b, [(BL1, 2, 2), (BL1, 1, 1), (FW, 3, 1)], (1, 2, 1, 0x11), cmd=c.try_slot(2, 10, t.trial_bits))
    t.check(len(run.resets) == 1, f"{len(run.resets)} resets")
    left = c.request_cmd(run.resets[0])
    t.check(left is not None and not left & 0xFF, f"request at the reset: {run.resets[0].hex(' ')}")
    t.check(b.firmware_sets(2, c.TRIED_AT[0], c.TRIED_XOR), "the firmware did not note that the trial came back (tried[0] of slot 2)")
    return "slot 2 once, its reset request seen; then BL1 slot 1 and the firmware, which sets tried[0]"


@scenario("fw-trial-hang", "C4 C5")
def fw_trial_hang(t):
    """The new firmware hangs, behind a BL1 (C4) and on the direct path (C5)."""
    for b, first, codes in _both_paths(t):
        b.place(3, t.fw, confirm=True)
        t.expect(b, first + [(FW, 3, 1)], codes + (1, 0x11), cold=True)
        b.place(4, c.hanging(c.FIRMWARE, t.chip, t.fw.header.version + 1), trial=True)
        t.expect(b, first + [(FW, 4, 2)], codes + (2, 1), cmd=c.try_slot(4, 10, t.trial_bits), end="hang")
        path, starts = ("BL1", t.trials) if first else ("direct", 1)    # the request of the direct path counts for one start
            # 직접 경로 요청은 시작 한 번으로 센다.
        t.check(b.word_set(4, c.TRIED_AT[0], c.TRIED_XOR) == bool(first), f"{path} path: tried[0] of slot 4 after the start")
        for n in range(1, starts):
            t.expect(b, first + [(FW, 4, 2)], codes + (2, 1), end="hang")
            t.check(b.word_set(4, c.TRIED_AT[n], c.TRIED_XOR), f"{path} path: tried[{n}] of slot 4 after start {n + 1}")
        t.expect(b, first + [(FW, 3, 1)], codes + (1, 2))
        t.check(b.firmware_sets(4, c.TRIED_AT[0], c.TRIED_XOR), f"{path} path: the returning firmware did not set tried[0]")
        t.check(not any(b.word_set(4, at, c.TRIED_XOR) for at in c.TRIED_AT[starts:]), "more tried words than starts")
        for cold in (False, True):
            t.expect(b, first + [(FW, 3, 1)], codes + (1, 2), cold=cold)
    return f"{_times(t.trials)} with how 2 behind the BL1, once on the direct path; then always the old firmware"


@scenario("warm-busy", "C7")
def warm_busy(t):
    """The reset hits the medium in the middle of its work."""
    b = t.bench()
    for slot, image in ((1, t.bl1), (2, t.bl1), (3, t.fw), (4, t.fw)):
        b.place(slot, image, confirm=True)
    starts, codes = [(BL1, 1, 1), (FW, 3, 1)], (1, 2, 1, 2)
    t.expect(b, starts, codes, cold=True)
    b.stage = "tool"
    if t.medium == c.NOR:
        b.nor._wait(100_000)                             # an erase that goes on for 100 ms
                                                         # 100 ms 동안 계속되는 지우기
        t.expect(b, starts, codes)
        t.check(b.sender.asked == 0, "the ROM asked for the stream")
        return "SPI NOR busy with an erase for 100 ms: the same images, first round"
    for prepare in (lambda: b.emmc.leave_writing("user", 0x200000, b"\x5A" * 512, 8000),
                    lambda: b.emmc.leave_sending("user", 0)):
        b.stage = "tool"
        prepare()
        t.check(b.emmc.dat0_low(), "THE TEST IS WRONG: the device is not busy")
        commands = len(b.emmc.log), len(b.nor.frames)
        t.expect(b, starts, codes)
        opened = sum(1 for stage, index, _, _ in b.emmc.log[commands[0]:] if stage == "rom" and index == 2)
        t.check(opened == 1 and len(b.nor.frames) == commands[1], f"not in the first round: {opened} identifications")
    return "eMMC writing, eMMC sending a block: the same images, first round, one identification"


@scenario("emmc-half-way")
def emmc_half_way(t):
    """[3.1, 7] An eMMC that never gets through its identification: the images come from elsewhere, and the bench checks at every jump
    that the last command to the device was CMD0. On SPI NOR also with a BL1 that comes by stream and has to go past the eMMC."""
    fitted = t.bench().fitted
    for mute in (1, 7) if fitted else (1,):              # silent from the start; silent when it is almost done
                                                         # 처음부터 응답이 없는 경우와 거의 끝났을 때 응답이 끊기는 경우
        b = t.bench()
        b.emmc.mute = mute
        if t.medium == c.NOR:
            b.place(1, t.bl1, confirm=True)
            b.place(3, t.fw, confirm=True)
            t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 0x11, 1, 0x11), cold=True)
            b.destroy(1)
            t.expect(b, [(FW, 3, 1)], (0x11, 0x11, 1, 0x11))
            b.place(3, c.reheader(t.fw, min_bl1=t.bl1.header.version), confirm=True)
            t.expect(b, [(BL1, 0, 4), (FW, 3, 1)], cold=True, by_stream=[t.bl1])
        else:
            t.expect(b, [(FW, 0, 4)], cold=True, by_stream=[t.fw])
    return ("both images, the firmware alone and a BL1 by stream" if t.medium == c.NOR else "a firmware by stream") \
        + " start with an idle eMMC; no answer to CMD1" + (", to CMD7" if fitted else ": this board has no eMMC")


@scenario("confirm-cut", "C9")
def confirm_cut(t):
    """Power fails between the two confirm words of a fresh device."""
    b = t.bench()
    b.place(1, t.bl1)
    b.place(3, t.fw)
    t.expect(b, [(BL1, 1, 3), (FW, 3, 3)], (1, 0x11, 1, 0x11), cold=True)
    t.check(b.confirm(t.confirm_line, [1, 3], cut_after=1) == "cut", "the firmware wrote no state word")
    t.check(b.word_set(1, c.CONFIRM_AT, c.CONFIRM_XOR) and not b.word_set(3, c.CONFIRM_AT, c.CONFIRM_XOR),
            "the first word was not that of the BL1 slot")
    t.expect(b, [(BL1, 1, 1), (FW, 3, 3)], (1, 0x11, 1, 0x11), cold=True)
    t.check(b.confirm(t.confirm_line, [3]) is True, "the firmware did not confirm itself")
    t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 0x11, 1, 0x11))
    return "BL1 confirmed first; how 1 / 3, then 1 / 1"


@scenario("state-lost", "C11", emmc_only=True)
def state_lost(t):
    """The power cut inside the confirm write leaves the state block unreadable, and there is no other image."""
    if t.medium == c.NOR:
        raise NotRun("needs an eMMC: a program of a SPI NOR that is cut leaves bits, not a block that cannot be read")
    for b, first, codes in _both_paths(t):
        b.place(3, t.fw)
        t.expect(b, first + [(FW, 3, 3)], codes + (1, 0x11), cold=True)
        t.check(b.confirm(t.confirm_line, [3], cut_after=1) == "cut", "the firmware wrote no state word")
        b.lose_state(3)
        for _ in range(2):                               # as often as somebody resets before it is confirmed
                                                         # 확정 전에 리셋할 때마다 반복한다.
            t.expect(b, first + [(FW, 3, 3)], codes + (1, 0x11), cold=True)
        t.check(b.confirm(t.confirm_line, [3]) is True, "the firmware did not write the state block anew")
        t.expect(b, first + [(FW, 3, 1)], codes + (1, 0x11), cold=True)
        b.place(4, t.newer(t.fw), confirm=True)          # beside a confirmed image it is the last one, whatever its version
                                                         # 반대쪽 이미지가 확정됐으면 이 이미지는 버전과 관계없이 후순위다.
        b.lose_state(4)
        t.expect(b, first + [(FW, 3, 1)], codes + (1, 2), cold=True)
    b = t.bench()                                        # the same for the BL1, whose word is the first one
                                                         # BL1도 마찬가지다. 이쪽 확정 워드를 가장 먼저 쓴다.
    b.place(1, t.bl1)
    b.place(3, c.reheader(t.fw, min_bl1=t.bl1.header.version))
    t.expect(b, [(BL1, 1, 3), (FW, 3, 3)], (1, 0x11, 1, 0x11), cold=True)
    t.check(b.confirm(t.confirm_line, [1, 3], cut_after=1) == "cut", "the firmware wrote no state word")
    b.lose_state(1)
    t.expect(b, [(BL1, 1, 3), (FW, 3, 3)], (1, 0x11, 1, 0x11), cold=True)
    t.check(b.confirm(t.confirm_line, [1, 3]) is True, "the firmware did not confirm both slots")
    t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 0x11, 1, 0x11), cold=True)
    return "firmware on both paths, then the BL1: how 3 without the block, confirmed again, how 1"


@scenario("bl1-mirror", "C10")
def bl1_mirror(t):
    """The same BL1 in both slots, a firmware that needs its version, and one copy decays."""
    version = t.bl1.header.version
    for lost, left in ((1, 2), (2, 1)):
        b = t.bench()
        for slot in (1, 2):
            b.place(slot, t.bl1, confirm=True)
        b.place(3, c.reheader(t.fw, min_bl1=version), confirm=True)
        t.expect(b, [(BL1, 1, 1), (FW, 3, 1)], (1, 2, 1, 0x11), cold=True)
        b.place(lost, c.flip(c.slot_bytes(t.bl1, confirm=True), 0x30, 5))
        t.expect(b, [(BL1, left, 1), (FW, 3, 1)], ((0x13, 1) if left == 2 else (1, 0x13)) + (1, 0x11))
    return f"version {version} in both slots, min_bl1 {version}: the other copy starts the firmware"
