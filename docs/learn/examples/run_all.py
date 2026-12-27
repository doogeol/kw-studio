#!/usr/bin/env python3
"""교재의 응용을 하나씩 빌드하고 실제 표준 출력을 expected.txt와 비교한다."""

import argparse
import difflib
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
PYTHON = sys.executable
KW = [PYTHON, "-B", "kw-rtos/scripts/kw"]
JOBS = 2
BOARDS = {
    "00-hello": ("qemu_m3", "emu_m3"),
    "31-clock": ("learn_m3",),
    "33-smp": ("emu_m3",),
    "41-irq": ("emu_m3_s",),
    "43-chain": ("ref_m3",),
}
SCENARIOS = ["good", "direct", "trial-by-firmware", "fw-trial-hang", "install-cut"]


def command(args, *, cwd=ROOT, timeout=180):
    """빌드 로그는 실패할 때만 표시한다. 실행 결과에는 표준 오류를 섞지 않는다."""
    try:
        p = subprocess.run(args, cwd=cwd, stdin=subprocess.DEVNULL, capture_output=True,
                           timeout=timeout, env={**os.environ, "PYTHONDONTWRITEBYTECODE": "1",
                                                "CMAKE_BUILD_PARALLEL_LEVEL": str(JOBS)})
    except subprocess.TimeoutExpired:
        raise RuntimeError(f"{timeout}초 초과 · {shlex.join(args)}") from None
    if p.returncode:
        log = (p.stdout + p.stderr).decode(errors="replace")
        raise RuntimeError(f"{cwd}에서 종료 코드 {p.returncode} · {shlex.join(args)}\n{log}")
    return p.stdout.decode().replace("\r\n", "\n")


def loaders(app):
    for project, folder, target in [("kw-rom", "rom", "rom_bin"), ("kw-bl1", "bl1", "image")]:
        out = str(app / "build" / folder)
        command(["cmake", "--preset", "ref_m3-make", "-B", out], cwd=ROOT / project)
        command(["cmake", "--build", out, f"-j{JOBS}", "--target", target])


def check(app, board):
    kw = KW + ["-q", "--app", str(app.relative_to(ROOT))]
    expected = (app / "expected.txt").read_bytes().decode().replace("\r\n", "\n")
    if not expected.strip():
        raise ValueError("expected.txt가 비어 있습니다")
    chain = app.name == "43-chain"
    if chain:
        loaders(app)
    command(kw + ["build", board, "--make", f"-j{JOBS}"])
    if chain:
        b = str(app.relative_to(ROOT) / "build")
        actual = command([PYTHON, "-B", "chain-test/run.py", "--board", board,
                          "--rom", f"{b}/rom/rom.bin", "--bl1", f"{b}/bl1/bl1.img",
                          "--fw", f"{b}/{board}-make/images/lesson/lesson.img",
                          "--scenario", *SCENARIOS], timeout=420)
        # 시험기 자체의 CPU 사용 시간만 매번 달라진다. 판정과 상세 문구는 모두 비교한다.
        timing = re.compile(r"  \[\d+\.\d s\]$", re.MULTILINE)
        actual, expected = timing.sub("", actual), timing.sub("", expected)
    else:
        extra = ["--", "--schedule", "cycles"] if app.name == "41-irq" else []
        actual = command(kw + ["run", board, "lesson", "--timeout", "10", *extra])
    if actual != expected:
        diff = difflib.unified_diff(expected.splitlines(True), actual.splitlines(True),
                                    fromfile="expected.txt", tofile="실제 출력")
        raise ValueError("출력이 다릅니다\n" + "".join(diff))


def main():
    apps = sorted(p for p in HERE.glob("[0-9][0-9]-*") if p.is_dir())
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("numbers", nargs="*", metavar="번호", help="예: 00 11 43 (생략하면 전체)")
    numbers = set(parser.parse_args().numbers)
    missing = numbers - {app.name[:2] for app in apps}
    if missing or not apps:
        parser.error("실습을 찾을 수 없습니다 " + ", ".join(sorted(missing)))
    passed = failed = 0
    for app in apps:
        if numbers and app.name[:2] not in numbers:
            continue
        for board in BOARDS.get(app.name, ("qemu_m3",)):
            print(f"{app.name} ({board}) … ", end="", flush=True)
            try:
                check(app, board)
            except (OSError, RuntimeError, ValueError) as e:
                failed += 1
                print(f"실패\n{e}", flush=True)
            else:
                passed += 1
                print("통과", flush=True)
    print(f"통과 {passed}건, 실패 {failed}건")
    return int(failed != 0)


if __name__ == "__main__":
    sys.exit(main())
