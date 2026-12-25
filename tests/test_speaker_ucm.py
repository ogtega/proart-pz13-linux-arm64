# SPDX-License-Identifier: MIT
from pathlib import Path
import tempfile
import unittest

from scripts import speaker_ucm


class SpeakerVerb(unittest.TestCase):
    def test_stereo_and_fallback(self):
        sense = ''.join(f"""\tcset "name='Spkr{s} VISENSE Switch' 0"\n"""
                        for s in ('Left', 'Right'))
        defaults = 'EnableSequence [\n' + sense + '\tcset "PA 2"\n]\n'
        verb = ('SectionVerb {\n\tEnableSequence [\n\t]\n'
                f'\tInclude.wsae.File "/{speaker_ucm.ENABLE}"\n'
                '}\nSectionDevice."Speaker" {\n'
                + ''.join(f'\t{action}Sequence [\n'
                          + ''.join('\t' + line for line in sense.splitlines(True))
                          + '\t]\n' for action in ('Enable', 'Disable'))
                + '\tValue { PlaybackChannels 4 }\n}\n')
        mic = 'SectionDevice."Mic" {\n\tValue { CaptureChannels 2 }\n}\n'
        output = speaker_ucm.render(verb + mic, defaults)
        stereo, fallback = output.split('\n\tFalse {')
        self.assertIn('(^| )PZ13-SPK2( |$)', stereo)
        self.assertIn('PlaybackChannels 2', stereo)
        self.assertIn('cset "PA 2"', stereo)
        self.assertNotIn('VISENSE', stereo)
        self.assertNotIn('Include.wsae', stereo)
        self.assertIn('PlaybackChannels 4', fallback)
        self.assertIn(speaker_ucm.ENABLE, fallback)
        self.assertEqual(fallback.count('VISENSE'), 4)
        self.assertEqual(output.count(mic), 1)
        with self.assertRaises(ValueError):
            speaker_ucm.render(verb + mic, defaults.replace('Left', 'Other'))

    def test_changed_sources_are_rejected(self):
        with tempfile.TemporaryDirectory() as d:
            for path in speaker_ucm.SOURCES:
                source = Path(d, path)
                source.parent.mkdir(parents=True, exist_ok=True)
                with self.assertRaises(FileNotFoundError):
                    speaker_ucm.read(Path(d), path)
                source.write_bytes(b'changed')
                with self.assertRaisesRegex(ValueError, 'Unreviewed'):
                    speaker_ucm.read(Path(d), path)
