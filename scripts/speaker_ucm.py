# SPDX-License-Identifier: MIT
"""Build a PZ13 HiFi verb for an isolated ALSA configuration."""
import argparse
import hashlib
from pathlib import Path
import textwrap


VERB = 'Qualcomm/x1e80100/PZ13-HiFi.conf'
ENABLE = 'codecs/wsa884x/two-speakers/DefaultEnableSeq.conf'
SOURCES = {
    VERB: '9552b7496b5425da127fc1aef1e5156d612aabe48a84d2afe25ad608789023d9',
    ENABLE: 'b236454409547e5190eafd1728e7b6b7d37097b0a1cd7d1e10287019db1b9e14',
    # ALSA still expands these includes to switch the SoC companders.
    'codecs/qcom-lpass/wsa-macro/Wsa1SpeakerEnableSeq.conf':
        '852db37730fbbfe7158fcc266bc3de52542e37fda706766a9987a3f1c4d7fcd1',
    'codecs/qcom-lpass/wsa-macro/Wsa1SpeakerDisableSeq.conf':
        'f75361eccc17673111568a296626f36a52c4ba405bed850fb5ef1c3ee0a9b85a',
}


def read(root, name):
    data = (root / name).read_bytes()
    if hashlib.sha256(data).hexdigest() != SOURCES[name]:
        raise ValueError(f'Unreviewed UCM input {name}')
    return data.decode()


def render(verb, enable):
    speaker, mic = verb.split('SectionDevice."Mic"')
    # Keep the shared amplifier file and the legacy sequence untouched.
    # Include expands the board defaults after the verb's own commands.
    writes = enable.split('[\n', 1)[1].rsplit(']', 1)[0]
    stereo = speaker.replace(f'\tInclude.wsae.File "/{ENABLE}"\n', '')
    stereo = stereo.replace('\t]\n', textwrap.indent(writes, '\t') + '\t]\n', 1)
    stereo = stereo.replace('PlaybackChannels 4', 'PlaybackChannels 2')
    for side in ('Left', 'Right'):
        line = f"""\t\tcset "name='Spkr{side} VISENSE Switch' 0"\n"""
        if stereo.count(line) != 3:
            raise ValueError(f'Unexpected {side} sensing sequence')
        stereo = stereo.replace(line, '')
    return ('''If.PZ13Speaker {
	Condition {
		Type RegexMatch
		String "${CardComponents}"
		Regex "(^| )PZ13-SPK2( |$)"
	}
	True {
''' + textwrap.indent(stereo.rstrip(), '\t\t') + '''
	}
	False {
''' + textwrap.indent(speaker.rstrip(), '\t\t') + '''
	}
}

SectionDevice."Mic"''' + mic)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ucm2', type=Path, help='source UCM2 directory')
    parser.add_argument('output', type=Path, help='new file in a separate test tree')
    args = parser.parse_args()
    try:
        sources = {name: read(args.ucm2, name) for name in SOURCES}
        result = render(sources[VERB], sources[ENABLE])
        with args.output.open('x') as f:
            f.write(result)
    except (OSError, ValueError) as error:
        parser.error(str(error))
