# SPDX-License-Identifier: MIT
"""Exercise the SoundWire, card and pause callbacks from reviews 64–68."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

PATCH = Path(__file__).resolve().parents[1] / 'patches/64-asoc-pz13-speaker-teardown.patch'


def patch_code(path):
    return '\n'.join(line[1:] for line in path.read_text().splitlines()
                     if line.startswith((' ', '+')))


class SpeakerTeardown(unittest.TestCase):
    @unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
    def test_retry_after_failed_close(self):
        src = patch_code(PATCH)
        helpers = src[src.index('int qcom_snd_sdw_prepare('):
                      src.index('EXPORT_SYMBOL_GPL(qcom_snd_sdw_hw_free)')]
        callbacks = src[src.index('static bool x1e80100_pz13_speaker('):
                        src.index('static const struct snd_soc_ops')]
        self.assertIn('.startup = x1e80100_snd_startup,', src)
        self.assertIn('data->card = card;', src)
        self.run_fixture(MOCK + helpers + callbacks + CASES)
        extra = patch_code(PATCH.with_name('65-asoc-pz13-check-released-ports.patch'))
        release = extra[extra.index('static int x1e80100_pz13_check_slave('):]
        setup = callbacks[:callbacks.index('static int x1e80100_snd_hw_free(')]
        self.run_fixture(MOCK + helpers + setup + BUS + release + BANK_CASES)

    @unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
    def test_shared_release(self):
        src = patch_code(PATCH.with_name('66-asoc-pz13-shared-release.patch'))

        def between(start, end):
            pos = src.index(start)
            return src[pos:src.index(end, pos)]

        self.assertIn('.prepare = qcom_swrm_prepare,', src)
        self.assertIn('.startup = x1e80100_snd_startup,', src)
        self.run_fixture(MOCK + BUS + SHARED +
                         between('static bool pz13_wsa_blocked(', 'static int qcom_swrm_hw_free(') +
                         between('static int qcom_swrm_set_sdw_stream(', 'static void *qcom_swrm_get') +
                         between('int qcom_snd_sdw_prepare(', 'EXPORT_SYMBOL_GPL(qcom_snd_sdw_prepare)') +
                         between('void qcom_snd_sdw_shutdown(', 'EXPORT_SYMBOL_GPL(qcom_snd_sdw_hw_free)') +
                         between('static bool pz13_wsa_link(', 'static int pz13_capture_link(') +
                         between('static int x1e80100_snd_startup(', 'static const struct snd_soc_ops') +
                         SHARED_CASES)

    @unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
    def test_pause_retry(self):
        src = patch_code(PATCH.with_name('67-asoc-dpcm-pause-retry.patch'))
        release = src[src.index('case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:'):
                      src.index('case SNDRV_PCM_TRIGGER_STOP:')]
        self.run_fixture(PAUSE.replace('/* release */', release))

    @unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
    def test_trigger_gate(self):
        src = patch_code(PATCH.with_name('68-asoc-pz13-trigger-check.patch'))
        self.assertIn('.trigger = x1e80100_snd_trigger,', src)
        self.assertIn('data->pz13 = of_machine_is_compatible("asus,proart-pz13");', src)
        functions = []
        for signature in ('static bool pz13_wsa_blocked(', '\nbool qcom_swrm_pz13_ready(struct snd_soc_dai *dai)\n{',
                          'static bool pz13_wsa_link(', 'static int x1e80100_snd_trigger('):
            pos = src.index(signature)
            functions.append(src[pos:src.index('\n}', pos) + 2])
        self.run_fixture(TRIGGER_MOCK + '\n'.join(functions) + TRIGGERS)

    def run_fixture(self, source):
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(['cc', '-std=gnu11', '-O2', '-Wall', '-Werror', '-x', 'c',
                            '-', '-o', 'teardown'], cwd=work, check=True, text=True,
                           input=source)
            subprocess.run(['./teardown'], cwd=work, check=True)


MOCK = r"""
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
enum { WSA_CODEC_DMA_RX_0, WSA_CODEC_DMA_RX_1, WSA_CODEC_DMA_TX_0, WSA_CODEC_DMA_TX_2, MIC };
#define SNDRV_PCM_STREAM_PLAYBACK 0
struct snd_soc_dai { int id; struct sdw_slave *dev; };
struct x1e80100_snd_data { bool stream_prepared[5], speaker_fault, wsa_fault; };
struct snd_soc_pcm_runtime { struct snd_soc_dai cpu; struct x1e80100_snd_data card; };
struct snd_pcm_substream { int stream; struct snd_soc_pcm_runtime *rtd;
                           struct { unsigned channels; } *runtime; };
struct sdw_stream_runtime { int dummy; };
static struct sdw_stream_runtime stream, *lookup = &stream;
static int board = 1, opens, maps, releases, logs, disables, deprepares;
static int map_err, prep_err, enable_err, disable_err, deprepare_err;
#define snd_soc_substream_to_rtd(s) ((s)->rtd)
#define snd_soc_rtd_to_cpu(r,i) (&(r)->cpu)
#define snd_soc_card_get_drvdata(c) (&(c))
#define of_machine_is_compatible(n) board
#define dev_err(...) (++logs)
#define EXPORT_SYMBOL_GPL(n)
#define IS_ERR(p) ((uintptr_t)(p) >= (uintptr_t)-4095)
#define IS_ERR_OR_NULL(p) (!(p) || IS_ERR(p))
#define PTR_ERR(p) ((intptr_t)(p))
#define qcom_snd_sdw_get_stream(s) lookup
#define qcom_snd_is_sdw_dai(id) ((id) != MIC)
#define qcom_snd_sdw_startup(s) (++opens, 0)
#define x1e80100_snd_hw_map_channels(a,n) ((void)(a), (void)(n), ++maps, map_err)
#define snd_soc_dai_set_channel_map(a,b,c,d,e) 0
#define sdw_prepare_stream(s) (assert((s)==&stream), prep_err)
#define sdw_enable_stream(s) (assert((s)==&stream), enable_err)
#define sdw_disable_stream(s) (assert((s)==&stream), ++disables, disable_err)
static int sdw_deprepare_stream(struct sdw_stream_runtime *s)
{
    assert(s==&stream);
    ++deprepares;
    return deprepare_err;
}
#define sdw_release_stream(s) (assert((s)==&stream), ++releases)
"""

CASES = r"""
int main(void)
{
    struct snd_soc_pcm_runtime r = {0};
    struct snd_pcm_substream s = {.rtd=&r};
    typeof(*s.runtime) runtime = {.channels=2};
    s.runtime = &runtime;
    for (int fault=0; fault<4; ++fault) {
        r.card = (struct x1e80100_snd_data){0};
        opens = maps = logs = disables = deprepares = 0;
        disable_err = fault & 1 ? -ETIMEDOUT : 0;
        deprepare_err = fault & 2 ? -EINVAL : 0;
        assert(!x1e80100_snd_startup(&s) && !x1e80100_snd_prepare(&s));
        assert(x1e80100_snd_hw_free(&s) == (disable_err ?: deprepare_err));
        assert(!r.card.stream_prepared[0] && !x1e80100_snd_hw_free(&s));
        assert(disables == 1 && deprepares == 1);
        qcom_snd_sdw_shutdown(&s);
        assert(releases == fault+1);
        assert(logs == !!fault);
        if (!fault) {
            assert(!x1e80100_snd_startup(&s) && !x1e80100_snd_prepare(&s));
            assert(!x1e80100_snd_hw_free(&s));
            continue;
        }
        assert(x1e80100_snd_startup(&s) == -EIO && opens == 1);
        assert(x1e80100_snd_prepare(&s) == -EIO && maps == 1);
        s.stream = 1;
        assert(!x1e80100_snd_startup(&s));
        s.stream = 0;
        r.cpu.id = WSA_CODEC_DMA_RX_1;
        assert(!x1e80100_snd_startup(&s) && !x1e80100_snd_prepare(&s));
        assert(x1e80100_snd_hw_free(&s) == (disable_err ?: deprepare_err));
        r.cpu.id = WSA_CODEC_DMA_RX_0;
    }
    board = 0;
    r.card = (struct x1e80100_snd_data){0};
    assert(!x1e80100_snd_prepare(&s));
    assert(x1e80100_snd_hw_free(&s) == -ETIMEDOUT && !r.card.speaker_fault);
    board = 1;
    map_err = -EINVAL;
    assert(x1e80100_snd_prepare(&s) == -EINVAL && !r.card.speaker_fault);
    map_err = 0;
    for (int i=0; i<6; ++i) {
        r.card = (struct x1e80100_snd_data){0};
        lookup = i < 2 ? NULL : i < 4 ? (void *)-ENXIO : &stream;
        r.card.stream_prepared[0] = i == 1 || i == 3;
        prep_err = i == 4 ? -EBUSY : 0;
        enable_err = i == 5 ? -EAGAIN : 0;
        int expected[] = {-ENODEV,-ENODEV,-ENXIO,-ENXIO,-EBUSY,-EAGAIN};
        assert(x1e80100_snd_prepare(&s) == expected[i]);
        assert(x1e80100_snd_startup(&s) == -EIO);
        assert(x1e80100_snd_hw_free(&s) == (i==1 || i==3 ? expected[i] : 0));
        assert(!r.card.stream_prepared[0] && r.card.speaker_fault);
        qcom_snd_sdw_shutdown(&s);
    }
    assert(releases == 6);
}
"""

BUS = r"""
#define SDW_MAX_DEVICES 11
#define SDW_SLAVE_ATTACHED 1
#define SDW_SCP_DEVNUMBER 0x46
#define SDW_SCP_DEVID_0 0x50
#define SDW_DPN_CHANNELEN_B0(p) (256*(p)+32)
#define SDW_DPN_CHANNELEN_B1(p) (256*(p)+48)
#define BIT(n) (1u<<(n))
#define ARRAY_SIZE(a) (sizeof(a)/sizeof(*(a)))
#define READ_ONCE(v) (v)
struct sdw_slave {
    struct { unsigned mfg_id, part_id, unique_id; } id;
    unsigned dev_num, status;
    int probed, sdw_dev_lock, active, refs;
};
static struct snd_soc_dai codecs[4];
#define for_each_rtd_codec_dais(r,i,d) for ((i)=0; (i)<4 && ((d)=&codecs[i]); ++(i))
#define is_sdw_slave(d) ((d)!=NULL)
#define dev_to_sdw_dev(d) (d)
#define pm_runtime_get_if_in_use(d) ((d)->active ? ++(d)->refs : 0)
#define pm_runtime_put_noidle(d) assert(--(d)->refs==0)
#define mutex_trylock(m) (*(m) ? 0 : ++*(m))
#define mutex_unlock(m) assert(--*(m)==0)
static int reads, fault, at, sensor_port;
static int sdw_read_no_pm(struct sdw_slave *s, int reg)
{
    assert(s->refs==1 && s->sdw_dev_lock==1);
    const int regs[]={0x46,0x50,0x120,0x130,0x220,0x230,0x320,0x330,0x420,0x430,0x50,0x46};
    if (sensor_port) {
        int sensor[]={0x46,0x50,256*sensor_port+32,256*sensor_port+48,0x50,0x46};
        assert(reg==sensor[reads%6]);
    } else {
        assert(reg==regs[reads%12]);
    }
    int v=reg==0x46?s->dev_num:reg==0x50?32+s->id.unique_id:0;
    if (++reads==at) {
        if (fault==0) return -ETIMEDOUT;
        if (fault==1) return v^1;
        if (fault==2) s->status=0;
        if (fault==3) s->dev_num++;
    }
    return v;
}
"""

BANK_CASES = r"""
int main(void)
{
    struct snd_soc_pcm_runtime r = {0};
    struct snd_pcm_substream s = {.rtd=&r};
    typeof(*s.runtime) runtime = {.channels=4};
    s.runtime = &runtime;
    for (int order=0; order<2; order++)
    for (fault=0; fault<4; fault++)
    for (at=0; at<=24; at++) {
        struct sdw_slave a={{0x217,0x204,0},2,1,1,0,1,0};
        struct sdw_slave b={{0x217,0x204,1},1,1,1,0,1,0};
        codecs[order].dev=&a;
        codecs[!order].dev=&b;
        r.card=(struct x1e80100_snd_data){0};
        reads=logs=0;
        assert(!x1e80100_snd_startup(&s) && !x1e80100_snd_prepare(&s));
        assert(!reads);
        int ret=x1e80100_snd_hw_free(&s);
        assert(ret==(at==0?0:fault==0?-ETIMEDOUT:fault==1?-EIO:-ESTALE));
        assert(reads==(at?at:24) && logs==!!at);
        assert(!a.refs && !b.refs && !a.sdw_dev_lock && !b.sdw_dev_lock);
        assert(!x1e80100_snd_hw_free(&s) && reads==(at?at:24));
        assert(x1e80100_snd_startup(&s)==(at?-EIO:0));
        assert(x1e80100_snd_prepare(&s)==(at?-EIO:0));
        assert(r.card.speaker_fault == !!at);
    }
    for (int f=0; f<7; ++f) {
        struct sdw_slave a={{0x217,0x204,0},2,1,1,0,1,0};
        struct sdw_slave b={{0x217,0x204,1},1,1,1,0,1,0};
        codecs[0].dev=&a;
        codecs[1].dev=&b;
        if (f==0) codecs[1].dev=NULL;
        if (f==1) b.id.unique_id=0;
        if (f==2) b.dev_num=2;
        if (f==3) b.sdw_dev_lock=1;
        if (f==4) b.active=0;
        if (f==5) b.probed=0;
        if (f==6) b.id.part_id=0;
        r.card=(struct x1e80100_snd_data){0};
        at=reads=0;
        assert(!x1e80100_snd_prepare(&s));
        assert(x1e80100_snd_hw_free(&s)<0 && r.card.speaker_fault);
        assert(!a.refs && !b.refs && !a.sdw_dev_lock && b.sdw_dev_lock==(f==3));
    }
    /* Other links, rollback without prepare and failed disables skip all reads. */
    r.card=(struct x1e80100_snd_data){0};
    reads=0;
    assert(!x1e80100_snd_hw_free(&s));
    r.cpu.id=WSA_CODEC_DMA_RX_1;
    assert(!x1e80100_snd_prepare(&s) && !x1e80100_snd_hw_free(&s));
    r.cpu.id=WSA_CODEC_DMA_RX_0;
    assert(!reads && !r.card.speaker_fault);
    disable_err=-EINVAL;
    assert(!x1e80100_snd_prepare(&s));
    assert(x1e80100_snd_hw_free(&s)==-EINVAL && reads==0);
}
"""

PAUSE = r"""
#include <assert.h>
#include <stdbool.h>
#include <errno.h>
enum { SNDRV_PCM_TRIGGER_PAUSE_RELEASE, SND_SOC_DPCM_STATE_START, SND_SOC_DPCM_STATE_PAUSED };
struct link { struct { int be_start, be_pause, state; bool fe_pause; } dpcm[1]; };
static int calls, error;
#define soc_pcm_trigger(s,c) (++calls, error)
static int release(struct link *fe, struct link *be)
{
    int cmd=SNDRV_PCM_TRIGGER_PAUSE_RELEASE, stream=0, ret=0;
    switch (cmd) {
    /* release */
    }
next:
    return ret;
}
int main(void)
{
    for (int other=0;other<2;other++) {
        struct link fe={.dpcm={{.fe_pause=true}}};
        struct link be={.dpcm={{.be_start=other,.be_pause=1,
            .state=other ? SND_SOC_DPCM_STATE_START : SND_SOC_DPCM_STATE_PAUSED}}};
        calls=0;
        error=-EIO;
        if (!other) {
            for (int i=0;i<2;i++) {
                assert(release(&fe,&be)==-EIO);
                assert(fe.dpcm[0].fe_pause && be.dpcm[0].be_pause==1);
                assert(!be.dpcm[0].be_start && be.dpcm[0].state==SND_SOC_DPCM_STATE_PAUSED);
            }
            error=0;
        }
        assert(!release(&fe,&be));
        assert(!fe.dpcm[0].fe_pause && !be.dpcm[0].be_pause);
        assert(be.dpcm[0].be_start==other+1 && be.dpcm[0].state==SND_SOC_DPCM_STATE_START);
        assert(calls==(other?0:3));
    }
}
"""

SHARED = r"""
#include <limits.h>
typedef unsigned int u32;
#define SNDRV_PCM_STREAM_CAPTURE 1
struct pz13_feedback { int id; };
static const struct pz13_feedback fb;
#define pz13_feedback_port(id) (board && ((id)==2 || (id)==3) ? &fb : NULL)
static int route_error, clears;
#define pz13_feedback_route(r,p) route_error
#define pz13_capture_ready(r) 0
#define qcom_snd_clear_wsa(s,n) (assert((n)==INT_MAX), ++clears)
struct qcom_swrm_ctrl {
    bool pz13_cps, cps_fault;
    struct { bool bank_error; } bus;
    int nports, num_dout_ports;
    struct sdw_stream_runtime *sruntime[13];
};
static struct qcom_swrm_ctrl controller;
#define dev_get_drvdata(d) (&controller)
#define guard(m) IGNORE_LOCK
#define IGNORE_LOCK(l) ((void)0)
#define PZ13_VI_LEFT 10
#define PZ13_CPS_PORT 13
struct snd_pcm_hw_params { int rate; };
#define params_rate(p) ((p)->rate)
#define params_channels(p) 2
#define params_format(p) 1
#define SNDRV_PCM_FORMAT_S32_LE 1
#define pz13_feedback_alloc(c,s,v) (assert((s)==&stream),0)
#define qcom_swrm_stream_alloc_ports(c,s,p,d) (assert((s)==&stream),0)
#define qcom_swrm_stream_free_ports(c,s) ((void)(s))
"""

SHARED_CASES = r"""
int main(void)
{
    struct snd_soc_pcm_runtime r = {0};
    struct snd_pcm_substream s = {.rtd=&r};
    typeof(*s.runtime) runtime = {.channels=4};
    const int ids[]={WSA_CODEC_DMA_RX_0,WSA_CODEC_DMA_TX_0,WSA_CODEC_DMA_TX_2};
    const int pins[]={0,9,12};
    s.runtime=&runtime;
    for (int path=0; path<3; path++) {
        /* A late error in the controller is invisible to the machine hw_free. */
        struct snd_soc_dai dai={.id=pins[path]};
        struct snd_pcm_hw_params params={path==1 ? 8000 : 24000};
        s.stream=path!=0;
        for (int err=0; err<4; err++) {
            controller=(struct qcom_swrm_ctrl){.pz13_cps=true,.nports=13,.num_dout_ports=9};
            assert(!qcom_swrm_set_sdw_stream(&dai,&stream,s.stream));
            controller.cps_fault=err&1;
            controller.bus.bank_error=err&2;
            int expected=err ? -EIO : 0;
            assert(qcom_swrm_hw_params(&s,&params,&dai)==expected);
            assert(qcom_swrm_prepare(&s,&dai)==expected);
            assert(!qcom_swrm_set_sdw_stream(&dai,NULL,s.stream));
            assert(!controller.sruntime[dai.id]);
            assert(qcom_swrm_set_sdw_stream(&dai,&stream,s.stream)==expected);
            controller.pz13_cps=false;
            assert(!qcom_swrm_prepare(&s,&dai));
        }
        sensor_port=path ? path+4 : 0;
        int total=path ? 12 : 24;
        for (int swap=0; swap<2; swap++)
        for (fault=0; fault<4; fault++)
        for (int inject=-4; inject<=total; inject++) {
            at=inject;
            struct sdw_slave a={{0x217,0x204,0},2,1,1,0,1,0};
            struct sdw_slave b={{0x217,0x204,1},1,1,1,0,1,0};
            codecs[swap].dev=&a;
            codecs[!swap].dev=&b;
            r.card=(struct x1e80100_snd_data){0};
            reads=logs=0;
            for (int i=0;i<3;i++) {
                r.cpu.id=ids[i];
                s.stream=i!=0;
                assert(!x1e80100_snd_startup(&s));
                assert(!x1e80100_snd_prepare(&s));
            }
            r.cpu.id=ids[path];
            s.stream=path!=0;
            disable_err=at==-1 ? -ETIMEDOUT : 0;
            deprepare_err=at==-2 || at==-1 ? -EINVAL : 0;
            lookup=at==-3 ? NULL : at==-4 ? (void *)-ENXIO : &stream;
            int expected=at==-4 ? -ENXIO : at==-3 ? -ENODEV : at==-2 ? -EINVAL :
                         at==0 ? 0 : at==-1 || !fault ? -ETIMEDOUT : fault==1 ? -EIO : -ESTALE;
            assert(x1e80100_snd_hw_free(&s)==expected);
            assert(reads==(at<0?0:at?at:total) && logs==!!at);
            assert(!x1e80100_snd_hw_free(&s));
            assert(!a.refs && !b.refs && !a.sdw_dev_lock && !b.sdw_dev_lock);
            assert(!r.card.stream_prepared[ids[path]]);
            assert(r.card.wsa_fault==!!at);
            lookup=&stream;
            disable_err=deprepare_err=0;
            int failed=!!at;
            for (int i=0;i<3;i++) {
                r.cpu.id=ids[i];
                s.stream=i!=0;
                assert(x1e80100_snd_startup(&s)==(failed?-EIO:0));
                assert(x1e80100_snd_prepare(&s)==(failed?-EIO:0));
            }
            r.cpu.id=MIC;
            s.stream=1;
            assert(!x1e80100_snd_startup(&s) && !x1e80100_snd_prepare(&s));
            /* All initialized links must still be allowed to unwind. */
            a.status=b.status=1;
            a.dev_num=2;
            b.dev_num=1;
            at=0;
            for (int i=0;i<3;i++) {
                r.cpu.id=ids[i];
                s.stream=i!=0;
                reads=0;
                sensor_port=i ? i+4 : 0;
                assert(!x1e80100_snd_hw_free(&s));
                assert(!r.card.stream_prepared[ids[i]]);
                qcom_snd_sdw_shutdown(&s);
            }
            assert(clears==releases && r.card.wsa_fault==failed);
            sensor_port=path ? path+4 : 0;
        }
    }
    r.card=(struct x1e80100_snd_data){0};
    r.cpu.id=WSA_CODEC_DMA_TX_0;
    s.stream=1;
    route_error=-EPERM;
    assert(x1e80100_snd_startup(&s)==-EPERM && !r.card.wsa_fault);
}
"""

TRIGGER_MOCK = r"""
#include <assert.h>
#include <stdbool.h>
#include <errno.h>
#include <stddef.h>
enum { WSA_CODEC_DMA_RX_0, WSA_CODEC_DMA_TX_0, WSA_CODEC_DMA_TX_2, MIC, WSA_CODEC_DMA_RX_1 };
enum { SNDRV_PCM_TRIGGER_START, SNDRV_PCM_TRIGGER_RESUME, SNDRV_PCM_TRIGGER_PAUSE_RELEASE,
       SNDRV_PCM_TRIGGER_STOP, SNDRV_PCM_TRIGGER_PAUSE_PUSH, SNDRV_PCM_TRIGGER_SUSPEND };
struct qcom_swrm_ctrl { bool pz13_cps, cps_fault; struct { bool bank_error; } bus; };
static const int qcom_swrm_pdm_dai_ops;
struct driver { const int *ops; };
struct snd_soc_dai { struct driver *driver; struct qcom_swrm_ctrl *dev; int id; };
struct x1e80100_snd_data { bool pz13, wsa_fault; };
struct snd_soc_pcm_runtime {
    struct x1e80100_snd_data card;
    struct snd_soc_dai cpu, codecs[4];
};
struct snd_pcm_substream { struct snd_soc_pcm_runtime *rtd; };
#define dev_get_drvdata(d) (d)
#define READ_ONCE(x) (x)
#define snd_soc_substream_to_rtd(s) ((s)->rtd)
#define snd_soc_card_get_drvdata(c) (&(c))
#define snd_soc_rtd_to_cpu(r,i) (&(r)->cpu)
#define for_each_rtd_codec_dais(r,i,d) for ((i)=0; (i)<4 && ((d)=&(r)->codecs[i]); ++(i))
"""

TRIGGERS = r"""
int main(void)
{
    struct snd_soc_pcm_runtime r={0};
    struct snd_pcm_substream s={&r};
    struct qcom_swrm_ctrl ctrl={0};
    struct driver other={0}, master={&qcom_swrm_pdm_dai_ops};
    for (int i=0; i<4; ++i) r.codecs[i].driver=&other;
    for (int board=0;board<2;board++)
    for (int id=0;id<5;id++)
    for (int flags=0;flags<8;flags++)
    for (int device=0;device<4;device++)
    for (int cmd=0;cmd<6;cmd++) {
        r.card.pz13=board;
        r.cpu.id=id;
        r.card.wsa_fault=flags&1;
        ctrl.cps_fault=flags&2;
        ctrl.bus.bank_error=flags&4;
        ctrl.pz13_cps=device!=2;
        r.codecs[2].driver=device==1 ? &other : &master;
        r.codecs[2].dev=device==3 ? NULL : &ctrl;
        bool block=board && id<3 && cmd<3 && (flags || device);
        assert(x1e80100_snd_trigger(&s,cmd)==(block ? -EIO : 0));
    }
}
"""
