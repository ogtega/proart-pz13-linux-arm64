# SPDX-License-Identifier: MIT
"""Exercise PZ13 master port allocation and amplifier properties without a device."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class PortAllocation(unittest.TestCase):
    def test_shared_ports(self):
        root = Path(__file__).resolve().parents[1]
        patch = (root / 'patches/49-soundwire-qcom-shared-ports.patch').read_text()
        hunk, = patch.split('\n@@ ')[1:]
        for fixed in (False, True):
            with self.subTest(fixed=fixed), tempfile.TemporaryDirectory() as work:
                src = '\n'.join(line[1:] for line in hunk.splitlines()[1:]
                                if line.startswith((' ', '+' if fixed else '-')))
                src = src[src.index('static void qcom_swrm_stream_free_ports'):
                          src.index('static int qcom_swrm_hw_free')]
                subprocess.run(['cc', '-std=gnu11', '-Wall', '-Werror', f'-DFIXED={int(fixed)}',
                                '-x', 'c', '-', '-o', 'ports'], input=MOCK + src + CASES,
                               text=True, check=True, cwd=work)
                subprocess.run(['./ports'], check=True, cwd=work)

    def test_comp_port(self):
        root = Path(__file__).resolve().parents[1]
        patches = root / 'kernel/patches'

        def probe(patch):
            codec = patch.read_text().split('diff --git a/sound/soc/codecs/wsa884x.c ', 1)[1]
            lines = codec.split('diff --git ', 1)[0].splitlines()
            after = '\n'.join(line[1:] for line in lines if line.startswith((' ', '+')))
            init = after[after.index('struct sdw_dpn_prop *sinks ='):after.index('struct device *dev = &pdev')]
            setup = after[after.index('ret = of_property_read_u32_array'):after.index('pdev->prop.scp_int1_mask')]
            return init + setup

        source = probe(patches / (patches / 'series').read_text().strip())
        self.assertEqual(source, probe(root / 'patches/74-asoc-wsa884x-pz13-comp.patch'))
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(['cc', '-std=gnu11', '-Wall', '-Werror', '-x', 'c', '-', '-o', 'comp'],
                           input=COMP.replace('/* probe */', source), text=True, check=True, cwd=work)
            subprocess.run(['./comp'], check=True, cwd=work)


COMP = r"""
#include <assert.h>
#include <errno.h>
#include <string.h>
enum { WSA884X_PORT_COMP=1, SDW_DPN_SIMPLE=1, SDW_DPN_REDUCED=2, WSA884X_MAX_SWR_PORTS=6 };
struct sdw_dpn_prop { int type; };
static struct sdw_dpn_prop wsa884x_sink_dpn_prop[6], copies[2][6];
struct slave {
    struct { unsigned unique_id; } id;
    unsigned m_port_map[7];
    struct { int sink_ports, simple_clk_stop_capable; struct sdw_dpn_prop *sink_dpn_prop; } prop;
};
#define GENMASK(hi,lo) 63
#define true 1
#define of_property_read_u32_array(n,k,d,s) read_error
#define of_machine_is_compatible(m) (board && !strcmp(m,"asus,proart-pz13"))
#define devm_kmemdup(d,p,s,f) (oom ? NULL : memcpy(copies[pdev->id.unique_id],p,s))
#define dev_err_probe(d,e,...) (e)
#define dev_dbg(...) ((void)0)
static int probe(struct slave *pdev, int board, int read_error, int oom) {
    int ret;
    /* probe */
    return 0;
}
int main(void) {
    struct slave amp[2] = {0};
    for (int j=0; j<6; ++j)
        wsa884x_sink_dpn_prop[j].type = SDW_DPN_SIMPLE;
    for (int i=0; i<2; ++i) {
        struct slave *a = &amp[i];
        a->id.unique_id = i;
        a->m_port_map[2] = i ? 2 : 5;
        assert(probe(a,1,0,0) == -EINVAL);
        a->m_port_map[2] = i ? 5 : 2;
        assert(!probe(a,0,0,1));
        assert(a->prop.sink_dpn_prop == wsa884x_sink_dpn_prop);
        assert(probe(a,1,-ENODATA,0) == -ENODATA);
        assert(probe(a,1,0,1) == -ENOMEM);
        assert(!probe(a,1,0,0));
        assert(a->prop.sink_dpn_prop == copies[i]);
        for (int j=0; j<6; ++j) {
            assert(wsa884x_sink_dpn_prop[j].type == SDW_DPN_SIMPLE);
            assert(copies[i][j].type == (j == 1 ? SDW_DPN_REDUCED : SDW_DPN_SIMPLE));
        }
    }
    struct slave other = { .id.unique_id=2, .m_port_map[2]=8 };
    assert(probe(&other,1,0,0) == -EINVAL);
    assert(!probe(&other,0,-ENODATA,1));
    assert(other.prop.sink_dpn_prop == wsa884x_sink_dpn_prop);
}
"""


MOCK = r"""
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char u8;
#define BITS_PER_LONG (sizeof(unsigned long) * CHAR_BIT)
#define BIT(n) (1UL << (n))
#define test_bit(n,p) (*(p) & BIT(n))
#define set_bit(n,p) (*(p) |= BIT(n))
#define clear_bit(n,p) (*(p) &= ~BIT(n))
#define list_for_each_entry(e,h,node) for ((e)=*(h); (e); (e)=(e)->next)
#define list_empty(h) (!*(h))
#define guard(x)(void)
#define mutex_lock(x) ((void)0)
#define mutex_unlock(x) ((void)0)
#define dev_err(...) ((void)0)
#define dev_get_drvdata(x) (x)
#define kzalloc_objs(x,n) calloc((n),sizeof(x))
#define __free(f) __attribute__((cleanup(release)))
#define params_rate(p) 48000
enum { SNDRV_PCM_STREAM_CAPTURE=1, SDW_DATA_DIR_RX=0, SDW_DATA_DIR_TX=1 };
struct sdw_bus { int id; };
struct sdw_stream_config { int direction, ch_count, frame_rate, type, bps; };
struct sdw_port_config { unsigned num, ch_mask; };
struct sdw_port_runtime { unsigned num, ch_mask; struct sdw_port_runtime *next; };
struct sdw_slave { unsigned m_port_map[7]; };
struct sdw_slave_runtime {
    struct sdw_slave *slave;
    struct sdw_port_runtime *port_list;
    struct sdw_slave_runtime *next;
};
struct sdw_master_runtime {
    struct sdw_bus *bus;
    struct sdw_slave_runtime *slave_rt_list;
    struct sdw_port_runtime *port_list;
    struct sdw_master_runtime *next;
};
struct sdw_stream_runtime { struct sdw_master_runtime *master_list; int type; };
struct qcom_swrm_ctrl {
    struct sdw_bus bus;
    unsigned long port_mask;
    int nports, num_dout_ports, port_lock;
    struct sdw_stream_runtime *sruntime[1];
};
struct snd_pcm_hw_params;
struct snd_pcm_substream { int stream; };
struct snd_soc_dai { struct qcom_swrm_ctrl *dev; int id; };
static void release(struct sdw_port_config **p) { free(*p); }
static int find_first_zero_bit(unsigned long *mask, int size) {
    for (int i=0;i<size;i++) if (!test_bit(i,mask)) return i;
    return size;
}
static int error, calls, count;
static struct sdw_port_config saved[13];
static int sdw_stream_add_master(struct sdw_bus *bus, struct sdw_stream_config *cfg,
        struct sdw_port_config *ports, int n, struct sdw_stream_runtime *stream) {
    assert(n<=13);
    count=n;
    calls++;
    memcpy(saved,ports,n*sizeof(*ports));
    return error;
}
"""

CASES = r"""
int main(void) {
    struct sdw_slave a={{0,1,2,3,7,10,13}}, b={{0,4,5,6,7,11,13}};
    struct sdw_port_runtime pa={5,3}, pb={6,3}, other={4,1};
    struct sdw_slave_runtime right={&b,&pb}, left={&a,&pa,&right};
    struct sdw_bus second={2};
    struct sdw_master_runtime foreign={&second,NULL,&other}, master={NULL,&left,NULL,&foreign};
    struct sdw_stream_runtime stream={&master};
    const unsigned long initial=BIT(0)|BIT(4);
    struct qcom_swrm_ctrl ctrl={{1},initial,13,9,0,{&stream}};
    struct snd_soc_dai dai={&ctrl};
    struct snd_pcm_substream sub={1};
    master.bus=&ctrl.bus;
#define open_ports() qcom_swrm_hw_params(&sub,NULL,&dai)
    /* A late failure must not leave port 10 busy or release bus 2's port 4. */
    int rc=open_ports();
    assert(rc==(FIXED?0:-EBUSY));
    if (!FIXED) {
        assert(!calls && ctrl.port_mask==(BIT(0)|BIT(10)));
        ctrl.port_mask=initial;
        pb.num=5;
        error=-EIO;
        assert(open_ports()==0 && calls==1);
        return 0;
    }
    assert(!rc && calls==1 && count==2 && saved[0].num==10 && saved[1].num==13);
    ctrl.port_mask=initial;
    pa.num=6;
    error=-EIO;
    assert(open_ports()==-EIO && ctrl.port_mask==initial);
    error=0;
    assert(!open_ports() && count==1 && saved[0].num==13 && saved[0].ch_mask==3);
    assert(ctrl.port_mask==(initial|BIT(13)));
    assert(open_ports()==-EBUSY);
    master.port_list=&(struct sdw_port_runtime){13,3};
    qcom_swrm_stream_free_ports(&ctrl,&stream);
    assert(ctrl.port_mask==initial);
    assert(open_ports()==-EBUSY);
    master.port_list=NULL;
    pa.ch_mask=1;
    pb.ch_mask=2;
    assert(!open_ports() && count==1 && saved[0].ch_mask==3);
    ctrl.port_mask=initial;
    b.m_port_map[6]=14;
    assert(open_ports()==-EINVAL && ctrl.port_mask==initial);
    b.m_port_map[6]=13;
    sub.stream=0;
    assert(open_ports()==-EINVAL && ctrl.port_mask==initial);
    pa.num=pb.num=4;
    pa.ch_mask=pb.ch_mask=1;
    assert(!open_ports() && count==1 && saved[0].num==7 && saved[0].ch_mask==1);
    ctrl.port_mask=initial;
    sub.stream=1;
    pa.num=pb.num=5;
    pa.ch_mask=pb.ch_mask=3;
    assert(!open_ports() && count==2 && saved[0].num==10 && saved[1].num==11);
    ctrl.port_mask=initial;
    a.m_port_map[5]=0;
    b.m_port_map[5]=1;
    sub.stream=0;
    assert(open_ports()==-EBUSY && ctrl.port_mask==initial);
    b.m_port_map[5]=0;
    assert(!open_ports() && count==2 && saved[0].num==1 && saved[1].num==2);
    return 0;
}
"""
