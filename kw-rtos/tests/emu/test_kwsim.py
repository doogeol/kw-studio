#!/usr/bin/env python3
"""The host of the C models (kwsim.py): models that are linked with each other, and one that has no registers.

A controller forwards its registers to the card in link[0] of its configuration, as an eMMC host talks to its device. The
card has no address on the bus, but time passes for it, too.

Exit status: 0 good, 1 bad, 77 no C compiler of the host."""
import os
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path[:0] = [os.path.join(ROOT, 'scripts'), os.path.join(ROOT, 'tests', 'devicetree'), HERE]
import dt_run                                                                   # noqa: E402
from kwemu import Machine                                                       # noqa: E402
from kwsim import KwSim                                                         # noqa: E402

MODELS = r"""
#include <stddef.h>
#include "kw_sim_model.h"
struct card { const struct kw_sim_env *env; uint32_t word, ticks; };
static void card_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    *(struct card *)model = (struct card){ .env = env, .word = cfg->param[0] };
}
static void card_tick(void *model) { ((struct card *)model)->ticks++; }
static const struct kw_sim_model_ops card_ops = { NULL, NULL, card_tick };
extern const struct kw_sim_model_desc card_model_desc, still_model_desc, ctl_model_desc;
const struct kw_sim_model_desc card_model_desc = { "card", sizeof(struct card), &card_ops, card_init };
const struct kw_sim_model_desc still_model_desc = { "still", sizeof(struct card), NULL, card_init };

struct ctl { struct card *card[2]; };
static void ctl_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    (void)env;
    *(struct ctl *)model = (struct ctl){ { cfg->link[0], cfg->link[1] } };
}
/* 0: word of the first card, 4: its ticks, 8: word of the second one */
static uint32_t ctl_read(void *model, uint32_t off, uint32_t width)
{
    const struct card *c = ((struct ctl *)model)->card[off / 8u];
    (void)width;
    return c == NULL ? 0xDEADu : off == 4u ? c->ticks : c->word;
}
static void ctl_write(void *model, uint32_t off, uint32_t width, uint32_t value)
{
    (void)width;
    ((struct ctl *)model)->card[off / 8u]->word = value;
}
static const struct kw_sim_model_ops ctl_ops = { ctl_read, ctl_write, NULL };
const struct kw_sim_model_desc ctl_model_desc = { "ctl", sizeof(struct ctl), &ctl_ops, ctl_init };
"""
BASE = 0x40000000


class Links(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.TemporaryDirectory(prefix='kwsim-')
        source, cls.library = os.path.join(cls.dir.name, 'models.c'), os.path.join(cls.dir.name, 'libmodels.so')
        with open(source, 'w', encoding='utf-8') as f:
            f.write(MODELS)
        dt_run.must([CC, '-shared', '-fPIC', '-std=c11', '-Wall', '-Wextra', '-Werror', '-I' + os.path.join(ROOT, 'arch', 'sim'),
                     source, '-o', cls.library])

    @classmethod
    def tearDownClass(cls):
        cls.dir.cleanup()

    def setUp(self):
        self.machine = Machine(1)
        self.sim = KwSim(self.machine, self.library)

    def read(self, addr):
        """A register, as an instruction of core 0 reads it."""
        return self.machine.bus.find(addr).read(addr, 4, 0)

    def test_card_behind_a_controller(self):
        card = self.sim.attach('card', params=[0x1234])
        still = self.sim.attach('still', params=[0x77])
        self.sim.attach('ctl', BASE, 0x10, link=[card, still])
        self.assertEqual((self.read(BASE), self.read(BASE + 8)), (0x1234, 0x77))
        self.machine.bus.find(BASE).write(BASE, 4, 0x5678, 0)
        self.assertEqual(self.read(BASE), 0x5678)
        for _ in range(3):
            self.sim.tick()                     # the card, the one without a tick and the controller
                                                # 카드와 틱이 없는 모델, 컨트롤러
        self.assertEqual(self.read(BASE + 4), 3)
        self.assertEqual(self.sim.violations, [])

    def test_no_link(self):
        self.sim.attach('ctl', BASE, 0x10)
        self.assertEqual(self.read(BASE), 0xDEAD)

    def test_a_bus_master_does_not_find_a_model_without_registers(self):
        self.sim.attach('card')
        self.sim.ticking = object()             # as inside tick() of another model
                                                # 다른 모델의 tick() 안에서처럼
        self.assertIsNone(self.sim._master(BASE, 4))
        self.assertRegex(self.sim.violations[0], 'unmapped address 0x40000000')

    def test_mistakes(self):
        card = self.sim.attach('card')
        other = KwSim(Machine(1), self.library).attach('card')
        for why, args, kw in (('has no registers', ('card', BASE, 4), {}), ('has no registers', ('still', BASE, 4), {}),
                              ('an address and a size', ('ctl', BASE), {}), ('an address and a size', ('ctl', None, 4), {}),
                              (r'link\[1\] is no model', ('ctl', BASE, 16), {'link': [card, other]}),
                              (r'link\[0\] is no model', ('ctl', BASE, 16), {'link': [None]})):
            with self.subTest(why, args=args), self.assertRaisesRegex(ValueError, why):
                self.sim.attach(*args, **kw)
        with self.assertRaises(IndexError):
            self.sim.attach('ctl', BASE, 16, link=[card, card, card])


if __name__ == '__main__':
    CC = next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang') if c and shutil.which(c)), None)
    if CC is None:
        print('skipped: no C compiler of the host')
        sys.exit(77)
    unittest.main()
