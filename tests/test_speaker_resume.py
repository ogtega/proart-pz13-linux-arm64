# SPDX-License-Identifier: MIT
"""Replay SoundWire detach and resume using the actual callbacks in patch 60."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


PATCH = Path(__file__).resolve().parents[1] / 'patches/60-asoc-wsa884x-resume-attached.patch'


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class SpeakerResume(unittest.TestCase):
    def test_detached_resume(self):
        for fixed in (False, True):
            with self.subTest(fixed=fixed), tempfile.TemporaryDirectory() as work:
                body = '\n'.join(line[1:] for line in PATCH.read_text().splitlines()
                                 if line.startswith((' ', '+' if fixed else '-')))
                code = MOCK
                for name in ('update_status', 'runtime_resume'):
                    start = body.index('static int wsa884x_' + name + '(')
                    code += body[start:body.index('\n}', start) + 2] + '\n'
                subprocess.run(['cc', '-std=c11', '-Wall', '-Werror', '-O2',
                                f'-DFIXED={int(fixed)}', '-x', 'c', '-', '-o', 'resume'],
                               input=code + CASES, text=True, cwd=work, check=True)
                subprocess.run(['./resume'], cwd=work, check=True)


MOCK = r"""
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#define SDW_MAX_DEVICES 11
#define READ_ONCE(x) (x)
#define dev_info(...) ((void)0)
#define dev_dbg(...) ((void)0)
#define dev_err(...) ((void)0)
#define dev_get_drvdata(d) ((d)->wsa)
#define dev_get_regmap(d, n) ((d)->wsa->regmap)
#define mutex_trylock(p) (*(p) ? 0 : (*(p) = 1))
#define mutex_unlock(p) do { assert(*(p)); *(p) = 0; } while (0)
#define regcache_cache_only(m, v) ((m)->cached = (v))
#define regcache_mark_dirty(m) ((m)->dirty = true)
#define wsa884x_init(w) ((w)->hw_init = true)
enum sdw_slave_status { SDW_SLAVE_UNATTACHED, SDW_SLAVE_ATTACHED, SDW_SLAVE_ALERT };
struct device { struct wsa884x_priv *wsa; };
struct sdw_slave {
    struct device dev;
    enum sdw_slave_status status;
    int dev_num, probed, sdw_dev_lock;
};
struct regmap { bool cached, dirty, restored; int syncs; };
struct wsa884x_priv { struct sdw_slave *slave; struct regmap *regmap; bool hw_init; };
static struct sdw_slave s;
static int error, detach, renumber;
static int regcache_sync(struct regmap *m)
{
    assert(!m->cached && (!FIXED || s.sdw_dev_lock));
    ++m->syncs;
    if (detach) s.status = SDW_SLAVE_UNATTACHED;
    if (renumber) ++s.dev_num;
    /* A detached bus may silently discard a write to a cached register. */
    if (m->dirty && !error && s.status == SDW_SLAVE_ATTACHED)
        m->restored = true;
    if (!error) m->dirty = false;
    return error;
}
"""

CASES = r"""
static int notify(enum sdw_slave_status status)
{
    assert(!s.sdw_dev_lock);
    s.sdw_dev_lock = 1;
    s.status = status;
    int rc = wsa884x_update_status(&s, status);
    s.sdw_dev_lock = 0;
    return rc;
}
int main(void)
{
    struct regmap m = {0};
    struct wsa884x_priv w = { &s, &m, true };
    s.dev.wsa = &w;
    s.probed = s.dev_num = 1;
    /* Image74 reported UNATTACHED twice before resume, then ATTACHED. */
    assert(!notify(SDW_SLAVE_UNATTACHED));
    assert(!notify(SDW_SLAVE_UNATTACHED) && !w.hw_init && m.cached && m.dirty);
    int rc = wsa884x_runtime_resume(&s.dev);
    assert(!m.restored);
    if (!FIXED) {
        assert(!rc && m.syncs == 1 && !m.cached && !m.dirty);
        assert(!notify(SDW_SLAVE_ATTACHED) && w.hw_init && !m.restored);
        return 0;
    }
    assert(rc == -EAGAIN);
    assert(!notify(SDW_SLAVE_ATTACHED) && w.hw_init && m.restored);
    assert(!wsa884x_runtime_resume(&s.dev) && m.syncs == 2);
    m.syncs = 0;
    assert(!notify(SDW_SLAVE_UNATTACHED));
    s.status = SDW_SLAVE_ATTACHED;
    assert(wsa884x_runtime_resume(&s.dev) == -EAGAIN);
    assert(m.syncs == 0 && m.cached && m.dirty);
    error = -EIO;
    assert(notify(SDW_SLAVE_ATTACHED) == -EIO && !w.hw_init && m.cached && m.dirty);
    error = 0;
    assert(!notify(SDW_SLAVE_ATTACHED) && w.hw_init);
    m.cached = m.dirty = true;
    s.sdw_dev_lock = 1;
    assert(wsa884x_runtime_resume(&s.dev) == -EAGAIN && s.sdw_dev_lock);
    s.sdw_dev_lock = s.probed = 0;
    assert(wsa884x_runtime_resume(&s.dev) == -EAGAIN);
    s.probed = 1;
    s.dev_num = 0;
    assert(wsa884x_runtime_resume(&s.dev) == -EAGAIN);
    s.dev_num = SDW_MAX_DEVICES + 1;
    assert(wsa884x_runtime_resume(&s.dev) == -EAGAIN);
    s.dev_num = 2;
    s.status = SDW_SLAVE_ALERT;
    assert(wsa884x_runtime_resume(&s.dev) == -EAGAIN);
    assert(m.syncs == 2 && m.cached && m.dirty);
    s.status = SDW_SLAVE_ATTACHED;
    renumber = 1;
    assert(wsa884x_runtime_resume(&s.dev) == -EAGAIN && m.cached && m.dirty);
    renumber = 0;
    detach = 1;
    assert(wsa884x_runtime_resume(&s.dev) == -EAGAIN && m.cached && m.dirty);
    detach = 0;
    s.status = SDW_SLAVE_ATTACHED;
    error = -EIO;
    assert(wsa884x_runtime_resume(&s.dev) == -EIO && m.cached && m.dirty);
    error = 0;
    assert(!wsa884x_runtime_resume(&s.dev) && !m.cached && !m.dirty);
    assert(m.syncs == 6 && !s.sdw_dev_lock);
}
"""
