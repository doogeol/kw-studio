#!/usr/bin/env python3
"""Differential fuzz of the module loader: random module files, right ones and broken ones, go through the unchanged loader
(fuzz_harness.c) and through the model (kwm_model.py). Compared: the result, the missing key, every byte of image and bss,
and that no memory is lost. The same seed gives the same files.

  test_fuzz.py --harness PATH [--cases 20000] [--seed 1] [--cpu-seconds N]

--cpu-seconds: instead of a number of cases, one seed after the other until the harness and this script have used so much
CPU time."""
import argparse
import os
import random
import resource
import signal
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kwm_model as model  # noqa: E402

EXPORTS = {0x11: 0x101, 0x2223: 0x20000005, 0x80000001: 0xFFFFFFF0}      # the table of the harness
    # 테스트 하네스의 표
NAMES = {model.OK: 'OK', model.EINVAL: 'EINVAL', model.ENOMEM: 'ENOMEM', model.ENOEXEC: 'ENOEXEC',
         model.EVERSION: 'EVERSION', model.ENOSYM: 'ENOSYM'}
SIZE_FIELDS = 'image_words text_words bss_words unit_count entry exit stack_words'.split()
HARNESS_CPU = 120                       # seconds for one process of the harness, far more than BATCH files need
                                        # 하네스 프로세스 하나의 제한 시간(초)이다. BATCH개 파일에 필요한 시간보다 훨씬 길다
BATCH = 5000


def one_file(r):
    """A module file with a right CRC, or with one kind of damage."""
    n = r.randint(1, 60) if r.random() < .98 else r.randint(61, 3000)
    app = r.random() < .4
    keys = list(EXPORTS) + [k & ~1 for k in EXPORTS] + [0x777, 0x776]
    words = [r.choice(keys) if r.random() < .4 else r.getrandbits(32) for _ in range(n)]
    units = [r.randrange(n) | (0x8000 if r.random() < .4 else 0) for _ in range(r.randint(0, 25))]
    if r.random() < .6:                 # as the packer makes them: a word has one unit, an import a key that exists
                                        # 패커가 만드는 대로 워드에는 단위 하나가 있고 임포트에는 실제로 존재하는 키가 있다
        units = [u & 0x7FFF if u & 0x8000 and words[u & 0x7FFF] | 1 not in EXPORTS else u for u in units]
        units = list({u & 0x7FFF: u for u in units}.values())
    text = r.randint(1, n)
    f = {'text_words': text, 'entry': r.randrange(2 * text), 'bss_words': r.randint(0, 40), 'align': r.randint(3, 5),
         'version': r.getrandbits(16)}
    if app:
        f |= {'type': model.APP, 'stack_words': 64 + 4 * r.randint(0, 40), 'prio': r.choice([0xFF, r.randrange(32), r.randrange(32), r.randrange(256)])}
    else:
        f['exit'] = r.randrange(2 * text)
    kind = r.randrange(12)
    name = b'mod'
    if kind == 0:                       # one field of the header is wrong, or happens to be right
                                        # 헤더 필드 하나가 틀리거나 우연히 맞는다
        f[r.choice([k for k in model.FIELDS if k != 'magic'])] = r.choice([0, 1, 2, 3, 6, 31, 32, 254, 0xFF])
    elif kind == 1:
        f[r.choice(SIZE_FIELDS)] = r.choice([0, 0x7FFF, 0x8000, 0x8001, 0xFFFF, n, n + 1, 2 * n, r.getrandbits(16)])
    elif kind == 2 and units:
        units[r.randrange(len(units))] = r.choice([r.getrandbits(16), n, n | 0x8000, 0x7FFF, 0xFFFF])
    elif kind == 3:
        name = r.choice([b'a' * 15, b'a' * 16, b'', b'x\0y'])
    elif kind == 4:                     # around the largest block of the heap
                                        # 힙의 최대 블록 크기 부근
        f['bss_words'] = min(0xFFFF, (1 << 16) - n - r.randint(0, 150))
    data = bytearray(model.build(name, words, units, **f))
    if kind == 5:
        for _ in range(r.randint(1, 3)):
            data[r.randrange(len(data))] ^= 1 << r.randrange(8)
    elif kind == 6:
        data = data[:r.randrange(len(data))]
    elif kind == 7:
        data += bytes(r.randint(1, 5))
    elif kind == 8:
        data = bytearray(r.getrandbits(8) for _ in range(r.randint(0, 200)))
        data[:4] = b'KW\x02\x7f'[:r.randint(0, 4)].ljust(4, b'\0')[:len(data)] if r.random() < .5 else data[:4]
    return bytes(data)


def run_harness(path, files):
    """Lines of one process, without the head, and the bytes in front of the image."""
    def limits():
        hard = resource.getrlimit(resource.RLIMIT_CPU)[1]           # a tighter limit of the caller stays
            # 호출자의 제한이 더 엄격하면 유지한다
        most = HARNESS_CPU if hard == resource.RLIM_INFINITY else min(HARNESS_CPU, hard)
        resource.setrlimit(resource.RLIMIT_CPU, (most, hard))

    data = b''.join(struct.pack('<II', chunk, len(f)) + f for chunk, f in files)
    p = subprocess.Popen([path], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                         start_new_session=True, preexec_fn=limits)
    try:
        out, err = p.communicate(data, timeout=1200)
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        out, err = p.communicate()
    lines = out.decode().splitlines()
    if p.returncode not in (0, 5) or len(lines) < 2:
        at = min(max(len(lines) - 1, 0), len(files) - 1)
        sys.exit(f'harness: status {p.returncode} in file {at}, chunk {files[at][0]}: {files[at][1].hex()[:400]}\n'
                 f'{err.decode()[-3000:]}\n' + '\n'.join(line[:200] for line in lines[-2:]))
    return lines[1:], tuple(int(w) for w in lines[0].split())


def compare(path, cases, seed):
    """-> (differences, {result: number})"""
    r = random.Random(seed)
    files = [(r.choice([1, 2, 3, 5, 7, 16, 64, 4096]), one_file(r)) for _ in range(cases)]
    lines, head = [], None
    while len(lines) < cases:           # a driver that cannot be unloaded ends the process: start again behind it
                                        # 언로드할 수 없는 드라이버에서 프로세스가 끝나면 그 다음부터 다시 시작한다
        part, head = run_harness(path, files[len(lines):][:BATCH])
        lines += part
    bad, count = 0, {}
    for i, ((chunk, data), line) in enumerate(zip(files, lines, strict=True)):
        words = line.split()
        result, miss, base = (int(w) for w in words[:3])
        want, want_miss, memory = model.load(data, EXPORTS, base, head)
        count[result] = count.get(result, 0) + 1
        same = result == want and (result != model.ENOSYM or miss == want_miss) and words[-1] in ('0', 'keep')
        if same and result == model.OK:
            same = bytes.fromhex(words[3]) == memory
        if not same:
            bad += 1
            if bad <= 5:
                print(f'file {i} of seed {seed}, chunk {chunk}: loader {line[:120]}, model {want} {want_miss} '
                      f'{(memory or b"").hex()[:60]}\n  {data.hex()[:200]}')
    return bad, count


def cpu():
    return sum(resource.getrusage(who).ru_utime + resource.getrusage(who).ru_stime
               for who in (resource.RUSAGE_SELF, resource.RUSAGE_CHILDREN))


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--harness', required=True)
    p.add_argument('--cases', type=int, default=20000)
    p.add_argument('--seed', type=int, default=1)
    p.add_argument('--cpu-seconds', type=float, default=0)
    a = p.parse_args()
    bad, cases, seed, count = 0, 0, a.seed, {}
    while not cases or cpu() < a.cpu_seconds:
        b, c = compare(a.harness, a.cases, seed)
        bad, cases, seed = bad + b, cases + a.cases, seed + 1
        for k, v in c.items():
            count[k] = count.get(k, 0) + v
        if a.cpu_seconds:
            print(f'seed {seed - 1}: {cases} files, {bad} differences, {cpu():.0f} s of CPU', flush=True)
        if bad:
            break
    print(f'{cases} files, {bad} differences, ' + ', '.join(f'{NAMES.get(k, k)} {v}' for k, v in sorted(count.items())))
    lacking = [NAMES[k] for k in NAMES if k not in count]
    if lacking:
        print(f'no file gave {", ".join(lacking)}: the generator does not reach all results')
    return bool(bad or lacking)


if __name__ == '__main__':
    sys.exit(main())
