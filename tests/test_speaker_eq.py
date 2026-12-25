# SPDX-License-Identifier: MIT
import cmath
import json
import math
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


CONFIG = Path(__file__).resolve().parents[1] / 'userspace/90-pz13-speaker-eq.conf'

# Baseline including trim at all band centers and the two diagnostic tones.
EXPECTED_DB = {
    47: -7.127, 141: -7.516, 234: -8.306, 328: -14.173,
    469: -16.175, 550: -14.508, 656: -5.541, 800: -9.002,
    844: -9.999, 1031: -10.167, 1200: -6.884, 1313: -5.537,
    1688: -8.684, 2250: -6.067, 3000: -2.403, 3750: -3.659,
    4410: -2.842, 4688: -4.514, 5813: -5.097, 7125: -4.245,
    9000: -2.450, 11250: -3.603, 13875: -3.990, 19688: -9.186,
}


def peak_magnitude(control, z):
    """Evaluate a 48 kHz peaking biquad at the supplied unit-circle point."""
    w = math.tau * control['Freq'] / 48000
    a = 10 ** (control['Gain'] / 40)
    center = 1 - 2 * math.cos(w) * z + z * z
    width = math.sin(w) * (1 - z * z) / (2 * control['Q'])
    return abs((center + width * a) / (center + width / a))


class MusicTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("cc"), "requires a C compiler")
    def test_linked_music(self):
        if subprocess.call(["cc", "-E", "-include", "ladspa.h", "-"],
                           stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL):
            self.skipTest("requires LADSPA headers")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "music"
            source = Path(__file__).with_name("test_speaker_music.c")
            subprocess.run(["cc", "-O3", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            source, "-lm", "-o", exe], check=True)
            subprocess.run([exe], check=True, timeout=30)

    @unittest.skipUnless(shutil.which("spa-json-dump"), "requires PipeWire tools")
    def test_stereo_music_rule(self):
        def rules(path):
            return json.loads(subprocess.check_output(["spa-json-dump", path]))
        fixed = rules(CONFIG)["monitor.alsa.rules"][0]["matches"][0]
        music = rules(CONFIG.with_name("pz13-music.conf"))
        monitor, = music["monitor.alsa.rules"]
        filter_rule, = music["node.software-dsp.rules"]
        for rule in (monitor, filter_rule):
            self.assertEqual(rule["matches"], [dict(fixed, **{"audio.channels": 2})])
        props = monitor["actions"]["update-props"]
        self.assertEqual(props["channelmix.max-volume"], 1)
        self.assertEqual(props["node.force-rate"], 48000)
        self.assertEqual(props["node.force-quantum"], 256)
        self.assertEqual(props["audio.position"], ["FL", "FR"])
        self.assertEqual(props["audio.format"], "S16LE")
        self.assertEqual(props["audio.rate"], 48000)
        self.assertIs(props["api.alsa.disable-mmap"], True)
        self.assertEqual(props["api.alsa.period-size"], 480)
        self.assertEqual(props["api.alsa.period-num"], 8)
        self.assertIs(props["node.pause-on-idle"], False)
        self.assertIs(props["pz13.music"], True)
        chain = filter_rule["actions"]["create-filter"]["filter-graph"]
        capture, playback = chain["capture.props"], chain["playback.props"]
        self.assertIs(capture["filter.smart"], True)
        self.assertEqual(capture["filter.smart.target"], {
            "pz13.music": True, "audio.channels": 2,
            "api.alsa.card.name": fixed["api.alsa.card.name"],
            "device.profile.name": fixed["device.profile.name"],
        })
        for port in (capture, playback):
            self.assertEqual(port["audio.rate"], 48000)
            self.assertEqual(port["audio.position"], ["FL", "FR"])
            self.assertIs(port["node.pause-on-idle"], False)
        self.assertIs(playback["node.passive"], True)
        self.assertIs(playback["node.dont-fallback"], True)
        graph = chain["filter.graph"]
        node, = graph["nodes"]
        self.assertEqual(node["label"], "pz13_music")
        self.assertEqual(node["plugin"], "/usr/local/lib/ladspa/pz13-music.so")
        self.assertEqual(node["control"], {"Endpoint attenuation (dB)": 0, "Adaptive tone": 1})
        self.assertEqual(graph["inputs"], ["music:In FL", "music:In FR"])
        self.assertEqual(graph["outputs"], ["music:Out FL", "music:Out FR"])


@unittest.skipUnless(shutil.which('spa-json-dump'), 'requires PipeWire tools')
class SpeakerEQ(unittest.TestCase):
    def test_speaker_only(self):
        conf = json.loads(subprocess.check_output(['spa-json-dump', CONFIG]))
        alsa, = conf['monitor.alsa.rules']
        eq, = conf['node.filter-graph.rules']
        name = 'alsa_output.platform-sound.HiFi__Speaker__sink'
        self.assertEqual(alsa['matches'], eq['matches'])
        match, = alsa['matches']
        pattern = match['node.name']
        self.assertEqual(match, {
            'media.class': 'Audio/Sink',
            'api.alsa.card.name': 'X1P42100-ASUS-ProArt-PZ13',
            'device.profile.name': 'HiFi: Speaker: sink',
            'audio.channels': 4,
            'node.name': pattern,
        })
        self.assertTrue(pattern.startswith('~^') and pattern.endswith('$'))
        for suffix in ('', '.2', '.9', '.10', '.99'):
            self.assertRegex(name + suffix, pattern[1:])
        for suffix in ('.0', '.1', '.02', '.100', '.2.3', '.monitor', 'x2'):
            self.assertNotRegex(name + suffix, pattern[1:])
        self.assertNotRegex(name.replace('.', 'x'), pattern[1:])
        self.assertNotRegex(name.replace('Speaker', 'Headphones'), pattern[1:])
        props = alsa['actions']['update-props']
        self.assertEqual(props['audio.position'], ['FL', 'AUX0', 'FR', 'AUX1'])
        self.assertEqual(props['channelmix.max-volume'], 1.0)
        self.assertEqual(props['node.force-quantum'], 256)
        if 'audio.channels' in props:
            self.assertEqual(int(props['audio.channels']), len(props['audio.position']))
        graph, = eq['actions']['create-filter-graph']
        *bands, trim = graph['nodes']
        self.assertEqual([b['label'] for b in bands], ['bq_peaking'] * 22)
        self.assertEqual(trim['label'], 'mixer')
        self.assertAlmostEqual(trim['control']['Gain 1'], 10 ** (-7 / 20), places=6)
        self.assertEqual(graph['inputs'], [bands[0]['name'] + ':In'])
        self.assertEqual(graph['outputs'], [trim['name'] + ':Out'])
        self.assertEqual(graph['links'], [
            {'output': a['name'] + ':Out',
             'input': b['name'] + (':In 1' if b is trim else ':In')}
            for a, b in zip(bands, graph['nodes'][1:])
        ])

    def test_fixed_response(self):
        conf = json.loads(subprocess.check_output(['spa-json-dump', CONFIG]))
        rule, = conf['node.filter-graph.rules']
        graph, = rule['actions']['create-filter-graph']
        *bands, trim = graph['nodes']
        for hz, expected in EXPECTED_DB.items():
            with self.subTest(hz=hz):
                z = cmath.exp(-1j * math.tau * hz / 48000)
                gain = trim['control']['Gain 1']
                for band in bands:
                    gain *= peak_magnitude(band['control'], z)
                self.assertAlmostEqual(20 * math.log10(gain), expected, delta=0.01)
