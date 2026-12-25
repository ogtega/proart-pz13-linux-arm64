# SPDX-License-Identifier: MIT
"""Exercise the SoundWire and codec observers in review patches 45–48 and 61."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


def body(number, fixed):
    patch, = (Path(__file__).resolve().parents[1] / 'patches').glob(f'{number}-*.patch')
    diff = patch.read_text().split('\n@@ ', 1)[1]
    return '\n'.join(line[1:] for line in diff.splitlines()[1:]
                     if line.startswith((' ', '+' if fixed else '-')))


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class SoundWireObservation(unittest.TestCase):
    def test_reattach(self):
        hunk = body(61, True)
        decl = hunk[hunk.index('u32 cached'):hunk.index('for (i =')]
        ack = hunk[hunk.index('observe ='):hunk.index('} while (intr_sts_masked)')]
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(['cc', '-std=c11', '-Wall', '-Werror', '-O2', '-x', 'c', '-', '-o', 'irq'],
                           input=REATTACH.replace('/* ACK */', decl + ack), text=True,
                           cwd=work, check=True)
            subprocess.run(['./irq'], cwd=work, check=True)

    def test_temperature(self):
        for fixed in (False, True):
            with self.subTest(fixed=fixed), tempfile.TemporaryDirectory() as work:
                subprocess.run(['cc', '-std=gnu11', '-Wall', '-Werror', '-O2', f'-DFIXED={int(fixed)}',
                                '-x', 'c', '-', '-o', 'temp'], cwd=work, check=True, text=True,
                               input=TEMPERATURE.replace('/* READER */', body(48, fixed)))
                subprocess.run(['./temp'], cwd=work, check=True)

    def test_active_readback(self):
        code = body(47, True)
        show = code[code.index('static int wsa884x_active_show'):code.index('DEFINE_SHOW_ATTRIBUTE')]
        self.assertIn('debugfs_create_file("active_readback", 0400, comp->debugfs_root', code)
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(['cc', '-std=gnu11', '-Wall', '-Werror', '-O2', '-x', 'c', '-', '-o', 'readback'],
                           input=READBACK.replace('/* SHOW */', show), text=True, cwd=work, check=True)
            subprocess.run(['./readback'], cwd=work, check=True)

    def test_dump_and_irq(self):
        for fixed in (False, True):
            with self.subTest(fixed=fixed), tempfile.TemporaryDirectory() as work:
                dump = body(45, fixed)
                irq = body(46, fixed)
                walk = dump[dump.index('for (reg ='):dump.index('pm_runtime_mark_last_busy')]
                masks = irq[irq.index('#define'):irq.index('#define SWRM_V1_3_INTERRUPT_MASK_ADDR')]
                init = irq[irq.index('ctrl->intr_mask ='):irq.index('/* Mask soundwire')]
                enable = irq[irq.index('/* enable CPU'):irq.index('/* Set IRQ')]
                code = MOCK + masks + CASES.replace('/* WALK */', walk).replace('/* INIT */', init + enable)
                subprocess.run(['cc', '-std=c11', '-Wall', '-Werror', '-O2', f'-DFIXED={int(fixed)}',
                                '-x', 'c', '-', '-o', 'observe'], input=code, text=True, cwd=work,
                               check=True)
                subprocess.run(['./observe'], cwd=work, check=True)


REATTACH = r"""
#include <assert.h>
#include <stdbool.h>
typedef unsigned u32;
#define SWRM_INTERRUPT_STATUS_NEW_SLAVE_ATTACHED 2
#define SWRM_INTERRUPT_STATUS_CHANGE_ENUM_SLAVE_STATUS 4
#define SWRM_INTERRUPT_STATUS_MASTER_CLASH_DET 8
#define SWRM_REG_INTERRUPT_CLEAR 0
#define SWRM_REG_INTERRUPT_STATUS 1
#define SWRM_MCP_SLV_STATUS 0x1090
#define READ_ONCE(v) (v)
#define dev_info_ratelimited(dev,fmt,irq,c,l,p) do { \
    assert((irq)==initial && (c)==0 && (l)==20 && (p)==pending); logged++; \
} while (0)
struct bus {
    int (*reg_read)(struct bus *, int, u32 *);
    void (*reg_write)(struct bus *, int, u32);
    u32 reg_layout[2], slave_status, intr_mask;
};
static unsigned initial, pending, stage, logged;
static void clear(struct bus *b, int reg, u32 v) {
    assert(!stage++ && reg==0 && v==initial);
}
static int status(struct bus *b, int reg, u32 *v) {
    assert(stage++==1 && reg==1);
    *v=pending;
    return 0;
}
static int qcom_swrm_cpu_reg_read(struct bus *b, int reg, u32 *v) {
    if (reg==SWRM_MCP_SLV_STATUS) {
        assert(stage==1 && !logged);
        *v=20;
        return 0;
    }
    return status(b,reg,v);
}
int main(void) {
    for (int mmio=0;mmio<=1;mmio++)
    for (initial=1;initial<16;initial++)
    for (pending=0;pending<=4;pending+=2) {
        struct bus b={mmio?qcom_swrm_cpu_reg_read:status,clear,{0,1},0,15}, *ctrl=&b;
        u32 intr_sts=initial, intr_sts_masked=initial;
        stage=logged=0;
        /* ACK */
        assert(stage==2 && intr_sts_masked==pending && !b.slave_status);
        assert(logged==(mmio && (initial&14)));
    }
}
"""


MOCK = r"""
#include <assert.h>
#include <stdio.h>
#define SWRM_V1_3_CMD_FIFO_RD_FIFO_ADDR 0x318
#define SWRM_V2_0_CMD_FIFO_RD_FIFO_ADDR 0x5040
#define SWRM_V2_REG_EE_STRIDE 0x1000
#define SWRM_VERSION_2_0_0 0x02000000
#define SWRM_INTERRUPT_STATUS_RMSK 0x1ffff
#define SWRM_REG_INTERRUPT_CPU_EN 0
#define BIT(n) (1u << (n))
struct bus {
    int max_reg, version, reg_layout[1], fifo, pending, empty, ports, reads;
    unsigned intr_mask, cpu;
    void (*reg_read)(struct bus *, int, int *);
    void (*reg_write)(struct bus *, int, unsigned);
};
static void fetch(struct bus *b, int reg, int *value)
{
    b->reads++;
    *value = 0;
    if (reg == b->fifo) {
        if (!b->pending) b->empty++;
        *value = b->pending;
        b->pending = 0;
    }
    if (reg == 0x104c || reg == 0x1a24 || reg == 0x1b24) b->ports++;
}
static void enable(struct bus *b, int reg, unsigned value)
{
    assert(reg == 0x5004);
    b->cpu = value;
}
#define seq_printf(file, ...) (bytes += snprintf(NULL, 0, __VA_ARGS__))
"""

CASES = r"""
static void dump(int fifo, int reply)
{
    int v2 = fifo != 0x318;
    struct bus b = {.max_reg=v2 ? 0x50ac : 0x1740, .fifo=fifo, .pending=reply, .reg_read=fetch};
    struct bus *ctrl = &b;
    int reg, reg_val, bytes, passes = 0;
    /* Model one seq_file record, with a 4 KiB initial buffer. */
    for (int size = 4096; ; size *= 2) {
        bytes = 0;
        passes++;
        /* WALK */
        if (bytes < size) break;
    }
    assert(passes == (v2 ? 6 : 4));
    assert(b.ports == passes * (v2 ? 3 : 1));
    assert(b.reads == passes * (1 + b.max_reg/4 - FIXED * (v2 ? 3 : 1)));
    assert(b.pending == (FIXED ? reply : 0));
    assert(b.empty == (FIXED ? 0 : passes - !!reply));
}
static void interrupts(int version)
{
    struct bus b = {.version=version, .reg_layout={0x5004}, .reg_write=enable};
    struct bus *ctrl = &b;
    /* INIT */
    unsigned seen = 0;
    for (int i = 0; i < SWRM_INTERRUPT_MAX; i++)
        seen |= b.cpu & b.intr_mask & BIT(i);
    unsigned wanted = 0x1ffff;
    if (FIXED && version == 0x02000000) wanted |= BIT(19);
    assert(seen == wanted && b.cpu == wanted && b.intr_mask == wanted);
}
int main(void)
{
    for (int i = 0; i < 2; i++) {
        dump(0x318, i);
        dump(0x4040, i);
        dump(0x5040, i);
    }
    interrupts(0x01070000);
    interrupts(0x02000000);
    interrupts(0x03010000);
}
"""

READBACK = r"""
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define READ_ONCE(a) (a)
#define SDW_MAX_DEVICES 11
#define SDW_SLAVE_ATTACHED 1
#define WSA884X_PA_FSM_EN_GLOBAL_PA_EN_MASK 1
enum { WSA884X_BUS_ID, WSA884X_PA_FSM_EN, WSA884X_DRE_CTL_1,
       WSA884X_BOP2_PROG, WSA884X_CDC_SPK_DSM_A3_0, WSA884X_PDM_WD_CTL };
struct sdw_slave {
    int sdw_dev_lock, probed, status;
    unsigned dev_num;
    struct { unsigned unique_id; } id;
};
struct wsa884x_priv {
    struct sdw_slave *slave;
    int sp_lock, hw_init, pa_on;
    int *dev;
    unsigned *regmap;
};
struct seq_file { void *private; char line[96]; };
#define seq_printf(s,...) snprintf((s)->line,sizeof((s)->line),__VA_ARGS__)
static int pm_runtime_get_if_in_use(int *n) { return *n > 0 ? ++*n : *n; }
static void __pm_runtime_put_autosuspend(int *n) { assert(*n==2); --*n; }
static int mutex_trylock(int *n) { return *n ? 0 : ++*n; }
static void mutex_unlock(int *n) { assert(*n==1); --*n; }

static struct sdw_slave slave;
static int reads, fault, at;
static int regmap_read_bypassed(unsigned *map, unsigned reg, unsigned *val)
{
    static const int order[]={0,1,2,5,3,4,5,2,1,0};
    assert(slave.sdw_dev_lock && reads<10 && order[reads]==reg);
    *val=map[reg];
    if (++reads==at) {
        if (fault==1) return -EIO;
        if (fault==2) slave.status=0;
        if (fault==3) slave.dev_num++;
        if (fault==4) *val^=1;
        if (fault==5) map[WSA884X_DRE_CTL_1]^=2;
        if (fault==6) map[WSA884X_PDM_WD_CTL]^=1;
    }
    return 0;
}
/* SHOW */
static int trial(int mode, int step, int gate, unsigned side)
{
    unsigned data[]={side,1,0x3b,0x66,0xf3,gate==10?0:1};
    int refs=gate==1?0:gate==2?-EINVAL:1;
    int saved=refs;
    slave=(struct sdw_slave){gate==3,gate!=5,1,gate==8?0:gate==9?12:2-side,{side}};
    struct wsa884x_priv w={&slave,gate==4,gate!=6,gate!=7,&refs,data};
    struct seq_file s={.private=&w};
    fault=mode; at=step; reads=0;
    int rc=wsa884x_active_show(&s,NULL);
    assert(refs==saved && w.sp_lock==(gate==4) && slave.sdw_dev_lock==(gate==3));
    if (rc) {
        assert(!s.line[0] && reads==(mode>=5?10:step));
    } else {
        char want[96];
        snprintf(want,sizeof(want),"id=%u num=%u pa=01 dre=3b bop=66 dsm=f3 wd=%02x\n",
                 side,2-side,data[5]);
        assert(reads==10 && !strcmp(s.line,want));
    }
    return rc;
}
int main(void)
{
    for (unsigned i=0;i<2;i++) {
        assert(!trial(0,0,0,i));
        assert(!trial(0,0,10,i)); /* Report an unarmed watchdog unchanged. */
        for (int g=1;g<=9;g++) assert(trial(0,0,g,i)<0);
        for (int n=1;n<=10;n++) {
            assert(trial(1,n,0,i)==-EIO);
            assert(trial(2,n,0,i)==-ESTALE);
            assert(trial(3,n,0,i)==-ESTALE);
        }
        assert(trial(4,1,0,i)==-ESTALE && trial(4,10,0,i)==-ESTALE);
        assert(trial(4,2,0,i)==-ENODATA && trial(4,9,0,i)==-ENODATA);
        for (int n=3;n<8;n++) assert(trial(5,n,0,i)==-ESTALE);
        for (int n=4;n<7;n++) assert(trial(6,n,0,i)==-ESTALE);
    }
}
"""


TEMPERATURE = r"""
#include <assert.h>
#include <errno.h>
enum {
    WSA884X_PA_FSM_STA0, WSA884X_PA_FSM_EN, WSA884X_PA_FSM_BYP0, WSA884X_TADC_VALUE_CTL,
    WSA884X_TEMP_DIN_MSB, WSA884X_TEMP_DIN_LSB, WSA884X_OTP_REG_1, WSA884X_OTP_REG_2,
    WSA884X_OTP_REG_3, WSA884X_OTP_REG_4
};
#define WSA884X_PA_FSM_EN_GLOBAL_PA_EN_MASK 1
#define WSA884X_TADC_VALUE_CTL_TEMP_VALUE_RD_EN_MASK 1
#define WSA884X_PA_FSM_BYP0_DC_CAL_EN_MASK 1
#define WSA884X_PA_FSM_BYP0_CLK_WD_EN_MASK 2
#define WSA884X_PA_FSM_BYP0_BG_EN_MASK 4
#define WSA884X_PA_FSM_BYP0_D_UNMUTE_MASK 32
#define WSA884X_PA_FSM_BYP0_SPKR_PROT_EN_MASK 64
#define WSA884X_PA_FSM_BYP0_TSADC_EN_MASK 128
#define WSA884X_T1_TEMP (-10L)
#define WSA884X_T2_TEMP 150L
#define WSA884X_LOW_TEMP_THRESHOLD 5
#define WSA884X_HIGH_TEMP_THRESHOLD 45
#define FIELD_PREP(mask, v) (v)
#define guard(mutex) (void)
#define dev_dbg(...) ((void)0)
struct wsa884x_priv { int dev, sp_lock, pa_on, temperature; unsigned *regmap; };
static int refs, calls, writes, fault, pm_error, persistent, warnings, drop;
#define dev_err_ratelimited(...) ((void)++warnings)
#define pm_runtime_resume_and_get(d) (pm_error ? -EIO : ++refs)
#define pm_runtime_put_autosuspend(d) assert(--refs == 0)
static int fetch(unsigned *map, int reg, unsigned *value, int direct)
{
    assert(refs == 1 && (reg >= WSA884X_PA_FSM_EN && reg <= WSA884X_TADC_VALUE_CTL) == direct);
    if (++calls == fault) return -ETIMEDOUT;
    *value = map[reg];
    return 0;
}
#define regmap_read(m,r,v) fetch(m,r,v,0)
#define regmap_read_bypassed(m,r,v) fetch(m,r,v,1)
static int regmap_update_bits(unsigned *map, int r, unsigned mask, unsigned value)
{
    assert(refs == 1);
    assert(r == WSA884X_PA_FSM_BYP0 ? mask == 0xe7 : r == WSA884X_TADC_VALUE_CTL && mask == 1);
    writes++;
    if (++calls == fault) return -ETIMEDOUT;
    if (writes == drop) return 0;
    map[r] = (map[r] & ~mask) | (value & mask);
    return 0;
}
#if FIXED
static int regmap_write_bits(unsigned *map, int r, unsigned mask, unsigned value)
{
    assert((r == WSA884X_TADC_VALUE_CTL && value == 1) ||
           (r == WSA884X_PA_FSM_BYP0 && value == 0));
    if (persistent) return -EIO;
    return regmap_update_bits(map,r,mask,value);
}
#endif
/* READER */
int main(void)
{
    unsigned map[] = {0,0,0,3,88,64,80,0,120,0};
    struct wsa884x_priv w = {.regmap=map, .pa_on=1};
    long t = -1;
    assert(wsa884x_get_temp(&w,&t) == (FIXED ? -ENODATA : 0));
    assert(t == (FIXED ? -1 : 0) && !calls && !refs);
    w.pa_on = 0;
    pm_error = 1;
    assert(wsa884x_get_temp(&w,&t) == -EIO && !calls && !refs);
    pm_error = 0;
    for (int r=0;r<=1;r++) {
        calls = writes = 0;
        map[r] = 1;
        assert(wsa884x_get_temp(&w,&t) == (FIXED ? -EBUSY : 0));
        assert(!refs && writes == (FIXED ? 0 : 4));
        map[r] = 0;
    }
    calls = writes = 0;
    assert(!wsa884x_get_temp(&w,&t) && t == 23000 && !refs && writes == 4);
    int count = calls;
    assert(count == (FIXED ? 16 : 10));
    for (fault=1;fault<=count;fault++) {
        calls = writes = 0;
        w.temperature = 30;
        t = -1;
        int ret = wsa884x_get_temp(&w,&t);
        assert(!refs);
        if (FIXED) {
            assert(ret == -ETIMEDOUT && t == -1 && w.temperature == 30);
            int retry = fault == 9 || fault == 10 || fault == 15 || fault == 16;
            assert(writes == (fault <= 2 ? 0 : fault <= 4 ? 2 : 4 + retry));
            assert(map[2] == 0 && map[3] == 3 && !warnings);
            if (retry) {
                persistent = 1;
                calls = 0;
                assert(wsa884x_get_temp(&w,&t) == -ETIMEDOUT && !refs && warnings == 1);
                assert(map[2] == (fault == 15 ? 0xe7 : 0));
                assert(map[3] == (fault == 9 ? 2 : 3));
                persistent = warnings = 0;
            }
        } else if (fault == 4) {
            assert(!ret && t == 22000);
        }
        map[2] = 0;
        map[3] = 3;
    }
    fault = 0;
    for (drop=1;drop<=4;drop++) {
        calls = writes = 0;
        t = -1;
        assert(wsa884x_get_temp(&w,&t) == (FIXED ? -EIO : 0));
        assert(!refs);
        if (FIXED) assert(t == -1 && map[2] == 0 && map[3] == 3);
        map[2] = 0;
        map[3] = 3;
    }
    w.pa_on = 1;
    calls = 0;
    assert(!wsa884x_get_temp(&w,&t) && !calls && !refs && t == w.temperature * 1000L);
}
"""
