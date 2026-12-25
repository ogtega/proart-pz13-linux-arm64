# SPDX-License-Identifier: MIT
"""Replay the packed sensor driver's submit, completion, work and ACK paths."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


def source():
    patches = Path(__file__).resolve().parents[1] / 'patches'
    pcm = (patches / '51-asoc-pz13-feedback-pcm.patch').read_text()
    timing = pcm.split('+++ b/sound/soc/qcom/pz13-feedback-period.h\n')[1].split('diff --git ')[0]
    period = ''.join(line[1:] + '\n' for line in timing.splitlines() if line.startswith('+'))
    diff = (patches / '52-asoc-pz13-feedback-replies.patch').read_text()
    additions = '\n'.join(line[1:] for line in diff.splitlines()
                          if line.startswith('+') and not line.startswith('+++'))
    state = additions[additions.index('#define Q6APM_FEEDBACK_TIMEOUT'):].split('\n};', 1)[0]
    # Keep whole functions, stopping before the edited ordinary PCM paths.
    start = additions.index('static atomic64_t feedback_cookie')
    end = additions.index('\n}', additions.index('notify:', start)) + 2
    fe = additions[additions.index('static void feedback_work'):]
    setup = additions[additions.index('if (prtd->feedback->rate == 24000) {'):]
    setup = setup[:setup.index('\n\t\t}') + 4]
    return (MOCK + period + state + '\n};\n' + additions[start:end] + '\n' +
            fe[:fe.index('\n}', fe.index('static int feedback_ack')) + 2] +
            CASES.replace('/* CPS setup */', setup))


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class ReplyTest(unittest.TestCase):
    def test_feedback_consumer(self):
        harness = Path(__file__).resolve().with_name('test_speaker_feedback.c')
        with tempfile.TemporaryDirectory() as cwd:
            subprocess.run(['cc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                            harness, '-lm', '-o', 'consumer'], cwd=cwd, check=True)
            subprocess.run(['./consumer'], cwd=cwd, check=True, timeout=10)

    def test_ring(self):
        with tempfile.TemporaryDirectory() as cwd:
            for options in ([], ['-DPZ13_FEEDBACK_5MS']):
                subprocess.run(['cc', '-std=gnu11', '-Wall', '-Werror', *options, '-x', 'c', '-',
                                '-o', 'ring'], input=source(), text=True, cwd=cwd, check=True)
                subprocess.run(['./ring'], cwd=cwd, check=True, timeout=10)


MOCK = r"""
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static char diagnostic[128];
#define pr_warn_ratelimited(...) snprintf(diagnostic, sizeof(diagnostic), __VA_ARGS__)
typedef uint32_t u32;
typedef uint64_t u64, phys_addr_t, atomic64_t, snd_pcm_uframes_t;
typedef int64_t s64;
#define BIT(n) (1U << (n))
#define READ_ONCE(x) (x)
#define ARRAY_SIZE(x) (sizeof(x)/sizeof((x)[0]))
static void memset32(u32 *dest,u32 value,size_t count)
{
    while (count--) *dest++=value;
}
#define IS_ALIGNED(x,a) ((x) % (a) == 0)
static unsigned fills, checks;
#define dma_wmb() (++fills)
#define dma_rmb() (++checks)
#define NSEC_PER_MSEC 1000000L
#define U32_MAX UINT32_MAX
#ifdef PZ13_FEEDBACK_5MS
#define MS 5
#else
#define MS 20
#endif
#define TICK_US (MS * 1000)
#define TICK_NS (MS * NSEC_PER_MSEC)
#define CPS_WORDS (48 * MS)
#define Q6APM_STREAM_RUNNING 2
#define Q6APM_STREAM_STOPPED 1
#define SNDRV_PCM_TRIGGER_START 1
#define SNDRV_PCM_TRIGGER_STOP 0
#define SNDRV_PCM_TRIGGER_SUSPEND 5
#define GPR_DOMAIN_ID_APPS 3
#define lower_32_bits(x) ((u32)(x))
#define upper_32_bits(x) ((u32)((x)>>32))
#define atomic_set(p,x) (*(p)=(x))
#define ATOMIC64_INIT(x) (x)
#define atomic64_inc_return(p) (++*(p))
#define max(x,y) ((x)>(y)?(x):(y))
#define max_t(t,x,y) max((t)(x),(t)(y))
#define __free(x)
#define IS_ERR(p) (!(p))
#define container_of(p,t,m) ((t *)((char *)(p)-offsetof(t,m)))
#define to_delayed_work(p) container_of(p,struct delayed_work,work)
#define guard(t) GUARD
#define GUARD(p) int *locked __attribute__((cleanup(unlock))) = acquire(p)
#define scoped_guard(t,p) for (GUARD(p);; ({goto done;})) if (0) { done: break; } else
static int *acquire(int *p) { assert(!*p); *p=1; return p; }
static void unlock(int **p) { if (*p) { assert(**p); **p=0; *p=NULL; } }
static u64 clock_ns, asleep_ns;
static s64 correction_ns;
#define ktime_get_boottime_ns() (clock_ns + asleep_ns + correction_ns)
#define ktime_get_raw_ns() clock_ns
#define TK_OFFS_BOOT 1
#define ktime_mono_to_any(t,offset) (assert((offset)==TK_OFFS_BOOT), (t)+asleep_ns)
#define ktime_to_ns(t) (t)
#define nsecs_to_jiffies(t) ((t)/NSEC_PER_MSEC)
struct work_struct { int dummy; };
struct delayed_work { struct work_struct work; unsigned int delay; };
#define mod_delayed_work(q,w,d) ((w)->delay=(d))
#define schedule_delayed_work(w,d) ((w)->delay=(d))
struct snd_pcm_substream { int periods, faults; };
#define snd_pcm_period_elapsed(s) ((s)->periods++)
#define snd_pcm_stop_xrun(s) ((s)->faults++)
struct control { u64 appl_ptr; };
struct snd_pcm_runtime { struct control *control; u64 period_size, buffer_size, boundary; };
struct gpr_hdr { u32 src_port,dest_port,src_domain,dest_domain,token,pkt_size; };
struct gpr_resp_pkt { struct gpr_hdr hdr; int payload_size; void *payload; };
struct data_cmd_rd_sh_mem_ep_data_buffer_v2 { u32 buf_addr_lsw,buf_addr_msw,mem_map_handle,buf_size; };
struct gpr_pkt { struct gpr_hdr hdr; struct data_cmd_rd_sh_mem_ep_data_buffer_v2 buf; };
#define GPR_HDR_SIZE sizeof(struct gpr_hdr)
struct port { u32 id, sends; int error; struct gpr_pkt packets[8]; };
struct abs_map { u32 mem_map_handle; };
struct audio_buffer { u64 phys; u32 size; };
struct audioreach_graph_data { struct audio_buffer *buf; u32 num_periods,dsp_buf,hw_ptr; };
struct q6apm_graph {
    int lock; struct q6apm_feedback *feedback; struct audioreach_graph_data tx_data;
    struct abs_map *info; struct port *port; u32 shm_iid;
};
struct q6apm_dai_rtd { struct q6apm_graph *graph; int state; u64 queue_ptr; };
#define audioreach_gpr_dest_domain(x) 2
#define audioreach_alloc_pkt(n,op,token,s,d) packet(token,s,d)
#define q6apm_read feedback_read
static struct gpr_pkt *packet(u32 token, u32 src, u32 dst)
{
    static struct gpr_pkt p;
    p.hdr=(struct gpr_hdr){src,dst,3,0,token,sizeof(p)};
    return &p;
}
static int gpr_send_port_pkt(struct port *p, struct gpr_pkt *pkt)
{
    if (p->error) return p->error;
    assert(pkt->hdr.src_port==p->id && pkt->hdr.dest_domain==2);
    p->packets[p->sends++ % 8]=*pkt;
    return sizeof(*pkt);
}
#define memchr_inv(ptr,v,n) memcmp((ptr),(u32[5]){0},(n))
"""

CASES = r"""
struct fixture {
    struct port port;
    struct abs_map info;
    struct audio_buffer buf[8];
    struct q6apm_feedback rx;
    struct q6apm_graph graph;
    struct q6apm_dai_rtd dai;
    struct snd_pcm_substream stream;
    struct control ctl;
    struct snd_pcm_runtime rt;
    u32 words[14];
};
static void init(struct fixture *s,int cps)
{
    memset(s,0,sizeof(*s));
    u32 frames=(cps?24:8)*MS;
    s->port.id=0x10000000+cps;
    s->info.mem_map_handle=91+cps;
    s->rx=(struct q6apm_feedback){.base=0x1fffffff0ULL+cps*65536,
        .bytes=8*frames,.map=s->info.mem_map_handle,.graph=&s->graph,.substream=&s->stream};
    s->graph=(struct q6apm_graph){0,&s->rx,{s->buf,8,0,0},&s->info,&s->port,cps?0x60e4:0x6104};
    s->dai=(struct q6apm_dai_rtd){&s->graph,Q6APM_STREAM_RUNNING};
    s->rt=(struct snd_pcm_runtime){&s->ctl,frames,8*frames,32*frames};
    for (int i=0;i<8;i++)
        s->buf[i]=(struct audio_buffer){s->rx.base+i*8*frames,8*frames};
}
static void start(struct fixture *s,int cps)
{
    init(s,cps);
    assert(feedback_trigger(&s->dai,1)==0 && s->port.sends==8);
    for (int i=0;i<8;i++)
        assert(s->port.packets[i].hdr.dest_port==(cps?0x60e4:0x6104));
    assert(feedback_trigger(&s->dai,1)==-EPIPE);
    assert(s->rx.deadline-clock_ns==60000000);
    assert(s->port.packets[0].buf.buf_size==(cps?192u:64u)*MS);
}
static struct gpr_resp_pkt reply(struct fixture *s)
{
    struct gpr_pkt p=s->port.packets[s->rx.next];
    struct gpr_hdr h=p.hdr;
    u64 stamp=s->rx.stamp?s->rx.stamp+TICK_US:0xfffffff0ULL;
    u32 w[14]={0,p.buf.buf_addr_lsw,p.buf.buf_addr_msw,p.buf.mem_map_handle,
               p.buf.buf_size,(u32)stamp,stamp>>32,BIT(31),MS};
    memcpy(s->words,w,sizeof(w));
    return (struct gpr_resp_pkt){{h.dest_port,h.src_port,2,3,h.token,76},56,s->words};
}
static void deliver(struct fixture *s,struct gpr_resp_pkt *p)
{
    feedback_done(&s->graph,p);
    assert(!s->graph.lock);
    feedback_work(&s->rx.work.work);
    assert(!s->graph.lock);
}
static int consume(struct fixture *s,u64 frames)
{
    s->ctl.appl_ptr=(s->ctl.appl_ptr+frames)%s->rt.boundary;
    return feedback_ack(&s->dai,&s->rt);
}
static void good(struct fixture *s)
{
    struct gpr_resp_pkt p=reply(s);
    int periods=s->stream.periods;
    unsigned sends=s->port.sends;
    deliver(s,&p);
    assert(!s->stream.faults && s->stream.periods==periods+1);
    assert(s->graph.tx_data.hw_ptr==(periods+1)%8);
    assert(!consume(s,s->rt.period_size-1) && s->port.sends==sends);
    assert(!consume(s,1) && s->port.sends==sends+1);
    assert(s->port.packets[periods%8].hdr.token!=p.hdr.token);
}
static void reject(struct fixture *s,struct gpr_resp_pkt p)
{
    int count=s->stream.periods;
    u32 ptr=s->graph.tx_data.hw_ptr;
    diagnostic[0]=0;
    deliver(s,&p);
    assert(strstr(diagnostic,"PZ13 feedback: ") && strstr(diagnostic,"at slot "));
    char expected[40];
    snprintf(expected,sizeof(expected),"expected %u bytes",s->rx.bytes);
    assert(strstr(diagnostic,expected));
    p=reply(s);
    deliver(s,&p);
    assert(!s->rx.running && s->stream.faults==1 && s->stream.periods==count);
    assert(s->graph.tx_data.hw_ptr==ptr && feedback_read(&s->graph)==-EPIPE);
}
static struct gpr_resp_pkt shifted(struct fixture *s, u64 step)
{
    struct gpr_resp_pkt p=reply(s);
    u64 stamp=s->rx.stamp+step;
    s->words[5]=lower_32_bits(stamp);
    s->words[6]=upper_32_bits(stamp);
    return p;
}
static void wake_clock(int cps)
{
    struct fixture a;
    for (int sign=-1;sign<=1;sign+=2) {
        start(&a,cps);
        /* The host slews by 1/12 s per second. DSP delivery stays regular. */
        for (int i=0;i<32;i++) {
            clock_ns+=TICK_NS;
            correction_ns+=sign*(TICK_NS/12);
            good(&a);
        }
        assert(a.rx.late==0 && a.rx.early==0);
        /* Raw time alone would accept a completion queued before sleep. */
        asleep_ns=5ULL*3600*1000000000;
        reject(&a,reply(&a));
        assert(strstr(diagnostic,"late reply"));
        asleep_ns=0;
        correction_ns=0;
    }
}
static void quantization(int cps)
{
    struct fixture a;
    for (int sign=-1;sign<=1;sign+=2) {
        start(&a,cps);
        clock_ns+=TICK_NS;good(&a);
        for (int i=0;i<101;i++) {
            struct gpr_resp_pkt p=shifted(&a,TICK_US+(i%2?-sign:sign));
            clock_ns+=TICK_NS;deliver(&a,&p);
            assert(a.stream.periods==i+2 && !a.stream.faults);
            assert(!consume(&a,a.rt.period_size));
        }
        for (int i=0;i<50;i++) { clock_ns+=TICK_NS;good(&a); }
        clock_ns+=TICK_NS;reject(&a,shifted(&a,TICK_US+sign));
        assert(strstr(diagnostic,"timestamp"));
    }
    u64 bad[]={0,UINT64_MAX,TICK_US-2,TICK_US+2,2*TICK_US-1,2*TICK_US,2*TICK_US+1,
               MS==5?20000:5000};
    for (unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++) {
        start(&a,cps);
        clock_ns+=TICK_NS;good(&a);
        clock_ns+=TICK_NS;reject(&a,shifted(&a,bad[i]));
        assert(strstr(diagnostic,"timestamp at slot 1"));
    }
}
static void faults(int cps)
{
    struct fixture a,b;
    start(&b,!cps);
#define BAD(inject) do { start(&a,cps); struct gpr_resp_pkt p=reply(&a); \
    inject; reject(&a,p); } while (0)
    BAD(p.hdr.token=b.rx.pending[0]);
    assert(strstr(diagnostic,"unknown token"));
    BAD(p.hdr.token=a.rx.pending[1]);
    assert(strstr(diagnostic,"out of order"));
    BAD(p.hdr.token=0);
    assert(strstr(diagnostic,"unknown token"));
    BAD(a.rx.pending[0]=0);
    assert(strstr(diagnostic,"empty slot"));
    BAD(p.hdr.src_port^=1);
    BAD(p.hdr.dest_port^=1);
    assert(strstr(diagnostic,"port at slot"));
    BAD(p.hdr.src_domain^=1);
    BAD(p.hdr.dest_domain^=1);
    assert(strstr(diagnostic,"domain at slot"));
    BAD(p.payload=NULL);
    BAD(p.payload_size=60);
    for (int n=0;n<56;n++) BAD(p.payload_size=n);
    assert(strstr(diagnostic,"payload at slot"));
    for (int n=0;n<14;n++) if (n!=5 && n!=6) BAD(a.words[n]^=1);
    BAD(a.words[4]=0);
    BAD(a.words[8]=MS==5?20:5);
    BAD(a.words[4]=MS==5?a.words[4]*4:a.words[4]/4);
    BAD(a.words[5]=a.words[6]=0);
    BAD(a.info.mem_map_handle++);
    BAD(a.buf[0].size--);
    BAD(a.buf[0].phys++);
    BAD(a.graph.tx_data.buf=NULL);
    BAD(a.graph.tx_data.num_periods=0);
    assert(strstr(diagnostic,"ring at slot"));
    BAD(clock_ns=a.rx.deadline);
    assert(strstr(diagnostic,"late reply"));
    start(&a,cps);
    struct gpr_resp_pkt old=reply(&a);
    u32 copy[14]; memcpy(copy,a.words,56); old.payload=copy;
    for (int i=0;i<8;i++) { clock_ns+=TICK_NS;good(&a); }
    reject(&a,old);
    assert(strstr(diagnostic,"unknown token"));
    /* At the observed rejection position, slot zero is already in flight. */
    start(&a,cps);
    for (int i=0;i<87;i++) { clock_ns+=TICK_NS;good(&a); }
    struct gpr_resp_pkt ahead=reply(&a);
    ahead.hdr.token=a.rx.pending[0];
    reject(&a,ahead);
    assert(strstr(diagnostic,"out of order at slot 7"));
    start(&a,cps);
    assert(!feedback_trigger(&a.dai,0));
    deliver(&a,&old);
    assert(!a.stream.faults && !a.stream.periods && feedback_trigger(&a.dai,1)==-EPIPE);
    start(&a,cps);
    struct gpr_resp_pkt reopened=reply(&a);
    reopened.hdr.token=old.hdr.token;
    reject(&a,reopened);
    quantization(cps);
    start(&a,cps);
    clock_ns=a.rx.deadline-1;feedback_work(&a.rx.work.work);
    assert(a.rx.running && a.rx.work.delay);
    clock_ns++;feedback_work(&a.rx.work.work);
    assert(a.stream.faults==1 && strstr(diagnostic,"timeout at slot 0"));
    start(&a,cps);
    clock_ns+=TICK_NS;good(&a);
    assert(a.rx.deadline-clock_ns==3*TICK_NS);
    clock_ns=a.rx.deadline;feedback_work(&a.rx.work.work);
    assert(a.stream.faults==1 && a.stream.periods==1 && !a.rx.running);
    for (int n=-1;n<=1;n+=2) {
        start(&a,cps);
        for(int i=0;i<=2*MS;i++) { clock_ns+=TICK_NS+n*1000000;good(&a); }
        clock_ns+=TICK_NS+n*1000000;
        reject(&a,reply(&a));
        assert(strstr(diagnostic,n<0?"arrival drift":"late reply"));
    }
    start(&a,cps);
    assert(consume(&a,a.rt.period_size)==-EPIPE && a.port.sends==8);
    init(&a,cps); a.port.error=-EIO;assert(feedback_trigger(&a.dai,1)==-EPIPE);
    assert(strstr(diagnostic,"read submission failed"));
    start(&a,cps);
    struct gpr_resp_pkt p=reply(&a);
    clock_ns+=TICK_NS;deliver(&a,&p);
    a.port.error=1;
    assert(consume(&a,a.rt.period_size)==-EPIPE && a.port.sends==8);
}
static void backlog(int cps)
{
    struct fixture a;
    start(&a,cps);
    for (int i=0;i<8;i++) {
        struct gpr_resp_pkt p=reply(&a);
        clock_ns+=TICK_NS;
        deliver(&a,&p);
        assert(!a.rx.pending[i] && a.port.sends==8);
    }
    assert(a.stream.periods==8 && !a.stream.faults);
    assert(!consume(&a,3*a.rt.period_size) && a.port.sends==11);
    for (int i=0;i<8;i++) assert(!!a.rx.pending[i]==(i<3));
    struct gpr_resp_pkt p=reply(&a);
    clock_ns+=TICK_NS;
    feedback_done(&a.graph,&p);
    assert(a.rx.notify && !feedback_trigger(&a.dai,SNDRV_PCM_TRIGGER_STOP));
    deliver(&a,&p);
    assert(a.port.sends==11 && a.stream.periods==8 && !a.stream.faults);
}
static int prepare_area(struct q6apm_feedback *f, unsigned rate, void *area,
                        void *fixed, unsigned bytes)
{
    struct endpoint { unsigned rate; } ep={rate};
    struct { struct endpoint *feedback; unsigned pcm_size; } owner={&ep,8*f->bytes}, *prtd=&owner;
    struct { void *dma_area; } rt={area}, *runtime=&rt;
    struct { struct { void *area; unsigned bytes; } dma_buffer; } sub={{fixed,bytes}}, *substream=&sub;
    /* CPS setup */
    return 0;
}
static void cps_writes(void)
{
    struct fixture a;
    u32 ring[8][CPS_WORDS];
    init(&a,0);
    assert(!prepare_area(&a.rx,8000,ring,ring,sizeof(ring)) && !a.rx.cps);
    assert(prepare_area(&a.rx,24000,ring,ring,sizeof(ring))==-EINVAL);
    init(&a,1);
    void *odd=(char *)ring+1;
    assert(prepare_area(&a.rx,24000,odd,odd,sizeof(ring))==-EINVAL);
    assert(prepare_area(&a.rx,24000,NULL,NULL,sizeof(ring))==-EINVAL);
    assert(prepare_area(&a.rx,24000,ring,ring+1,sizeof(ring))==-EINVAL);
    assert(prepare_area(&a.rx,24000,ring,ring,sizeof(ring)-1)==-EINVAL);
    assert(!a.rx.cps);
    for (int reuse=0;reuse<=1;reuse++) for (int half=0;half<3;half++)
    for (int word=0;word<CPS_WORDS;word++) {
        init(&a,1);
        assert(!prepare_area(&a.rx,24000,ring,ring,sizeof(ring)));
        fills=checks=0;
        assert(!feedback_trigger(&a.dai,1) && fills==8);
        for (int i=0;i<8*reuse;i++) {
            u32 previous=i==7 ? 0 : (412u<<10)|744;
            for (int j=0;j<CPS_WORDS;j++) {
                assert(ring[i][j]==0xfffffca3u);
                ring[i][j]=previous;
            }
            clock_ns+=TICK_NS;
            struct gpr_resp_pkt p=reply(&a);
            deliver(&a,&p);
            assert(!a.stream.faults && checks==i+1u);
            assert(!consume(&a,a.rt.period_size-1));
            assert(ring[i][word]==previous);
            assert(!consume(&a,1) && fills==9u+i);
            assert(ring[i][word]==0xfffffca3u);
        }
        assert(a.rx.next==0 && ring[0][word]==0xfffffca3u);
        u32 sample=(412u<<10)|558;
        for (int j=0;j<CPS_WORDS;j++)
            if (j!=word) ring[0][j]=sample;
        if (half) {
            size_t offset=(half-1)*2;
            memcpy((char *)&ring[0][word]+offset, (char *)&sample+offset, 2);
        }
        clock_ns+=TICK_NS;
        reject(&a,reply(&a));
        assert(strstr(diagnostic,"incomplete CPS word") && checks==8u*reuse+1);
        assert(a.port.sends==8u*(1+reuse));
    }
}
int main(void)
{
    struct fixture a,b;
    start(&a,0);start(&b,1);
    for (int i=0;i<1000;i++) {
        clock_ns+=TICK_NS+((i&1)?2000000:-2000000);
        good(i&1?&a:&b);good(i&1?&b:&a);
    }
    faults(0);faults(1);
    wake_clock(0);wake_clock(1);
    backlog(0);backlog(1);
    assert(!fills && !checks);
    cps_writes();
    feedback_cookie=UINT32_MAX-8;
    start(&a,0);init(&b,1);
    assert(feedback_trigger(&b.dai,1)==-EPIPE && !b.port.sends);
    return 0;
}
"""
