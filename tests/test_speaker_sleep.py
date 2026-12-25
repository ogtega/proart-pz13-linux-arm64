# SPDX-License-Identifier: MIT
"""Run the machine driver's sleep callback with instrumented runtime PM."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class SpeakerSleep(unittest.TestCase):
    @unittest.skipUnless(shutil.which("cc"), "requires a C compiler")
    def test_suspend_order(self):
        patches = Path(__file__).resolve().parents[1] / "kernel/patches"
        patch = (patches / (patches / "series").read_text().strip()).read_text()
        code = "\n".join(line[1:] for line in patch.splitlines()
                         if line.startswith("+") and not line.startswith("+++"))
        start = code.index("static int pz13_speaker_sleep(")
        end = code.index("static void pz13_speaker_exit(", start)
        self.assertIn("cpu_dai->id != WSA_CODEC_DMA_RX_0", code)
        self.assertIn('!of_machine_is_compatible("asus,proart-pz13")', code)
        self.assertIn("rtd->dai_link->num_codecs != 4", code)
        self.assertIn("unregister_pm_notifier(&data->speaker_pm)", code)
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "sleep"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Werror", "-x", "c",
                            "-", "-o", exe], input=MOCK + code[start:end] + CASES,
                           text=True, check=True)
            subprocess.run([exe], check=True)


MOCK = r"""
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <string.h>
#define PM_SUSPEND_PREPARE 3
#define NOTIFY_DONE 0
#define NOTIFY_OK 1
#define dev_dbg(...) ((void)0)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof(*(a)))
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#define snd_soc_rtd_to_codec(rtd, i) (&(rtd)->dais[i])
#define of_device_is_compatible(node, type) (!strcmp((node), (type)))
struct notifier_block { int unused; };
struct device { struct device *parent; const char *of_node; };
struct snd_soc_pcm_runtime { struct { struct device *dev; } dais[4]; };
struct x1e80100_snd_data {
    struct notifier_block speaker_pm;
    struct snd_soc_pcm_runtime *speaker;
};
static struct device path[5];
static int calls, failure, error;
static int pm_runtime_suspend(struct device *dev)
{
    assert(calls < 5 && dev == &path[calls]);
    int i = calls++;
    return i == failure ? error : i % 2; /* 1 means already suspended */
}
"""

CASES = r"""
int main(void)
{
    struct snd_soc_pcm_runtime rtd = { .dais = {
        {path}, {path+1}, {path+3}, {path+4} } };
    struct x1e80100_snd_data data = { .speaker = &rtd };
    struct notifier_block *nb = &data.speaker_pm;
    path[0].parent = path[1].parent = path + 2;
    path[2].parent = path + 3;
    path[4].of_node = "qcom,x1e80100-lpass-wsa-macro";
    assert(pz13_speaker_sleep(nb, 4, NULL) == NOTIFY_DONE && !calls);
    for (failure = 0; failure < 5; failure++) {
        int errors[] = {-EAGAIN, -EBUSY, -EIO};
        for (int i = 0; i < 3; i++) {
            calls = 0;
            error = errors[i];
            assert(pz13_speaker_sleep(nb, PM_SUSPEND_PREPARE, NULL) == NOTIFY_DONE);
            assert(calls == failure + 1);
        }
    }
    calls = 0;
    assert(pz13_speaker_sleep(nb, PM_SUSPEND_PREPARE, NULL) == NOTIFY_OK);
    assert(calls == 5);
    calls = 0;
    path[1].parent = NULL;
    assert(pz13_speaker_sleep(nb, PM_SUSPEND_PREPARE, NULL) == NOTIFY_DONE && !calls);
    path[1].parent = path + 2;
    path[4].of_node = "other";
    assert(pz13_speaker_sleep(nb, PM_SUSPEND_PREPARE, NULL) == NOTIFY_DONE && !calls);
    return 0;
}
"""
