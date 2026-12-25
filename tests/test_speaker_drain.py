# SPDX-License-Identifier: MIT
"""Exercise both versions of the PipeWire drain callbacks without a server."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


PATCH = Path(__file__).resolve().parents[1] / 'userspace/pipewire-1.6.2-async-drain.patch'


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class SpeakerDrain(unittest.TestCase):
    def test_drain(self):
        _, fields, notify, request = PATCH.read_text().split('\n@@ ')
        for fixed in (False, True):
            def source(hunk):
                return '\n'.join(line[1:] for line in hunk.splitlines()[1:]
                                 if line.startswith((' ', '+' if fixed else '-')))

            flags = source(fields).split('unsigned int draining:1;')[1].split('unsigned int drained:1;')[0]
            code = (MOCK.replace('EXTRA_FLAGS', flags)
                    + source(notify)[source(notify).index('static void node_drained'):]
                    + '\n' + source(request).split('SPA_EXPORT')[0] + CASES)
            with self.subTest(fixed=fixed), tempfile.TemporaryDirectory() as work:
                subprocess.run(['cc', '-std=c11', '-Wall', '-Werror', '-O2',
                                f'-DFIXED={int(fixed)}', '-x', 'c', '-', '-o', 'drain'],
                               input=code, text=True, cwd=work, check=True)
                subprocess.run(['./drain'], cwd=work, check=True)


MOCK = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#define pw_log_trace_fp(...) ((void)0)
#define call_drained(s) ((s)->calls++)
enum { SPA_DIRECTION_OUTPUT = 1, SPA_NODE_FLAG_ASYNC = 4, SPA_STATUS_NEED_DATA = 8 };
struct spa_loop;
struct node { bool driving; };
struct io { int status; };
struct stream {
    unsigned int draining:1;
    EXTRA_FLAGS
    unsigned int drained:1;
    int calls, direction;
    struct { int flags; } info;
    struct { struct node *node; } this;
    struct io *io;
};
"""

CASES = r"""
int main(void)
{
    for (int mask = 0; mask < 8; ++mask) {
        struct node node = { .driving = mask & 4 };
        struct io io;
        struct stream s = { .direction = mask & 1, .this.node = &node, .io = &io };
        s.info.flags = (mask & 2) ? SPA_NODE_FLAG_ASYNC : 0;
        for (int round = 0; round < 3; ++round) {
            io.status = 0;
            assert(do_drain(NULL, false, 0, NULL, 0, &s) == 0);
            node_drained(&s);
            assert(s.calls == round && s.draining && !s.drained);
            s.drained = true;
            node_drained(&s);
            if (FIXED && mask == 3) {
                assert(s.calls == round && s.draining && io.status == 0);
                node_drained(&s);
            }
            assert(s.calls == round + 1 && !s.draining && io.status == SPA_STATUS_NEED_DATA);
            node_drained(&s);
            assert(s.calls == round + 1);
        }
    }
}
"""
