# SPDX-License-Identifier: MIT
"""Exercise the two WSA884x capture interfaces from review 57."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


def source():
    path = Path(__file__).resolve().parents[1] / 'patches/57-asoc-wsa884x-feedback.patch'
    post = '\n'.join(s[1:] for s in path.read_text().splitlines()
                     if s.startswith(('+', ' ')) and not s.startswith('+++'))

    def part(start, end):
        a = post.index(start)
        return post[a:post.index(end, a)]

    state = part('struct wsa884x_feedback {', 'struct wsa884x_priv {')
    sources = part('static struct sdw_dpn_prop wsa884x_sources', 'static const struct sdw_port_config')
    probe = part('if (of_machine_is_compatible(', 'pdev->prop.scp_int1_mask')
    ports = part('int i;\n\n\twsa884x->active_ports', 'void *stream, int direction)')
    playback = part('void *stream, int direction)', '.mute_unmute_on_trigger')
    ops = part('enum {\n\tWSA884X_DAI_CPS', 'static const struct snd_soc_dai_ops')
    return (HEAD + state + sources + MOCK + probe + 'return num_dais; }\n' + SELECT +
            ports + '} }\nstatic int playback(struct snd_soc_dai *dai, ' +
            playback + ops + CASES)


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class FeedbackCodec(unittest.TestCase):
    def test_stream_lifetimes(self):
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(['cc', '-std=gnu11', '-Wall', '-Werror', '-x', 'c', '-', '-o', 'codec'],
                           input=source(), text=True, cwd=work, check=True)
            subprocess.run(['./codec'], check=True, timeout=10, cwd=work)


HEAD = r"""
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#define IS_ERR(s) ((s)==(void *)-1)
#define IS_ERR_OR_NULL(s) (!(s)||IS_ERR(s))
#define BIT(n) (1u<<(n))
#define GENMASK(h,l) ((BIT((h)+1)-1)&~(BIT(l)-1))
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define of_machine_is_compatible(name) true
#define dev_get_drvdata(d) (d)
#define params_rate(p) ((p)->rate)
#define params_channels(p) ((p)->channels)
#define params_format(p) ((p)->format)
enum { WSA884X_PORT_VISENSE=4, WSA884X_PORT_CPS, WSA884X_MAX_SWR_PORTS,
       SDW_DATA_DIR_TX, SDW_STREAM_PDM, SDW_STREAM_PCM,
       SNDRV_PCM_STREAM_CAPTURE, SNDRV_PCM_FORMAT_S32_LE };
struct sdw_stream_runtime { int port, removes; };
struct sdw_port_config { int num, ch_mask; };
struct sdw_stream_config { int direction, type, frame_rate, ch_count, bps; };
struct snd_pcm_hw_params { int rate, channels, format; };
struct snd_pcm_substream { int stream; };
struct snd_soc_dai { void *dev; int id; };
enum { SDW_DPN_SIMPLE, SDW_DPN_FULL };
struct sdw_dpn_prop { int num, type, min_ch, max_ch, simple_ch_prep_sm, read_only_wordlength; };
"""
MOCK = r"""
struct slave {
    struct { unsigned source_ports, sink_ports; struct sdw_dpn_prop *src_dpn_prop; } prop;
    struct { int unique_id; } id;
    int m_port_map[7];
};
struct wsa884x_priv {
    struct sdw_stream_runtime *sruntime;
    struct wsa884x_feedback vi, cps;
    struct slave *slave;
    int active_ports, port_config[6], port_enable[6];
};
static int fail;
static int sdw_stream_add_slave(struct slave *s, struct sdw_stream_config *c,
        struct sdw_port_config *p, int n, struct sdw_stream_runtime *r)
{
    assert(!r->port && n==1 && p->ch_mask==3 && c->direction==SDW_DATA_DIR_TX);
    if (p->num==5)
        assert(c->type==SDW_STREAM_PDM && c->bps==1 && c->ch_count==2 && c->frame_rate==8000);
    else
        assert(p->num==6 && c->type==SDW_STREAM_PCM && c->bps==25 &&
               c->ch_count==1 && c->frame_rate==24000);
    r->port=p->num;
    return fail;
}
static int sdw_stream_remove_slave(struct slave *s, struct sdw_stream_runtime *r)
{
    assert(r->port);
    r->port=0;
    r->removes++;
    return 0;
}
static int probe(struct slave *pdev)
{
    int num_dais=1, wsa884x_dais[3];
"""
SELECT = r"""
static void select_ports(struct wsa884x_priv *wsa884x)
{
    int wsa884x_pconfig[]={1,2,3,4,5,6};
"""
CASES = r"""
#define OPEN(d,r) wsa884x_feedback_set_stream(d,r,SNDRV_PCM_STREAM_CAPTURE)
static void run(int first, int close_first, int error)
{
    struct slave slave={0};
    struct wsa884x_priv w={.slave=&slave,.port_enable={1,1,1,1,1,1}};
    struct snd_soc_dai d[]={{&w,WSA884X_DAI_VI},{&w,WSA884X_DAI_CPS}};
    struct snd_pcm_hw_params p[]={{8000,2,SNDRV_PCM_FORMAT_S32_LE},{24000,2,SNDRV_PCM_FORMAT_S32_LE}};
    struct snd_pcm_substream sub={SNDRV_PCM_STREAM_CAPTURE};
    struct sdw_stream_runtime r[2]={0}, speaker={0};
    select_ports(&w);
    assert(w.active_ports==6);
    slave.id.unique_id=first;
    slave.m_port_map[6]=13;
    slave.m_port_map[5]=11-first;
    assert(probe(&slave)==-EINVAL);
    slave.m_port_map[5]=10+first;
    assert(probe(&slave)==3 && slave.prop.source_ports==0x60 && slave.prop.sink_ports==0x1e);
    struct sdw_dpn_prop *src=slave.prop.src_dpn_prop;
    assert(ARRAY_SIZE(wsa884x_sources)==2 && src[0].num==5 && src[1].num==6);
    assert(src[0].type==SDW_DPN_SIMPLE && src[0].max_ch==2 && src[0].read_only_wordlength);
    assert(src[1].type==SDW_DPN_FULL && src[1].max_ch==1 && !src[1].read_only_wordlength);
    select_ports(&w);
    assert(w.active_ports==4 && w.port_config[3]==4);
    assert(!playback(d,&speaker,0));
    for (int j=0;j<2;j++) {
        int i=first^j;
        assert(OPEN(&d[i],&speaker)==-EBUSY);
        if (j) assert(OPEN(&d[i],&r[first])==-EBUSY);
        assert(!OPEN(&d[i],&r[i]));
        assert(playback(d,&r[i],0)==-EBUSY);
        assert(wsa884x_feedback_params(&sub,&p[!i],&d[i])==-EINVAL);
        if (!i) {
            w.port_enable[4]=0;
            assert(wsa884x_feedback_params(&sub,&p[i],&d[i])==-EINVAL);
            w.port_enable[4]=1;
        }
        fail=j?error:0;
        assert(wsa884x_feedback_params(&sub,&p[i],&d[i])==fail);
        assert(r[i].port==(fail?0:5+i) && r[first].port==5+first);
        assert(wsa884x_feedback_params(&sub,&p[i],&d[i])==-EBUSY);
    }
    for (int j=0;j<2;j++) {
        int i=close_first^j, other=r[!i].port;
        if (!j) assert(!wsa884x_feedback_free(&sub,&d[i]));
        assert(!OPEN(&d[i],NULL));
        assert(!r[i].port && r[i].removes==1 && r[!i].port==other && w.sruntime==&speaker);
    }
}
int main(void)
{
    for (int i=0;i<2;i++)
        for (int j=0;j<2;j++) {
            run(i,j,0);
            run(i,j,-EIO);
        }
}
"""
