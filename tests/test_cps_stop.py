# SPDX-License-Identifier: MIT
"""Check supply capture cleanup in review 55."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class SupplyStop(unittest.TestCase):
    def test_mode_lifetime(self):
        self.run_helpers(MOCK, ('pz13_cps_idle', 'pz13_cps_mode',
                                'pz13_cps_enable', 'pz13_cps_release'), CASES)

    def test_partial_disable(self):
        self.run_helpers(PORTS, ('sdw_enable_disable_ports', 'sdw_clear_capture_ports'),
                         PORT_CASES)

    def run_helpers(self, code, names, cases):
        patch = Path(__file__).resolve().parents[1] / 'patches/55-soundwire-pz13-cps-stop.patch'
        lines = '\n'.join(s[1:] for s in patch.read_text().splitlines()
                          if s.startswith(('+', ' ')) and not s.startswith('+++'))
        for name in names:
            start = lines.index('static int ' + name + '(')
            code += lines[start:lines.index('\n}', start) + 2] + '\n'
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(['cc', '-std=gnu11', '-Wall', '-Werror', '-x', 'c', '-', '-o', 'stop'],
                           input=code + cases, text=True, cwd=work, check=True)
            subprocess.run(['./stop'], check=True, timeout=10, cwd=work)


PORTS = r"""
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#define list_for_each_entry(p,head,node) for (p=*(head); p; p=p->next)
#define dev_err(...) ((void)0)
struct sdw_port_runtime { struct sdw_port_runtime *next; int result; };
struct sdw_slave_runtime { struct sdw_slave_runtime *next; struct sdw_port_runtime *port_list; };
struct sdw_bus { bool bank_error; };
struct sdw_master_runtime {
    struct sdw_bus *bus;
    struct sdw_slave_runtime *slave_rt_list;
    struct sdw_port_runtime *port_list;
    bool clear_on_error;
};
static int calls;
#define sdw_enable_disable_slave_ports(b,s,p,en) (++calls,(p)->result)
#define sdw_enable_disable_master_ports(m,p,en) (++calls,(p)->result)
"""

PORT_CASES = r"""
int main(void) {
    struct sdw_port_runtime left={0,-EIO}, right={0,-EINVAL}, master={0,-EBUSY};
    struct sdw_slave_runtime b={0,&right}, a={&b,&left};
    struct sdw_bus bus={0};
    struct sdw_master_runtime m={&bus,&a,&master,false};
    assert(sdw_enable_disable_ports(&m,false)==-EIO && calls==1);
    m.clear_on_error=true;
    calls=0;
    assert(sdw_enable_disable_ports(&m,true)==-EIO && calls==1);
    assert(!bus.bank_error);
    for (int i=0;i<4;i++) {
        int expected=i==0 ? -EIO : i==1 ? -EINVAL : i==2 ? -EBUSY : 0;
        calls=0;
        assert(sdw_clear_capture_ports(&m)==expected && calls==3);
        assert(bus.bank_error);
        if (!i) left.result=0;
        if (i==1) right.result=0;
        if (i==2) master.result=0;
    }
}
"""

MOCK = r"""
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
typedef unsigned int u32;
#define PZ13_CPS_PORT 13
#define PZ13_CPS_PCM_CTRL 0x1d54
#define SWRM_OFFSET_DP_PORT_CTRL_BANK 0
#define SWRM_DP_PORT_CTRL_EN_CHAN_SHFT 24
#define SWRM_DPn_PORT_CTRL_BANK(o,n,b) ((o)+0x100*((n)-1)+0x40*(b))
#define guard(type) (void)
#define IS_ERR_OR_NULL(s) (!(s))
#define clear_bit(n,p) (*(p)&=~(1UL<<(n)))
#define dev_err(...) ((void)0)
struct sdw_stream_runtime { int m_rt_count; };
struct sdw_bus { int bus_lock; };
struct qcom_swrm_ctrl {
    struct sdw_bus bus;
    int port_lock;
    bool cps_active, cps_fault;
    unsigned long port_mask;
    u32 reg_layout[1];
    int (*reg_read)(struct qcom_swrm_ctrl *, int, u32 *);
    int (*reg_write)(struct qcom_swrm_ctrl *, int, int);
};
static int writes, fail_clear, drop_enable, removed;
static u32 mode, banks[2];
static int get(struct qcom_swrm_ctrl *c, int reg, u32 *v) {
    assert(reg==0x1d54 || reg==0x1d24 || reg==0x1d64);
    *v = reg==0x1d54 ? mode : banks[reg==0x1d64];
    return 0;
}
static int put(struct qcom_swrm_ctrl *c, int reg, int v) {
    assert(reg==0x1d54 && v==(removed ? 0 : 3));
    writes++;
    if (!v && fail_clear) return -EIO;
    if (!drop_enable || !v) mode=v;
    return 0;
}
static void sdw_stream_remove_master(struct sdw_bus *b, struct sdw_stream_runtime *s) {
    assert(!removed && s->m_rt_count==1);
    removed=1;
    s->m_rt_count=0;
}
"""

CASES = r"""
int main(void) {
    for (int k=0; k<9; k++) {
        struct qcom_swrm_ctrl c={.reg_layout={0x1124},.reg_read=get,.reg_write=put,
                                .port_mask=(1UL<<13)|0x91};
        struct sdw_stream_runtime s={1};
        removed=writes=0;
        mode=k==1 ? 3 : 0;
        banks[0]=k==2 ? 1u<<24 : 0;
        banks[1]=k==3 ? 1u<<24 : 0;
        drop_enable=k==4;
        fail_clear=k==5;
        if (k>=1 && k<=3) {
            assert(pz13_cps_enable(&c)==-EBUSY && !c.cps_active);
            assert(!pz13_cps_release(&c,&s) && !writes && mode==(k==1 ? 3 : 0));
            continue;
        }
        if (k!=8) {
            assert(pz13_cps_enable(&c)==(drop_enable ? -EIO : 0));
            if (!drop_enable) assert(!pz13_cps_enable(&c));
            assert(writes==1 && c.cps_active);
        }
        if (k==6 || k==7) banks[k-6]=3u<<24;
        int rc=pz13_cps_release(&c,&s);
        assert(rc==(k==5 ? -EIO : k==6 || k==7 ? -EBUSY : 0));
        assert(c.cps_fault==(rc!=0) && c.port_mask==0x91 && removed);
        fail_clear=0;
        assert(!pz13_cps_release(&c,&s) && !mode && !c.cps_active);
        assert(c.cps_fault==(rc!=0) && writes==(k==8 ? 0 : k==5 ? 3 : 2));
    }
}
"""
