# SPDX-License-Identifier: MIT
"""Check the PZ13 playback admission function from the review patch."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


PATCH = Path(__file__).resolve().parents[1] / 'patches/63-asoc-wsa884x-check-playback-config.patch'


class SpeakerPreflight(unittest.TestCase):
    @unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
    def test_warm_open(self):
        src = '\n'.join(line[1:] for line in PATCH.read_text().splitlines()
                        if line.startswith((' ', '+')))
        start = src.index('static int wsa884x_pz13_check_config(')
        end = src.index('static int wsa884x_hw_params(', start)
        self.assertLess(src.index('ret = wsa884x_pz13_check_config(', end),
                        src.index('wsa884x->active_ports = 0;', end))
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(['cc', '-std=c11', '-O2', '-Wall', '-Werror', '-x', 'c',
                            '-', '-o', 'preflight'], cwd=work, check=True, text=True,
                           input=MOCK + src[start:end] + CASES)
            subprocess.run(['./preflight'], cwd=work, check=True)


MOCK = r"""
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#define SDW_MAX_DEVICES 11
#define SDW_SLAVE_ATTACHED 1
#define READ_ONCE(v) (v)
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define of_machine_is_compatible(n) board
#define pm_runtime_get_if_in_use(d) (pm > 0 ? ++refs : pm)
#define pm_runtime_put_noidle(d) assert(--refs == 0)
#define mutex_trylock(m) (*(m) ? 0 : (*(m) = 1))
#define mutex_unlock(m) assert((*(m))-- == 1)
struct reg_sequence { unsigned reg, def; };
struct sdw_slave {
    struct { int unique_id; } id;
    int sdw_dev_lock, dev_num, status, probed;
};
struct wsa884x_priv { struct sdw_slave *slave; bool hw_init; };
enum { WSA884X_BUS_ID, WSA884X_BOP2_PROG, WSA884X_CDC_SPK_DSM_A3_0 };
static int board, refs, pm, reads, fault, at;
static int sdw_read_no_pm(struct sdw_slave *s, unsigned reg)
{
    const unsigned order[] = {0, 1, 2, 1, 0};
    int values[] = {s->id.unique_id, 0x66, 0xf3};
    assert(refs == 1 && s->sdw_dev_lock && reads < 5 && reg == order[reads]);
    if (++reads == at) {
        if (fault == 1) return -ENODATA;
        if (fault == 2) return values[reg] ^ 1;
        if (fault == 3) s->dev_num++;
        if (fault == 4) s->status = 0;
    }
    return values[reg];
}
"""

CASES = r"""
int main(void)
{
    const int expected[] = {0, -ENODATA, -EIO, -ESTALE, -ESTALE};
    struct sdw_slave s;
    struct wsa884x_priv w = {&s, true};
    board = pm = 1;
    for (int id = 0; id < 2; ++id)
        for (fault = 0; fault <= 4; ++fault)
            for (at = 1; at <= 5; ++at) {
                s = (struct sdw_slave){{id}, 0, 2-id, SDW_SLAVE_ATTACHED, 1};
                reads = 0;
                assert(wsa884x_pz13_check_config(&w) == expected[fault]);
                assert(reads == (fault ? at : 5) && !refs && !s.sdw_dev_lock);
            }
    reads = 0;
    s.status = SDW_SLAVE_ATTACHED;
    w.hw_init = false;
    assert(wsa884x_pz13_check_config(&w) == -EAGAIN);
    w.hw_init = true;
    s.sdw_dev_lock = 1;
    assert(wsa884x_pz13_check_config(&w) == -EAGAIN && s.sdw_dev_lock);
    s.sdw_dev_lock = 0;
    pm = 0;
    assert(wsa884x_pz13_check_config(&w) == -EAGAIN);
    pm = -EINVAL;
    assert(wsa884x_pz13_check_config(&w) == -EINVAL);
    board = 0;
    assert(!wsa884x_pz13_check_config(&w) && !reads && !refs);
}
"""
