# SPDX-License-Identifier: MIT
"""Replay coalesced presence changes through the complete IRQ handler in RFC 62."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


PATCH = Path(__file__).resolve().parents[1] / 'patches/62-soundwire-qcom-rescan-presence.patch'


def functions(fixed):
    lines = PATCH.read_text().split('\n@@ ', 1)[1].splitlines()[1:]
    src = '\n'.join(line[1:] for line in lines if line.startswith((' ', '+' if fixed else '-')))
    first = src.index('static void qcom_swrm_')
    last = src.index('static void qcom_swrm_set_slave_dev_num')
    irq = src.index('static void qcom_swrm_check_status' if fixed else 'static irqreturn_t qcom_swrm_irq_handler')
    enum = src.index('static int qcom_swrm_enumerate(')
    return src[first:last] + src[irq:], src[enum:src.index('\n}', enum)+2]


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class Rescan(unittest.TestCase):
    def run_cases(self, index, mock, cases):
        for fixed in (False, True):
            with self.subTest(fixed=fixed), tempfile.TemporaryDirectory() as work:
                subprocess.run(['cc', '-std=c11', '-O2', '-Wall', '-Werror', '-x', 'c',
                                f'-DFIXED={int(fixed)}', '-', '-o', 'irq'], cwd=work,
                               input=mock + functions(fixed)[index] + cases, text=True, check=True)
                subprocess.run(['./irq'], cwd=work, check=True, timeout=5)

    def test_irq_clear(self):
        self.run_cases(0, MOCK, CASES)

    def test_slot_owner(self):
        self.run_cases(1, BUS, OWNERS)


MOCK = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
typedef uint32_t u32;
typedef int irqreturn_t;
#define BIT(n) (1u << (n))
#define GENMASK(h,l) ((UINT32_MAX >> (31-(h))) & (UINT32_MAX << (l)))
#define IRQ_HANDLED 1
#define IRQ_NONE 0
#define SDW_MAX_DEVICES 11
#define SDW_CMD_OK 0
#define SDW_SLAVE_UNATTACHED 0
#define SDW_SLAVE_ATTACHED 1
#define SWRM_MCP_SLV_STATUS_MASK 3
#define SWRM_MCP_SLV_STATUS 0x1090
#define SWRM_CMD_FIFO_CMD 0x308
#define SWRM_INTERRUPT_MAX 17
#define SWRM_INTERRUPT_STATUS_SLAVE_PEND_IRQ BIT(0)
#define SWRM_INTERRUPT_STATUS_NEW_SLAVE_ATTACHED BIT(1)
#define SWRM_INTERRUPT_STATUS_CHANGE_ENUM_SLAVE_STATUS BIT(2)
#define SWRM_INTERRUPT_STATUS_MASTER_CLASH_DET BIT(3)
#define SWRM_INTERRUPT_STATUS_RD_FIFO_OVERFLOW BIT(4)
#define SWRM_INTERRUPT_STATUS_RD_FIFO_UNDERFLOW BIT(5)
#define SWRM_INTERRUPT_STATUS_WR_CMD_FIFO_OVERFLOW BIT(6)
#define SWRM_INTERRUPT_STATUS_CMD_ERROR BIT(7)
#define SWRM_INTERRUPT_STATUS_DOUT_PORT_COLLISION BIT(8)
#define SWRM_INTERRUPT_STATUS_READ_EN_RD_VALID_MISMATCH BIT(9)
#define SWRM_INTERRUPT_STATUS_SPECIAL_CMD_ID_FINISHED BIT(10)
#define SWRM_INTERRUPT_STATUS_BUS_RESET_FINISHED_V2 BIT(13)
#define SWRM_INTERRUPT_STATUS_CLK_STOP_FINISHED_V2 BIT(14)
#define SWRM_INTERRUPT_STATUS_EXT_CLK_STOP_WAKEUP BIT(16)
#define SWRM_INTERRUPT_STATUS_CMD_IGNORED_AND_EXEC_CONTINUED BIT(19)
#define dev_dbg(...) ((void)0)
#define dev_dbg_ratelimited(...) ((void)0)
#define dev_err(...) ((void)0)
#define dev_err_ratelimited(...) ((void)0)
#define clk_prepare_enable(...) ((void)0)
#define clk_disable_unprepare(...) ((void)0)
#define complete(...) ((void)0)
#define usleep_range(...) ((void)0)
#define qcom_swrm_get_alert_slave_dev_num(c) (-1)
#define qcom_swrm_enumerate(...) do { enumerations++; event(6); } while (0)
#define of_machine_is_compatible(name) board
static bool board=true;
#define sdw_handle_slave_status(bus,status) receive(status)
enum { SWRM_REG_INTERRUPT_STATUS, SWRM_REG_INTERRUPT_CLEAR,
       SWRM_REG_INTERRUPT_CPU_EN, SWRM_REG_CMD_FIFO_STATUS };
struct qcom_swrm_ctrl {
    int (*reg_read)(struct qcom_swrm_ctrl *, int, u32 *);
    int (*reg_write)(struct qcom_swrm_ctrl *, int, int);
    u32 reg_layout[4], intr_mask, slave_status, status[12];
};
static u32 pending, live, seen, sampled, destination, reported_absent;
static int reads, acks, enumerations, reports, stage, added, reassert, repeat;
static void event(int step)
{
    if (step != stage || live == destination) return;
    live = destination;
    pending |= added;
}
static void receive(u32 *s)
{
    seen = 0;
    for (int i=1; i<=11; i++) seen |= s[i] << (2*i);
    reported_absent |= seen & ~live;
    reports++;
    event(3);
    if (repeat && reports == 2 && (!reassert || repeat==2)) {
        assert(seen==20);
        live=0;
        pending |= 4;
    }
}
static int qcom_swrm_cpu_reg_read(struct qcom_swrm_ctrl *p, int reg, u32 *v)
{
    assert(++reads < 50);
    if (reg == SWRM_MCP_SLV_STATUS) {
        *v=live;
        event(2);
    } else {
        assert(reg == SWRM_REG_INTERRUPT_STATUS);
        sampled=*v=pending;
        event(1);
    }
    return 0;
}
static int bridge(struct qcom_swrm_ctrl *p, int reg, u32 *v)
{
    return qcom_swrm_cpu_reg_read(p, reg, v);
}
static int wr(struct qcom_swrm_ctrl *p, int reg, int bits)
{
    if (reg == SWRM_REG_INTERRUPT_CPU_EN) return 0;
    assert(reg == SWRM_REG_INTERRUPT_CLEAR && bits && bits == sampled);
    acks++;
    event(4);
    pending &= ~bits;
    if (reassert && live != seen) pending |= 4;
    event(5);
    if (repeat==1 && reassert && acks==2) {
        /* The next disconnect follows delivery of the reasserted IRQ. */
        live=0;
        pending |= 4;
    }
    return 0;
}
"""

CASES = r"""
static struct qcom_swrm_ctrl run(u32 old, u32 start, u32 end, u32 irq, bool mmio)
{
    struct qcom_swrm_ctrl c={mmio ? qcom_swrm_cpu_reg_read : bridge,wr,{0,1,2,3},14,old};
    live=start;
    seen=old;
    destination=end;
    pending=irq;
    reads=acks=reports=enumerations=reported_absent=0;
    assert(qcom_swrm_irq_handler(0,&c)==IRQ_HANDLED);
    assert(!pending && c.slave_status==seen && reports==enumerations);
    return c;
}
int main(void)
{
    struct qcom_swrm_ctrl c={.reg_read=qcom_swrm_cpu_reg_read};
    live=20;
    qcom_swrm_get_device_status(&c);
    assert(c.status[1]==1 && c.status[2]==1 && c.slave_status==20);
    for (int reverse=0; reverse<=1; reverse++) {
        int misses=0, cases=0;
        for (int clash=0; clash<=8; clash+=8)
        for (reassert=0; reassert<=1; reassert++)
        for (added=0; added<=6; added+=2)
        for (stage=0; stage<=5; stage++) {
            if (!added && stage) continue;
            u32 old=reverse ? 0 : 20;
            run(old,old^20,old,4|clash,true);
            cases++;
            misses+=seen!=live;
            assert((seen!=live)==(!FIXED && !reassert && added==4 && (stage==3 || stage==4)));
            if (FIXED && stage>=2) {
                assert(!reported_absent);
                assert(reports==(reverse && stage==2 ? 1 : 2));
            }
        }
        assert(cases==76 && misses==(FIXED ? 0 : 4));
    }
    stage=6;
    added=4;
    reassert=0;
    run(0,20,0,4,true);
    assert(seen==(FIXED ? 0 : 20) && reported_absent==seen);
    run(0,20,16,4,true);
    assert(seen==(FIXED ? 16 : 20) && reported_absent==(FIXED ? 0 : 4));
    stage=4;
    run(20,0,20,4,false);
    assert(!seen && live==20 && reports==1);
    board=false;
    run(20,0,20,4,true);
    assert(!seen && live==20 && reports==1);
    board=true;
    run(20,20,24,4,true); /* ALERT on slot 1 */
    assert(!reports);
    run(20,20,28,4,true); /* reserved on slot 1 */
    assert(!reports);
    run(20,20,21,4,true); /* enumeration address only */
    assert(!reports);
    run(20,0,4,4,true);
    assert(seen==(FIXED ? 4 : 0));
    run(20,0,16,4,true);
    assert(seen==(FIXED ? 16 : 0));
    for (added=2; added<=6; added+=2) {
        run(20,0,20,added,true);
        assert(seen==(FIXED ? 20 : 0));
    }
    added=4;
    run(20,0,BIT(22),4,true);
    assert(seen==(FIXED ? BIT(22) : 0));
    run(20,20,20,4,true); /* detach and reattach before first sample */
    assert(!reports);
    repeat=1;
    for (reassert=0; reassert<=1; reassert++) {
        run(20,0,20,4,true);
        if (FIXED) assert(seen==20 && reports==4 && acks==(reassert ? 4 : 2));
    }
    /* If both changes occur inside the second pass before the next
       sample, matching final status cannot reveal the hidden reset. */
    reassert=1;
    repeat=2;
    run(20,0,20,4,true);
    assert(seen==20 && live==20 && reports==2 && acks==2);
}
"""


BUS = r"""
#include <assert.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
typedef uint32_t u32;
typedef uint64_t u64;
#define SDW_MAX_DEVICES 11
#define SDW_SLAVE_UNATTACHED 0
#define SWRM_ENUMERATOR_SLAVE_DEV_ID_1(n) (2*(n))
#define SWRM_ENUMERATOR_SLAVE_DEV_ID_2(n) (2*(n)+1)
#define to_qcom_sdw(bus) (&master)
#define complete(p) ((void)0)
#define dev_err_ratelimited(...) ((void)0)
#define sdw_extract_slave_id(b,a,id) ((id)->value=(a))
#define sdw_compare_devid(s,id) ((s)->identity != (id).value)
#define sdw_slave_add(...) (added++)
#define test_bit(n,b) ((b)&(1u<<(n)))
#define list_for_each_entry_safe(s,t,list,node) \
    for ((s)=amps,(t)=amps+1; (s)<amps+2; (s)=(t),(t)+=((t)<amps+2))
struct sdw_slave_id { int value; };
struct sdw_slave { int dev_num,identity; struct {bool clk_stop_mode1;} prop; };
struct sdw_bus { unsigned assigned; };
struct qcom_swrm_ctrl {
    void (*reg_read)(struct qcom_swrm_ctrl *, int, u32 *);
    int status[12],clock_stop_not_supported;
};
static struct sdw_slave amps[2];
static int identity[12],added;
static void read_id(struct qcom_swrm_ctrl *c, int reg, u32 *v)
{
    *v=0;
    if (reg%2) ((unsigned char *)v)[1]=identity[reg/2];
}
static struct qcom_swrm_ctrl master={.reg_read=read_id};
static void qcom_swrm_set_slave_dev_num(struct sdw_bus *bus,struct sdw_slave *s,int slot)
{
    if (s) s->dev_num=slot;
    bus->assigned|=1u<<slot;
}
"""

OWNERS = r"""
static void scan(struct sdw_bus *bus, int a, int b, bool board)
{
    identity[1]=a;
    identity[2]=b;
    master.status[1]=a>=0;
    master.status[2]=b>=0;
#if FIXED
    assert(!qcom_swrm_enumerate(bus,board));
#else
    assert(!qcom_swrm_enumerate(bus));
#endif
}
int main(void)
{
    for (int side=0; side<2; side++) {
        struct sdw_bus bus={0};
        amps[0]=(struct sdw_slave){.identity=1};
        amps[1]=(struct sdw_slave){.identity=2};
        scan(&bus,1,2,true);
        assert(amps[0].dev_num==1 && amps[1].dev_num==2);
        scan(&bus,-1,-1,true);
        scan(&bus,side ? -1 : 2, side ? 1 : -1,true);
        assert((amps[0].dev_num==amps[1].dev_num)==!FIXED);
        if (!FIXED) continue;
        assert(!master.status[1] && !master.status[2]);
        scan(&bus,2,1,true);
        assert(!master.status[1] && !master.status[2]);
        scan(&bus,0,3,true);
        assert(!master.status[1] && !master.status[2] && !added);
        assert(amps[0].dev_num==1 && amps[1].dev_num==2 && bus.assigned==6);
        scan(&bus,1,2,true);
        assert(master.status[1] && master.status[2]);
        scan(&bus,2,1,false);
        assert(amps[0].dev_num==2 && amps[1].dev_num==1);
    }
}
"""
