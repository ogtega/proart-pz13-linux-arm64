# SPDX-License-Identifier: MIT
"""Check the five clock error branches in review patch 43 with a fake provider."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


PATCH = Path(__file__).resolve().parents[1] / 'patches/43-soundwire-qcom-check-interface-clock.patch'


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class SoundWireClock(unittest.TestCase):
    def test_clock_errors(self):
        hunks = PATCH.read_text().split('\n@@ ')[1:]
        for patched in (False, True):
            with self.subTest(patched=patched), tempfile.TemporaryDirectory() as work:
                wake, irq, probe, request, resume = [
                    '\n'.join(line[1:] for line in hunk.splitlines()[1:]
                              if line.startswith((' ', '+' if patched else '-')))
                    for hunk in hunks]
                # Retain the statements up to the first controller access.
                code = MOCK + '''
static int irq(void) {
''' + irq[irq.index('int ret'):irq.index('ctrl->reg_read')] + '''
    reached++;
    return ret;
}
static int probe(int wake_error) {
    int ret;
''' + probe.split('}', 1)[1].split('ctrl->dev =')[0] + '''
    reached++;
    ret = wake_error;
''' + request[request.index('if (ret)'):request.rindex('}')] + '''
    return 0;
err_clk:
    releases++;
err_init:
    return ret;
}
static int resume(void) {
    int ret;
''' + resume[:resume.index('if (ctrl->clock_stop')] + '''
    reached++;
    return 0;
}
static int wake(int ret) {
''' + wake[wake.index('pm_runtime_put_noidle'):wake.index('}')] + '''
}
''' + CASES
                subprocess.run(['cc', '-std=c11', '-Wall', '-Werror', '-Wno-unused-label',
                                f'-DFIXED={int(patched)}', '-x', 'c', '-', '-o', 'clock'],
                               input=code, text=True, cwd=work, check=True)
                subprocess.run(['./clock'], cwd=work, check=True)


MOCK = """
#include <assert.h>
#include <errno.h>
enum { IRQ_NONE, IRQ_HANDLED };
static int error, reached, releases, requests;
static int prepare(void) { requests++; return error; }
#define clk_prepare_enable(clk) prepare()
#define dev_err_probe(dev, err, ...) (err)
#define dev_err_ratelimited(...)
#define dev_info(dev, fmt, result) ((void)(result))
#define dev_err(...)
#define pm_runtime_put_noidle(dev) releases++
"""

CASES = """
int main(void)
{
    for (int i = 0; i < 2; i++) {
        error = i ? -ETIMEDOUT : -EIO;
        requests = reached = 0;
        assert(irq() == (FIXED ? IRQ_NONE : IRQ_HANDLED));
        assert(probe(0) == (FIXED ? error : 0));
        assert(resume() == (FIXED ? error : 0));
        assert(requests == 3 && reached == (FIXED ? 0 : 3) && !releases);
    }
    error = reached = 0;
    assert(irq() == IRQ_HANDLED && !probe(0) && !resume());
    assert(reached == 3 && !releases);
    assert(probe(-EBUSY) == -EBUSY && releases == FIXED);
    assert(wake(-EIO) == (FIXED ? IRQ_HANDLED : -EIO) && releases == FIXED + 1);
}
"""
