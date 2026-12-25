# SPDX-License-Identifier: MIT
"""Exercise the capture-only pair and port reservation in reviews 53 and 58."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


def source(dual=False):
    name = '58-soundwire-pz13-dual.patch' if dual else '53-soundwire-pz13-cps.patch'
    patch = Path(__file__).resolve().parents[1] / 'patches' / name
    added = '\n'.join(line[1:] for line in patch.read_text().splitlines()
                      if line.startswith(('+', ' ')) and not line.startswith('+++'))

    def function(name):
        start = added.index('static int ' + name + '(')
        return added[start:added.index('\n}', start) + 2] + '\n'

    constants = [line for line in added.splitlines() if line.startswith('#define PZ13_')]
    if dual:
        helpers = ('pz13_vi_enable', 'pz13_feedback_pair', 'pz13_vi_master',
                   'pz13_feedback_alloc', 'pz13_vi_release')
        return ('\n'.join(constants) + MOCK + DUAL + ''.join(map(function, helpers)) + VI_CASES +
                CASES.replace('pz13_cps_alloc', 'allocate_cps').replace(
                    'int main(void) {', 'int main(void) {\n    check_vi();'))
    return ('\n'.join(constants) + MOCK + function('pz13_cps_pair') +
            function('pz13_cps_alloc') + CASES)


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class SupplyCapture(unittest.TestCase):
    def test_pair(self):
        self.compile_and_run(source())

    def test_dual(self):
        self.compile_and_run(source(True))

    def compile_and_run(self, code):
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(['cc', '-std=gnu11', '-Wall', '-Werror', '-x', 'c', '-', '-o', 'pair'],
                           input=code, text=True, cwd=work, check=True)
            subprocess.run(['./pair'], check=True, timeout=10, cwd=work)


MOCK = r"""
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#define BIT(n) (1UL << (n))
#define test_bit(n,p) (*(p) & BIT(n))
#define set_bit(n,p) (*(p) |= BIT(n))
#define IS_ERR_OR_NULL(p) (!(p))
#define guard(x) (void)
#define list_for_each_entry(e,h,node) for ((e)=*(h); (e); (e)=(e)->next)
#define list_empty(h) (!*(h))
#define list_is_singular(h) (*(h) && !(*(h))->next)
#define list_first_entry(h,t,n) (*(h))
enum { SDW_DATA_DIR_TX=1, SDW_STREAM_PCM=0, SDW_MAX_DEVICES=11,
       SWR_INVALID_PARAM=255, SWRM_VERSION_2_0_0=0x02000000 };
struct sdw_bus { int bank_error, bus_lock; };
struct sdw_port_runtime { int num, ch_mask; struct sdw_port_runtime *next; };
struct sdw_slave {
    struct { unsigned unique_id, mfg_id, part_id; } id;
    unsigned dev_num, m_port_map[7];
};
struct sdw_slave_runtime {
    struct sdw_slave *slave;
    struct sdw_port_runtime *port_list;
    int direction, ch_count;
    struct sdw_slave_runtime *next;
};
struct sdw_master_runtime {
    struct sdw_bus *bus;
    struct sdw_stream_runtime *stream;
    int direction;
    struct sdw_slave_runtime *slave_rt_list;
    struct sdw_port_runtime *port_list;
    struct sdw_master_runtime *next;
    int ch_count, clear_on_error;
};
struct sdw_stream_runtime {
    struct sdw_master_runtime *master_list;
    int type;
    struct { int rate, bps, ch_count; } params;
    int m_rt_count;
};
struct qcom_swrm_port_config {
    int si, off1, off2, bp_mode, hstart, hstop, word_length, blk_group_count, lane_control;
};
struct qcom_swrm_ctrl {
    int pz13_cps, version, nports, num_dout_ports, port_lock;
    struct sdw_bus bus;
    unsigned long port_mask;
    struct qcom_swrm_port_config pconfig[14];
    int cps_fault;
    int (*reg_write)(struct qcom_swrm_ctrl *, unsigned, unsigned);
    int (*reg_read)(struct qcom_swrm_ctrl *, unsigned, unsigned *);
};
struct sdw_port_config { int num, ch_mask; };
struct sdw_stream_config { int direction, type, frame_rate, bps, ch_count; };
static int result, calls;
static int sdw_stream_add_master(struct sdw_bus *bus, struct sdw_stream_config *cfg,
        const struct sdw_port_config *port, int count, struct sdw_stream_runtime *stream) {
    assert(bus == stream->master_list->bus);
    if (count==2) {
        assert(cfg->type==1 && cfg->frame_rate==8000 && cfg->bps==1 && cfg->ch_count==4);
        assert(port[0].num==10 && port[1].num==11 && port[0].ch_mask==3 && port[1].ch_mask==3);
        stream->m_rt_count++;
        return result;
    }
    assert(count==1);
    assert(cfg->direction == SDW_DATA_DIR_TX && cfg->type == SDW_STREAM_PCM);
    assert(cfg->frame_rate == 24000 && cfg->bps == 25 && cfg->ch_count == 2);
    assert(port->num == 13 && port->ch_mask == 3);
    calls++;
    return result;
}
"""

CASES = r"""
int main(void) {
    struct sdw_slave a={{0,0x217,0x204},2,{[6]=13}}, b=a;
    struct sdw_port_runtime l={6,3}, r=l;
    struct sdw_slave_runtime left={&a,&l,1,1}, right={&b,&r,1,1,&left};
    struct qcom_swrm_ctrl c={1,0x02000000,13,9,.port_mask=129,
                             .pconfig={[13]={799,0,255,0,15,15,24,255,255}}};
    struct sdw_master_runtime m={&c.bus,NULL,1,&right};
    struct sdw_stream_runtime s={&m,0,{24000,25,2}};
    m.stream=&s;
    b.id.unique_id=1;
    b.dev_num=1;
    assert(pz13_cps_alloc(&c,NULL)==-EINVAL);
#define REJECT(field,value) do { \
    __typeof__(field) old=(field); (field)=(value); \
    assert(pz13_cps_alloc(&c,&s)==-EINVAL && c.port_mask==129 && !calls); \
    (field)=old; \
} while (0)
    REJECT(c.pz13_cps,0);
    REJECT(c.version,0x01060000);
    REJECT(c.num_dout_ports,8);
    REJECT(c.pconfig[13].si,798);
    REJECT(c.pconfig[13].word_length,25);
    REJECT(c.pconfig[13].off2,1);
    REJECT(s.params.rate,48000);
    REJECT(s.params.ch_count,1);
    REJECT(s.params.bps,32);
    REJECT(m.next,&m);
    REJECT(m.direction,0);
    REJECT(right.next,NULL);
    REJECT(left.direction,0);
    REJECT(a.id.unique_id,1);
    REJECT(a.id.unique_id,255);
    REJECT(a.id.part_id,0x205);
    REJECT(a.dev_num,1);
    REJECT(a.dev_num,0);
    REJECT(a.dev_num,255);
    REJECT(a.m_port_map[6],11);
    REJECT(r.num,5);
    REJECT(l.ch_mask,1);
    REJECT(l.next,&r);
    result=-EIO;
    assert(pz13_cps_alloc(&c,&s)==-EIO && c.port_mask==129 && calls==1);
    left.next=&right;
    right.next=NULL;
    m.slave_rt_list=&left;
    result=0;
    assert(!pz13_cps_alloc(&c,&s) && c.port_mask==(129|BIT(13)) && calls==2);
    assert(pz13_cps_alloc(&c,&s)==-EBUSY && calls==2);
}
"""

DUAL = r"""
#include <stdbool.h>
typedef unsigned u32;
#define SWRM_DP_PORT_CTRL_OFFSET1_SHFT 8
#define SWRM_DP_PORT_CTRL_OFFSET2_SHFT 16
#define SWRM_DP_PORT_CTRL_EN_CHAN_SHFT 24
#define SDW_STREAM_PDM 1
struct sdw_enable_ch { int port_num, ch_mask, enable; };
static int busy, stale;
static u32 value;
static int put(struct qcom_swrm_ctrl *c, u32 reg, u32 v) { value=v; return 0; }
static int get(struct qcom_swrm_ctrl *c, u32 reg, u32 *v) { *v=value^stale; return 0; }
static int pz13_port_idle(struct qcom_swrm_ctrl *c,int p) { return busy==p?-EBUSY:0; }
static void sdw_stream_remove_master(struct sdw_bus *bus,struct sdw_stream_runtime *s) {
    assert(s->m_rt_count==1);
    s->m_rt_count=0;
}
#define allocate_cps(c,s) pz13_feedback_alloc(c,s,false)
static void check_vi(void);
"""

VI_CASES = r"""
static void check_vi(void) {
    const unsigned keep=BIT(13)|BIT(1)|BIT(4);
    struct sdw_slave a={{0,0x217,0x204},2,{[5]=10}}, b={{1,0x217,0x204},1,{[5]=11}};
    struct sdw_port_runtime l={5,3}, r=l, p={10,3}, q={11,3,&p};
    struct sdw_slave_runtime left={&a,&l,1,2}, right={&b,&r,1,2,&left};
    struct qcom_swrm_ctrl c={1,0x02000000,13,9,.port_mask=keep,.reg_write=put,.reg_read=get,
        .pconfig={[10]={15,6,255,1,255,255,255,255,255},[11]={15,13,255,1,255,255,255,255,255}}};
    struct sdw_master_runtime m={&c.bus,NULL,1,&right,.ch_count=4};
    struct sdw_stream_runtime s={&m,SDW_STREAM_PDM,{8000,1,4}};
    m.stream=&s;
    for (int n=10;n<=11;n++) {
        c.port_mask=keep|BIT(n);
        assert(pz13_feedback_alloc(&c,&s,true)==-EBUSY && c.port_mask==(keep|BIT(n)));
        c.port_mask=keep;
        busy=n;
        assert(pz13_feedback_alloc(&c,&s,true)==-EBUSY && !s.m_rt_count);
        busy=0;
        struct sdw_enable_ch ch={n,3,1};
        u32 timing=n==10?0x060f:0x0d0f;
        assert(!pz13_vi_enable(&c,&ch,0,0xff0000|timing) && value==(0x3000000|timing));
        ch.enable=0;
        assert(!pz13_vi_enable(&c,&ch,0,value) && value==(0xff0000|timing));
        assert(pz13_vi_enable(&c,&ch,0,timing^1)==-EINVAL);
        stale=1;
        assert(pz13_vi_enable(&c,&ch,0,value)==-EIO);
        stale=0;
    }
    result=-ENOMEM;
    assert(pz13_feedback_alloc(&c,&s,true)==-ENOMEM && !s.m_rt_count && c.port_mask==keep);
    result=0;
    assert(!pz13_feedback_alloc(&c,&s,true) && m.clear_on_error && c.port_mask==(keep|BIT(10)|BIT(11)));
    m.port_list=&q;
    assert(!pz13_vi_master(&c,&m));
    a.m_port_map[5]=11;
    assert(pz13_vi_master(&c,&m)==-EINVAL);
    a.m_port_map[5]=10;
    q.num=10;
    assert(pz13_vi_master(&c,&m)==-EINVAL);
    assert(!pz13_vi_release(&c,&s) && c.port_mask==keep && !c.bus.bank_error);
    assert(!pz13_vi_release(&c,&s) && c.port_mask==keep);
}
"""
