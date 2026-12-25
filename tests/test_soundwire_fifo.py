# SPDX-License-Identifier: MIT
"""Run both sides of the Qualcomm SoundWire read patch against a mock FIFO."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


PATCH = Path(__file__).resolve().parents[1] / 'patches/42-soundwire-qcom-validate-read-retries.patch'


def functions(patched):
    body = PATCH.read_text().split('\n@@', 1)[1]
    code = '\n'.join(line[1:] for line in body.splitlines()
                     if line.startswith((' ', '+' if patched else '-')))
    for name in ('swrm_wait_for_rd_fifo_avail', 'swrm_wait_for_wr_fifo_avail',
                 'qcom_swrm_cmd_fifo_rd_cmd'):
        start = code.index('static int ' + name + '(')
        yield code[start:code.index('\n}', start) + 2]


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class SoundWireFIFO(unittest.TestCase):
    def test_read_retries(self):
        with tempfile.TemporaryDirectory() as work:
            for patched in (False, True):
                with self.subTest(patched=patched):
                    code = '\n'.join([MOCK, *functions(patched), CASES])
                    subprocess.run(['cc', '-std=c11', '-Wall', '-Werror', '-O2',
                                    f'-DPATCHED={int(patched)}', '-x', 'c', '-', '-o', 'fifo'],
                                   input=code, text=True, cwd=work, check=True)
                    subprocess.run(['./fifo'], cwd=work, check=True)


MOCK = r"""
#include <assert.h>
#include <errno.h>
#include <stdint.h>
typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;
enum { SDW_CMD_OK, SDW_CMD_IGNORED, SDW_CMD_FAIL_OTHER };
enum { SWRM_REG_CMD_FIFO_STATUS, SWRM_REG_CMD_FIFO_RD_CMD, SWRM_REG_CMD_FIFO_RD_FIFO_ADDR };
enum { SWRM_CMD_FIFO_CMD = 0x308, SWRM_CMD_FIFO_FLUSH = 1 };
#define SWRM_WR_CMD_FIFO_CNT_MASK 0x1f00u
#define SWRM_RD_CMD_FIFO_CNT_MASK 0x1f0000u
#define SWRM_RD_FIFO_CMD_ID_MASK 0xf00u
#define FIELD_GET(mask,v) (((v) & (mask)) >> __builtin_ctz(mask))
#define SWR_OVERFLOW_RETRY_COUNT 30
#define SWR_MAX_CMD_ID 14
#define MAX_FIFO_RD_RETRY 3
#define dev_err_ratelimited(...) ((void)0)
#define dev_err(...) ((void)0)
#define usleep_range(a,b) ((void)0)
struct qcom_swrm_ctrl {
    u8 rcmd_id;
    u32 wr_fifo_depth, reg_layout[3];
    int (*reg_read)(struct qcom_swrm_ctrl *, int, u32 *);
    int (*reg_write)(struct qcom_swrm_ctrl *, int, int);
};
static u32 swrm_get_packed_reg_val(u8 *id, u8 len, u8 dev, u16 reg) {
    *id = (*id + 1) % 15;
    return (len << 24) | (dev << 20) | (*id << 16) | reg;
}
static struct {
    int writes, flushes, empty, pending, delay, mismatches, occupancy, fail_at, io;
    u8 data, ids[MAX_FIFO_RD_RETRY];
} bus;
static int submit(struct qcom_swrm_ctrl *c, int reg, int value) {
    if (++bus.io == bus.fail_at) return -EIO;
    if (reg == SWRM_CMD_FIFO_CMD) {
        assert(value == SWRM_CMD_FIFO_FLUSH);
        bus.flushes++;
        bus.pending = 0;
    } else {
        assert(reg == SWRM_REG_CMD_FIFO_RD_CMD);
        assert(value == ((1<<24) | (2<<20) | (c->rcmd_id<<16) | 0x3583));
        assert(bus.writes < MAX_FIFO_RD_RETRY);
        bus.ids[bus.writes++] = c->rcmd_id;
        bus.pending = 1;
    }
    return 0;
}
static int fetch(struct qcom_swrm_ctrl *c, int reg, u32 *v) {
    if (++bus.io == bus.fail_at) return -EIO;
    if (reg == SWRM_REG_CMD_FIFO_STATUS) {
        *v = bus.occupancy << 8;
        if (bus.pending) {
            if (bus.writes > 1 && bus.delay > 0) bus.delay--;
            else *v |= 1 << 16;
        }
    } else {
        assert(reg == SWRM_REG_CMD_FIFO_RD_FIFO_ADDR && bus.pending);
        if (bus.delay == -1 || (bus.writes > 1 && bus.delay > 0)) {
            /* Model an empty read returning zero. Hardware response is unknown. */
            bus.empty++;
            *v = 0;
        } else if (bus.writes > 1 && (bus.delay == -3 ||
                   (bus.delay == -2 && bus.writes == 2))) {
            /* A late zero byte from the previous request survives the flush. */
            bus.pending = 0;
            *v = bus.ids[bus.writes - 2] << 8;
        } else {
            bus.pending = 0;
            *v = bus.writes <= bus.mismatches ? 0xfe7 : (c->rcmd_id << 8) | bus.data;
        }
    }
    return 0;
}
"""

CASES = r"""
#include <string.h>
static u8 result;
static int run(int id, int mismatches, int delay, int occupancy, int fail_at, u8 data) {
    struct qcom_swrm_ctrl c = { (id+14)%15, 8, {0,1,2}, fetch, submit };
    memset(&bus, 0, sizeof(bus));
    bus.mismatches=mismatches; bus.delay=delay; bus.occupancy=occupancy;
    bus.fail_at=fail_at; bus.data=data;
    result=0xaa;
    int ret=qcom_swrm_cmd_fifo_rd_cmd(&c,2,0x3583,1,&result);
    for (int i=0; i<bus.writes; i++) {
        int first = id ? id : 1;
        assert(bus.ids[i] == (PATCHED ? (first-1+i)%14+1 : id));
    }
    if (PATCHED) {
        assert(!bus.empty || delay == -1);
        assert(result == (ret ? 0xaa : data));
    }
    return ret;
}
int main(void) {
    for (int id=0; id<15; id++) {
        assert(run(id,1,-2,0,0,0x80)==SDW_CMD_OK);
        assert(result==(PATCHED ? 0x80 : 0) && bus.writes==(PATCHED ? 3 : 2));
        assert(run(id,1,-3,0,0,0x80)==(PATCHED ? SDW_CMD_IGNORED : SDW_CMD_OK));
        assert(result==(PATCHED ? 0xaa : 0));
    }
    assert(run(0,1,1,0,0,0x80)==SDW_CMD_OK);
    assert(result==(PATCHED ? 0x80 : 0) && bus.empty==!PATCHED);
    /* Simulate a flush between the ready check and each data read. */
    assert(run(0,0,-1,0,0,0x80)==(PATCHED ? SDW_CMD_IGNORED : SDW_CMD_OK));
    assert(result==(PATCHED ? 0xaa : 0) && bus.empty==(PATCHED ? 3 : 1));
    assert(run(1,0,0,8,0,1)==(PATCHED ? SDW_CMD_FAIL_OTHER : SDW_CMD_OK));
    assert(bus.writes==!PATCHED);
    assert(run(2,3,0,0,0,1)==SDW_CMD_IGNORED);
    assert(result==(PATCHED ? 0xaa : 0xe7) && bus.flushes==2);
    if (!PATCHED) return 0;
    for (int id=0; id<15; id++) {
        for (int m=0; m<=2; m++) {
            for (int value=0; value<256; value++) {
                assert(run(id,m,0,0,0,value)==SDW_CMD_OK);
                assert(bus.writes==m+1 && bus.flushes==m);
            }
        }
        assert(run(id,1,30,0,0,1)==SDW_CMD_OK);
        assert(run(id,1,31,0,0,1)==SDW_CMD_FAIL_OTHER);
        assert(run(id,0,0,9,0,1)==SDW_CMD_FAIL_OTHER && !bus.writes);
        assert(run(id,2,0,0,0,1)==SDW_CMD_OK);
        int count=bus.io;
        assert(count==14);
        for (int i=1; i<=count; i++)
            assert(run(id,2,0,0,i,1)==SDW_CMD_FAIL_OTHER && bus.io==i);
    }
    return 0;
}
"""
