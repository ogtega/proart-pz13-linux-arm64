# Userspace components

## Stereo Music filter for isolated testing

[pz13-music.c](pz13-music.c) recreates the measured PZ13 Music
mode effect with stereo-linked dynamics, frequency shaping and a sample
limiter. It has no fixed −7 dB trim. Its linked limiter uses the
0.9999 sample ceiling measured in the Windows effect. The earlier
0.901 ceiling still applies to the separate four-channel EQ.
Neither value sets the physical amplifier limit. See the
[response, timing and peak measurements](../docs/build-validation.md#music-filter-without-the-fixed-trim).
The ASUS package also specifies a [per-stream equalizer](../docs/build-validation.md#separating-windows-stream-processing-from-the-music-mix).
The isolated WirePlumber profile enables the approximation so it
starts with the two stages used in the corrected listening test.
Standalone LADSPA hosts can still use Music alone.
With a C11 compiler and LADSPA headers, build from the repository root.

```sh
cc -O3 -std=c11 -fPIC -shared userspace/pz13-music.c -lm -o /tmp/pz13-music.so
```

[pz13-music.conf](pz13-music.conf) is a WirePlumber rule template
for an isolated 48 kHz, two-channel test graph. Set its plugin path
to the test library. Put [pz13-music.lua](pz13-music.lua) in that
session's WirePlumber scripts directory. The rule uses WirePlumber
0.5.13's `node.software-dsp` component to load a
[smart filter](https://pipewire.pages.freedesktop.org/wireplumber/policies/smart_filters.html)
when the stereo speaker appears. Only this speaker gets the
`pz13.music` property. Keep it as the player target. PulseAudio
clients can also list the intermediate filter. The script tells it
how much the endpoint attenuates the louder channel. This adjusts
the individual band thresholds at [lower listening levels](../docs/build-validation.md#music-dynamics-at-different-volume-settings).
The fader and mute stay in PipeWire. This requires neither a new
audio service nor a patched PipeWire. The script holds ordinary
player links until the filter is present. Include both files.
Direct ALSA access and explicit PipeWire links can bypass the policy.

The [combined Music profile](../docs/build-validation.md#starting-music-with-the-stream-effect-enabled)
sets `"Adaptive tone" = 1`. Set that value to 0 in the existing
`control` table for a comparison with Music alone.
The setting follows the spectrum and level of the mixed stereo signal.
It applies [tone and peak control](../docs/build-validation.md#the-dip-after-the-kick)
before Music processes the result. Both stages link the stereo channels.
There is no content classification. Multiple players share one adjustment,
so this approximates the Windows stream effect most closely with a single
player. Do not stack the old 22-band EQ with either Music setting.

The older EQ and peak rules now require four channels. Use the
matching revision of both files when testing them together. The
filter expects 256-frame callbacks. Players can supply 44.1 or
96 kHz audio through normal resampling. Both filter ports request
48 kHz even if another application forces a different graph clock.
The plugin itself emits silence if instantiated at an unsupported rate.
With whole blocks, the filter delays audio by 176 frames (3.67 ms) in
mode only or 352 frames (7.33 ms) with adaptive tone. A split adds
another 256 frames (5.33 ms) until reactivation. These figures exclude
the player, PipeWire queues and speaker hardware.
The rule does not set up sensing or enforce hardware limits. Keep it
off the normal speaker device until the driver independently handles
protection, startup and loss of feedback.
The [tablet system test](../docs/build-validation.md#stock-pipewire-through-the-onboard-speaker-processor)
used the distribution PipeWire with a separate 96-count input guard.
It required a private kernel and the matching board calibration.
The [automatic discovery test](../docs/build-validation.md#loading-speaker-tuning-with-the-sound-card)
also required stereo UCM and a driver that owns the sensor controls.
For an isolated test tree, run
`python3 scripts/speaker_ucm.py UCM2_ROOT NEW_VERB_FILE` against
the reviewed source files. The generator checks the board verb,
amplifier defaults and both LPASS speaker sequences before writing a
new file. ALSA still reads those sequences when it loads the profile.
Use the same UCM2 tree and repeat validation after any update.
The generator refuses to overwrite files. It selects stereo only on
a card reporting the exact `PZ13-SPK2` component. It leaves the
microphone shared.
The rule requests interleaved S16_LE with eight 480-frame periods.
The [buffer tests](../docs/build-validation.md#selecting-the-stereo-speaker-profile-and-measuring-queue-depth)
found missing samples with two periods. The eight-period capacity
is independent of the 256-frame filter quantum. Its observed mean
queue was about 17 ms. The [virtual output test](../docs/build-validation.md#comparing-both-music-renders-through-the-same-speaker-processor)
verified that the slider acts after the Music filter and caps at unity.
The stereo rule [keeps writing silence during brief gaps](../docs/build-validation.md#short-gaps-and-the-end-of-a-sound)
until normal session suspension. This can keep sensing active during
the gap. The [separate filter step](../docs/build-validation.md#preserving-the-end-of-a-sound-on-stock-pipewire)
kept the delayed samples when the final player exited without padding.
An asynchronous player can still drop the last samples before they
reach this filter. Only the unpadded test players force synchronous
delivery.

## GNOME listening profiles

**Stretch goal after Music is ready for everyday use.** Let people
switch the PZ13's built-in speakers between [listening profiles](../docs/research.md#which-speaker-profiles-does-asus-supply)
during playback. No selector ships with the Music test.

Consider a GNOME Shell extension with a Quick Settings menu, or a
standalone Vala app with a GNOME Shell shortcut to its profile picker.
Show the active profile, default to **Music** and remember each user's
last successful choice. Keep switching manual. Offer Game, Movie,
Voice and Dynamic as each is reproduced and checked. Describe what
changes in each mode so people can compare them during playback.

Either interface should request a change from the audio stack and
show the profile it confirms. Keep processing independent of the UI.
Switch in place without a click, a sudden jump in level or a change
to volume, mute or balance. Keep speaker protection active and
preserve the DSP's [temperature history](../docs/build-validation.md#restarting-music-with-a-simulated-hot-speaker),
even when listening effects are **Off**. If a change fails, retain
the last working profile.

Check switching during music, video and a game, including after a
sleep and wake. Confirm that closing the UI leaves audio running and
that headphones, Bluetooth, HDMI and microphone routes are unaffected.

## Built-in speaker EQ

[90-pz13-speaker-eq.conf](90-pz13-speaker-eq.conf) applies the
[fixed speaker curve](../docs/research.md#factory-speaker-curve-and-kick-timing)
inside the normal PipeWire output. Both the channel map and the filter
require an exact match on output class, card, UCM speaker profile
and the four-channel PCM layout.
The speaker node name may include [WirePlumber's collision suffix](../docs/build-validation.md#numbered-speaker-nodes)
from `.2` through `.99`. The rule assigns left and right to PCM slots 0 and 2.
[Single-tone listening tests](../docs/research.md#speaker-channel-identities)
on merge1219 support this mapping for playback.
The 22 peaking filters use a fixed −7 dB trim. Expect less volume at the
same slider setting. The EQ-only configuration has no compressor.
Neither configuration needs a content classifier, extra sink or login
script. Direct ALSA playback bypasses the speaker chain.
The trim provides headroom but cannot prevent every clipped sample.
A [virtual output test](../docs/build-validation.md#peak-headroom-on-a-virtual-speaker)
found clipping with a full-scale 3 kHz square wave. The EQ does
not implement the factory speaker protection loop.

The speaker rule sets `channelmix.max-volume = 1.0` because PipeWire
applies sink volume after the filters. [Requests above 100%](../docs/build-validation.md#speaker-volume-after-the-limiter)
can still appear on the slider. The speaker mixer caps the applied
gain at unity. Check `channelmix.max-volume` in the speaker node's
`Props` with `pw-cli enum-params <sink-id> Props`. This rule leaves
application volume, headphones and external outputs alone.

The speaker sets `node.force-quantum = 256` to address [missed player
deadlines](../docs/build-validation.md#speaker-graph-timing-on-image74)
at 128 frames. At 48 kHz this schedules the graph every 5.33 ms,
2.67 ms longer than at 128 frames. Larger requests can incur more
wakeups. Nodes sharing the speaker graph can inherit its timing.
To revert only this change, remove the `node.force-quantum` line
and restart WirePlumber while idle.

Leave the graph at 48 kHz for ordinary playback, including 96 kHz
files. If a native PipeWire app specifically needs a **96 kHz graph**,
try `PIPEWIRE_QUANTUM=512/96000` for that process only. This keeps
the processing interval at 5.33 ms. A 256-frame interval at that
rate caused [gaps on the PZ13 file output](../docs/build-validation.md#per-player-speaker-clock-and-buffer-size).
The request can affect other players sharing the graph until the
app exits. Remove the setting to revert. Server clock overrides
can take precedence.

For a game using libpulse, try `PULSE_LATENCY_MSEC=20` in that
game's launch environment only. In the [PZ13 buffering test](../docs/build-validation.md#speaker-buffering-during-playback),
this reduced a 40 ms client's stream buffer from 1,216 to 768 frames.
A [paired speaker and microphone test](../docs/build-validation.md#speaker-response-to-the-libpulse-buffer-setting)
measured about 9 ms less delay with the smaller buffer at the login screen.
A 10 ms setting gave the same buffer size. The setting follows the
process across outputs and does not target native PipeWire clients.
Remove it if audio breaks up under load. No system-wide change is needed.

Tested with WirePlumber 0.5.13 and PipeWire 1.6.2 at 48 kHz. The image
needs working PZ13 audio firmware, topology, UCM and the WirePlumber
`node.filter-graph.rules` hook. Check the target version when upgrading.
From the repository root, an image build can stage the
[vendor fragment](https://pipewire.pages.freedesktop.org/wireplumber/daemon/locations.html)
in its Linux root filesystem with GNU install.

```sh
install -Dm0644 userspace/90-pz13-speaker-eq.conf \
  "${DESTDIR:?set DESTDIR to the image root}/usr/share/wireplumber/wireplumber.conf.d/90-pz13-speaker-eq.conf"
```

For a local system-wide installation use `/etc/wireplumber/wireplumber.conf.d/`
instead. Install only one copy. WirePlumber combines rule arrays across
configuration directories. Restart `wireplumber.service` with
`systemctl --user restart wireplumber.service` while audio is idle, or
wait for the next login. To roll back, remove just the installed fragment
and restart the same service. Ensure the previous working speaker
channel map is in place before restarting.

For new images the EQ fragment supplies its own layout. Avoid adding
a wildcard map for `alsa_output.platform-sound.*`. Older lab images
with `51-pz13-speakers.conf` can also assign the speaker layout to
other platform outputs. On the [tested tablet](../docs/build-validation.md#limiting-the-mix-on-the-pz13)
the older fragment is backed up with a `.disabled` suffix. The speaker
rule alone supplies the four-slot map.

Check the selected speaker with `wpctl inspect @DEFAULT_AUDIO_SINK@`.
PipeWire's sink monitor can expose the signal before the EQ. For a live
check, enable PipeWire info logging briefly and play silence through the
speaker. Look for one `loading filter-graph` event on node creation and
`instantiate bq_peaking` for b0 through b21 plus `mixer trim` on all four
channels. Restore the previous log level afterwards.

While the stream is running, use `pw-cli enum-params <sink-id> Format`
to check for four channels at 48 kHz in the order `FL AUX0 FR AUX1`.
Changing just the labels to `FL FR` can [leave four channels active](../docs/research.md#native-stereo-eq-and-diagnostic-playback)
and move right to slot 1. Keep the four-slot map for the standard
topology. [Image74 requires four channels](../docs/build-validation.md#speaker-playback-on-image74-and-virx1220)
on the speaker PCM. The [direct stereo trial](../docs/build-validation.md#december-19-2026-direct-stereo-boot)
required a separate topology and bypassed PipeWire.

With `spa-json-dump` installed, run
`python3 -m unittest discover -s tests -p test_speaker_eq.py -v` to check
the rule and its calculated response at 48 kHz. This checks the source
fragment. It cannot detect whether a running session loaded the EQ.

### Speaker processing on stock PipeWire

Keep the distribution's PipeWire and SPA libraries. WirePlumber matches
the built-in speaker sink and attaches EQ and optional LADSPA processing
in place. Leave volume, balance and mute with the final channel mixer.
This path needs no additional sink, background process or PipeWire patch.
The [stock mixer test](../docs/build-validation.md#split-filter-on-stock-pipewire)
also exercised the experimental split filter this way. A limiter here
sees the signal at full mixer gain even at low listening levels.

Keep hardware protection separate. Direct ALSA playback can bypass the
graph, and a missing plugin can leave audio playing. Any required sensor
validation, shutdown and thermal or excursion limits must cover the
speaker route in the driver and DSP. The current route lacks that
verification. Exclude all four `pipewire-1.6.2-*.patch` experiments
from device builds, including the superseded ALSA probe retry.

The [ALSA discovery rule](#recovering-a-missing-hifi-profile) checks
the card and its nodes after discovery. It uses WirePlumber's Lua
interface and runs outside the audio processing path.

On December 22, both Image74 speaker sessions loaded Ubuntu's filter
chain and ALSA backend alongside `/usr/local/lib/ladspa/pz13-peak.so`.
The installed versions were PipeWire 1.6.2-1ubuntu1.1 and WirePlumber
0.5.13-1ubuntu1. Package verification reported no differences for
`pipewire-bin`, `wireplumber`, `libwireplumber-0.5-0`, `libspa-0.2-modules`,
`libpipewire-0.3-0t64` or `libpipewire-0.3-modules`.

The installed speaker customization consists of the enabled 90 fragment,
the 93 and 94 fragments, their two Lua scripts and one LADSPA library.
All five text files matched the sources after omitting the later
`#split` file-test lines and enabling the `#peak` lines.
On Image74, GCC 15.2.0 and Ubuntu's `ladspa-sdk` 1.17-2 headers built
`check-peak` and `pz13-peak.so` with the commands below. Both builds and
the test exited zero. The rebuilt library matched the installed file
byte for byte. It links only to libm, libc and the ARM64 loader.

After an Ubuntu upgrade, check both package integrity and what the
running processes loaded. A local override can pass the package check.
Run these read-only checks as root on the tablet with audio services
running.

```sh
dpkg -V pipewire-bin wireplumber libwireplumber-0.5-0 libspa-0.2-modules libpipewire-0.3-0t64 libpipewire-0.3-modules
for service in pipewire wireplumber; do
  for pid in $(pgrep -x "$service"); do
    awk -v pid="$pid" '$6 ~ /\/(libspa-(alsa|audioconvert|filter-graph)|libpipewire-module-filter-chain|pz13-peak)\.so$/ { print pid,$6,$7 }' \
      "/proc/$pid/maps" | sort -u
  done
done
```

Expect no package differences and paths under `/usr/lib/` for the
ALSA backend, mixer, filter graph and filter chain. A `(deleted)` suffix
means the process still holds an old file. With the optional limiter, the speaker
server also loads `/usr/local/lib/ladspa/pz13-peak.so`. A loaded library
alone cannot establish filter order or channel mapping. Repeat the
file test below and [check both playback paths](../docs/build-validation.md#overlapping-playback-on-stock-ubuntu-audio).

### Optional linked peak limiter

The [LADSPA plugin](pz13-peak.c) limits digital sample peaks after
the EQ on a 48 kHz four-slot sink. It uses the [factory amplitude
threshold and release measurement](../docs/research.md#amplitude-threshold-stereo-balance-and-recovery).
It applies the same reduction to all four slots. The plugin adds no
lookahead and never boosts the signal. It can change the shape of
transients. The default fragment leaves this stage disabled.

The same library provides a stateless input check, `pz13_clean`,
before the EQ. It replaces NaN, infinity and samples above 64 times
full scale in magnitude with zero. The cutoff allows about 36 dB for
summed streams. It is a software input check with no relationship to
the speaker's electrical limits. A [file test](../docs/build-validation.md#malformed-float-input-on-the-speaker-chain)
reproduced an outlier in one channel reducing the other for over 200 ms.
Both stages operate on the whole mix. The input check cannot restore
other streams' contributions to a corrupt sample.

The speaker PCM runs at 48 kHz. If a client forces another **graph**
rate, the limiter follows that clock and reserves an additional 4 dB
for the final resampler. The normal 48 kHz path stays unchanged,
including when an application plays a 44.1 kHz file. See the
[clock change tests](../docs/build-validation.md#speaker-limiter-across-graph-clock-changes).
This margin is empirical. It cannot bound every resampled waveform.

Build and test on Linux with LADSPA headers. The virtual test requires
`spa-json-dump`, the PipeWire LADSPA backend and a disposable environment without
`/dev/snd`. It builds a private library and uses a temporary configuration.

```sh
cc -std=c11 -O2 tests/test_peak.c -lm -o check-peak
./check-peak
python3 -m unittest discover -s tests -p test_speaker_downmix.py -k peak_output -v
```

To include the tested combination in a **PZ13** image, build the plugin
for the target architecture with LADSPA headers. Include the PipeWire
LADSPA backend. Stage this version in place of the EQ-only rule above.
Use a clean image root and ensure there is no second copy under `/etc`.

```sh
cc -std=c11 -O2 -fPIC -shared -Wl,-z,relro,-z,now,-z,defs,-z,noexecstack \
  userspace/pz13-peak.c -lm -o pz13-peak.so
install -Dm0644 pz13-peak.so \
  "${DESTDIR:?set DESTDIR to the image root}/usr/local/lib/ladspa/pz13-peak.so"
sed '/^#split /d; s/^#peak //' userspace/90-pz13-speaker-eq.conf > 90-pz13-speaker-eq.conf
install -Dm0644 90-pz13-speaker-eq.conf \
  "$DESTDIR/usr/share/wireplumber/wireplumber.conf.d/90-pz13-speaker-eq.conf"
```

Keep all three graphs in one action. List the limiter first, then
the EQ, then the input check. Use the matching library and rule.
The earlier library lacks the `pz13_clean` label.
On the [tested sink](../docs/build-validation.md#linked-digital-peak-limiter)
the graphs ran in reverse list order. A missing library left the EQ
running without any limiting. Confirm the output in the file test.
When replacing a loaded plugin, restart PipeWire and its session services
while idle. Restarting WirePlumber alone can leave the old library mapped.
To revert, restore the original EQ-only fragment first. Restart the
idle WirePlumber session or sign in again, then remove the unused plugin.

The [two-player comparison](../docs/build-validation.md#limiting-the-mix-on-the-pz13)
found that the limiter sees the mix before the output volume slider.
Two loud applications can engage it even at a low listening level.
Ordinary material below the threshold passes unchanged once any previous
gain reduction has decayed. In a [paired replay](../docs/build-validation.md#does-the-installed-peak-limiter-cause-the-dip),
all 20 individual passages passed unchanged. Deliberately aligning
the loudest peaks of two tracks could still trigger a reduction.

The plugin cannot protect against downstream gain, intersample peaks,
direct ALSA playback, heat or excess cone travel. It has no amplifier
feedback. Keep hardware limits unchanged.

### Paired speaker feedback diagnostic

[`pz13-feedback.c`](pz13-feedback.c) checks the two packed sensor streams
used on [TICK1221](../docs/build-validation.md#paired-playback-startup-and-stop-on-tick1221).
It is a single-owner diagnostic for short, quiet test signals. The
installed EQ and peak limiter run independently. Run the synthetic
test without opening any sound device.

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror tests/test_speaker_feedback.c -lm -o check-feedback
./check-feedback
```

Start a new state with `begin` only after silent playback is running.
Pass `observe` one complete voltage/current period and one supply/die
period with separate monotonic host receipt times in microseconds.
Use 1,280 bytes aligned for `int16_t` and 3,840 bytes aligned for
`uint32_t`, respectively. Both inputs use consecutive left and right
planes. An incomplete or misaligned period latches Stop. Call `permit` before
each 480-frame source write. A wait preserves the source position.
Feed zeros during startup and hold after release. On Stop or any I/O
error, drop playback immediately and close both inputs. Reopen before
starting again. The caller owns polling, timeouts during blocked I/O,
queue depth, source level, duration and matching the response to the
stimulus. The helper has no I/O or independent timer.

#### Five millisecond packet replay

The [short-period experiment](../docs/build-validation.md#five-millisecond-speaker-feedback)
uses a separate format. Each 5 ms VI packet holds two 80-halfword
planes. Each CPS packet holds two 120-word planes. Concatenating four
packets of either kind gives the expected byte count for `observe` but
puts the samples in the wrong order.

For a single 5 ms submission to the disconnected DSP, call
`short_dsp_inputs` with the measured TOP_CFG1 value and a separate
`struct dsp_short`. It checks the format, rails and supply range.
It interleaves the speaker planes, putting voltage in the low half
of each word and current in the high half. On failure it clears
the destination if supplied. Discard that block and stop. The caller
must check both timelines, freshness and signal history before use.
Successful conversion alone never grants a write to the speakers.

For offline comparison, call `replay_short_pairs` with a fresh `begin`
state, a zero-based next sequence number and four consecutive
`struct short_pair` records per call. Record receipt times in µs from
the same clock. Each feed must advance by 2.5 to under 7.5 ms and
both receipts must follow the preceding pair. The helper reconstructs
the planes and calls `observe_for_replay` below. It retains 20 ms of
samples per decision. A rejected group clears the output and latches
Stop. Keep the session in this format throughout.
The [physical inputs](../docs/build-validation.md#five-millisecond-physical-feedback)
started about 18 ms apart. Do not pair independently opened inputs by
ordinal position. This helper requires already aligned packets.

For a separate simulation of supply changes, call `short_supply` with
both load tables, its own zero-based next sequence number and all
newly completed CPS packets. With ideal timing at 48 kHz and 256 frames
per callback this takes one or two packets per call. Use the returned
2×2 ceilings with `replay_limits`. On failure the ceilings are zero and
the sequence is invalidated. Discard the run. Sequence numbers check
order only. The helper assumes known timing and speaker assignment.

For [measured callback times](../docs/build-validation.md#five-millisecond-supply-updates-in-pipewire),
zero a `struct supply_replay` and call `replay_supply` once per callback.
Supply all new packets with their original monotonic reader times in
µs. A publication delay can put a read just before the previous callback.
Keep the sequence continuous. A single empty callback sets `held` and
retains the previous limits and timestamp. A second empty call, a gap
of 7.5 ms or more, a packet interval below 2.5 ms or any packet already
7.5 ms old rejects the replay. Discard the state on failure. Recheck
age after rendering. This tracks time since host receipt only. None of
these helpers grant playback permission or change the live monitor.

#### Simultaneous feedback replay

For the [two-feed file test](../docs/build-validation.md#independent-speaker-feedback-clocks),
include [pz13-paired.c](pz13-paired.c) in the test translation unit.
It includes the split and feedback sources. Activate a 48 kHz replay,
connect all eight ports and start a zeroed `struct paired_replay`.
For [repeated opens](../docs/build-validation.md#reopening-the-paired-speaker-filter),
set `opened_us` once when the owner starts the new sensor session,
before either feed starts. Use the receipt clock. Both feeds must
start strictly after this time, including the oldest reading of
a two-packet batch. Zero is the origin for single-session files.
Keep the fault latch outside the filter. PipeWire may destroy the
instance on suspend. A new instance cannot authorize a restart.

For a [clean restart in the same test owner](../docs/build-validation.md#keeping-speaker-heat-across-player-changes),
keep one `struct paired_heat` in trusted RAM for that speaker pair and
calibration. The [interruption tests](../docs/build-validation.md#interrupted-speaker-state-transfers)
use an atomic word in this memory. Verify it is lock-free before
sharing it. The owner initializes `struct paired_heat memory = {
.epoch = HEAT_FIRST };` only once for a known cold simulation.
Zero means stop. Never recreate the initial grant on a player restart.

1. On **every** open, including the first, activate the renderer,
   set `opened_us` in a fresh replay and call
   `paired_restore_heat(&memory, p, &s)` before rendering. Keep
   both instances at stable addresses. Restore consumes the grant
   or the previous close. Opening times must be positive, strictly
   newer than the previous close and below `INT64_MAX`.
2. After the last verified block, stop callbacks and confirm a clean
   drain. In file replay call `paired_save_heat(&memory, p, &s, closed_us)`
   once before deactivation. Use the same monotonic clock.
   For a separate PCM writer use [the checked close](#saving-heat-after-stop)
   instead. Both reject overwritten mixer history, an active pilot
   ramp and nonzero input or program output still ahead of the estimator.
3. End the trial on a failed call, missing state, time reversal,
   interruption or overlapping player. Recheck `paired_fresh`
   before handoff. The owner must enforce exclusive access and
   the independent cutoff. Never serialize this structure or
   accept one from a client.

Only the controller, power filters, conditioned temperature history,
unrecovered pilot misses and gain cross the boundary. The elapsed
gap earns no cooling or recovery credit.
Start both packet sequences, pilot, waveform ring and delivery queue
anew. A restarted estimator must get past its 100 ms baseline and
each side must report 100 consecutive valid milliseconds with a
steady pilot before the linked cut can relax. Hotter readings can
still tighten it. Limit the first downward correction to the usual
0.064 °C per valid millisecond until the estimate catches up.
These are replay rules for a clean handoff. No recovery policy for
loss of the owner or a change of calibration has been established.

Call `paired_render` on each 256-frame block with the filters, pilot
scales, supply tables, a nonblocking reader, its context and a clock.
The reader runs on entry and at each subsequent 48-frame mixer boundary.
Fill the zeroed `struct paired_batch` with up to two new packets per
feed, using **separate** zero-based sequences. Put original host receipt
times in `vt` and `ct` and set `nv` and `nc`. Return the snapshot time
in µs on the same monotonic clock used for receipt and completion.
Never wait for data. Report overflow by returning a count above two
without writing past the arrays. Start with at least one packet of
each type. Either feed may be empty for one callback. Polls inside
that callback do not consume additional holds or refresh the age.

Each VI packet takes the 320-byte current/voltage buffer at TOP_CFG1
zero plus two time-aligned stereo S16 buffers of 240 frames each.
`pcm` is the input to the split stage. `program` is the mixed program
after thermal trim, before the fixed reserve and without the pilot.
Use the waveforms corresponding to the measurements. The caller owns
the storage and alignment. Each CPS packet takes 960 bytes. Keep the
two feeds independent even when both deliver the same number of packets.

For [streaming input](../docs/build-validation.md#streaming-speaker-history-in-stock-pipewire),
attach a zeroed `struct paired_history` to `s.history` before the first
callback and keep it for the whole run. Leave both waveform pointers
null. For each VI packet set `output_frame[i]` to the signed index of
its first rendered frame. Frame zero begins the first callback. Supply
an independently measured origin and advance by 240 frames per packet.
Host receipt time alone cannot establish the origin. The first packet
must lie entirely in known silent pre-roll. Negative indices read as zero.

The ring holds 4,096 stereo frames each of input and output. It captures
the input before in-place writes and removes the fixed 6 dB reserve
from the output while retaining the applied trim. It adds no buffering
delay. The corresponding input starts 143 frames before the output
tag, on a 48-frame boundary. Both ranges must fit in completed history.
A tag jump, an unrepresentable S16 sample or a switch between modes
stops the replay. Reset the ring with the replay after any interruption.

For the [post-mixer replay](../docs/build-validation.md#paired-feedback-after-the-stock-mixer)
set `history.post_mix = true` before starting. For the
[stock mixer transfer test](../docs/build-validation.md#checking-stock-mixer-transfers),
connect four input and four output planes of 256 floats each.
In-place processing is supported. Restore the session grant before
the first block. Check the negotiated 48 kHz format, interleaved
four-slot S16 layout and ring offsets in the adapter. Check the
initial silence separately. Then call
`paired_mixer_input(p, &s, first, pcm, bytes)` once immediately
before each `paired_render`. Start `first` at zero after the prefix
and advance it by 256 per transfer. Each 2,048-byte block carries
left and right in slots 0 and 2. The helper checks both spare slots
for zeros and converts the samples to float by dividing by 32,768.
Stop on either failure. Finish the last render before saving heat.
For a fixed-length test, verify any extra drain blocks are silent
and exclude them from both the history and the writer.

In this mode `paired_render` applies the linked [tail fade](#offline-stereo-travel-model)
before saving the program used to estimate heating. Do not fade it
again at the sink. Changing modes during playback or sending a
fractional S16 count in this mode stops the replay. Use undithered
input. Dither applied before quantization can still break up a run
of zeros. A stereo run of zeros can be a rest or a mute. The
[level comparison](../docs/build-validation.md#speaker-feedback-at-mixer-levels)
keeps the sensing reference out of the program file.
The [live post-mixer check](../docs/build-validation.md#live-feedback-after-the-stock-mixer)
sent a separate quiet copy through a guarded writer. Its 7,500 µs
receipt limit measures sensor freshness, independent of the audio
already queued at the PCM.

For a [continuous pilot comparison](../docs/build-validation.md#rolling-pilot-reference-in-stock-pipewire),
zero a `struct paired_pilot` alongside the history. Call
`paired_pilot_block(&pilot, &s, wave)` once after each successful
`paired_render`, including silence. It reads the saved input and
returns 256 reference samples in a separate `double wave[256]`.
The first 143 samples are zeros. A missing or duplicate block clears
the reference and invalidates the pilot state. Stop on failure and
reset both states before another run. Keep this analysis signal
out of the desktop output.

For the [FIVE1222 timing experiment](../docs/build-validation.md#speaker-timing-without-chirps),
set `history.preroll = true` at initialization. Pass `INT64_MIN` for
unknown positions while sending exact digital silence. Check every
VI and supply packet as usual. The first real tag locks alignment.
Keep that entire callback silent. Even sub-count input during pre-roll
or a return to unknown positions after locking will stop the replay.

In the [startup delay test](../docs/build-validation.md#discarding-a-delayed-pair-before-speaker-playback),
call `paired_start_skip` once on the first 16 monotonic µs timestamps
from each reader, before releasing the graph. The PCM owner must
still be sending zeros. Check the packet identities, continuity,
hardware status and independent raw arrival deadlines separately.
Stop on a negative result. Zero keeps both prefixes. A result of
16 means discard 16 packets from **each** feed and collect fresh
timing data. Never retry a kernel failure or use this after launch.
Check every following receipt interval, including the one across
the prefix boundary. The test waited for at least 54 retained packets
per feed before starting silent graph callbacks.

For the [sensor startup check](../docs/build-validation.md#checking-sensor-values-before-music),
call `short_baseline` once outside the callback, before publishing the
first ready counts. Pass eight records, monotonic time in µs and
the active TOP_CFG1 value. Each column contains that reader's eight
most recent consecutive packets in order. This checks the two streams
independently and makes no alignment claim. Recheck that the newest
receipt on **each** feed is under 7,500 µs old when publishing. Abort
the start on failure. A pass grants no write credit. Continue checking
arrival timing, active routing and sensor values throughout playback.

For the [overlapping startup trial](../docs/build-validation.md#overlapping-speaker-startup-checks)
on FIVE1222, use `short_prime` in the observer with a zeroed
`struct short_start` for each open. Start VI first. Number retained
packets from zero on each feed. Once each has eight packets, pass the
latest eight from each on every receipt, with TOP_CFG1 and a monotonic
microsecond clock. Check continuity and arrival times separately.
`SHORT_WAIT` keeps the graph disconnected. `SHORT_SILENCE` permits
silent warmup after 55 VI and 45 supply packets. Continue until
`SHORT_CHECKED` after at least 58 VI and 54 supply packets. Stop
calling on either `SHORT_CHECKED` or `SHORT_FAILED`. Failure is
terminal for that open. Withhold the clock origin until the second
check succeeds. Keep the independent meter, position and writer
checks below. Neither baseline authorizes program audio.

Outside the callback, `paired_origin_us` takes 24 consecutive playback
pointer transitions for periods 5–28, the first 80 retained VI receipt times
and the number of silent frames submitted before graph frame zero.
Bracket each transition with monotonic µs timestamps. Supply unwrapped
frame positions from submitted frames minus pending frames. The
diagnostic driver reports the last completed frame of each 480-frame
period. The result estimates output start in µs after the first
retained VI packet begins. Pass it and the capture index of replay
packet zero **minus the skip count** to `paired_first_frame`.
**Stop if either clock helper returns zero.** The
first tag must be between −3,200 and −240 frames for this geometry.
The helper rounds the origin to the nearest millisecond and places
the tag on the 143-frame delay grid. Advance by 240 frames for each
replay packet, including packets consumed during silent pre-roll.
Keep the replay sequence zero-based even when discarding complete
packets before graph startup.
The 6,150 µs correction applies only to this measured diagnostic setup.
Recheck it after changes to the driver, routing or buffer geometry.

For the [shorter queue trial](../docs/build-validation.md#removing-one-speaker-period),
use `paired_playback_us(edges)` on the same transitions. This returns
the host time of ALSA start in µs, before the silent prefix and without
the VI correction. Stop on zero. From block 24 onward, before writing,
check `paired_position_ok(start, submitted, pending, before, after)`.
Count all frames successfully submitted since Start, including silence,
without wrapping. Bracket the ALSA availability query with monotonic µs
timestamps and subtract the available frames from 3,840 to get pending
frames. Reject query errors before conversion. For this run the owner
required 481–1,920 pending frames and a query shorter than 2 ms.
Drop on failure. Keep checking block sequence and ownership separately.
This check can miss a one-period error near an edge or a repeated
waveform behind a correctly advancing pointer.

For [clock-following replay](../docs/build-validation.md#following-a-simulated-speaker-clock)
use one `struct paired_cursor c = { .earliest = start, .latest = start };`
per open. Use the same host start estimate and bracket as above. Call
`paired_follow(&c, submitted, pending, before, after)` once per block
starting by block 24. Each subsequent call requires exactly 256 more
submitted frames. Zero is terminal. Discard this cursor after a failed
write, player restart, re-prepare or clock change. The check uses a
9,990–10,010 µs period in simulation. This is an experimental timing
range. It does not schedule writes or change sample rates. Continue
checking the sensor clocks, receipts and writer grant independently.

In the [clock-linked diagnostic](../docs/build-validation.md#following-the-physical-playback-clock),
start with a zeroed `struct probe_clock` and a fresh lock-free atomic
64-bit word per open. Publish the last completed frame minus the
writer's silent prefix plus 1,024 in the high half and the low 32
bits of the query start time in monotonic µs in the low half.
Check arithmetic before packing. The first frame index is normally
63 with 961 pending frames. Allow less than 7.5 ms for first publication.
Call `probe_playhead(&clock, word, now_us, written)` before reporting
`probe_position(&clock)` to ALSA. Include initial silence in the unwrapped
graph write count. On false, stop the queue and drop playback.
The last completed index must be strictly below that count. Keep that
index for the tail check. ALSA needs the next position in the ring.
Returning the index directly can trigger [an extra wait at startup](../docs/build-validation.md#ending-unpadded-playback-on-five1222).
The short test rejects positions aged 7.5 ms or more, gaps of 12 ms
or more between checks and a stationary frame observed for 20 ms.
The low timestamp alone cannot identify a prior session.

The filter steps the thermal history for every received millisecond.
The largest thermal cut seen so far in the callback drives the next
ramp. A separate minimum supply ceiling applies per channel and load.
New limits affect the remaining render and internal queues. Earlier
frames in the current block retain their prior limits. Check freshness
on each slice, including the last one before returning to the host. A false return
zeros the current output block and latches failure. Restart both states
together. The [intermittent feedback test](../docs/build-validation.md#intermittent-feedback-on-linked-speakers)
rejects the block when `s.coils.unrecovered_ms` reaches 100, even
if readings recover later in that packet. Each steady pilot millisecond
with either level check failing adds one. After meter warm-up, a
millisecond with both sides qualifying removes one, down to zero.
Ramps and idle periods leave the count unchanged. This preserves
the 100 consecutive miss stop and also covers alternating sides.
The threshold is experimental. The test cannot stop queued
audio or establish that a sensor is calibrated. The installed desktop
chain does not call it.

For a delayed handoff after a successful render, call
`paired_fresh(&state, now_us)` again before handing off the block.
Use the same clock and the unchanged state for that block. A receipt
from either feed that is in the future or at least 7,500 µs old
invalidates the handoff. Discard the block and stop the sink. Checking
a newer state would incorrectly extend the old block's lifetime.
The [bounded hardware trial](../docs/build-validation.md#guarded-speaker-writes-with-two-live-feeds)
also checked every frame against a fixed quiet reference and used
a separate PCM owner to discard queued frames on failure.

For the [quiet handoff test](../docs/build-validation.md#two-slot-handoff-through-a-four-second-pause),
use one zeroed `struct probe_queue` per run, one producer and one
consumer. Verify lock-free atomics in shared memory on the target.
The producer fills a private `struct probe_block` with a zero-based
sequence, the two positive receipt counts, the original receipt times
and the completion time in monotonic µs. The test format is 256
four-slot S16 frames. Only slots 0 and 2 may be nonzero, at most 96
counts in magnitude. Call `probe_push` once per completed block.
On false, stop the run. Never wait for room inside the callback.

Pin the same `opened_us` independently at the relay and writer before
the first receipt. After a successful restore, call
`probe_pop(&queue, &copy, clock_us, &memory.epoch, opened_us)` with
private destination storage and a monotonic clock. WAIT clears the
destination. WRITE allows forwarding that copy for the owner's
remaining checks. STOP clears the destination. An explicit end
also returns STOP, preserving any separate failure latch.
Recheck the grant while waiting, including when a separate relay
has no data to forward. A [rejected callback](../docs/build-validation.md#intermittent-feedback-stop-on-five1222)
revokes the grant without publishing another block. Drop playback
before collecting status or waiting for the feedback tail.
Never retarget an existing queue or pipe to a new open.

The [isolated writer](../docs/build-validation.md#checking-session-ownership-at-the-speaker-writer)
checks both process handles and calls
`probe_live(&queue, &copy, &memory.epoch, opened_us, clock_us())`
immediately before and after each nonblocking write. Use the same
shared queue as the relay. A queue stop invalidates copies already
forwarded to the writer, even with a valid grant. Both original readings must
postdate the open and remain less than 7,500 µs old. Process exit can
leave the shared word unchanged. The owner must still bound waits and
check sequence, sample values, silence, total energy and queue depth.
On failure invalidate the grant and drop playback. The post-write
check cannot retract samples already played. This test format does
not authorize ordinary desktop playback.

#### Saving heat after Stop

For the [application stop test](../docs/build-validation.md#stopping-the-mixer-on-application-exit),
count offered frames at transfer entry, excluding initial prefill.
Call `probe_end(&queue)` at PCM Stop. This freezes the published
count and invalidates outstanding copies. The owner must check for
end while waiting and request drop immediately. Revoke the grant
on writer failure, process loss or a failed post-write check.
Once producer, relay and writer are quiescent,
`probe_accounted(&queue, &memory.epoch, opened_us, offered_frames, written_frames)`
checks for matching nonempty whole blocks at all four stages.
A match cannot prove a clean drain. An
unverified stop must never authorize a restart, even if ALSA
reuses the handle.

For the [physical stop check](../docs/build-validation.md#checking-queued-silence-on-five1222),
snapshot the last accepted `probe_clock` at PCM Stop. Drop playback
before doing any analysis. The writer's tail check is
`probe_quiet_tail(&clock, stop_us, written_frames, tail, bytes)`.
Use the same write count excluding prefill. Supply a contiguous
copy ending at the last verified write, including all four slots
and the pilot. Keeping the last 3,840 frames covers one buffer.
The function checks every frame after the last completed index
for exact zeros. A stale clock, a position outside the retained
range or an unverified write invalidates the comparison. Check
amplifier status and the two sensor feeds independently.

For the [reopen test](../docs/build-validation.md#restoring-heat-after-physical-stop),
retain the time immediately after the last verified write. Only after
the owner confirms clean shutdown, call
`paired_save_stop(&memory, p, &s, &queue, &clock, stop_us, offered_frames, written_frames, last_write_us, tail, bytes)`.
This checks the counts and writer's tail before saving heat. Stop
can overtake **one** final block before relay or before write.
In that case the two retained slots must prove consecutive, fresh,
silent blocks. The last 512 written frames must also be silent and
the estimator must not have used the discarded frames. Never count
a discarded block as written. A partial or uncertain write, a fault
or a missing check terminates the trial. Never attempt another save
after failure.

#### Twenty millisecond packet replay

For disconnected replay, start a separate state with `begin` and call
`observe_for_replay` once per pair. Use the later recorded receipt as
`now`. Each input must advance by 10 to under 30 ms after its first
receipt. Both new receipts must follow the previous decision and
be less than 20 ms old. Preserve the original ordering and gaps.
Replay advances past baseline after 36 quiet pairs and at least
720 ms on both timelines. Mixing replay with live observations or
requesting write permission on a replay latches Stop.

Read the active WSA macro TOP_CFG1 and require zero. A cached register
value alone cannot confirm the physical configuration.
On that layout each VI plane holds current then voltage. The DSP
input instead takes voltage in the low half and current in the high
half of each word. The helper also alternates left and right words
for both feeds. Use little-endian inputs and a separate
`struct dsp_period` output owned by the same thread. One accepted
pair yields 320 VI words and 960 supply/die words. No scaling,
polarity change or offset subtraction is applied.

`WAIT` means the pair was converted. It grants no playback permission.
`STOP` clears the supplied output and latches failure. Discard the
block and end the run. A missing register read is an error. Do not
substitute zero for an unknown setting. The converter cannot tell
whether the source supplied the correct channel order or a fresh
measurement. Host receipt times cannot establish alignment at the DSP.

#### Disconnected supply timing

For the [40-event timing test](../docs/build-validation.md#supply-timing-inside-a-dsp-period),
call `check_supply_phase(peak, rows)` in [speaker_cps.py](../scripts/speaker_cps.py).
Supply the largest absolute S16 sample across the entire run and
160 ordered tuples of (zero-based output millisecond, left sum of
squares, right sum of squares). Accumulate 48 frames per channel
in 64 bits at offsets −1, 0, +1 and +40 ms from each scheduled
event. Keep the original output clock. Aligning measurements to
the observed dip would conceal delays. Reject the run on
`ValueError`. The [first onboard run](../docs/build-validation.md#phase1222-on-the-tablet)
failed this check despite successful transfers. The
[one-millisecond transfer test](../docs/build-validation.md#one-millisecond-per-transfer)
passed all 40 events but ran slower than real time. The
[synchronized graph](../docs/build-validation.md#synchronizing-the-three-speaker-inputs)
passed with 20 ms transfers in 5.31 s for 11.2 s of input. This
checks only the specified memory-only stimulus. Missing inputs at
startup and stale readings need independent checks.

For an exact replay comparison, verify consecutive zero-based
periods and the count first. Hash each 20 ms block of 3,840 bytes
of interleaved stereo S16_LE with SHA-256. Concatenate the 32-byte
binary digests in order and take SHA-256 again. Keep the energy
checks to locate differences.

| Memory test | Periods | Expected digest |
| --- | ---: | --- |
| 40 supply dips, verified on PHASE1222-sync | 560 | `78785dcdecae11969f0bb2024ee09d6088c6eb8e127829ffc53c54937efa0909` |
| [Both simulated load changes](../docs/build-validation.md#synchronized-thermal-and-stereo-replay), first part of PHASE1222-h2 | 320 | `251ad12b3882c82955f468440b06566012e1195e5a56c11a2445b1890449434e` |
| PHASE1222-h2 including the stereo continuation | 560 | `52ccc4ff3bad236e2239f11a4eef70ada927e9e322593cda3d249017a8dcbbaa` |

#### Offline receipt alignment

For the [reduced pilot experiment](../docs/build-validation.md#reduced-pilot-on-both-pz13-speakers),
`replay_offset(vi_us, cps_us)` in [speaker_thermal.py](../scripts/speaker_thermal.py)
takes 154 receipt times per stream in integer microseconds on one
monotonic clock. It selects a single CPS offset from −2 to +2 periods
by the smallest absolute median difference. Pair VI indices 2 through
151 with the corresponding CPS indices plus that offset. Keep the
original timestamps. Validate the extra quiet periods separately.

All intervals, including the margins, must be 10 to under 30 ms. Each
retained pair must be uniquely nearest in both directions within 8 ms.
The signed differences may span at most 3 ms. Compare the median of
the first 50 differences with the median of the last 50. They may
differ by at most 1.5 ms. Discard the replay on
`ValueError`. These thresholds apply only to this offline recording
layout. They grant no live write credit.

For the [300 ms reduced stereo probe](../docs/build-validation.md#weak-pilot-and-noisy-sensor-loss),
pass the four unpacked VI lanes to `check_pilot_edges` before trimming.
Each lane contains 154 × 160 signed samples. The result gives the
first and last active 25 ms window starts per lane in milliseconds.
Discard the replay on `ValueError`. Use this check only with the
recorded probe timing and level. A common delay on all four lanes can
pass, as can a delay that clears before the trailing edge.

For the [320 ms probe with frequency markers](../docs/build-validation.md#finding-stale-speaker-readings-inside-a-burst),
use `check_pilot_continuity` instead. It includes the edge check.
Pass current then voltage for the left speaker, then current and
voltage for the right. This requires the specific 40 Hz pilot and
the two offset tones. An ordinary music stream or the earlier probe
cannot substitute for that input. Reject the capture on `ValueError`.
This check runs after capture. It cannot authorize live playback.

For the [quiet music probe](../docs/build-validation.md#thermal-estimates-with-music-and-a-weak-pilot),
call `pilot_temperature(record, r0_q24, t0_q6, current, voltage)` on
one speaker at a time. Each lane contains 1,600 consecutive signed
8 kHz readings, current first. Supply that unit's reference resistance
in Q24 ohms and reference temperature in Q6 °C. Confirm the record
order and the presence and timing of the 40 Hz pilot separately.
The result is a model estimate in °C. Discard the window on
`ValueError`. A coherent stale pair, incorrect calibration or music
at the pilot frequency can fool this offline comparison.

For [passive music comparisons](../docs/build-validation.md#checking-feedback-against-music),
call `program_response` separately for each current and voltage lane.
Give it 2,240 predicted samples in sensor counts at 8 kHz and the 160
signed readings corresponding to the last 20 ms. Use final playback
samples and fix the delay and gain from a separate lead-in. Refitting
on the block under test can hide stale data. Check buffer sizes before
calling and validate the packed feeds separately.

`PROGRAM_AGREES` means the reading fits the prediction and differs
from the tested alternatives. `PROGRAM_MISMATCH` signals a rail or a
large discrepancy. Treat `PROGRAM_UNKNOWN` as inconclusive, including
on silence and repeats. Never renew a watchdog from these results.
Use a separate diagnostic worker outside the PipeWire audio callback.

#### Feedback signal checks

The quiet baseline takes at least 720 ms. The paired and passive
checks reject a complete active period if any raw lane falls below
eight counts RMS **including DC**. Apply this before removing bias.
The [fault replay](../docs/build-validation.md#thermal-feedback-loss-and-recovery)
covered one tablet's signal format. A device with a smaller idle
offset could trip the check during silence. Replay of plausible old
readings can pass. This cannot establish electrical cutoff, speaker
temperature or allowable drive. Keep it out of the desktop audio path.

Both checks also reject [eight identical milliseconds](../docs/build-validation.md#repeated-milliseconds-in-speaker-feedback)
on any one raw lane when the eight sample values span at most eight
counts. This catches small loops even when they preserve the usual DC
offset. Run history carries across adjacent active periods. Idle and
mixed idle periods break the run. The host still waits for a full
20 ms delivery. Varying noise at a plausible offset can pass, and an
exactly periodic low-level input can cause a false stop.

For [replays crossing packet boundaries](../docs/build-validation.md#speaker-feedback-copied-between-packet-boundaries),
the same checks compare each 10 ms half with that lane's previous
20–480 ms at single-sample offsets. They compare the change between
the first and second 5 ms, allowing either polarity. This catches a
copy with an added repeating 5 ms pattern. It can also reject a
perfectly repeatable signal, and fresh noise can mask a copy.
The test requires the source samples to be present in the history.
Its result cannot extend the 30 ms deadline for either input.

The diagnostic also [checks each speaker's voltage and current together](../docs/build-validation.md#one-sensor-returning-noise).
After removing DC, one input at or below 8 counts RMS with the other
at or above 48 counts RMS can indicate a lost input. Require activity
in all four 5 ms sections of the stronger input. This misses weak drive
and simultaneous loss of both inputs. These are diagnostic thresholds,
unrelated to allowable amplifier gain.

For weaker signals, the [pilot check](../docs/build-validation.md#weak-pilot-and-noisy-sensor-loss)
compares the voltage and current of each speaker over two consecutive
40 Hz cycles. It first runs after three complete 20 ms periods.
It rejects a strong, steady component on one input with almost none
on the other. It cannot establish freshness during a periodic signal.
These rules remain diagnostic only.

For a separate [onset experiment](../docs/build-validation.md#speaker-feedback-at-desktop-startup),
`permit_probe` checks the entire proposed four-slot S16_LE period
before each write. The first write requires two good pairs and at
least 40 ms since `begin`. The first request still waiting at 100 ms
fails. Only slots 0 and 2 may carry samples, each limited to ±96
counts. The caller must write the exact checked buffer and stop
after at most 16 writes. Switching between the two functions after
either has issued a write latches Stop. The shorter history misses
some delayed copies. These are constraints on a diagnostic signal,
not recommended operating limits.

### Passive feedback monitor

For [independent playback](../docs/build-validation.md#continuous-monitoring-during-desktop-playback),
call `arm` once when both sensor PCMs start with playback closed. Use
one owner and a monotonic microsecond clock. Pass the observed hardware
playback state (running or draining) to every `monitor_step`. Send
`TICK` with a null pointer and zero bytes on every state change and
regularly during waits. Send `SENSE_VI` with 640 aligned signed 16-bit
values or `SENSE_CPS` with 960 aligned unsigned 32-bit words as each
period arrives. Use the same little-endian planes as the paired check.

Wait for `IDLE` before starting the player. Only two complete periods
per feed can establish `TRACKING`. A `LOST` result latches the first
reason. Close both readers on loss, backlog or I/O error. A new playback
start alone cannot clear the latch. This observer checks transport and
sample format. It cannot control playback or determine safe drive.

After playback leaves RUNNING or DRAINING, keep both readers open
through [stop confirmation](../docs/build-validation.md#feedback-during-speaker-shutdown).
Once a lane reports idle, activity on that lane before the next start
latches loss. Each feed must deliver a complete idle period at least
20 ms and less than 60 ms after the observed stop, then another
consecutive idle period. The usual 10 to under 30 ms receipt interval
still applies. Initial setup with playback closed needs one idle period
per feed. `IDLE` describes the streams. An enabled amplifier with
disconnected sensors can also produce idle codes.

### Diagnostic playback cutoff

Use `arm_silent` instead of `arm` for a player that sends only zeros
until release. A passive monitor cannot authorize playback. During
startup each current and voltage channel must vary, have a mean of
64–240 counts and standard deviation below eight counts, with all
magnitudes below 512. These are [observations on one tablet](../docs/build-validation.md#speaker-feedback-at-desktop-startup).
Two consecutive quiet periods are required. An initial transient
uses the same two-period allowance as mixed idle data. A replay,
flat channel or return to a transient after the first quiet period
stops the check. After release, ordinary signal variation is allowed.

To schedule the initial silent trigger, publish the monotonic receipt
time of each valid idle VI block from this reader. Call `silent_trigger`
with the original trigger request time, that idle receipt and the
current time, all in microseconds. On `TRIGGER_DEFER`, keep the hardware
prepared and retry from a later pointer callback without advancing the
playback position. Clear the pending request on Stop. A missing or
future time, a 30 ms wait or a 30 ms old receipt requires aborting.
`TRIGGER_SILENCE` schedules zeros only, within 9 ms of a receipt.
Recheck ownership and cutoff before starting. The [startup timing
experiment](../docs/build-validation.md#speaker-startup-at-a-feedback-block-boundary)
explains the margin and why the monitor still rejects a numeric rail
in a fully active block.

The [separate transfer check](../docs/build-validation.md#required-alsa-step-on-tick1221)
uses a zero-initialized, lock-free 64-bit `cutoff` shared by one
observer and one playback owner. Keep the same storage across playback
reopens and process restarts. Each `prepare_output` returns a new ID.
Bind the observer to that ID when playback starts. Only publish readings
from the corresponding start. Do not rebind a live observer on a reopen.

Call `publish_feedback` after each `monitor_step`. Only tracking can
publish a nonzero time, always the older of the two receipts. Stop on a
failed publish. Call `trip` on I/O errors. Call `check_output` before
each transfer with the owner's ID and the same monotonic microsecond clock.
The check reads the gate again after sampling the clock. A fault or
changed prepare during that call returns Stop. Withdrawal of the
tracking timestamp for the same prepare returns Wait.

When waiting for playback space, `check_output_until` also supplies an
absolute deadline in monotonic microseconds. On Write, wait for space
or the deadline, whichever comes first. Recheck on either wake-up.
A fresh pair can extend the deadline while the writer sleeps. Wait and
Stop clear the deadline. A zero deadline never authorizes a write.
The [quiet streaming check](../docs/build-validation.md#streaming-music-with-a-feedback-deadline)
used a separate timer descriptor to wake even when ALSA had no space.
An earlier fault still needs its own wake-up for immediate handling.
The [independent timer test](../docs/build-validation.md#stopping-the-speaker-pcm-independently-of-transfers)
combined that wake-up with a Drop request on the test PCM.
An expiry races with reader updates. The check retries once if
the observed receipt changed and returns Wait on a second refresh
during expiry. An old prepare cannot expire its replacement.

For a [separate Stop process](../docs/build-validation.md#when-the-playback-process-or-its-watchdog-stalls),
give each prepare a second, initially zero `cutoff`. Only the Stop
process calls `confirm_output` to copy a checked receipt into it. Use
`check_confirmed_probe` before and after copying a diagnostic block.
Both receipts must be current. An unconfirmed start waits. An expired
confirmation stops even if the reader is still updating. On Stop,
latch the main gate and request Drop independently of further transfers.
Keep the latch across recovery. Require a nonzero `prepare_output`
result **before** opening, configuring or preparing the underlying
PCM, including retries. An ALSA extplug initialization hook runs
after the underlying prepare. A [temporary ioplug](../docs/build-validation.md#blocking-recovery-before-the-driver)
checked the latch before forwarding the request on TICK1221.

Publish the final `IDLE` transition before withdrawing the reader.
The first stop notification reserves that prepare ID with an all-ones
48-bit time. Until confirmation, transfers return Wait and an attempted
new prepare latches Stop. Update both sides of the shared word together
with the PCM closed. An earlier reader can publish zero too soon.
On Wait or Stop, fill all four slots with zeros. A transfer already in
progress and previously queued audio can still play. The caller bounds
the duration, level and queue depth even on Write.
In a [direct PipeWire test](../docs/build-validation.md#direct-pipewire-playback-with-speaker-feedback),
the first transfer to reject a frozen timestamp still had up to
19.4 ms of older frames in the ALSA queue. Do not use the 30 ms
receipt deadline as a bound on speaker shutdown.

For the [bounded speaker test](../docs/build-validation.md#live-amplifier-checks-and-transfer-rejection),
use `check_probe_output` in place of `check_output`. Supply a nonempty,
contiguous four-slot S16_LE buffer and its byte count. The silent mode
requires zeros. The quiet mode accepts ±96 counts in slots 0 and 2
and requires zeros elsewhere. These are test inputs only. Invalid
samples latch Stop even while waiting for feedback. Validate the area
addresses, offsets, lengths and strides before constructing the buffer
view. While the destination is still private, repeat the same check on
the copied samples. Clear the entire destination range on Wait, Stop
or copy error. Call `trip` on layout or copy errors and propagate any
copy or clearing error. Only count frames as accepted after both checks.
An observer can still trip after the last check.

When one module owns both playback and sensing, latch Stop on failure
before requesting playback suspension. Keep the readers open until
the adapter and playback PCM have both closed. On a normal stop, also
wait for both sensor feeds to return to idle. The
[shutdown test](../docs/build-validation.md#closing-playback-before-the-sensor-readers)
checked this order while the owner stayed alive.

Expiry, monitor loss or exhausting the prepare IDs latches Stop.
Preparing again while a tracking timestamp is still published also
latches Stop. This catches a recovery that skips the observed stop.
No automatic reset is provided. Discard the state only after both sides
are closed and the failure is understood. The repository supplies the
check and synthetic tests. The private ALSA adapter and diagnostic
sensor routing are outside the installed speaker path. The check alone
cannot enforce routing or protect against an uncalibrated signal.

### Diagnostic speaker startup

[`pz13-prime.lua`](pz13-prime.lua) lets a short sound wait for the
[two sensor feeds](../docs/build-validation.md#short-clips-through-the-diagnostic-pcm).
It applies only to the private `pz13check` PCM with the exact PZ13 speaker
name. No installed profile loads it. The [on-demand experiment](../docs/build-validation.md#on-demand-speaker-feedback-on-tick1221)
uses the sink's `settings` metadata.

1. WirePlumber waits for the previous reader to withdraw and suspends
   an idle sink before posting `pz13.request` as `sink-serial:nonce`.
2. While the readers start, the policy creates a disconnected loopback
   tagged with that request in `pz13.prime`. A cold reader can echo the
   request in `pz13.starting` while it collects the silent baseline.
   This extends the deadline once without linking anything.
   The private observer echoes
   the request in `pz13.armed` after checking the idle feeds. Only then
   may the matching loopback output link to the sink. Its input stays
   disconnected.
3. Once tracking, the observer posts `pz13.ready` as
   `sink-serial:prepare-id`. The policy requires a running sink, a new
   valid prepare ID and the matching acknowledgement before linking the
   player. Other players can join an already running, ready sink.
4. Each player selection extends the silent link by 180 ms. Every
   20 ms the policy renews it for a running player on this sink while
   the acknowledgement and prepare ID still match. The loopback cannot
   renew itself. This lets the filter finish delayed samples after
   unpadded playback. Always check the actual writes, temperature history
   and queued PCM before reusing state. The timer cannot guarantee them.

Loss of acknowledgement during startup aborts the silent link. A
missing or stale response times out after 400 ms. A matching cold start
allows 800 ms total. Keep its claim until the matching `pz13.armed`
is visible. Pending players receive an I/O error on failure.

The [cold-start check](../docs/build-validation.md#starting-on-the-first-player-request)
calls `paired_start_ready` while rendering silence. It requires aligned
post-mix history, fresh feedback, 100 ms of supply and thermal readings
and both coil meters at the same tick. The writer checks its own position
and successful silent transfer before signalling readiness. These checks
do not establish a fresh coil temperature. A reopened stream still holds
the previous estimate until the pilot qualifies again.

On failure the private module marks the sink with the node property
`pz13.fault=true` before deactivating it. The state change lets the
policy report an I/O error to players still linked to that sink.
The startup timer also checks the property on every tick. A fault
while the previous reader closes rejects pending players, even if
readiness arrives in the same tick. New players see the same error.
WirePlumber records the failed sink serial on each stream's session
item. Repeated state changes, startup timeout handling and target
selection can then report a single error for the same loss. A new
sink serial or another player gets its own notification.
Deactivation alone can leave a client waiting indefinitely for its
buffers to drain.

Run `lua5.4 tests/test_speaker_prime.lua` from the repository root for
the [pending client checks](../docs/build-validation.md#pending-players-during-speaker-shutdown).
This test uses simulated WirePlumber events and opens no devices.

Metadata only coordinates timing. It can be written by other clients.
Keep the independent ALSA cutoff on every transfer. The [file output
test](../tests/test_speaker_downmix.py) substitutes a synthetic readiness
message and runs without audio hardware.

The [short music test](../docs/build-validation.md#starting-a-short-sound-with-both-watchdogs)
used `check_confirmed_output` before posting readiness. Require an active
playback prepare and a fresh acknowledgement from the Stop process.
An old close timestamp can come from format discovery alone. Preserve
the prepare counter and any fault latch across a real close. After a
clean close, wait for the previous reader's idle publication and both
watchdogs to exit before reusing the confirmation storage. Start the
next prepare with an empty confirmation. Never use a readiness message
to skip `check_confirmed_probe` on the samples.

The separate [PipeWire 1.6.2 drain proposal](pipewire-1.6.2-async-drain.patch)
addresses a player disconnecting before the EQ receives its last block.
It waits for another drained notification on non-driving asynchronous
output. In the [virtual comparison](../docs/build-validation.md#short-clips-and-pipewire-client-drain)
this added about 5.3 ms to end-of-stream completion. It affects clients
on other devices too and can leave a player waiting if the graph stops.
Keep it out of the device profile. No installed service depends on it.

The [PipeWire 1.6.2 filter volume proposal](pipewire-1.6.2-filter-volume.patch)
is for isolated tests of a graph that handles speaker volume before
limiting. The current speaker profile leaves volume to the mixer.
The experimental graph could start at full digital level on stock
PipeWire. Keep it off hardware. See the [file tests](../docs/build-validation.md#volume-before-speaker-limiting)
for the four-port mapping, startup case and remaining limitations.

The [mixer ordering experiment](pipewire-1.6.2-mix-before-peak.patch)
keeps volume in PipeWire's mixer. In the [isolated file test](../docs/build-validation.md#speaker-volume-between-eq-and-limiting),
only the last graph, a linked limiter, requests `channelmix.before = true`.
It must emit zeros on silent input because mute now precedes it. Keep
this patch separate from the filter volume proposal. Neither patch is
required by the installed profile.

### Offline stereo travel model

[`pz13-travel.c`](pz13-travel.c) is a simulation for comparing
[linked bass and amplitude control](../docs/build-validation.md#stereo-travel-model-on-arm64)
with the factory replay. It has no PipeWire entry point or hardware
defaults. The [test](../tests/test_speaker_travel.c) uses synthetic
filters and does not open audio devices.

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror tests/test_speaker_travel.c -lm -o check-travel
./check-travel
```

Call `reset` once per independent run. Pass `render` two planes of 48
samples in [−1, 1] at 48 kHz. Keep the high-pass and three crossover
sections fixed. Use coefficient order `b0, b1, b2, a1, a2` with
subtractive feedback. Each channel needs an updated 24 kHz bass
model, 48 kHz whole-signal model, remaining travel in internal units
and digital amplitude ceiling for each block. The first output
block is silent. Feed zeros through the decay at the end. A failed
call clears both output planes and invalidates the run. Discard the
run, including earlier output, if any check fails.

For offline comparison, [`motion_coefficients`](../scripts/speaker_travel.py)
converts each [four-word feedback update](../docs/research.md#predicting-both-gains-from-feedback)
into the 24 kHz section. Set `rate=48000` for the full waveform.
Both use the current model parameters. Keep voltage scaling and the
pilot and DC reserves separate. The [comparison against the DSP](../docs/build-validation.md#checking-the-factory-motion-estimate)
tests arithmetic with synthetic loads. It cannot validate speaker
calibration.

The full-rate forecast also checks what happens if playback cuts
to zero after any sample. It holds the current coefficients fixed
during decay and reserves 0.1% of modeled travel for rounding and
small changes. Recheck the final PCM independently. This cannot
guarantee safety across a load change or downstream processing.

To compare [loss of electrical damping](../docs/build-validation.md#speaker-motion-after-drive-removal),
set `m.passive = true` after `reset` or `s.model.passive = true` after
`split_start`. Keep it fixed for the run. Supply bilinear displacement
sections with numerator `(p, 2p, p)`, positive `p`, and fixed mass and
stiffness per load. This mode carries position and velocity across
damping changes and limits the mix for a possible unpowered stop at
each frame. It assumes no injected energy after cutoff.

The [supply and motion checks](../docs/build-validation.md#separating-supply-and-motion-cuts)
in passive mode use separate bass gains. The requested gain drives
the supply peak history. If motion would turn down the whole mix
further, the replay tries reducing bass first and checks both channels
again. The delivered gain drives overlap and speaker state. Both
channels still share the final gains. This adds no buffering.

The default `m.damping = 0` credits no mechanical damping. For a
[sensitivity comparison](../docs/build-validation.md#mechanical-damping-and-the-stop-transient)
only, set a fixed lower bound on both loads' mechanical damping ratios
in passive mode. It must be in [0, 1) and no greater than either
driven ratio. A nominal factory parameter is no guarantee of this
minimum in the fitted speakers. Leave it at zero if unknown.

The [factory comparison](../docs/build-validation.md#how-protection-changes-speaker-output)
uses a separate reference in the test only. Its gain floor can
exceed the motion budget and is unsuitable for playback.

If the two calibration records could be reversed, set `m.unmapped = true`
immediately after `reset(&m)` and keep it fixed for the run. Each channel
then tracks both loads independently and uses the lower supply ceiling.
Record order gives the nominal bass response. When the other assignment
requires a lower gain, the replay checks whether the whole-mix peak
already forces enough attenuation. Otherwise it lowers bass before
checking the final mix. See the [burst comparisons](../docs/build-validation.md#linked-bass-and-whole-mix-gain).
The input filters still apply in channel order. For [post-EQ replay](../docs/build-validation.md#speaker-travel-with-uncertain-record-order)
use identity sections except for `other.b0 = -1` on both channels. This
routes the entire signal through the full-rate amplitude check. Reserve
room for output quantization and recheck the rounded samples separately.

For [split-band streaming replay](../docs/build-validation.md#split-band-speaker-replay-through-pipewire),
call `split_start(&s, p, r)` with two fixed profiles and loads, then
`split_frame(&s, stereo)` once per stereo float frame. It checks both
load assignments, preserves partial blocks between callbacks and
replaces the input in place. The first 95 frames are silent at 48 kHz.
Feed zeros through the filter decay. A failed frame silences both
channels until reset and invalidates the run. A downstream mute
that subsequently releases can still invalidate the forecast.

For the [mixer replay](../docs/build-validation.md#checking-the-final-mixer-during-playback),
include `pz13-split.c` in a test translation unit. Supply these constant
tables and check the synthetic fixture with LADSPA headers installed.

* `struct profile pz13_filters[2]` and `struct reading pz13_loads[2]` set
  the crossover and fixed loads for the split stage.
* `struct section pz13_bounds[2][2]` describes both speaker records.
  Each row gives the two endpoints of the 48 kHz motion model. Normalize
  the numerator to the remaining travel budget per unit of final PCM.
  Use a common linear interpolation parameter for all coefficients in
  a row. The model carries position and scaled velocity across changes.

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function tests/test_speaker_split.c -lm -o check-split
./check-split
python3 -m unittest discover -s tests -p test_speaker_downmix.py -k split_output -v
```

The last test needs a Linux sandbox without sound devices, the PipeWire
tools including `pw-metadata`, WirePlumber and LADSPA headers. It builds
a synthetic test plugin and enables `#peak` and `#split` together in a
temporary copy of the rule. Keep the fixture out of the system plugin
directory. The sink executes the listed stages in reverse order.

Use the `pz13_motion` label at 48 kHz after the linked peak stage.
Connect this stage in **FL, FR, AUX0, AUX1** order. The final mixer
maps the output to **FL, AUX0, FR, AUX1** on the speaker PCM.
Using PCM order at the split stage silences a right-only signal.
The [clock transition test](../docs/build-validation.md#split-filter-clock-recovery)
exercises both sides separately. The plugin emits zeros at other graph
rates so that PipeWire keeps the stage when 48 kHz returns. Other file
rates still work through normal input resampling. Avoid forcing a
different graph clock in this experiment.

Both auxiliary inputs must remain zero. The first nonzero sample on
either side starts the 48-frame clock. Feed subsequent silence through
the filter and activate again before an independent comparison.
The plugin keeps 6 dB of headroom in addition to the program trim.
In the [kick passage check](../docs/build-validation.md#driving-the-speaker-dynamics-before-the-mixer),
the sink volume and mute changed the delivered samples while the gain
curves remained identical. Reducing the input level before this stage
would change how hard it limits the program.
It emits no pilot. The mixer check adds 48 frames of lookahead to
the split stage, for 143 frames total. The model assumes at least
256 consecutive output frames between jumps, final gain between zero
and unity, and at most one S16 count of rounding error per sample.
The [tablet benchmark](../docs/build-validation.md#speaker-filter-timing-under-load)
shows how much more CPU the filter uses during sustained limiting.
Keep this on an isolated file sink. Actual DSP edit lengths, sensor
failure and thermal limits remain unverified. The installed speaker
rule stays unchanged.

For a separate [pilot comparison](../docs/build-validation.md#volume-placement-and-the-sensing-pilot),
zero-initialize a `struct pilot_reference` for each independent run.
Call `predict_pilot(&state, pcm, wave)` once per millisecond, including
silence. Supply 48 interleaved S16 stereo frames at the protection input
after EQ and volume. The 13 ms history needs no future samples. On success,
`wave` holds 48 full-scale fractions common to both sides. On failure,
discard the comparison and reset the state. Never add this signal to live
output or infer a cool coil from an absent pilot.

For the [temperature gate replay](../docs/build-validation.md#temperature-updates-across-volume-changes),
zero two `struct coil_history` objects at the same time as the pilot
reference. After each successful prediction call
`condition_coil(&history[c], &state, valid[c], target_q22[c])` for each
channel. Put the two returned Q22 values into the same tick of
`struct coil_input`. Supply the estimator's flag and temperature from
that tick. The model accepts a valid target only on the steady part of
the pilot. A held value or the initial 50 °C is a controller input
with no guarantee of freshness. Distinguish an explicitly invalid
estimate from a missing packet. Reject a broken sequence and never
substitute a held temperature to pass a playback check.
`waiting_ms` counts consecutive invalid ticks during a steady pilot.
A valid tick or leaving steady state resets it. `longest_wait_ms` keeps
the maximum until reinitialization, including gaps that end inside a
5 ms packet. Both counters saturate at `UINT32_MAX`. These per-side
statistics are separate from the paired stop decision. The raw replay
still returns held values for comparison with the factory algorithm.

For [raw sensor replay](../docs/build-validation.md#from-speaker-readings-to-thermal-gain),
zero a `struct pilot_meter` per side. Before conditioning, call
`estimate_coil(&meter[c], bank, scale[c], vi, tick, &valid, &target)`
once per consecutive millisecond starting at zero. Use eight signed
16-bit voltage/current pairs from one DSP plane. Reverse the pair order
when starting from the TOP_CFG1 zero capture. Use the same six
`struct section` coefficients and per-side scale throughout. The scale
contains the two unsigned Q11 sensor factors, minimum scaled amplitudes, trace and
reference resistances in Q24 ohms, reference temperature in Q6 °C and
lower and upper Q24 resistance bounds. No hardware profile is supplied.

Before starting a replay, use
`pilot_limits(&scale[c], tone_q18, full_q10, fraction_q16, nominal_q8)`
to derive the two minima from the [same speaker's VI thermal
record](../docs/build-validation.md#when-the-factory-processor-accepts-a-reading).
The nominal impedance differs from the measured reference resistance.
Discard the scale on failure. The minima apply to filtered sensor
levels. They neither set a volume limit nor authorize playback.

Compile with `-ffp-contract=off` to reproduce the mixed fused and separate
operations. On false, discard the run. On success, forward both the
validity flag and Q22 target, even when the flag is clear. A strong
signal alone cannot establish that the sensing tone was present.
Even [digital silence](../docs/build-validation.md#native-estimator-on-physical-feedback)
can give qualifying levels during the first 100 ms. Treat the warm-up
output as a calibration baseline only.

For a [5 ms capture replay](../docs/build-validation.md#calibration-error-and-current-drift)
use a zeroed `struct coil_replay` and call
`replay_coils(&state, bank, scale, sequence, pcm, 240, vi, 320, top_cfg1, &out)`.
Start the packet sequence at zero. Supply 240 interleaved S16 stereo
frames at the protection input and the corresponding 320-byte VI packet
with one plane per speaker and current first. Pass the observed TOP_CFG1
value. Only zero is supported. Keep both side records fixed. The caller
must establish alignment, transport freshness and route identity first.
On success, `out.tick` contains five consecutive controller inputs.
Bit i of each side's `valid` mask indicates a qualifying level at tick i
within the packet. The `accepted` mask additionally requires a steady
pilot envelope. For [longer trials](../docs/build-validation.md#sustained-speaker-feedback-and-volume),
`state.accepted_ms[c]` counts set bits from successful packets on
channel `c` since this open. The separate conditioning counter
`state.history[c].accepted` stops at 1,000 and can survive a clean
reopen. Neither counter proves physical pilot presence or temperature
accuracy. Discard the whole replay on false. The helper latches
failure until reinitialized.

For the [post-mixer file test](../docs/build-validation.md#streaming-after-the-stock-mixer),
start with a zeroed `struct replay_tail`. Call `tail_gain` once per
frame with `quiet` true only when **both** input samples are exactly zero.
Save that flag before overwriting input. Multiply the two corresponding
output samples by the same returned gain. Keep the filter running through
silence. The helper assumes 143 frames of delay and no dither. It cannot
identify a mute command or enforce a hardware stop. Neither file helper
runs in the LADSPA callback.

For [thermal replay](../docs/build-validation.md#applying-thermal-gain-to-the-speaker-waveform),
use `split_process(p, frames, trace, count)` in the test translation unit.
Pass the same full array of `struct thermal_input` on every call. Each
zero-based millisecond supplies smoothed watts in Q23 and conditioned
coil temperature in Q22 for both sides.

To [estimate power from the program](../docs/build-validation.md#power-from-the-rendered-program),
call `split_temperatures(p, frames, batch, count)` instead. Supply one
`struct coil_input` per newly completed 48 frames, in order, with the
absolute tick and both conditioned Q22 temperatures. A pair of 256-frame
calls from reset takes ticks 0–4 and 5–9. The remaining 32 frames count
toward tick 10. Pass `NULL, 0` when no tick completes. The full 48 samples
feed the power history before the fixed 6 dB reserve. Each side tracks
both load records. The largest requested cut applies to both sides.

Include leading silence and the final flush in either replay. A missing,
repeated or out-of-order tick, invalid reading or midstream mode change
silences the entire current callback and latches silence until activation.
The gain ramps across the mixed bands before the mixer forecast with no
extra buffering. Tick numbers cannot detect old readings given new tags.
The LADSPA callback keeps thermal gain at unity. Do not substitute die
temperature for coil temperature or use this as live protection.

For the [bass-first comparison](../docs/build-validation.md#bass-first-limiting-before-buffer-repeats),
set `s.model.bass_first = true` just after `split_start`. Supply the
desired final sample bounds as `reading.ceiling` in full-scale units.
On an over-limit mix, each low band requests enough attenuation to fit
on its own. The quieter gain applies to both low bands. The amplitude
stage still checks the sum. This option does not derive a ceiling or
measure speaker feedback. A signal of zeros can produce a filter tail.

#### Replaying aligned supply readings

For a known clock and channel assignment in an offline replay,
call `supply_windows(&table, cps, bytes, dbfs)` from
[pz13-feedback.c](pz13-feedback.c) with `double dbfs[20][2]`.
Use a complete raw TX2 period in amplifier planes, before conversion
to interleaved DSP order. The first index selects the millisecond,
the second the amplifier. A failed call leaves the array unchanged.
Discard the run on failure, including any previous limits.

For each modeled load, convert each value with the rounding rule
below. Pass `split_limits` a two-by-two array with amplifier rows
and load columns before the corresponding 48 frames. If using one
conservative table covering both loads, duplicate each amplifier's
value across its row. This keeps the [ceiling with its signal](../docs/build-validation.md#matching-a-supply-reading-to-its-channel)
until the mixer chooses the lower gain. Host arrival times alone
cannot identify the matching audio millisecond.

When replaying through the full mixer in [pz13-split.c](pz13-split.c),
use `replay_limits(p, limits)` in place of `split_limits(&p->stream, limits)`.
The mixer has already copied two blocks from the split stage. This
call also applies the new absolute ceiling to the [unsent samples](../docs/build-validation.md#supply-changes-after-mixer-lookahead)
in each block. It scales both channels together only where needed.
A later increase cannot restore those samples. Discard the run on
failure. This does not reach frames already returned to PipeWire.

For [simulated supply changes](../docs/build-validation.md#split-band-replay-with-simulated-amplifier-feedback)
without that alignment, retain the minimum across both planes and
all 20 windows. To do this,
pass `supply_limit` a prevalidated 14 by 13 grid of conservative
dBFS limits, a complete active TX2 period, its byte length and a
pointer to the result. Require a successful return and a current
`WRITE` decision before using the result. Convert with
`floor(32768 * pow(10, dbfs / 20)) / 32768` and pass that fraction
to `split_limit` before releasing another frame. The initial lower
ceiling still applies. A decrease also attenuates pending samples.
Use a single owner for the replay. Recheck before delivery, send
zeros while waiting and discard the run on failure. The table is
external. This input measures amplifier die temperature only.

In the [quiet playback experiment](../docs/build-validation.md#live-supply-limits-during-quiet-speaker-playback),
`supply_word` takes both load tables and a complete accepted CPS
period with its original monotonic receipt in microseconds. It packs
the smaller rounded count above the 48-bit time. Reject zero.
Use a single writer and separate zero-initialized atomic `cutoff`
words for the sequence, sample and feedback gate. Clear the sample
before a new start. For a supply update, increment the sequence to
odd, store the sample, call `publish_feedback` and increment to even.
Trip the gate on failure. Keep using `publish_feedback` on VI and
state changes even when the supply word stays the same.

Call `read_supply` with those three words, the current prepare ID
and the monotonic clock before and after processing. Each attempt
reads the clock even when the writer is busy. Only a stable even
sequence can pass. The reader retries a concurrent update once.
Zero while tracking requires discarding the
output and stopping. Retain the original 30 ms deadline across the
callback. Use the lower ceiling on a decrease and keep both transfer
checks with the independent stop owner. The supply word alone gives
no permission to play.

Pair this replay with [reference 52](../patches/52-asoc-pz13-feedback-replies.patch)
using the `0xfffffca3` fill. The [missing byte check](../docs/build-validation.md#bounding-a-missing-supply-byte)
interprets code 675 as the interval 512–767 even on genuine samples.
The earlier all-ones fill leaves different ambiguous codes. Do not
use either half of this change alone to infer a supply bound.

For the [mute replay](../docs/build-validation.md#muting-the-split-band-speaker-filter),
call `split_mute(&s, left, right)` at each control change before
processing the affected samples. Each boolean closes one channel.
This drops its pending audio and EQ history, preserves model state
and fades in the next 240 input frames on release. Keep feeding frames
while muted. A zero sample by itself has no control meaning.

To include EQ in the gate, call `split_equalize(&s, bands, trim, stereo)`
before applying the speaker volumes, linked peak stage and `split_frame`.
Use the 22 fixed, prevalidated peaking sections at 48 kHz in graph
order and the linear trim from the [speaker rule](90-pz13-speaker-eq.conf).
Remove the separate EQ from the test graph to avoid applying it twice.
A rejected frame invalidates the run. Mute cannot clear a fault or
recall audio already written to the device.

For the [sample-by-sample alternative](../docs/build-validation.md#speaker-motion-after-an-abrupt-stop),
call `stream_start(&s, r)` with two fixed full-rate sections and their
positive program budgets. It copies only `full` and `budget`. Feed one
48 kHz frame at a time to `stream_frame(&s, x)` after peak limiting.
It updates four floats in place with one linked gain. Preserve the state
across callbacks and feed silence during gaps. Each port is evaluated
against both records. The [volume-change check](../docs/build-validation.md#speaker-motion-when-volume-changes)
allows each downstream sample gain to vary independently between zero
and unity. Reordering, repeating or skipping samples breaks that
assumption. A rejected frame clears all four samples and
invalidates the run. A new run requires fresh initialization.

For [whole-block drops or repeats](../docs/build-validation.md#speaker-motion-across-missing-and-repeated-blocks),
use `splice_start(&s, r)` followed by `splice_block(&s, planes, frames)` as a
separate replay. Supply four distinct writable planes after the 0.901
peak stage. Each call takes 32 to 256 frames in multiples of 32. Use
32-frame calls to cover aligned 256-frame graph and 480-frame PCM
boundaries. Larger calls require preserving each larger chunk intact.
This version uses the two fixed
48 kHz sections with conjugate poles. It allocates part of the travel
budget to each block so that two arbitrary blocks can meet. Both models
must accept the same gain on all four planes. Leave a rounding margin in
each budget. A failed block is silenced and invalidates the run.
Changing the order of samples inside a block or splicing at another
offset invalidates the result.

For [unrestricted cuts and repeats](../docs/build-validation.md#speaker-motion-at-arbitrary-sample-boundaries),
use `sample_ceiling(budget, coefficients)` in
[`scripts/speaker_travel.py`](../scripts/speaker_travel.py) on each fixed
model. Take the minimum across all channel and load assignments.
The result bounds the absolute final S16 sample value. A zero result
allows only silence. An unresolved bound raises `ValueError`.

If the coefficients change while the two delay values are retained,
use [`switching_ceiling(budget, first, last)`](../docs/build-validation.md#speaker-motion-with-changing-load)
on each speaker model separately. Supply the endpoint tuples
`(b0, b1, b2, a1, a2)` and the smallest available program budget.
The five coefficients must interpolate together on a line segment.
The result covers arbitrary motion along that segment in the simulated
filter. It excludes changes between speaker models, state resets to
unknown values and arithmetic errors in the running filter. Keep the
smaller result. If the search raises `ValueError`, the calculation
provides no bound. Do not substitute a fixed-load result.

For bilinear sections with numerator `(p, 2p, p)`, also check
[`position_ceiling(budget, first, last)`](../docs/build-validation.md#carrying-speaker-position-and-velocity-between-samples).
This carries position and velocity across coefficient updates. Keep
the lower result across both state choices and both records. Neither
calculation establishes an electrical or mechanical rating. A
[volume cap alone](../docs/build-validation.md#speaker-travel-at-different-playback-volumes)
passed the music examples at 85% but exceeded the modeled travel
budget with a square wave on a file output.

To check whether an observed drive level could fit the zero-damping
stop model, use [`passive_tone_bound(budget, sections, hz)`](../docs/build-validation.md#speaker-bursts-after-the-installed-eq).
Supply one 48 kHz displacement section per millisecond and a fixed
position budget in the same units. Compare the result with twice the
magnitude of the mean complex projection of the output samples at
that frequency. Exceeding the bound rules out a match under those
assumptions. Passing it establishes neither feasibility nor a safe
volume setting.

For [short peaks across unaligned edits](../docs/build-validation.md#short-speaker-peaks-across-unaligned-edits),
choose a sustained S16 magnitude and call
`burst_allowance(budget, first, last, sustained)` separately for each
bilinear model. Use the smaller integer allowance. This calculation
requires **at least 32 output frames between edits**. It allows either
side and any cut position. It also allows downstream attenuation down
to zero on individual samples. If edit spacing is unknown, use the
unrestricted calculations above.

For that offline replay initialize `struct recovery s = { .gain = 1 };`
once. Pass consecutive 32-by-4 arrays of 48 kHz floats from the linked
peak stage to `burst_block(&s, frames, sustained, allowance)`. Discard
the run on failure. After rounding to S16, sum the excess of the largest
absolute slot over the sustained value in each frame, counting negative
excess as zero. Each group of 32 must fit the allowance. A zero allowance
permits only the sustained magnitude. Resampling, added noise and
downstream mixing can violate the bound. No device setting uses it.

For [individual edits to recorded output](../docs/build-validation.md#bass-shelves-and-interrupted-playback),
pass one channel of equal-length S16 periods and one fixed section to
`period_peaks(periods, section)`. Each row gives the peak position
including the intermediate control point for normal play, skipping the
preceding period, starting from rest, stopping and repeating the current
period once. Divide each result by that record's remaining budget. Repeat
for both channels and load assignments. Only normal playback carries
forward. The other columns cover the first period after one edit each.

For the separate [gain recovery replay](../docs/build-validation.md#speaker-gain-recovery-after-a-burst),
initialize `struct recovery s = { .gain = 1 };` once. Call
`recovery_frame(&s, frame, ceiling)` for each 48 kHz post-EQ frame
of four floats with a fixed ceiling in (0, 0.901]. Convert S16 counts
to this scale by dividing by 32,768. A failed call silences the frame
and invalidates the run. All channels share an immediate gain reduction.
Peaks within 0.5% of the limiting crest renew a 25 ms hold. Recovery
slows from 5 ms to about a second as sustained limiting increases.
This offline experiment queues no samples.

The simulation assumes valid, synchronized inputs. It cannot detect
stale calibration, measure coil temperature or stop an amplifier.
There is no installation step.

### Multichannel playback

The optional [WirePlumber hook](pz13-downmix.lua) sets
[`channelmix.normalize`](https://docs.pipewire.org/page_man_pipewire-props_7.html)
on multichannel PCM streams when policy selects the internal speaker
sink. PipeWire scales the downmix coefficients so adding channels has
more headroom. This can make surround material quieter. It adds no
processing node, lookahead, compression or content classification.
The hook registers before initial routing. It also handles a running
player switching from stereo to surround without changing outputs.
When a player offers several PCM layouts, the hook uses the
first PCM offer to prepare for surround before the first buffer. An
[AC-3 alternative](../docs/build-validation.md#pcm-playback-with-an-encoded-alternative)
in either position leaves PCM normalization available. The hook
also reads the preferred count from a [channel range or list](../docs/build-validation.md#players-with-a-choice-of-channel-counts).
A [stereo fallback](../docs/build-validation.md#surround-with-a-stereo-fallback)
leaves the surround mix normalized. The negotiated channel
count takes precedence once available. Mono or stereo turns the
override off. An offer that never takes effect can leave normalization
on for the current stream. The hook skips passthrough and clients
that supply their own normalization property. When
WirePlumber moves the stream to another output, the hook undoes only
its own changes. For a player that stays open across a WirePlumber
restart, the hook saves the node serial under `pz13.downmix` in
PipeWire's in-memory `settings` metadata for that node ID. The
[restart tests](../docs/build-validation.md#moving-a-running-player-after-a-policy-restart)
checked that the marker disappears on player exit. If this metadata
is unavailable or read-only, reopen the player after restarting
WirePlumber to clear any remaining override.

If dialogue disappears, check the source channel order first. For
[WAV files without a speaker mask](../docs/build-validation.md#wav-playback-with-and-without-a-channel-map),
players can assign different roles to the same samples. Where possible
export a WAV with a channel mask. For an existing file known to contain
7.1 in the order front left, front right, center, LFE, rear pair, side
pair, either of these commands supplies that order for one playback.

```sh
pw-play --channel-map=FL,FR,FC,LFE,RL,RR,SL,SR input.wav
paplay --channel-map=front-left,front-right,front-center,lfe,rear-left,rear-right,side-left,side-right input.wav
```

Use the actual channel order from the source. If unknown, select a
stereo track when available. The policy cannot recover missing labels
from the channel count.

For WirePlumber 0.5.13 image builds, stage both files together.

```sh
install -Dm0644 userspace/pz13-downmix.lua \
  "${DESTDIR:?set DESTDIR to the image root}/usr/share/wireplumber/scripts/pz13-downmix.lua"
install -Dm0644 userspace/93-pz13-downmix.conf \
  "$DESTDIR/usr/share/wireplumber/wireplumber.conf.d/93-pz13-downmix.conf"
```

The [fragment](93-pz13-downmix.conf) loads the hook in the main and
policy profiles. Restart WirePlumber while idle and reopen the player.
To roll back, remove the fragment and script, then repeat the restart
and reopen the player. Leave the EQ fragment in place.

Run `python3 -m unittest discover -s tests -p test_speaker_downmix.py -v`
in a disposable Linux environment with PipeWire, WirePlumber, wpctl and
dbus-run-session. The routing tests use silence and two private null sinks.
With no `/dev/snd`, the output test uses an ALSA file PCM backed by a
null device. It checks speaker gains at 800 and 1,200 Hz across a
restart and with 44.1, 48 and 96 kHz stereo input. At 48 kHz it also
measures both speakers at all 22 EQ band centers against the baseline
in [test_speaker_eq.py](../tests/test_speaker_eq.py). Distinct tones
check three through eight channels, including rear center and 80 Hz
for LFE. With `paplay` and `pipewire-pulse` installed, the same test
compares an explicitly mapped 7.1 WAV through a private Pulse server
with native PipeWire playback. A [16 kHz mono test](../docs/build-validation.md#speaker-balance-and-mono-playback)
checks each speaker alone, both together, silence and recovery.
All tests require silent AUX slots. Supply explicit channel positions
for multichannel streams. The test needs the PipeWire ALSA plugin. An empty
`audioconvert.filter-graph` field in `pw-dump` alone cannot establish
whether the EQ is active. See the [output measurements](../docs/build-validation.md#speaker-eq-after-reopening-the-output).
The in-place format test also needs a C compiler, pkg-config and
libpipewire-0.3-dev. It suspends only the private test stream.
See [test results](../docs/build-validation.md#speaker-downmix-and-digital-headroom)
for the limits of the fixed trim and this policy. The
[installed PZ13 test](../docs/build-validation.md#installed-pz13-downmix-policy)
compared stereo, 5.1 and 7.1 through a private file output.
Neither the hook nor the EQ monitors the physical speakers.

## Built-in microphone and PZ13 Voice

On the PZ13, keep **Built-in Audio Internal microphones** as the default
stereo source. The [WirePlumber rule](91-pz13-mic-start.conf) adds a
[startup filter](pz13-mic-start.c) only to that input. At 48 kHz it waits
up to 500 ms for a sample above four 16-bit counts, silences the first
15 ms from that point and fades in for 5 ms. It buffers no audio. This
can trim speech at the moment capture starts. Direct ALSA bypasses it.

For calls, select **PZ13 Voice** in the app. The optional
[PipeWire module configuration](92-pz13-voice.conf) takes a mono mix
from the built-in source. Its [filter](pz13-voice.cpp) uses WebRTC 1.3
high-pass filtering and moderate noise suppression at 48 kHz. It buffers
one 10 ms frame. Including WebRTC, the measured speech delay was about
17 ms. The LADSPA latency port reports 808 samples. Remeasure if changing
WebRTC versions or processing settings. The filter leaves gain and echo
control to the app. Avoid stacking
two noise suppressors. The input waits for the named source and does not
follow a headset. Install this module only on the PZ13, since the virtual
input can appear even if the physical device is absent.

Build from the project root on Linux with LADSPA headers, pkg-config and
the development package for webrtc-audio-processing-1. Run the tests
without defining `NDEBUG`.

```sh
set -e
cc -std=c11 -O2 tests/test_mic_start.c -o check-mic
./check-mic
cc -std=c11 -O2 -fPIC -shared userspace/pz13-mic-start.c -o pz13-mic-start.so
c++ -std=c++17 -O2 tests/test_voice.cpp -o check-voice \
  $(pkg-config --cflags --libs webrtc-audio-processing-1)
./check-voice
c++ -std=c++17 -O2 -fPIC -shared userspace/pz13-voice.cpp -o pz13-voice.so \
  $(pkg-config --cflags --libs webrtc-audio-processing-1)
```

For a local install, back up any existing files and install each selected
pair as root with mode 0644. Install the library first.

| Library under `/usr/local/lib/ladspa/` | Matching configuration copied from `userspace/` |
| --- | --- |
| `pz13-mic-start.so` | `/etc/wireplumber/wireplumber.conf.d/91-pz13-mic-start.conf` |
| `pz13-voice.so` | `/etc/pipewire/pipewire.conf.d/92-pz13-voice.conf` |

When idle, restart the audio stack as the desktop user. Include the last
unit only on systems using the split camera session below.

```sh
systemctl --user restart pipewire.service pipewire-pulse.service \
  wireplumber.service wireplumber@video-capture.service
wpctl status
```

Verify the stereo default, mono capture and closed capture PCMs during
speaker-only playback. For rollback remove only the installed pairs,
restore any backups and repeat the restart. Leave the speaker EQ in place.
See [measurements and limitations](../docs/research.md#microphone-startup-on-ao).

### Optional three-channel ALSA capture

[pz13-array.conf](pz13-array.conf) provides two opt-in capture devices.
Both require the stereo UCM microphone route enabled and the hardware PCM idle.

| ALSA name | Tested kernels | Third input and startup handling |
| --- | --- | --- |
| `pz13_array` | AO and mic1219 | DMIC2 through DEC3. Selects three of four slots and requires the startup filter above. |
| `pz13_array_native` | mic1219 and merge1219 | DMIC2 through DEC2. Requires the three-channel AudioReach map and VA settling delay in the kernel. No software filter. |

With microphone permission, run this from the repository root to discard
the samples. On mic1219 or merge1219 substitute `pz13_array_native` to test native capture.

```sh
ALSA_CONFIG_PATH="/usr/share/alsa/alsa.conf:$PWD/userspace/pz13-array.conf" \
  arecord -D pz13_array -r 48000 -c 3 -f S16_LE -t raw -d 2 /dev/null
```

This is exclusive direct capture. Desktop software mute, processing and
app indicators may not apply. Avoid using it for calls. Both profiles preserve
gain and restore the mixer on normal close. After a killed client, check
that `VA_AIF1_CAP Mixer DEC3` is off and `VA DMIC MUX3` is ZERO for the
four-slot profile. Check DEC2 and MUX2 instead for native capture.
Installing the file outside ALSA's search path leaves desktop defaults
intact. Remove that copy or restore the prior version to roll back.

## Camera tuning

The PZ13 uses libcamera's simple pipeline. Its [software ISP](https://raw.githubusercontent.com/libcamera-org/libcamera/v0.7.0/src/libcamera/software_isp/software_isp.cpp)
looks up a YAML file by sensor model. The tablet already had profiles
with measured black levels for both sensors. In 0.7.0 the [Adjust algorithm](https://raw.githubusercontent.com/libcamera-org/libcamera/v0.7.0/src/ipa/simple/algorithms/adjust.cpp)
ignores tuning data during initialization. The following candidate adds
low-light controls for both cameras, one rear focus scan at stream start
and optional front color smoothing on the packed RAW10 GPU path.

| File | Role |
|---|---|
| [libcamera patch](libcamera-0.7.0-softisp.patch) | Generic software ISP and simple IPA changes for Ubuntu `0.7.0-1ubuntu2`. The shader retains BSD-2-Clause terms and C++ files retain LGPL-2.1-or-later. |
| [Camera selection](pz13-libcamera.yaml) | Merge the `software_isp` mapping under `configuration` in the active libcamera `configuration.yaml`. It matches the device-tree path, sensor and lens. The front requires `lens: none` and the rear requires a DW9714. |
| [Rear IPA tuning](pz13-ov13858.yaml) | MIT profile under `simple/` in the IPA configuration search path. Contains black level, analogue gain ceiling and low-light tone settings. |
| [Front IPA tuning](pz13-ov5675.yaml) | Fixed-focus OV5675 profile in the same directory. The color matrix applies at all light levels. The tone adjustment ramps in over the last stop of exposure and gain. |

The new keys require the patch. Keep the model-wide profile in place.
Use a private directory for [runtime configuration](https://raw.githubusercontent.com/libcamera-org/libcamera/v0.7.0/Documentation/runtime_configuration.rst)
when testing. Libcamera reads only the first configuration file it finds.
An unmatched camera uses the original model lookup. A missing selected
tuning file falls back to `uncalibrated.yaml`, so check the log.

To check selection without capturing frames, use a fresh shell with
`repo` set to this checkout and `out` set to the absolute path of the
[patched build](../docs/build-validation.md#camera-builds). The test
requires the tablet's existing sensor files and a matching `cam` utility.

```sh
set -eu
work=$(mktemp -d)
mkdir -p "$work/libcamera" "$work/ipa/simple"
cp "$repo/userspace/pz13-libcamera.yaml" "$work/libcamera/configuration.yaml"
cp "$repo/userspace/pz13-ov13858.yaml" "$repo/userspace/pz13-ov5675.yaml" "$work/ipa/simple/"
export LD_LIBRARY_PATH="$out/src/libcamera:$out/src/libcamera/base"
export XDG_CONFIG_HOME="$work" LIBCAMERA_IPA_CONFIG_PATH="$work/ipa:/usr/share/libcamera/ipa"
export LIBCAMERA_LOG_LEVELS='*:ERROR,IPAProxy:INFO'
cam -l >"$work/matched" 2>&1
grep -F "$work/ipa/simple/pz13-ov13858.yaml" "$work/matched"
grep -F "$work/ipa/simple/pz13-ov5675.yaml" "$work/matched"
sed -i 's/lens: dw9714/lens: mismatch/; s/lens: none/lens: dw9714/' "$work/libcamera/configuration.yaml"
cam -l >"$work/fallback" 2>&1
grep -F '/simple/ov13858.yaml' "$work/fallback"
grep -F '/simple/ov5675.yaml' "$work/fallback"
```

The [rear](../docs/research.md#native-rear-camera-profile) and
[front](../docs/research.md#native-front-camera-profile) tests used
isolated processes. No login hook or service is required for tuning.
The separate desktop discovery workaround below addresses device access.

## PZ13 cameras at graphical login

On the development tablet, a lingering user manager started PipeWire and
WirePlumber before the graphical login granted access to `/dev/udmabuf`.
Libcamera disabled its software ISP. The desktop advertised both built-in
cameras with **zero formats** even after login. A fresh libcamera process
could stream at that point. Check for `Could not open any dma-buf provider`
and `disabling software debayering` in the user journal before applying
this workaround.

The two MIT-licensed files below are a pair for the tested WirePlumber
0.5.13 setup. They use its [split profiles](https://pipewire.pages.freedesktop.org/wireplumber/daemon/multi_instance.html).
The default instance retains policy, audio and Bluetooth. Video capture
starts with the graphical session. This affects V4L2 devices including
external webcams as well as libcamera. Headless video discovery is lost.
Keep the original configuration on systems without the template service,
the graphical session target or an accessible `/dev/udmabuf`.

| Source | Path relative to the user's home |
|---|---|
| [pz13-camera.conf](pz13-camera.conf) | `.config/wireplumber/wireplumber.conf.d/92-pz13-camera.conf` |
| [pz13-camera-session.conf](pz13-camera-session.conf) | `.config/systemd/user/wireplumber@video-capture.service.d/92-pz13-camera-session.conf` |

The user manager needs a single wants link from
`graphical-session.target.wants/wireplumber@video-capture.service` to
the distribution's `wireplumber@.service` template. Use
`systemctl --user add-wants graphical-session.target wireplumber@video-capture.service`
after placing the files and reloading the user manager. Enabling the
template under the default `pipewire.service` would start it too early.
Only apply to a session without an existing split setup. Restart the main
WirePlumber instance during an idle period before starting the video
instance. Audio may briefly disconnect. The drop-in opens and immediately
closes the buffer device to test access. No permission changes are needed.

Check that each built-in source has nonempty `EnumFormat` in `pw-dump`
and test video in an app. The user journal reports a skipped condition
if buffer access is unavailable. Once access is ready, starting only
`wireplumber@video-capture.service` retries discovery. For rollback,
stop that instance, remove only the two files and wants link added above,
reload the user manager and restart the main WirePlumber instance.

## CDSP startup

The kernel's CDSP auto-start is disabled by the startup-order change. The
provided systemd unit and helper were used to start it after the ADSP was
running. Without appropriate userspace integration the CDSP can remain offline.

These files are reference components, not an installation command. Review the
unit dependencies and install paths for your system. The helper assumes exactly
one ADSP and CDSP. It waits for ADSP to report running, starts an offline
CDSP once and verifies that CDSP reaches running. Both waits share a budget
of 300 sleeps of 100 ms each. The unit limits total runtime to 40 seconds.
An already running CDSP needs no start. Missing state, a failed write, an
unexpected CDSP state or a timeout causes the helper to fail.

Additional sensor, audio and tablet-mode services used by the development
installation are not supplied by this component. See
[firmware and userspace requirements](../docs/firmware.md).

## Recovering a missing HiFi profile

The test device permits both the login screen and a background user
session to play audio. They can open the same PCM during profile
discovery. One busy open can leave a session with dummy output.

The [WirePlumber component](94-pz13-reprobe.conf) and
[discovery rule](pz13-reprobe.lua) use the stock ALSA monitor.
On Image74 the fragment lives in `/etc/wireplumber/wireplumber.conf.d/`
and the script in `/usr/share/wireplumber/scripts/`. They require
neither a new service nor a PipeWire build. Use the main WirePlumber
profile with session-bus device reservations enabled.

The rule checks the internal card 350–700 ms after discovery. This
timer does not delay normal setup. Two separate failures can leave
the desktop with dummy output.

* If the card is Off, offers no HiFi profile and has no nodes, releasing
  its owned reservation lets the stock monitor request a fresh probe.
  An intentional Off selection with HiFi available is preserved.
* If HiFi is active and declares one sink and one source, the rule
  checks that both nodes actually appeared. With a missing node and
  all remaining nodes suspended, it requests Off then HiFi without
  saving either selection. Requesting HiFi alone leaves the failed
  adapter missing.

Both paths check device identity, reservation ownership, node state
and ALSA availability. Each gets at most two attempts per WirePlumber
process. A replacement card starts its own settle timer. Follow-up
checks on the same card wait 450–850 ms. The rule logs reservation
releases and profile cycles. There is no polling during playback.

Neither missing profiles nor missing nodes reveal the original error
code. The busy check is a snapshot, and another process can open the PCM immediately
after it. A long conflict can still leave a session without HiFi.
Recheck the monitor's reservation and profile behavior when updating WirePlumber.
Run `lua5.4 tests/test_speaker_reprobe.lua` from the repository root
for the policy checks. See [initial startup tests](../docs/build-validation.md#recovering-hifi-with-stock-wireplumber)
and [adapter recovery and boot checks](../docs/build-validation.md#missing-adapters-after-hifi-recovery).

## PipeWire startup audio candidate

Historical comparison only. The tablet now uses the WirePlumber rule
above. Keep the package libraries and omit this patch from new builds.

[`pipewire-1.6.2-ucm-busy-retry.patch`](pipewire-1.6.2-ucm-busy-retry.patch)
addresses a reproduced race between two audio managers probing the PZ13 sound
card. One manager receives `EBUSY` and discards its HiFi profile, leaving dummy
output. The patch retries the complete profile after releasing its probe PCMs.
It preserves logged-out audio access; no account-group change is required.

The base is [PipeWire 1.6.2](https://github.com/PipeWire/pipewire/tree/1.6.2).
The GitHub tag archive used for validation has SHA-256
`2014c187fccdd6d245585be4eda7dabd781dcddd921604c40ab015bba6cb042d`.
From an unpacked source tree, use `git apply --check` followed by `git apply`
with this patch's absolute path. It is **not** part of `kernel/patches/series`.
Retain your distribution's patches and build settings when integrating it.
The modified files retain their LGPL-2.1-or-later terms and original notices.

On November 14, native GCC 15.2.0 and binutils 2.46 built targets
`spa/plugins/alsa/spa-acp-tool` and `spa/plugins/alsa/libspa-alsa.so` with exit
status zero. The final candidate includes all Ubuntu `1.6.2-1ubuntu1.1` patches,
distribution hardening flags, `/usr` data paths, ALSA/udev and compress-offload
support. The system packages were not replaced during testing.

Eight controlled cases covered ordinary probing, one busy error during either
playback or capture probing, persistent busy errors, and a non-busy error.
The original loses HiFi on a single busy error; the candidate recovers it.
Three synchronized pairs of real probes reproduced one missing profile and
DSP duplicate-graph errors per pair in the original. Both profiles survived
each candidate pair. Two actual WirePlumber sessions then loaded the candidate,
recovered from observed contention and completed two seconds of silent speaker
playback each, with no new kernel warnings. Normal installed plugins were
restored after the test. Raw machine logs remain private.

On the later AO session, the persistent WirePlumber override loaded the
local retry plugin after an idle service restart. On the mic1219 boot both
WirePlumber processes loaded it and desktop playback and capture worked.
There was no evidence of probe contention on that boot. The retry adds
at most five 100 ms waits per profile. A persistently busy PCM can still
prevent profile discovery.

Before the December 22 migration both Image74 WirePlumber processes mapped the local
`libspa-alsa.so` alongside the distribution's PipeWire library. Both
PipeWire servers used Ubuntu's ALSA plugin. The desktop server loaded
`pz13-peak.so` via LADSPA. Package verification (`dpkg -V`) was clean
for `pipewire-bin`, `libpipewire-0.3-0t64` and `libspa-0.2-modules`.
The override requires an exact `libspa-0.2-modules` package version
match and falls back to the distribution library after an upgrade.
The two sessions use separate D-Bus session buses. A reservation on
one session bus cannot serialize both probes. The old service override
is disabled. The local library remains on disk for rollback.
