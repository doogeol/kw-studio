"""The conformance images of a port (tests/port) on the simulator, judged as "kw port report" judges the logs of a board.

Usage: test_port.py BOARD TREE [--evidence DIR]
TREE is a build tree with the images port_conf and port_drv of the board. With --evidence the files that "kw port report"
reads are left in DIR: port-check.json, port_conf.log, port_drv.log."""
import argparse
import contextlib
import json
import os
import signal
import subprocess
import sys
import tempfile
import threading
import unittest

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import kwport                                                                   # noqa: E402
from kwcli import ident, port                                                   # noqa: E402

STEPS = 1_500_000_000                                   # clocks; a run needs about a third
                                                        # 클록 단위다. 한 번 실행에 약 1/3이 필요하다.
LIMIT = 900                                             # seconds of a run on a busy machine
                                                        # 바쁜 머신에서 한 번 실행할 시간(초)
ARGS = None


def console(image, out, *options):
    """Runs an image until its last line and writes what the console printed to the file `out`."""
    folder = os.path.join(ARGS.tree, 'images', image)
    elf = os.path.join(folder, image + '.elf')
    # In clocks of the CPU, not of instructions: the items measure time.
    # 시간을 재는 항목이므로 명령 수 대신 CPU 클록으로 센다.
    command = [sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwemu'), elf, '--dt', os.path.join(folder, 'gen', 'devicetree_generated.json'),
               '--schedule', 'cycles', '--steps', str(STEPS), '--chip-id', str(ident.of_file(elf).chip), *options]
    p = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, start_new_session=True)

    def end():
        with contextlib.suppress(ProcessLookupError, PermissionError):          # it has ended by itself
            # 스스로 종료했다.
            os.killpg(p.pid, signal.SIGKILL)

    timer = threading.Timer(LIMIT, end)
    timer.start()
    try:
        with open(out, 'wb') as f:
            for line in p.stdout:                       # the program idles after its last line
                                                        # 프로그램은 마지막 줄을 출력한 뒤 유휴 상태가 된다.
                f.write(line)
                if line.startswith(b'$KT,end,'):
                    break
    finally:
        timer.cancel()
        end()
        p.stdout.close()
        p.wait()
    return port.Run(out)


class Port(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = ARGS.evidence
        if cls.dir is None:
            temporary = tempfile.TemporaryDirectory()
            cls.addClassCleanup(temporary.cleanup)
            cls.dir = temporary.name
        os.makedirs(cls.dir, exist_ok=True)
        path = os.path.join(cls.dir, 'port-check.json')
        subprocess.run([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwcheck.py'), 'port', ROOT, '--board', ARGS.board,
                        '--tree', ARGS.tree, '-o', path], check=True, stdout=subprocess.DEVNULL, timeout=LIMIT)
        with open(path, encoding='utf-8') as f:
            cls.check = json.load(f)
        cls.several = 'smp.online' in cls.check['tests']                    # it applies: the build has more than one core
            # 여러 코어로 빌드했으므로 적용된다.

    def judge(self, *runs):
        for r in runs:
            self.assertEqual((r.problem, r.damaged, r.board), ('', 0, ARGS.board))
        return port.level_of(self.check, runs, kwport.load_contract())

    def test_levels(self):
        conf = console('port_conf', os.path.join(self.dir, 'port_conf.log'))
        self.assertEqual(self.judge(conf)[:2], (3, []), conf.rows)
        smp = {r for name, r in conf.rows.items() if name.startswith('smp.')}
        self.assertEqual(smp, {('pass', 0)} if self.several else {('skip', 2)})
        # chain.request resets the chip once: the lines of the items before it come twice, the last line once.
        # chain.request가 칩을 한 번 리셋하므로 그 앞의 항목은 두 번, 마지막 줄은 한 번 나온다.
        drv = console('port_drv', os.path.join(self.dir, 'port_drv.log'), '--warm-resets', '1')
        self.assertEqual(self.judge(conf, drv)[:2], (4, []), drv.rows)
        self.assertEqual(drv.rows['chain.request'], ('pass', 0))
        self.assertNotEqual(conf.build, drv.build)

    def test_no_block(self):
        """Nothing has run before the image: a second core is not released, which is an error, and nothing resets the chip."""
        with tempfile.TemporaryDirectory() as d:
            conf = console('port_conf', os.path.join(d, 'conf.log'), '--no-bootinfo')
            drv = console('port_drv', os.path.join(d, 'drv.log'), '--no-bootinfo')
        self.assertEqual(conf.rows['boot.info'], ('skip', 2))
        self.assertEqual(self.judge(conf)[0], 2 if self.several else 3, conf.rows)
        self.assertEqual({drv.rows[i] for i in ('chain.info', 'chain.request')}, {('skip', 2)})


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('board')
    p.add_argument('tree', type=os.path.abspath)
    p.add_argument('--evidence', metavar='DIR')
    ARGS = p.parse_args()
    unittest.main(argv=sys.argv[:1], verbosity=2)
