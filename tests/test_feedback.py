# SPDX-License-Identifier: MIT
"""Exercise the proposed packed capture constraints without opening any devices."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


@unittest.skipUnless(shutil.which("cc"), "requires a C compiler")
class Feedback(unittest.TestCase):
    def test_routes_and_periods(self):
        patch = Path(__file__).resolve().parents[1] / "patches/51-asoc-pz13-feedback-pcm.patch"
        header = patch.read_text().split("+++ b/sound/soc/qcom/pz13-feedback-period.h\n")[1]
        code = "\n".join(line[1:] for line in header.split("diff --git a/sound/soc/qcom/qdsp6/")[0].splitlines()
                         if line.startswith("+") and not line.startswith(("+#include", "+++")))
        put = header.split("static int audioreach_put_audio_mixer(")[1].split("diff --git ")[0]
        body = "\n".join(line[1:] for line in put.splitlines() if line.startswith(("+", " ")))
        code += MIXER + body[body.index("const struct pz13_feedback *p ="):]
        with tempfile.TemporaryDirectory() as tmp:
            for options in ([], ['-DPZ13_FEEDBACK_5MS']):
                subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", *options,
                                "-x", "c", "-", "-o", "test"], cwd=tmp, input=MOCK + code + CASES,
                               text=True, check=True)
                subprocess.run(["./test"], cwd=tmp, check=True)


MOCK = r"""
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
typedef uint32_t u32;
static int admin, board;
#define capable(cap) (admin && (cap) == CAP_SYS_RAWIO)
#define CAP_SYS_RAWIO 17
#define of_machine_is_compatible(s) (board && !strcmp(s, "asus,proart-pz13"))
#define WSA_CODEC_DMA_TX_0 106
#define WSA_CODEC_DMA_TX_2 109
#define SNDRV_PCM_FORMAT_S32_LE 10
#define SNDRV_PCM_FMTBIT_S32_LE (1U << 10)
#define SNDRV_PCM_STREAM_CAPTURE 1
struct snd_soc_pcm_stream { unsigned int channels_min, channels_max, rate_min, rate_max; uint64_t formats; };
struct snd_soc_dai_driver { unsigned int id; struct snd_soc_pcm_stream playback, capture; };
struct snd_soc_dai { struct snd_soc_dai_driver *driver; };
struct snd_soc_dpcm { struct snd_soc_pcm_runtime *fe; };
struct list { unsigned int count; struct snd_soc_dpcm *item; };
struct links { struct list fe_clients, be_clients; };
struct config { int num_cpus; };
struct snd_soc_pcm_runtime { struct links dpcm[2]; struct config *dai_link; struct snd_soc_dai cpu; };
#define list_is_singular(l) ((l)->count == 1)
#define list_first_entry(l,t,m) ((l)->item)
#define snd_soc_rtd_to_cpu(r,i) (&(r)->cpu)
struct snd_pcm_hw_params { unsigned int fmt, rate, channels, frames, bytes, periods, buffer; };
#define params_format(x) ((x)->fmt)
#define params_rate(x) ((x)->rate)
#define params_channels(x) ((x)->channels)
#define params_period_size(x) ((x)->frames)
#define params_period_bytes(x) ((x)->bytes)
#define params_periods(x) ((x)->periods)
#define params_buffer_bytes(x) ((x)->buffer)
"""
MIXER = r"""
struct control { unsigned int graph_id, module_instance_id; };
static struct {
    bool feedback_routing, graph_idr[256], graph_info_idr[256];
    int lock;
} apm;
static struct { int pcm_mutex; } card;
static int updates, result, connected;
#define idr_find(map,key) ((*(map))[key])
static void release(int **lock) { assert(**lock == 1); **lock = 0; }
#define JOIN2(a,b) a##b
#define JOIN(a,b) JOIN2(a,b)
#define guard(type) ACQUIRE
#define ACQUIRE(ptr) int *JOIN(g,__LINE__) __attribute__((cleanup(release))) = (ptr); \
    assert(!*(ptr)); *(ptr) = 1
#define audioreach_connect_sub_graphs(data,s,d,on) (connected = (on))
static int update(void)
{
    assert(!card.pcm_mutex && !apm.lock);
    assert(apm.feedback_routing);
    updates++;
    return result;
}
#define snd_soc_dapm_mixer_update_power(d,k,on,u) update()
static int put(struct control *scontrol, struct control *dapm_scontrol, int on)
{
    typeof(apm) *data = &apm;
    struct { typeof(card) *card; } component = { &card }, *c = &component;
    struct { struct { struct { int value[1]; } integer; } value; } ctl, *ucontrol = &ctl;
    ucontrol->value.integer.value[0] = on;
"""
CASES = r"""
static void reroute(void)
{
    struct control vi = {106, 0x6111}, a = {6, 0x6100};
    struct control cps = {109, 0x60f1}, b = {7, 0x60e0};
    assert(put(&vi, &a, 1) == -ENODEV);
    apm.graph_info_idr[6] = apm.graph_info_idr[7] = true;
    admin = 0;
    assert(put(&cps, &b, 1) == -EPERM);
    admin = 1;
    assert(put(&vi, &b, 1) == -EINVAL && put(&cps, &a, 1) == -EINVAL);
    struct control old_source = {106, 0x6091}, voice = {2, 0x6020};
    assert(put(&old_source, &voice, 1) == -EINVAL);
    assert(put(&old_source, &a, 1) == -EINVAL);
    assert(put(&vi, &voice, 1) == -EINVAL);
    struct control stale_sink = {6, 0x6020};
    assert(put(&vi, &stale_sink, 1) == -EINVAL);
    apm.feedback_routing = true;
    assert(put(&vi, &a, 1) == -EBUSY);
    apm.feedback_routing = false;
    apm.graph_idr[6] = apm.graph_idr[109] = true;
    assert(put(&vi, &a, 0) == -EBUSY && put(&cps, &b, 0) == -EBUSY);
    apm.graph_idr[7] = apm.graph_idr[106] = true;
    for (int i = 0; i < 1000; i++) {
        assert(put(&vi, &a, i & 1) == -EBUSY);
        assert(put(&cps, &b, i & 1) == -EBUSY);
    }
    assert(!updates);
    memset(apm.graph_idr, 0, sizeof(apm.graph_idr));
    assert(put(&vi, &a, 1) == -ENODEV && !connected);
    result = 1;
    assert(put(&vi, &a, 1) == 1 && connected);
    assert(put(&cps, &b, 0) == 1 && !connected);
    assert(updates == 3 && !apm.feedback_routing && !card.pcm_mutex && !apm.lock);
}
static void check(int port, int graph, unsigned int rate, unsigned int bytes)
{
    const struct pz13_feedback *p = pz13_feedback_port(port);
    struct snd_soc_dai_driver dai = { .id = graph, .capture = {2, 2, rate, rate, 1024} };
    struct config cfg = {1};
    struct snd_soc_pcm_runtime fe = {.dai_link = &cfg, .cpu = {&dai}};
    struct snd_soc_pcm_runtime be = {.dai_link = &cfg};
    struct snd_soc_dpcm link = {&fe};
    struct snd_pcm_hw_params valid = {10, rate, 2, bytes / 8, bytes, 8, 8 * bytes};
    assert(p && p->fe == (unsigned int)graph && p->rate == rate);
    fe.dpcm[1].be_clients.count = 1;
    be.dpcm[1].fe_clients = (struct list){1, &link};
    admin = 0;
    assert(pz13_feedback_route(&be, p) == -EPERM);
    admin = 1;
    assert(pz13_feedback_route(&be, p) == 0);
#define REJECT(field,v) do { \
    unsigned int old = field; field = v; \
    assert(pz13_feedback_route(&be, p) == -EINVAL); field = old; \
} while (0)
    REJECT(be.dpcm[1].fe_clients.count, 0);
    REJECT(be.dpcm[1].fe_clients.count, 2);
    REJECT(fe.dpcm[1].be_clients.count, 2);
    REJECT(cfg.num_cpus, 2);
    REJECT(dai.id, 2);
    REJECT(dai.id, 3);
    REJECT(dai.id, graph == 6 ? 7 : 6);
    REJECT(dai.playback.channels_max, 2);
    REJECT(dai.capture.formats, 1025);
    REJECT(dai.capture.rate_max, 48000);
    REJECT(dai.capture.channels_min, 1);
    assert(pz13_feedback_params(p, &valid) == 0);
    unsigned other = bytes == rate / 50 * 8 ? bytes / 4 : bytes * 4;
    struct snd_pcm_hw_params wrong = {10, rate, 2, other / 8, other, 8, 8 * other};
    assert(pz13_feedback_params(p, &wrong) == -EINVAL);
#define BAD(field,v) do { struct snd_pcm_hw_params x = valid; x.field = v; \
    assert(pz13_feedback_params(p, &x) == -EINVAL); } while (0)
    BAD(fmt, 6);
    BAD(rate, 48000);
    BAD(channels, 4);
    BAD(frames, bytes / 4);
    BAD(bytes, 6144);
    BAD(periods, 4);
    BAD(buffer, 0);
}
int main(void)
{
    assert(!pz13_feedback_port(106) && !pz13_feedback_port(109));
    board = 1;
    for (int i = 0; i < 256; i++)
        if (i != 106 && i != 109) assert(!pz13_feedback_port(i));
#ifdef PZ13_FEEDBACK_5MS
    check(106, 6, 8000, 320);
    check(109, 7, 24000, 960);
#else
    check(106, 6, 8000, 1280);
    check(109, 7, 24000, 3840);
#endif
    reroute();
}
"""
