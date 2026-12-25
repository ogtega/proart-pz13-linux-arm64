# SPDX-License-Identifier: MIT
"""Run the board and DAI checks in reviews 54 and 59 against simulated bindings."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class SupplyLink(unittest.TestCase):
    def test_binding_and_startup(self):
        self.run_binding(False)

    def test_both_inputs(self):
        self.run_binding(True)

    def run_binding(self, dual):
        def function(patch, name):
            path = Path(__file__).resolve().parents[1] / 'patches' / patch
            lines = '\n'.join(s[1:] for s in path.read_text().splitlines()
                              if s.startswith(('+', ' ')) and not s.startswith('+++'))
            start = lines.index('static ' + name + '(')
            return lines[start:lines.index('\n}', start) + 2] + '\n'

        original = '54-asoc-pz13-cps-link.patch'
        code = MOCK + function(original, 'bool wsa_macro_has_cps')
        patch = '59-asoc-pz13-dual-link.patch' if dual else original
        prefix = 'pz13_capture_' if dual else 'pz13_cps_'
        for name in ('int ' + prefix + 'link', 'int ' + prefix + 'ready', 'int x1e80100_add_be_ops'):
            code += function(patch, name)
        cases = CASES.replace('pz13_cps_', prefix)
        if dual:
            cases = cases.replace('    rc = -EIO;', VI + '    rc = -EIO;')
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(['cc', '-std=gnu11', '-Wall', '-Werror', '-x', 'c', '-', '-o', 'link'],
                           input=code + cases, text=True, cwd=work, check=True)
            subprocess.run(['./link'], check=True, timeout=10, cwd=work)


MOCK = r"""
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <string.h>
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#define SNDRV_PCM_RATE_24000 1
#define SNDRV_PCM_FMTBIT_S32_LE 2
static bool pz13 = true;
#define of_machine_is_compatible(s) (pz13 && !strcmp(s, "asus,proart-pz13"))
#define of_property_match_string(n,k,v) strcmp(n,v)
#define of_device_is_compatible(n,s) ((n) && !strcmp(n,s))
struct device { const char *of_node; };
struct snd_soc_dai_link_component { const char *of_node, *dai_name; };
struct snd_soc_dai_link {
    struct snd_soc_dai_link_component codecs[4];
    int no_pcm, num_codecs, capture_only, ignore_suspend;
    int id, init, be_hw_params_fixup;
    const int *ops;
};
struct snd_soc_card { struct snd_soc_dai_link links[3]; };
#define for_each_card_prelinks(c,i,l) for ((i)=0; (i)<3 && ((l)=&(c)->links[i]); (i)++)
#define WSA_CODEC_DMA_TX_0 106
#define WSA_CODEC_DMA_TX_2 109
#define SNDRV_PCM_RATE_8000 8
#define pz13_feedback_port(id) (pz13 && ((id)==WSA_CODEC_DMA_TX_2 || (id)==WSA_CODEC_DMA_TX_0))
static const int x1e80100_snd_init, x1e80100_be_hw_params_fixup, x1e80100_be_ops;
struct snd_soc_pcm_stream { int channels_min, channels_max, rates, formats; };
struct driver { struct snd_soc_pcm_stream capture, playback; };
struct snd_soc_dai { const char *name; struct driver *driver; };
struct snd_soc_pcm_runtime { struct snd_soc_dai_link *dai_link; struct snd_soc_dai *dais[4]; };
#define snd_soc_rtd_to_codec(r,i) ((r)->dais[i])
#define snd_soc_dai_name(d) ((d)->name)
static int rc;
static unsigned int slots = 2, bits = 3;
static int snd_soc_dai_get_channel_map(struct snd_soc_dai *d, unsigned *n, unsigned *m,
                                       void *rx, void *map)
{
    assert(!strcmp(d->name,"wsa_macro_cpsfeedback") || !strcmp(d->name,"wsa_macro_vifeedback"));
    *n = slots;
    *m = bits;
    return rc;
}
"""

CASES = r"""
int main(void)
{
    struct device dev = {"WSA"};
    assert(wsa_macro_has_cps(&dev));
    pz13 = false;
    assert(!wsa_macro_has_cps(&dev));
    pz13 = true;
    dev.of_node = "WSA2";
    assert(!wsa_macro_has_cps(&dev));

    char left[] = "sdw20217020400", right[] = "sdw20217020400";
    struct snd_soc_dai_link l = {.num_codecs=4, .ignore_suspend=1};
    l.codecs[0].of_node = left;
    l.codecs[1].of_node = right;
    assert(pz13_cps_link(&l) == -EINVAL);
    l.no_pcm = 1;
    const char *bad[] = {left, "other", NULL};
    for (int i=0; i<3; i++) {
        l.codecs[1].of_node = bad[i];
        assert(pz13_cps_link(&l) == -EINVAL && !l.codecs[0].dai_name);
    }
    l.codecs[1].of_node = right;
    struct snd_soc_card card = {.links={l,l,l}};
    card.links[0].id = 105;
    card.links[1].id = 110;
    card.links[2].id = WSA_CODEC_DMA_TX_2;
    pz13 = false;
    assert(!x1e80100_add_be_ops(&card) && !card.links[2].capture_only);
    pz13 = true;
    card.links[2].num_codecs = 3;
    assert(x1e80100_add_be_ops(&card) == -EINVAL);
    card.links[2].num_codecs = 4;
    assert(!x1e80100_add_be_ops(&card));
    for (int i=0; i<2; i++)
        assert(!card.links[i].codecs[0].dai_name && card.links[i].ignore_suspend);
    l = card.links[2];
    assert(l.capture_only && !l.ignore_suspend && l.ops == &x1e80100_be_ops);
    assert(!strcmp(l.codecs[0].dai_name,"CPS") && !strcmp(l.codecs[1].dai_name,"CPS"));

    struct driver drv[4] = {0};
    struct snd_soc_dai d[] = {{"CPS"}, {"CPS"}, {"SDW Pin12"}, {"wsa_macro_cpsfeedback"}};
    struct snd_soc_pcm_runtime r = {&l, {d, d+1, d+2, d+3}};
    struct snd_soc_pcm_stream ok = {2,2,SNDRV_PCM_RATE_24000,SNDRV_PCM_FMTBIT_S32_LE};
    for (int i=0; i<4; i++) {
        drv[i].capture = ok;
        d[i].driver = &drv[i];
    }
    assert(!pz13_cps_ready(&r));
    l.num_codecs = 3;
    assert(pz13_cps_link(&l) == -EINVAL && pz13_cps_ready(&r) == -EINVAL);
    l.num_codecs = 4;
    for (int i=0; i<4; i++) {
        r.dais[i] = NULL;
        assert(pz13_cps_ready(&r) == -EINVAL);
        r.dais[i] = &d[3-i];
        assert(pz13_cps_ready(&r) == -EINVAL);
        r.dais[i] = &d[i];
        drv[i].playback.channels_max = 1;
        assert(pz13_cps_ready(&r) == -EINVAL);
        drv[i].playback.channels_max = 0;
        drv[i].capture.channels_min = 1;
        assert(pz13_cps_ready(&r) == -EINVAL);
        drv[i].capture = ok;
        drv[i].capture.rates |= 4;
        assert(pz13_cps_ready(&r) == -EINVAL);
        drv[i].capture = ok;
        drv[i].capture.formats |= 4;
        assert(pz13_cps_ready(&r) == -EINVAL);
        drv[i].capture = ok;
    }
    rc = -EIO;
    assert(pz13_cps_ready(&r) == -EIO);
    rc = 0;
    slots = 1;
    assert(pz13_cps_ready(&r) == -EINVAL);
    slots = 2;
    bits = 5;
    assert(pz13_cps_ready(&r) == -EINVAL);
}
"""

VI = r"""
    card.links[1].id = WSA_CODEC_DMA_TX_0;
    assert(!x1e80100_add_be_ops(&card));
    l = card.links[1];
    assert(l.capture_only && !l.ignore_suspend);
    assert(!strcmp(l.codecs[0].dai_name,"VI") && !strcmp(l.codecs[1].dai_name,"VI"));
    assert(!strcmp(card.links[2].codecs[0].dai_name,"CPS"));
    assert(pz13_capture_ready(&r)==-EINVAL);
    const char *names[]={"VI","VI","SDW Pin9","wsa_macro_vifeedback"};
    for (int i=0;i<4;i++) {
        d[i].name = names[i];
        drv[i].capture.rates = SNDRV_PCM_RATE_8000;
    }
    drv[3].capture = (struct snd_soc_pcm_stream){1,4,SNDRV_PCM_RATE_8000|16,SNDRV_PCM_FMTBIT_S32_LE|4};
    assert(!pz13_capture_ready(&r));
    for (int i=0;i<4;i++) {
        struct snd_soc_pcm_stream saved = drv[i].capture;
        drv[i].capture.rates = SNDRV_PCM_RATE_24000;
        assert(pz13_capture_ready(&r)==-EINVAL);
        drv[i].capture = saved;
        drv[i].capture.formats = 4;
        assert(pz13_capture_ready(&r)==-EINVAL);
        drv[i].capture = saved;
        drv[i].capture.channels_max = 1;
        assert(pz13_capture_ready(&r)==-EINVAL);
        drv[i].capture = saved;
    }
"""
