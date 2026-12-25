# SPDX-License-Identifier: MIT
"""Exercise the WSA884x mute callback before and after review patch 44."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


PATCH = Path(__file__).resolve().parents[1] / 'patches/44-asoc-wsa884x-handle-mute-errors.patch'


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class SpeakerMute(unittest.TestCase):
    def test_mute_errors(self):
        hunk = PATCH.read_text().split('\n@@ ', 1)[1]
        for fixed in (False, True):
            with self.subTest(fixed=fixed), tempfile.TemporaryDirectory() as work:
                body = '\n'.join(line[1:] for line in hunk.splitlines()[1:]
                                 if line.startswith((' ', '+' if fixed else '-')))
                start = body.index('static int wsa884x_mute_stream(')
                callback = body[start:body.index('\n}', start) + 2]
                subprocess.run(['cc', '-std=c11', '-Wall', '-Werror', '-O2',
                                f'-DFIXED={int(fixed)}', '-x', 'c', '-', '-o', 'mute'],
                               input=MOCK + callback + CASES, text=True, cwd=work, check=True)
                subprocess.run(['./mute'], cwd=work, check=True)


MOCK = r"""
#include <assert.h>
#include <errno.h>
enum { WSA884X_DRE_CTL_1, WSA884X_PA_FSM_EN };
#define WSA884X_DRE_CTL_1_CSR_GAIN_EN_MASK 1
#define WSA884X_PA_FSM_EN_GLOBAL_PA_EN_MASK 1
struct regmap { unsigned cache[2], live[2]; };
struct wsa884x_priv { struct regmap *regmap; };
struct snd_soc_component { struct regmap *regmap; };
struct snd_soc_dai { struct wsa884x_priv *dev; struct snd_soc_component *component; };
#define dev_get_drvdata(dev) (dev)
#define dev_err_ratelimited(...) ((void)++warnings)
static int fail, applied, silent, persistent, warnings, writes, forced, enabled;

static int update(struct regmap *m, int reg, unsigned mask, unsigned val, int force)
{
    assert(mask == 1 && val <= 1 && (reg == 0 || reg == 1));
    unsigned next = (m->cache[reg] & ~mask) | val;
    if (!force && m->cache[reg] == next)
        return 0;
    if (force) {
        assert(!val && reg == 1 - forced);
        forced++;
    } else {
        assert(reg == writes % 2);
    }
    enabled += reg && val;
    writes++;
    m->cache[reg] = next;
    if ((fail & (1 << reg)) && (!force || persistent)) {
        if (applied)
            m->live[reg] = next;
        return silent ? 0 : reg ? -ETIMEDOUT : -EIO;
    }
    m->live[reg] = next;
    return !force;
}
#define snd_soc_component_write_field(c,r,k,v) update((c)->regmap,r,k,v,0)
#define regmap_write_bits(m,r,k,v) update(m,r,k,v,1)
"""

CASES = r"""
static void trial(int mute)
{
    struct regmap m = { {0x3a | mute, 0x80 | mute}, {0x3a | mute, 0x80 | mute} };
    struct wsa884x_priv w = { &m };
    struct snd_soc_component c = { &m };
    struct snd_soc_dai dai = { &w, &c };
    warnings = writes = forced = enabled = 0;
    int ret = wsa884x_mute_stream(&dai, mute, 0);
    if (!fail) {
        assert(!ret && writes == 2 && !forced && !warnings);
        assert(m.live[0] == (0x3a | !mute) && m.live[1] == (0x80 | !mute));
        assert(!wsa884x_mute_stream(&dai, mute, 0) && writes == 2);
    } else if (FIXED && !silent) {
        assert(ret == ((fail & 1) ? -EIO : -ETIMEDOUT));
        assert(writes == (!mute && (fail & 1) ? 3 : 4));
        assert(forced == 2 && enabled == (!mute && !(fail & 1)));
        assert(warnings == (persistent ? !!(fail & 1) + !!(fail & 2) : 0));
        assert(m.live[0] == (0x3a | (persistent && mute && (fail & 1))));
        assert(m.live[1] == (0x80 | (persistent && mute && (fail & 2))));
        if (!persistent) {
            int saved = fail;
            fail = writes = 0;
            assert(!wsa884x_mute_stream(&dai, 0, 0) && writes == 2);
            assert(m.live[0] == 0x3b && m.live[1] == 0x81);
            assert(!wsa884x_mute_stream(&dai, 1, 0) && writes == 4);
            assert(m.live[0] == 0x3a && m.live[1] == 0x80);
            fail = saved;
        }
    } else {
        assert(!ret && !forced && writes == 2);
        assert(m.live[1] == (0x80 | ((fail & 2) && !applied ? mute : !mute)));
    }
}
int main(void)
{
    for (int mute = 0; mute <= 1; mute++) {
        fail = applied = persistent = silent = 0;
        trial(mute);
        for (fail = 1; fail <= 3; fail++) {
            trial(mute);
            applied = 1;
            trial(mute);
            applied = 0;
            persistent = 1;
            trial(mute);
            persistent = 0;
            silent = 1;
            trial(mute);
            silent = 0;
        }
    }
}
"""
