# SPDX-License-Identifier: MIT
"""Exercise the patched idle helper with mock EL1 timer registers."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


PATCH = Path(__file__).resolve().parents[1] / 'kernel/patches/pz13-next-20261014.patch'


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class PsciTimer(unittest.TestCase):
    def test_stopped_timer_restored(self):
        patch = PATCH.read_text()
        start = patch.index('+static __always_inline int psci_system_idle(')
        end = patch.index('\n+}\n', start) + 3
        helper = '\n'.join(line[1:] for line in patch[start:end].splitlines())
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(['cc', '-std=c11', '-Wall', '-Werror', '-x', 'c',
                            '-', '-o', 'timer'], input=MOCK + helper + CASES,
                           text=True, cwd=work, check=True)
            subprocess.run(['./timer'], cwd=work, check=True)


MOCK = """
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
typedef uint64_t u64;
typedef uint32_t u32;
#define CONFIG_ARM64 1
#ifndef __always_inline
#define __always_inline inline
#endif
#define ARCH_TIMER_CTRL_ENABLE 1
#define BIT_ULL(n) (1ULL << (n))
#define read_sysreg(reg) (reg)
#define write_sysreg(val, reg) do { (reg) = (val); writes++; } while (0)
#define isb() ((void)0)
#define __arch_counter_get_cntvct() now
static bool pz13_el1, borrow;
static u64 cntv_ctl_el0, cntv_cval_el0, now;
static int writes, calls, rc;

static int psci_cpu_suspend_enter(u32 state)
{
    calls++;
    assert(state == 7 && writes == (borrow ? 2 : 0));
    if (borrow) {
        assert(cntv_ctl_el0 == 1);
        assert(cntv_cval_el0 == now + BIT_ULL(44));
    }
    return rc;
}
"""

CASES = """
int main(void)
{
    for (int board = 0; board <= 1; board++)
    for (int sleep = 0; sleep <= 1; sleep++)
    for (u32 ctl = 0; ctl < 8; ctl++)
    for (int wrap = 0; wrap <= 1; wrap++)
    for (rc = -1; rc <= 0; rc++) {
        pz13_el1 = board;
        borrow = board && sleep && !ctl;
        now = wrap ? UINT64_MAX - 4 : 100;
        cntv_ctl_el0 = ctl;
        cntv_cval_el0 = 1234;
        writes = 0;
        assert(psci_system_idle(7, sleep) == rc);
        assert(writes == (borrow ? 4 : 0));
        assert(cntv_ctl_el0 == ctl && cntv_cval_el0 == 1234);
    }
    assert(calls == 128);
}
"""
