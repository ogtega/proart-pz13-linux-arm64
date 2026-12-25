# SPDX-License-Identifier: MIT
"""Exercise WirePlumber routing and EQ on private null and file outputs."""
import array
from contextlib import ExitStack
import json
import math
import os
from pathlib import Path
import shlex
import shutil
import subprocess as sp
import sys
import tempfile
import time
import unittest
import wave


TOOLS = ('dbus-run-session', 'pipewire', 'wireplumber', 'pw-cli', 'pw-dump', 'wpctl', 'pw-play')
SOURCE = Path(__file__).resolve().parents[1] / 'userspace'
SPEAKER = 'alsa_output.platform-sound.HiFi__Speaker__sink' + os.environ.get('TEST_SPEAKER_SUFFIX', '')


def stop(proc):
    if proc.poll() is None:
        proc.terminate()
        try:
            proc.wait(timeout=3)
        except sp.TimeoutExpired:
            proc.kill()
            proc.wait()


def wait_for(check):
    deadline = time.monotonic() + 4
    while not check():
        if time.monotonic() >= deadline:
            raise AssertionError('Timed out waiting for ' + check.__name__)
        time.sleep(0.05)


def nodes(objects, kind):
    return [o for o in objects if o['type'].endswith(':Node')
            and o['info']['props'].get('media.class') == kind]


def dump():
    return json.loads(sp.check_output(['pw-dump'], timeout=3))


def tone_peak(window, hz):
    step = math.tau * hz / 48000
    return 2 * math.hypot(*(sum(v * fn(step * i) for i, v in enumerate(window))
                            for fn in (math.sin, math.cos))) / len(window)


def steady_window(data, slot, stage, skip, length, channels=4):
    values = data[slot::channels]
    onset = next((i for i, v in enumerate(values) if abs(v) > 100), None)
    if onset is None or onset + skip + length > len(values):
        raise AssertionError((stage, slot, 'missing or short capture'))
    start = onset + skip
    window = values[start:start + length]
    # A missing block need not start on a 1 ms boundary. Report its full
    # length within the window so a lost graph cycle is recognizable.
    quiet = 0
    for i, sample in enumerate(window):
        quiet = quiet + 1 if abs(sample) < 10 else 0
        if quiet == 48:
            first = i + 1 - quiet
            end = next((j for j in range(i + 1, length) if abs(window[j]) >= 10), length)
            raise AssertionError((stage, slot, 'quiet frames', end - first, 'at frame', start + first))
    return window


def check_music_volume(sink, render_samples, launch, read_output):
    target = str(sink['id'])
    key = 'music:Endpoint attenuation (dB)'

    def processor():
        return next((n for n in nodes(dump(), 'Audio/Sink')
                     if n['info']['props'].get('filter.smart.name') == 'pz13.music'), None)

    wait_for(processor)

    def attenuation():
        node = processor()
        for p in node['info']['params']['Props']:
            params = p.get('params', [])
            if key in params:
                return params[params.index(key) + 1]

    # No padding after the last impulse. The delayed peak must survive player exit.
    impulses = array.array('h', [0]) * (4097 * 2)
    impulses[0] = impulses[-2] = 80
    data = render_samples(('FL', 'FR'), impulses, 48000, pad_end=False)
    left = data[::2]
    first = next((i for i, x in enumerate(left) if abs(x) > 30), None)
    if first is None or first < 100 or len(left) < first + 4352 or any(data[1::2]) or any(
            abs(left[i] - left[i + 4096]) > 1 for i in range(first - 100, first + 256)):
        raise AssertionError('missing or shortened Music response after player exit')

    # Check the loaded two-stage profile before touching any filter controls.
    tone = array.array('h', (round(512 * math.sin(math.tau * i * 3000 / 48000))
                             if c == 0 else 0 for i in range(32768) for c in range(2)))
    for enabled, gain in ((None, 3.9), (0, 6.22), (1, 3.9), (0, 6.22)):
        if enabled is not None:
            sp.run(['pw-cli', 'set-param', str(processor()['id']), 'Props',
                    '{ params = [ "music:Adaptive tone" %d.0 ] }' % enabled],
                   check=True, timeout=3, stdout=sp.DEVNULL)
        data = render_samples(('FL', 'FR'), tone, 48000)
        window = steady_window(data, 0, 'Music tone', 23040, 8192, 2)
        db = 20 * math.log10(tone_peak(window, 3000) / 512)
        if any(data[1::2]) or abs(db - gain) > .3:
            raise AssertionError(('Music tone', enabled, db, gain))

    # This band changes distinctly with the endpoint setting. Measure the file
    # output to catch missing feedback, doubled volume and the wrong dB law.
    tone = array.array('h', (round(.6 * 32768 * math.sin(math.tau * i * 656.25 / 48000))
                             if c == 0 else 0 for i in range(32768) for c in range(2)))
    for fader, gain in ((.75, -11.55), (.5, -4.40), (1, -19.28)):
        sp.run(['wpctl', 'set-volume', target, str(fader)], check=True, timeout=3)
        data = render_samples(('FL', 'FR'), tone, 48000)
        window = steady_window(data, 0, 'Music endpoint', 23040, 8192, 2)
        db = 20 * math.log10(tone_peak(window, 656.25) / (.6 * 32768 * fader**3))
        if any(data[1::2]) or abs(db - gain) > .3:
            raise AssertionError(('Music endpoint', fader, db, gain))
    # Keep the sink running through the first live change after each start.
    Path('silence.raw').write_bytes(bytes(48000 * 4 * 5))
    player = launch('pw-play', '--raw', '--rate=48000', '--format=s16', '--channels=2',
                    '--channel-map=FL,FR', '--target=' + SPEAKER, 'silence.raw')
    wait_for(lambda: processor()['info']['state'] == 'running' and attenuation() == 0)
    for volumes, control in (('0.125 0.125', 18.0625), ('0.125 0.5', 6), ('0.5 0', 6),
                             ('0 0.00001', 75), ('1 1', 0)):
        sp.run(['pw-cli', 'set-param', target, 'Props', '{ channelVolumes = [ ' + volumes + ' ] }'],
               check=True, timeout=3, stdout=sp.DEVNULL)
        wait_for(lambda: attenuation() == control)
    stop(player)
    read_output()
    sp.run(['wpctl', 'set-mute', target, '1'], check=True, timeout=3)
    if any(render_samples(('FL', 'FR'), tone, 48000)):
        raise AssertionError('Music endpoint ignored mute')
    sp.run(['wpctl', 'set-mute', target, '0'], check=True, timeout=3)


def check_output(launch, *, peak_test=False, prime=False, volume_test=False, split=False, music=False):
    manager = launch('wireplumber', '-p', 'policy')
    pcm = 'pz13check' if prime else 'test'
    # Manual nodes bypass the ALSA monitor. Copy its speaker settings.
    settings = ''
    channels, position = (2, 'FL FR') if music else (4, 'FL AUX0 FR AUX1')
    if peak_test or split or music:
        profile = 'pz13-music.conf' if music else '90-pz13-speaker-eq.conf'
        config = json.loads(sp.check_output(['spa-json-dump', SOURCE / profile]))
        rule, = config['monitor.alsa.rules']
        props = rule['actions']['update-props']
        keys = ('channelmix.max-volume', 'node.force-quantum')
        if music:
            keys += ('node.pause-on-idle', 'pz13.music')
        settings = ''.join(f'{key}={json.dumps(props[key])} ' for key in keys)
    desc = ('{ factory.name=api.alsa.pcm.sink api.alsa.path=' + pcm + ' media.class=Audio/Sink '
            f'{settings}object.linger=true audio.format=S16LE audio.rate=48000 audio.channels={channels} '
            f'audio.position=[ {position} ] api.alsa.card.name="X1P42100-ASUS-ProArt-PZ13" '
            'device.profile.name="HiFi: Speaker: sink" node.name=' + SPEAKER + ' }')
    sp.run(['pw-cli', 'create-node', 'adapter', desc], check=True, timeout=3)
    sink, = [n for n in nodes(dump(), 'Audio/Sink') if n['info']['props'].get('node.name') == SPEAKER]
    if sink['info']['props'].get('api.alsa.path') != pcm:
        raise RuntimeError('Expected the private file sink')

    # Async pw-play can disconnect before the graph consumes its last block.
    # Synchronize only the unpadded test players with the virtual sink.
    sync_player = dict(os.environ, PIPEWIRE_PROPS='{ node.async = false }')

    def render_samples(layout, tone, rate, *, pulse=False, quantum=None, pad_end=True):
        pad = array.array(tone.typecode, [0]) * (rate // 4 * len(layout))
        pcm = (pad + tone + pad if pad_end else pad + tone).tobytes()
        wait_for(lambda: any(o['type'].endswith(':Metadata') and
                             o['props'].get('metadata.name') == 'default' for o in dump()))
        if pulse:
            assert tone.typecode == 'h'
            # Plain PCM WAV carries no channel mask. Supply the known order at playback.
            with wave.open('plain.wav', 'wb') as wav:
                wav.setparams((len(layout), 2, rate, 0, 'NONE', ''))
                wav.writeframes(pcm)
            roles = dict(FL='front-left', FR='front-right', FC='front-center', LFE='lfe',
                         RL='rear-left', RR='rear-right', SL='side-left', SR='side-right')
            sp.run(['paplay', '--server=unix:' + str(Path('pulse/native').absolute()),
                    '--device=' + SPEAKER, '--channel-map=' + ','.join(roles[ch] for ch in layout),
                    'plain.wav'], check=True, timeout=6)
        else:
            fmt = {'h': 's16', 'f': 'f32'}[tone.typecode]
            env = os.environ.copy() if pad_end else sync_player.copy()
            if quantum:
                env['PIPEWIRE_QUANTUM'] = quantum
            sp.run(['pw-play', '--raw', f'--rate={rate}', '--format=' + fmt, '--channels=' + str(len(layout)),
                    '--channel-map=' + ','.join(layout), '--latency=1024', '--target=' + SPEAKER, '-'],
                   input=pcm, check=True, timeout=6, env=env)
        if not pad_end:
            sink_file = Path('samples.raw')
            end = sink_file.stat().st_size + 4800 * channels * 2
            wait_for(lambda: sink_file.stat().st_size >= end)
        return read_output()

    def read_output():
        sp.run(['pw-cli', 'send-command', str(sink['id']), 'Suspend', '{}'],
               check=True, timeout=3, stdout=sp.DEVNULL)
        wait_for(lambda: any(n['id'] == sink['id'] and n['info']['state'] == 'suspended'
                             for n in nodes(dump(), 'Audio/Sink')))
        # Dropping a client's clock request can reopen ALSA before Suspend.
        data = array.array('h')
        for samples in [Path('samples.raw'), *sorted(Path('.').glob('samples.raw.[0-9][0-9][0-9][0-9]'))]:
            part = array.array('h', samples.read_bytes())
            samples.unlink()
            if len(part) % channels:
                raise AssertionError('partial frame on speaker reopen')
            data.extend(part)
        if not data or (not music and any(data[1::2])):
            raise AssertionError('missing frames or nonzero AUX slot')
        return data

    def render_overlap(level):
        players = []
        for hz in (3000, 4500):
            pcm = array.array('h', (round(level * math.sin(math.tau * i * hz / 48000))
                                    for i in range(480) for _ in range(2)))
            path = Path(f'{hz}.raw')
            path.write_bytes((pcm * 125).tobytes())
            players.append(launch('pw-play', '--raw', '--rate=48000', '--format=s16',
                                  '--channels=2', '--channel-map=FL,FR', '--target=' + SPEAKER,
                                  str(path)))
        wait_for(lambda: sum(n['info']['state'] == 'running'
                             for n in nodes(dump(), 'Stream/Output/Audio')
                             if n['info']['props'].get('node.name') != 'pz13.music.output') == 2)
        for player in players:
            if player.wait(timeout=4):
                raise AssertionError('overlapping playback failed')
        if music:
            # Keep advancing after both players exit, beyond the driver's 40 ms timeout.
            sink_file = Path('samples.raw')
            end = sink_file.stat().st_size + 9600 * channels * 2
            wait_for(lambda: sink_file.stat().st_size >= end)
        data = read_output()
        if music and any(data[-2400 * channels:]):
            raise AssertionError('nonzero speaker output in the idle gap')
        return data

    if music:
        wait_for(lambda: any(o['type'].endswith(':Metadata') and
                             o['props'].get('metadata.name') == 'default' for o in dump()))
        check_music_volume(sink, render_samples, launch, read_output)
    if split or music:
        level = 512 if music else 30000
        stride = channels // 2
        stage = 'Music' if music else 'split'
        # Distinguish input resampling from re-instantiating the graph.
        # An activation failure can permanently remove this one stage.
        for clock, source in ((48000, 48000), (48000, 44100), (48000, 96000),
                              (44100, 48000), (48000, 48000), (96000, 48000), (48000, 48000)):
            for key, value in (('quantum', 512 if clock == 96000 else 256), ('rate', clock)):
                sp.run(['pw-metadata', '-n', 'settings', '0', 'clock.force-' + key, str(value)],
                       check=True, timeout=3, stdout=sp.DEVNULL)
            for side in (0, 1):
                tone = array.array('h', (round(level * math.sin(math.tau * i * 3000 / source))
                                        if c == side else 0
                                        for i in range(source // 4) for c in range(2)))
                data = render_samples(('FL', 'FR'), tone, source)
                # Both Music ports stay at 48 kHz even if the graph is resampled.
                if split and clock != 48000:
                    if any(data):
                        raise AssertionError((stage, 'bypass', clock, side))
                    continue
                if any(data[(1 - side) * stride::channels]):
                    raise AssertionError(('wrong speaker', source, side))
                window = steady_window(data, side * stride, stage, 2400, 7200, channels)
                if music:
                    # Stereo Music alone gives 1048.03 counts with a 512-count tone.
                    peak = tone_peak(window, 3000)
                    if abs(peak - 1048) > 2:
                        raise AssertionError(('Music missing or stacked with EQ', source, side, peak))
                elif abs(max(map(abs, window)) - 5847) > 10:
                    raise AssertionError(('unexpected synthetic split level', source, side))
        if music:
            # Two full-scale streams must share the peak limit. Check both
            # fundamentals and an intermodulation product of a clipped sum.
            # Standalone Music with continuous state and 49 quiet blocks between plays.
            for volume, first, second in ((1.0, 13658, 15424), (.5, 16370, 16306),
                                          (1.25, 15207, 16806)):
                sp.run(['wpctl', 'set-volume', str(sink['id']), str(volume)], check=True, timeout=3)
                scale = min(volume, 1) ** 3
                data = render_overlap(32767)
                if max(map(abs, data)) > math.ceil(.9999 * 32768 * scale) + 1:
                    raise AssertionError(('Music mixed peak', volume))
                for slot in (0, 1):
                    window = steady_window(data, slot, 'Music overlap', 12000, 24000, channels)
                    peaks = [tone_peak(window, hz) / scale for hz in (3000, 4500, 1500)]
                    # Allow for different start times of the two clients.
                    if (not math.isclose(peaks[0], first, rel_tol=.05) or
                            not math.isclose(peaks[1], second, rel_tol=.05) or peaks[2] > 100):
                        raise AssertionError(('Music overlap or volume order', volume, slot, peaks))
        return

    if volume_test or peak_test:
        # At half volume a full-scale square only hits the limiter if mixed last.
        level = 32764 if peak_test else 2048
        expected = 287
        if peak_test:
            expected = 4587 if os.environ.get('PZ13_TEST_MIX_DIR') else 3691
        tone = array.array('h', (level if i % 16 < 8 else -level
                                 for i in range(14400) for _ in range(2)))
        for stage in ('first', 'repeat', 'repeat again', 'restart'):
            if stage == 'restart':
                stop(manager)
                manager = launch('wireplumber', '-p', 'policy')
            wait_for(lambda: any(o['type'].endswith(':Metadata') and
                                 o['props'].get('metadata.name') == 'default' for o in dump()))
            sp.run(['wpctl', 'set-volume', str(sink['id']), '0.5'], check=True, timeout=3)
            data = render_samples(('FL', 'FR'), tone, 48000)
            for slot in (0, 2):
                window = steady_window(data, slot, stage, 4800, 4800)
                peak = max(map(abs, window))
                if abs(peak - expected) > 2:
                    raise AssertionError((stage, slot, peak))
        if volume_test:
            return
        sp.run(['wpctl', 'set-volume', str(sink['id']), '1'], check=True, timeout=3)

    if prime:
        serial = str(sink['info']['props']['object.serial'])
        clip = array.array('h', (round(1200 * math.sin(math.tau * i * hz / 48000))
                                 for i in range(960) for hz in (800, 1200)))
        Path('clip.raw').write_bytes(clip.tobytes())

        def play():
            return launch('pw-play', '--raw', '--rate=48000', '--format=s16', '--channels=2',
                          '--channel-map=FL,FR', '--latency=480', '--target=' + SPEAKER, 'clip.raw',
                          env=sync_player)

        def state():
            return nodes(dump(), 'Audio/Sink')[0]['info']['state']

        def request():
            return next((m['value'] for obj in dump() if obj['type'].endswith(':Metadata')
                         and obj['props'].get('metadata.name') == 'settings'
                         for m in obj.get('metadata', []) if m['key'] == 'pz13.request'
                         and m['subject'] == sink['id']), None)

        def reply(key, value):
            args = [value, 'Spa:String'] if value else ['--delete']
            sp.run(['pw-metadata', '-n', 'settings', str(sink['id']), key, *args],
                   check=True, timeout=2)

        wait_for(lambda: any(o['type'].endswith(':Metadata') and
                             o['props'].get('metadata.name') == 'default' for o in dump()))
        first = play()
        wait_for(request)
        token = request()
        assert token.startswith(serial + ':')
        reply('pz13.starting', token)
        time.sleep(0.41)
        # The silent player can be built early but must not wake the sink.
        wait_for(lambda: any(o['info']['props'].get('pz13.prime') == token
                             for o in nodes(dump(), 'Stream/Output/Audio')))
        assert first.poll() is None and state() == 'suspended'
        reply('pz13.armed', token)
        reply('pz13.starting', None)
        wait_for(lambda: state() == 'running')
        assert first.poll() is None
        reply('pz13.ready', serial + ':2')
        assert first.wait(timeout=2) == 0
        # Outlast the startup link, then join during the drain after the long player.
        Path('clip.raw').write_bytes(clip.tobytes() * 21)
        time.sleep(0.024)
        assert state() == 'running' and play().wait(timeout=2) == 0
        Path('clip.raw').write_bytes(clip.tobytes())
        time.sleep(0.05)
        assert state() == 'running' and play().wait(timeout=2) == 0
        assert state() == 'running'
        wait_for(lambda: state() == 'idle')
        data = read_output()
        for slot in (0, 2):
            channel = data[slot::4]
            hits = [i for i, x in enumerate(channel) if abs(x) > 10]
            a, b, c = [hits[0]] + [j for i, j in zip(hits, hits[1:]) if j - i > 300]
            cold, warm = channel[a:a+960], channel[c:c+960]
            # Both short plays can lose the same tail. The first repetition
            # of the long play has identical input and no drain at frame 960.
            reference = channel[b:b+960]
            assert len(cold) == len(warm) == len(reference) == 960
            assert sum(abs(x) > 10 for x in cold) > 880
            for i, samples in enumerate(zip(cold, warm, reference)):
                if max(samples) - min(samples) > 1:
                    raise AssertionError(('startup', slot, i, samples))
            assert max(i for i in hits if i < c) - b >= 21 * 960 - 48
            assert len(channel) - hits[-1] > 4800 and not any(channel[-4800:])

        # The old reader still owns the device after the playback stream closes.
        second = play()
        time.sleep(0.05)
        assert not request() and state() == 'suspended'
        reply('pz13.armed', None)
        wait_for(request)
        assert request() != token
        reply('pz13.armed', request())
        # Reopening with the previous prepare ID must time out in silence.
        assert second.wait(timeout=2) > 0
        wait_for(lambda: state() == 'idle')
        time.sleep(0.21)
        reply('pz13.armed', None)
        reply('pz13.ready', None)
        third = play()
        wait_for(request)
        assert state() == 'suspended'
        reply('pz13.armed', request())
        wait_for(lambda: state() == 'running')
        reply('pz13.ready', serial + ':65535')
        time.sleep(0.03)
        assert third.poll() is None
        # A late readiness announcement cannot undo reader withdrawal.
        reply('pz13.armed', None)
        reply('pz13.ready', serial + ':4')
        assert third.wait(timeout=2) > 0
        wait_for(lambda: state() == 'idle')
        assert not any(read_output()) and manager.poll() is None

        # A latched sink must reject a new client without starting a reader.
        sp.run(['pw-cli', 'destroy', str(sink['id'])], check=True, timeout=3)
        wait_for(lambda: not nodes(dump(), 'Audio/Sink'))
        sp.run(['pw-cli', 'create-node', 'adapter', desc[:-1] + 'pz13.fault=true }'],
               check=True, timeout=3)
        sink, = nodes(dump(), 'Audio/Sink')
        assert play().wait(timeout=0.3) > 0
        assert not request() and state() == 'suspended'
        return

    if peak_test:
        target = str(sink['id'])
        # Compare corrupt float samples against explicit zeros at the EQ input.
        tone = array.array('f', (.25 * math.sin(math.tau * i / period)
                                 for i in range(24000) for period in (16, 40)))
        bad = (math.nan, math.inf, -math.inf, 1e20, -1e6, 3.4e38)
        offsets = [2 * (4800 + 2400 * i) + i % 2 for i in range(len(bad))]
        for i in offsets:
            tone[i] = 0
        reference = render_samples(('FL', 'FR'), tone, 48000)
        for i, value in zip(offsets, bad):
            tone[i] = value
        actual = render_samples(('FL', 'FR'), tone, 48000)
        for slot in (0, 2):
            baseline = steady_window(reference, slot, 'float reference', 2400, 19200)
            result = steady_window(actual, slot, 'float recovery', 2400, 19200)
            if result != baseline:
                raise AssertionError(('corrupt samples reached speaker EQ', slot))

        # A 3 kHz square wave clips after EQ if the limiter runs first.
        for loud in (0, 1):
            for level in (16384, 32764):
                pair = [level, -level // 4]
                if loud:
                    pair.reverse()
                tone = array.array('h', (v if i % 16 < 8 else -v
                                         for i in range(14400) for v in pair))
                data = render_samples(('FL', 'FR'), tone, 48000)
                high = data[2*loud::4]
                low = data[2*(1-loud)::4]
                if max(map(abs, high)) > 29525:
                    raise AssertionError('post-EQ peak exceeded the ceiling')
                window = steady_window(data, 2*loud, 'linked peaks', 4800, 4800)
                expected = 18351 if level == 16384 else 29524
                if abs(max(map(abs, window)) - expected) > 6:
                    raise AssertionError(('peak', loud, level, max(map(abs, window))))
                if any(abs(a + 4*b) > 8 for a, b in zip(high, low)):
                    raise AssertionError('stereo gain diverged')

            # Replay the full-scale case with extra sink gain after the limiter.
            volume = ('1.05', '1.50')[loud]
            sp.run(['wpctl', 'set-volume', target, volume], check=True, timeout=3)
            boosted = render_samples(('FL', 'FR'), tone, 48000)
            for slot in (0, 2):
                baseline = steady_window(data, slot, 'unity', 4800, 4800)
                actual = steady_window(boosted, slot, 'over-amplification', 4800, 4800)
                if baseline != actual:
                    raise AssertionError(('post-limiter gain', volume, slot))
            sp.run(['wpctl', 'set-volume', target, '1.0'], check=True, timeout=3)

        # Each player fits on its own. A per-stream limiter misses their sum.
        for level in (16384, 32767):
            data = render_overlap(level)
            if max(map(abs, data)) > 29525:
                raise AssertionError('mixed peak exceeded the ceiling')
            for slot in (0, 2):
                window = steady_window(data, slot, 'overlap', 12000, 24000)
                peaks = [tone_peak(window, hz) for hz in (3000, 4500)]
                if level == 16384:
                    if abs(peaks[0] - 12425) > 8 or abs(peaks[1] - 11277) > 8:
                        raise AssertionError(('unexpected attenuation', peaks))
                elif min(peaks) < 13000 or abs(max(map(abs, window)) - 29524) > 6:
                    raise AssertionError(('missing mixed signal', peaks))

        # Volume and mute still belong to the sink, including after reopening.
        sp.run(['wpctl', 'set-volume', target, '0.85'], check=True, timeout=3)
        tone = array.array('h', (16384 if i % 16 < 8 else -16384
                                 for i in range(14400) for _ in range(2)))
        for muted in (False, True, False):
            sp.run(['wpctl', 'set-mute', target, str(int(muted))], check=True, timeout=3)
            data = render_samples(('FL', 'FR'), tone, 48000)
            if muted:
                if any(data):
                    raise AssertionError('muted sink emitted audio')
                continue
            for slot in (0, 2):
                window = steady_window(data, slot, 'volume', 4800, 4800)
                if abs(max(map(abs, window)) - 18351 * .85**3) > 6:
                    raise AssertionError(('sink volume', slot, max(map(abs, window))))
        # Change the graph clock, not just the file rate. An activation error
        # can remove the limiter even after the clock returns to 48 kHz.
        if shutil.which('pw-metadata') and not os.environ.get('PZ13_TEST_MIX_DIR'):
            sp.run(['wpctl', 'set-volume', target, '1'], check=True, timeout=3)
            tone = array.array('h', (32764 if i % 16 < 8 else -32764
                                     for i in range(14400) for _ in range(2)))
            # A native player's request must expire on exit. Check an ordinary
            # player immediately afterwards, before changing server metadata.
            for quantum in ('512/96000', None):
                data = render_samples(('FL', 'FR'), tone, 48000, quantum=quantum)
                if data[::4] != data[2::4]:
                    raise AssertionError(('stereo mismatch across clock change', quantum))
                window = steady_window(data, 0, 'player clock', 2400, 9600)
                peak = max(map(abs, window))
                low, high = (14000, 22000) if quantum else (29518, 29530)
                if not low <= peak <= high or max(map(abs, data)) > 29530:
                    raise AssertionError(('player clock', quantum, peak))
            for rate in (44100, 96000, 48000):
                # Keep the private, non-RT player on the 5.33 ms speaker budget
                # at 96 kHz too. This test checks the filter across clock changes.
                sp.run(['pw-metadata', '-n', 'settings', '0', 'clock.force-quantum',
                        '512' if rate == 96000 else '0'], check=True, timeout=3,
                       stdout=sp.DEVNULL)
                sp.run(['pw-metadata', '-n', 'settings', '0', 'clock.force-rate', str(rate)],
                       check=True, timeout=3, stdout=sp.DEVNULL)
                data = render_samples(('FL', 'FR'), tone, 48000)
                for slot in (0, 2):
                    window = steady_window(data, slot, 'graph rate', 4800, 4800)
                    peak = max(map(abs, window))
                    low, high = (29518, 29530) if rate == 48000 else (14000, 22000)
                    if not low <= peak <= high or max(map(abs, data[slot::4])) > 29530:
                        raise AssertionError(('graph clock', rate, slot, peak))
        return

    def render(layout, frequencies, rate=48000, *, pulse=False):
        tone = array.array('h', (int(1800 * math.sin(math.tau * i * hz / rate))
                                 for i in range(rate // 2) for hz in frequencies))
        return render_samples(layout, tone, rate, pulse=pulse)

    for stage, rate in (('first', 48000), ('reopen', 48000), ('restart', 48000),
                        ('music', 44100), ('high-rate', 96000)):
        if stage == 'restart':
            stop(manager)
            launch('wireplumber', '-p', 'policy')
        data = render(('FL', 'FR'), (800, 1200), rate)
        for slot, expected in ((0, -9.002), (2, -6.884)):
            steady = steady_window(data, slot, stage, 4800, 12000)
            gain = 10 * math.log10(2 * sum(v * v for v in steady) / len(steady) / 1800**2)
            if abs(gain - expected) > 0.05:
                raise AssertionError((stage, slot, gain))

    # Each integer frequency completes whole cycles in the one-second window.
    from test_speaker_eq import EXPECTED_DB
    rate = 48000
    steps = [math.tau * hz / rate for hz in EXPECTED_DB]
    mono = [round(1000 * sum(math.sin(i * step) for step in steps)) for i in range(rate)]
    tone = array.array('h', (v for v in mono + mono[:rate // 2] for _ in range(2)))
    data = render_samples(('FL', 'FR'), tone, rate)
    for slot in (0, 2):
        window = steady_window(data, slot, 'multitone', rate // 4, rate)
        errors = []
        for hz, expected in EXPECTED_DB.items():
            peak = tone_peak(window, hz)
            gain = 20 * math.log10(peak / 1000) if peak else -math.inf
            errors.append((abs(gain - expected), hz, gain, expected))
        error, hz, gain, expected = max(errors)
        if error > 0.05:
            raise AssertionError(('multitone', slot, hz, gain, expected))

    # ALSA and SDL3 put the rear pair in different slots. The same role
    # should reach the same speaker at the same level in either layout.
    tags = dict(FL=600, FR=700, FC=800, LFE=80, RL=1000, RR=1100, SL=1200, SR=1300, RC=900)
    reference = {}

    def check_layout(order, *, pulse=False):
        layout = order.split()
        data = render(layout, [tags[ch] for ch in layout], pulse=pulse)
        for slot, active in ((0, {'FL', 'RL', 'SL', 'FC', 'RC', 'LFE'}),
                             (2, {'FR', 'RR', 'SR', 'FC', 'RC', 'LFE'})):
            values = data[slot::4]
            start = next(i for i, v in enumerate(values) if abs(v) > 50)
            window = values[start + 4800:start + 14400]
            if len(window) != 9600:
                raise AssertionError((layout, slot, 'short capture'))
            for ch in layout:
                peak = tone_peak(window, tags[ch])
                previous = reference.setdefault((frozenset(layout), slot, ch), peak)
                if abs(peak - previous) > 5:
                    raise AssertionError((layout, slot, ch, previous, peak))
                if (ch in active and peak < 60) or (ch not in active and peak > 5):
                    raise AssertionError((layout, slot, ch, peak))

    surround = 'FL FR FC LFE RL RR SL SR'
    for order in ('FL FR FC', 'FL FR RL RR', 'FL FR FC SL SR', 'FL FR FC LFE RC SL SR',
                  'FL FR FC LFE RL RR', 'FL FR RL RR FC LFE', 'FL FC FR RL RR LFE',
                  surround, 'FL FR RL RR FC LFE SL SR'):
        check_layout(order)
    if shutil.which('pipewire-pulse') and shutil.which('paplay'):
        launch('pipewire-pulse')
        wait_for(Path('pulse/native').is_socket)
        check_layout(surround, pulse=True)

    # Leave AUX at unity to catch a right channel assigned to slot 1.
    for left, right in ((1, 1), (1, 0), (0, 1), (0, 0), (1, 1)):
        sp.run(['pw-cli', 'set-param', str(sink['id']), 'Props',
                f'{{ channelVolumes: [ {left}.0 1.0 {right}.0 1.0 ] }}'],
               check=True, timeout=3, stdout=sp.DEVNULL)
        data = render(('MONO',), (800,), 16000)
        for slot, enabled in ((0, left), (2, right)):
            peak = max(map(abs, data[slot::4]))
            if (enabled and peak < 600) or (not enabled and peak):
                raise AssertionError((left, right, slot, peak))


def exercise(mode):
    if Path(os.environ['PIPEWIRE_RUNTIME_DIR']) != Path.cwd() or Path('pipewire-0').exists():
        raise RuntimeError('Expected a fresh private PipeWire directory')
    with ExitStack() as stack:
        def launch(*command, stdin=None, env=None):
            proc = sp.Popen(command, stdin=stdin, env=env)
            stack.callback(stop, proc)
            return proc

        file_sink = mode in ('--private-eq', '--private-peak', '--private-prime', '--private-volume',
                             '--private-split', '--private-music')
        if file_sink:
            if any(os.access(p, os.R_OK) or os.access(p, os.W_OK)
                   for p in Path('/dev/snd').glob('*') if not p.is_dir()):
                raise RuntimeError('Audio hardware accessible')
            os.environ['ALSA_CONFIG_PATH'] = str(Path('null.conf').resolve())
            Path('null.conf').write_text('pcm.null { type null }\n'
                                         'pcm.test { type file slave.pcm "null" '
                                         'file "samples.raw" format "raw" truncate false }\n'
                                         'pcm.pz13check "test"\n')
        launch('pipewire')
        wait_for(Path('pipewire-0').is_socket)
        if file_sink:
            return check_output(launch, peak_test=mode == '--private-peak', prime=mode == '--private-prime',
                                volume_test=mode == '--private-volume', split=mode == '--private-split',
                                music=mode == '--private-music')
        smart = mode == '--private-smart'
        for name in (SPEAKER, 'alsa_output.usb-test'):
            position = 'FL AUX0 FR AUX1' if name == SPEAKER and not smart else 'FL FR'
            marker = 'pz13.music=true audio.channels=2 ' if smart and name == SPEAKER else ''
            priority = 1000 if name == SPEAKER else 100
            props = ('{ factory.name=support.null-audio-sink media.class=Audio/Sink '
                     f'object.linger=true {marker}priority.session={priority} audio.position=[ {position} ] '
                     'api.alsa.card.name="X1P42100-ASUS-ProArt-PZ13" '
                     'device.profile.name="HiFi: Speaker: sink" node.name=' + name + ' }')
            sp.run(['pw-cli', 'create-node', 'adapter', props], check=True, timeout=3)
        sinks = {o['info']['props']['node.name']: o['id'] for o in nodes(dump(), 'Audio/Sink')}
        if set(sinks) != {SPEAKER, 'alsa_output.usb-test'}:
            raise AssertionError(sinks)

        def select(name):
            sp.run(['wpctl', 'set-default', str(sinks[name])], check=True, timeout=3)

        def players(graph):
            return [n for n in nodes(graph, 'Stream/Output/Audio')
                    if n['info']['props'].get('node.name') != 'pz13.music.output']

        def linked(channels=None):
            graph = dump()
            streams = players(graph)
            if len(streams) != 1:
                return False
            stream, = streams
            if channels is not None:
                formats = stream['info']['params'].get('Format', [])
                if stream['id'] != stream_id or not any(
                        f.get('mediaSubtype') == 'raw' and f.get('channels') == channels for f in formats):
                    return False
            links = {(o['info']['output-node-id'], o['info']['input-node-id']) for o in graph
                     if o['type'].endswith(':Link') and o['info']['state'] == 'active'}
            destination = sinks[target]
            if smart:
                by_name = {o['info']['props'].get('node.name'): o['id'] for o in graph
                           if o['type'].endswith(':Node')}
                output = by_name.get('pz13.music.output')
                if any((a == output) != (b == sinks[SPEAKER]) for a, b in links):
                    raise AssertionError('Music bypass or wrong output')
                if target == SPEAKER:
                    if (output, sinks[SPEAKER]) not in links:
                        return False
                    destination = by_name.get('pz13.music.input')
            for param in stream['info']['params'].get('Props', []):
                values = param.get('params', [])
                if 'channelmix.normalize' in values:
                    value = values[values.index('channelmix.normalize') + 1]
                    return {b for a, b in links if a == stream['id']} == {destination} and value is expected
            return False

        if mode not in ('--private', '--private-smart'):
            choices = mode == '--private-choices'
            fallback = mode == '--private-fallback'
            encoded = mode == '--private-encoded'
            if choices or encoded:
                options, initial, sequence = ['--choices' if choices else '--encoded'], 6, (2, 6)
            elif fallback:
                options, initial, sequence = ['--fallback'], 6, (8, 2, 6)
            else:
                options, initial, sequence = [], 2, (6, 8, 2)
            target, expected = SPEAKER, initial > 2
            launch('wireplumber', '-p', 'policy')
            proc = launch('./format-test', *options, stdin=sp.PIPE)
            stack.callback(proc.stdin.close)
            wait_for(linked)
            stream_id = nodes(dump(), 'Stream/Output/Audio')[0]['id']
            if choices:
                sp.run(['wpctl', 'set-volume', str(stream_id), '0.37'], check=True, timeout=3)
                sp.run(['wpctl', 'set-mute', str(stream_id), '1'], check=True, timeout=3)

            def muted_at_saved_level():
                stream, = nodes(dump(), 'Stream/Output/Audio')
                props = stream['info']['params']['Props'][0]
                levels = props.get('channelVolumes', [])
                return props.get('mute') and levels and all(abs(v - 0.37**3) < 1e-5 for v in levels)

            def offered():
                stream, = nodes(dump(), 'Stream/Output/Audio')
                offers = stream['info']['params'].get('EnumFormat', [])
                if encoded:
                    expected = [('raw', channels), ('iec958', None)]
                    if channels == 2:
                        expected.reverse()
                    return [(f['mediaSubtype'], f.get('channels')) for f in offers] == expected
                if choices:
                    choice = ({'default': 2, 'min': 2, 'max': 4} if channels == 2 else
                              {'default': 6, 'alt1': 6, 'alt2': 8})
                    return [f.get('channels') for f in offers] == [choice]
                layouts = [channels]
                if fallback:
                    layouts.append(6 if channels == 2 else 2)
                return [f.get('channels') for f in offers] == layouts

            for target in (SPEAKER, 'alsa_output.usb-test', SPEAKER):
                select(target)
                expected = target == SPEAKER and initial > 2
                wait_for(lambda: linked(initial))
                for channels in sequence:
                    proc.stdin.write(str(channels).encode())
                    proc.stdin.flush()
                    wait_for(offered)
                    # Renegotiate in place without moving or replacing the stream.
                    sp.run(['pw-cli', 'send-command', str(stream_id), 'Suspend', '{}'],
                           check=True, timeout=3, stdout=sp.DEVNULL)
                    expected = target == SPEAKER and channels > 2
                    wait_for(lambda: linked(channels))
                    if choices:
                        wait_for(muted_at_saved_level)
            proc.stdin.close()
            if proc.wait(timeout=3):
                raise AssertionError('format test client failed')
            if choices:
                wait_for(lambda: not nodes(dump(), 'Stream/Output/Audio'))
                reopened = launch('./format-test', *options, stdin=sp.PIPE)
                stack.callback(reopened.stdin.close)
                wait_for(linked)
                wait_for(muted_at_saved_level)
            return

        surround = 'FL,FR,FC,LFE,RL,RR'
        manager = None
        for layout, override in [(surround, None), ('FL,FR', None), ('MONO', None),
                                 (surround, True), (surround, False)]:
            options = [] if override is None else [
                '-P', '{ channelmix.normalize=' + str(override).lower() + ' }']
            with open('/dev/zero', 'rb') as silence:
                proc = launch('pw-play', '--raw', '--format=s16', '--rate=48000',
                              '--channels=' + str(len(layout.split(','))),
                              '--channel-map=' + layout, *options, '-', stdin=silence)
                if manager is None:
                    # Exercise the first link before any default-device change.
                    wait_for(lambda: players(dump()))
                    manager = launch('wireplumber', '-p', 'policy')
                if layout == surround:
                    # Keep the player alive across a policy restart and the next move.
                    target, expected = SPEAKER, override is not False
                    wait_for(linked)
                    stop(manager)
                    manager = launch('wireplumber', '-p', 'policy')
                    wait_for(linked)
                for target in (SPEAKER, 'alsa_output.usb-test', SPEAKER):
                    select(target)
                    expected = (target == SPEAKER and layout == surround) if override is None else override
                    wait_for(linked)
                stop(proc)
                wait_for(lambda: not players(dump()))
                for obj in dump():
                    if obj['type'].endswith(':Metadata'):
                        assert all(m['key'] != 'pz13.downmix' for m in obj.get('metadata', []))


class Capture(unittest.TestCase):
    def test_unaligned_gap(self):
        for gap in (47, 48, 256):
            samples = [0] * 7 + [120] * 36 + [-9] * gap + [10] * 32
            data = [value for sample in samples for value in (180, sample)]
            if gap < 48:
                self.assertEqual(steady_window(data, 1, 'tone', 5, 63 + gap, 2), samples[12:])
            else:
                with self.assertRaises(AssertionError) as error:
                    steady_window(data, 1, 'tone', 5, 63 + gap, 2)
                self.assertEqual(error.exception.args[0], ('tone', 1, 'quiet frames', gap, 'at frame', 43))


@unittest.skipUnless(all(shutil.which(tool) for tool in TOOLS), 'requires PipeWire and WirePlumber tools')
class Downmix(unittest.TestCase):
    @unittest.skipUnless(os.environ.get('PZ13_TEST_SPA_DIR') and not Path('/dev/snd').exists(),
                         'requires a private SPA tree with the filter volume patch and no sound devices')
    def test_filter_volume(self):
        self.run_policy('--private-volume')

    @unittest.skipUnless(shutil.which('pw-metadata') and not Path('/dev/snd').exists(),
                         'requires pw-metadata and a sandbox without audio devices')
    def test_feedback_startup(self):
        self.run_policy('--private-prime')

    def require_ladspa(self):
        if not shutil.which('spa-json-dump'):
            self.skipTest('requires spa-json-dump to read the ALSA monitor rule')
        if not shutil.which('cc') or sp.call(['cc', '-E', '-include', 'ladspa.h', '-'],
                                            stdin=sp.DEVNULL, stdout=sp.DEVNULL):
            self.skipTest('requires a C compiler and LADSPA headers')

    @unittest.skipUnless(shutil.which('pw-metadata') and not Path('/dev/snd').exists(),
                         'requires pw-metadata and a sandbox without audio devices')
    def test_split_output(self):
        self.require_ladspa()
        self.run_policy('--private-split')

    @unittest.skipIf(Path('/dev/snd').exists(), 'requires a sandbox without audio devices')
    def test_peak_output(self):
        self.require_ladspa()
        self.run_policy('--private-peak')
        self.run_policy('--private-peak', suffix='.2')

    @unittest.skipUnless(shutil.which('pw-metadata') and not Path('/dev/snd').exists(),
                         'requires pw-metadata and a sandbox without audio devices')
    def test_music_output(self):
        self.require_ladspa()
        self.run_policy('--private-music', '--private-smart')

    @unittest.skipIf(Path('/dev/snd').exists(), 'requires a sandbox without audio devices')
    def test_filter_output(self):
        self.run_policy('--private-eq')
        self.run_policy('--private-eq', suffix='.2')

    def test_speaker_moves(self):
        self.run_policy('--private')
        self.run_policy('--private', suffix='.99')

    def test_format_changes(self):
        if not shutil.which('cc') or not shutil.which('pkg-config') or sp.call(
                ['pkg-config', '--exists', 'libpipewire-0.3']):
            self.skipTest('requires a C compiler and PipeWire development headers')
        self.run_policy('--private-format', '--private-fallback', '--private-choices', '--private-encoded')

    @unittest.skipUnless(os.environ.get('PZ13_TEST_MIX_DIR') and not Path('/dev/snd').exists(),
                         'requires a private SPA tree with the mixer patch and no sound devices')
    def test_mix_before_peak(self):
        self.run_policy('--private-peak', mix_first=True)

    def run_policy(self, *modes, suffix='', mix_first=False):
        with tempfile.TemporaryDirectory() as d:
            if '--private-format' in modes:
                flags = sp.check_output(['pkg-config', '--cflags', '--libs', 'libpipewire-0.3'],
                                        text=True)
                sp.run(['cc', '-Wall', '-Werror', Path(__file__).with_name('test_speaker_format.c'),
                        *shlex.split(flags), '-o', Path(d, 'format-test')], check=True, timeout=20)
            wp = Path(d, 'wireplumber')
            for filename in ('90-pz13-speaker-eq.conf', '93-pz13-downmix.conf', 'pz13-downmix.lua'):
                dest = wp / ('scripts' if filename.endswith('.lua') else 'wireplumber.conf.d')
                dest.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(SOURCE / filename, dest / filename)
            if '--private-music' in modes:
                shutil.copyfile(SOURCE / 'pz13-music.lua', wp / 'scripts/pz13-music.lua')
                plugin = Path(d, 'pz13-music.so')
                sp.run(['cc', '-std=c11', '-O2', '-fPIC', '-shared', SOURCE / 'pz13-music.c',
                        '-lm', '-o', plugin], check=True, timeout=20)
                profile = (SOURCE / 'pz13-music.conf').read_text()
                (wp / 'wireplumber.conf.d/95-pz13-music.conf').write_text(
                    profile.replace('/usr/local/lib/ladspa/pz13-music.so', str(plugin)))
            if '--private-prime' in modes:
                shutil.copyfile(SOURCE / 'pz13-prime.lua', wp / 'scripts/pz13-prime.lua')
                rule = (wp / 'wireplumber.conf.d/93-pz13-downmix.conf').read_text()
                (wp / 'wireplumber.conf.d/94-prime.conf').write_text(
                    rule.replace('pz13-downmix', 'pz13-prime').replace('pz13-policy', 'pz13-prime-policy'))
            if '--private-peak' in modes or '--private-split' in modes:
                plugin = Path(d, 'pz13-peak.so')
                sp.run(['cc', '-std=c11', '-O2', '-fPIC', '-shared', SOURCE / 'pz13-peak.c',
                        '-lm', '-o', plugin], check=True, timeout=20)
                eq = wp / 'wireplumber.conf.d/90-pz13-speaker-eq.conf'
                eq.write_text(eq.read_text().replace('#peak ', '').replace(
                    '/usr/local/lib/ladspa/pz13-peak.so', str(plugin)))
                if '--private-split' in modes:
                    plugin = Path(d, 'pz13-split.so')
                    sp.run(['cc', '-std=c11', '-O2', '-fPIC', '-shared', '-DPZ13_TEST_PLUGIN',
                            Path(__file__).with_name('test_speaker_split.c'), '-lm', '-o', plugin],
                           check=True, timeout=20)
                    eq.write_text(eq.read_text().replace('#split ', '').replace(
                        '/usr/local/lib/ladspa/pz13-split.so', str(plugin)))
            env = dict(HOME=d, PATH=os.environ['PATH'], XDG_RUNTIME_DIR=d, XDG_DATA_HOME=d,
                       TEST_SPEAKER_SUFFIX=suffix,
                       XDG_CONFIG_HOME=d, PIPEWIRE_RUNTIME_DIR=d, PIPEWIRE_REMOTE='pipewire-0')
            if mix_first:
                tree = Path(os.environ['PZ13_TEST_MIX_DIR']).resolve()
                self.assertTrue((tree / 'audioconvert/libspa-audioconvert.so').is_file())
                env['SPA_PLUGIN_DIR'] = env['PZ13_TEST_MIX_DIR'] = str(tree)
                config = json.loads(sp.check_output(['spa-json-dump', eq]))
                limiter = config['node.filter-graph.rules'][0]['actions']['create-filter-graph'][0]
                limiter['channelmix.before'] = True
                eq.write_text(json.dumps(config))
            if '--private-volume' in modes:
                tree = Path(os.environ['PZ13_TEST_SPA_DIR']).resolve()
                self.assertTrue((tree / 'filter-graph/libspa-filter-graph.so').is_file())
                env['SPA_PLUGIN_DIR'] = str(tree)
                eq = wp / 'wireplumber.conf.d/90-pz13-speaker-eq.conf'
                config = json.loads(sp.check_output(['spa-json-dump', eq]))
                graphs = config['node.filter-graph.rules'][0]['actions']['create-filter-graph']
                # Graphs run in reverse order. Map device slots to FL, FR, AUX0, AUX1.
                graphs.insert(0, {
                    'nodes': [dict(type='builtin', name=f'v{i}', label='mixer') for i in range(4)],
                    'inputs': [f'v{i}:In 1' for i in range(4)],
                    'outputs': [f'v{i}:Out' for i in range(4)],
                    'input.volumes': [dict(control=f'v{i}:Gain 1', min=0, max=1, scale='linear')
                                      for i in (0, 2, 1, 3)],
                })
                eq.write_text(json.dumps(config))
            for mode in modes:
                sp.run(['dbus-run-session', '--', sys.executable, str(Path(__file__).resolve()), mode],
                       env=env, cwd=d, timeout=45, check=True)


if __name__ == '__main__' and len(sys.argv) == 2 and sys.argv[1] in (
        '--private', '--private-format', '--private-fallback', '--private-choices',
        '--private-encoded', '--private-eq', '--private-peak', '--private-prime', '--private-volume',
        '--private-split', '--private-music', '--private-smart'):
    exercise(sys.argv[1])
elif __name__ == '__main__':
    unittest.main()
