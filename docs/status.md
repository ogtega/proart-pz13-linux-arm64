# Hardware status and validation limits

**December 19, 2026 — two lid wakes on merge1219.** The [combined
candidate](research.md#physical-lid-test-on-merge1219) spent 92.0% of
a 148.38 s battery sleep and 86.3% of an 85.03 s plugged-in sleep in
DDR D4. The lid woke the tablet both times. The second cycle included
late USB-C registration. Both hosts recovered without an observed SMMU
fault. Wi-Fi transfers and all three microphone inputs passed after
each wake. Sleep is enabled. Image74 remains the default. The PCIe L2
timeout persisted. These results cover one boot and short intervals.

**December 18, 2026 — earlier timed tests.** A private
[full Ubuntu candidate](research.md#full-ubuntu-test-with-queued-usb-retry)
completed two timed sleeps on one boot, first on battery and then after
plugging in the charger. The primary USB host registered after the first
wake. The trace confirmed child-first suspend and parent-first resume.
Both hosts recovered after state loss. Wi-Fi reconnected without help
and passed an 8 MiB transfer after each wake. The operator confirmed
display, touchpad and keyboard operation after the second. PCIe L2 entry
still timed out twice. This leaves repeatability across boots, physical
wake and sustained battery drain open. Image74 remains the default.
AO's timed results apply only to AO.

**Earlier failures.** Three trials restarted
after the charger brought up a USB host following battery sleep. A fourth
restarted on battery during the first devices-only check, with the primary
host already registered. Image74 remains the recovery boot. A later
automatic sleep request on Image74 also ended without a recorded return,
with only the keyboard USB host registered. See the
[failed requests and charging controls](research.md#resets-after-late-usb-host-registration).
A [RAM-only comparison](research.md#delayed-usb-startup-before-the-first-suspend)
completed the devices check with both hosts present early. After a delayed
charger connection the tablet restarted before the scheduled result hold
could finish. The last callback remains unknown. Two separate RAM tests
reproduced the delayed start and recovered from deliberate stops before
the first and second primary USB root hubs respectively. The first hub
completed a bus suspend and resume. Neither test entered sleep.
The follow-up two-hub check returned at the fallback stop before
`a600000.usb`. Only `usb4` appeared in the callback summary. A reporting
bug left the second hub's bus activity unknown. Image74 returned and the
observation slot was restored.

A [preparation-only check](research.md#usb-parent-and-child-order-after-delayed-registration)
found the primary DWC3 parent **after its xHCI child** in the power
management list. This would suspend the parent too early. Direct probe
retry reproduced the inversion with synthetic devices in a VM.
A [deferred retry](research.md#retrying-a-deferred-usb-controller)
restored parent-first order in one tablet run at a similar boot age.
Both tablet checks unwound all 1,198 devices before regular device
suspend. A [two-hub retest](research.md#two-root-hubs-after-queued-retry)
reproduced the corrected order. Both primary hubs suspended and resumed
once around a deliberate stop before xHCI. A separate
[controller check](research.md#xhci-suspend-and-restore-before-dwc3)
then suspended xHCI and both hubs. All three resumed in reverse order
without a controller reset. A [fourth queued-retry boot](research.md#primary-dwc3-suspend-and-restore)
also suspended the primary DWC3 parent. All four devices resumed in
reverse order, with no xHCI reset or matching SMMU fault message.
The test deliberately stopped after DWC3. A subsequent
[complete devices test](research.md#complete-devices-test-after-queued-retry)
passed once with the primary host registering about 77 seconds after
boot. Both USB controllers restored without a reset. The keyboard and
Wi-Fi callbacks succeeded in both directions. A
[two-cycle test](research.md#two-devices-tests-on-one-boot) then passed
both requests on another boot, with 5.25 seconds between the first
return and second request. Neither entered sleep. A subsequent
[platform test](research.md#platform-test-after-queued-retry) completed
all eight phases, including late and noirq callbacks. Both USB hosts
restored without a reset. The Wi-Fi PCIe link timed out entering L2
despite successful callbacks. The sleep loop was blocked.

The [first timed sleep after queued retry](research.md#timed-sleep-after-queued-retry)
then returned on the CPU timer after 45.004 seconds, with 39.294
seconds in DDR D4. Both USB controllers lost state and reinitialized
successfully. The filter found no matching SMMU fault. The touchpad
and Wi-Fi PHY were present after wake. A [second RAM boot](research.md#two-timed-wakes-after-queued-retry)
completed two consecutive 45.004-second sleeps with 38.316 and 37.594
seconds in D4. Both controllers again recovered on each wake with
no matching faults. The Wi-Fi PCIe L2 timeout persisted on all three
cycles. The charger was connected for all three sleeps.

The [battery-first test](research.md#battery-wake-before-primary-usb-registration)
then completed a 45.004-second sleep on battery and another after the
charger brought up the primary USB host for the first time. D4 residency
was 38.438 and 44.803 seconds respectively. Both USB hosts recovered
after the second sleep with no matching SMMU fault. The PCIe warning
persisted. This sequence passed once in RAM. The RAM test could
check Wi-Fi PHY presence but did not test network reassociation.
Separately, Image74 restarted unexpectedly before the battery-first
test was staged. Its journal showed no system sleep entry or shutdown,
and the next boot reported ext4 recovery. The cause is unknown.

For the December investigation, see the [source audit and hardware test plan](research.md).
The results below cover October and November 2026. They describe one
PZ13 HT5306QA; it is not a compatibility claim for other Snapdragon laptops or
board revisions.

## Best recorded sleep configuration

Image85 + p11, with WoWLAN disabled before suspend, returned from two real s2idle
cycles on each of three consecutive fresh boots. The second request followed
the first return by about five seconds. Power-button wake was observed on five
cycles and touchpad/USB wake on one. Both speakers were attached after return,
and the recorded journals contain no targeted kernel fault signatures.

Two runner results initially said FAIL because human wake-up occurred after the
observer timeout. Retained journals confirm two suspend exits on each boot.
The second boot did not complete the prescribed GPU-loaded 120-second
post-resume soak. The third had a separate loaded soak on the same boot.
These qualifications matter: this is useful evidence for the WoW-off workaround,
not a claim of full production reliability or proof of deep platform collapse.

## Open issues

- **WoWLAN wake/resume:** WCN7850 became inaccessible during WoW sleep in failed
  tests. Subsequent PCIe/ath12k recovery could hang the system. Firmware failure
  is implicated; the underlying cause is not established.
- **Intermittent suspend-entry reset:** later instrumentation localized recorded
  deaths to regular device suspend (`dpm_suspend`). Earlier late/noirq labels
  were recorder artifacts. Rapid re-suspend is not required. Several proposed
  fixes failed repeated tests; the issue is still open.
- **GPU resume:** a scheduler/runtime-PM ordering fix is included. Tests with and
  without it both passed the diagnostic workload, so that workload did not prove
  it fixes the original reset.
- **USB device tree:** p11 adds missing aggregate-NoC AXI clocks. It fixed an
  observed controller-dependency failure, but its eleven-clock binding needs
  cleanup before an upstream submission.
- **Audio.** See the [Windows and Linux speaker paths](research.md#speaker-and-microphone-measurements).
  [Acoustic checks on private AO](research.md#initial-measurements)
  found a 500 Hz peak on both speakers. Both microphones hit full scale
  on [cold opens through ALSA and PipeWire](research.md#microphone-startup-on-ao).
  With the [desktop startup filter](../userspace/README.md#built-in-microphone-and-pz13-voice),
  two cold opens stayed below −36 dBFS. Direct ALSA still clipped on AO.
  The optional PZ13 Voice input passed a capture check. Stereo remains
  the default. An [optional ALSA profile](../userspace/README.md#optional-three-channel-alsa-capture)
  delivered three simultaneous inputs through DEC0, DEC1 and DEC3 on AO.
  On [mic1219](research.md#microphone-validation-on-mic1219), all four
  immediate ALSA starts stayed at or below −45.4 dBFS in the first 10 ms.
  Native three-channel capture worked through DEC0, DEC1 and DEC2.
  After [one battery lid wake](research.md#lid-wake-and-microphones-on-mic1219),
  all three hardware inputs detected both tones. Desktop stereo and Voice
  had no clipping. DDR D4 remained at zero. Image74 remains the default.
  The [factory three-channel route](research.md#factory-microphone-routing)
  remains unverified on Linux. On merge1219 the [closed-loop speaker
  protection path](research.md#speaker-protection-on-merge1219) is missing
  from the board link and installed DSP topology. Neither amp exposes
  a [feedback source](research.md#amplifier-feedback-channel-checks).
  The private [vi1219 diagnostic](research.md#speaker-feedback-on-vi1219)
  opened both return ports. During digital silence, roughly 53% of
  captured words still had opposite full-scale halves with the
  [converters bypassed](research.md#playback-first-with-the-converters-bypassed).
  Neither the [timing waits](research.md#feedback-timing-on-vitime1219)
  nor [changing CFG0 bit 0 during capture](research.md#feedback-input-comparison-on-vicfg1219)
  cleared the opposite limits.
  In a [two-pitch test](research.md#feedback-channel-order-on-vicfg1219),
  the first block tracked left playback and the second tracked right
  playback in each 960-frame period of the bypass capture.
  The [phase check](research.md#feedback-polarity-and-scaling-on-vicfg1219)
  found opposite-phase peaks near 1.73 kHz during digital silence.
  On [vitop1219](research.md#feedback-transport-on-vitop1219), clearing
  the active SoundWire Offset2 on master ports 10 and 11 eliminated
  the opposite limits. Restoring `0xff` brought them back. TOP_CFG1
  set to 3 put voltage first and current second in the bypass capture.
  Both speakers tracked their own tones. Inferred impedance was within
  5.4% of the factory model at 800 and 1,200 Hz. Absolute scale and
  terminal polarity remain unverified. These switches were diagnostic
  only and ended off.
  An [offline candidate](research.md#calibration-setup-and-feedback-monitoring)
  rejected incomplete calibration in host tests. A [temperature
  check](research.md#checking-both-temperature-readings-before-calibration)
  reproduced plausible readings after a failed register read. A private
  revision rejected all 20 simulated register failures. A [graph
  setup replay](research.md#calibration-failures-during-speaker-setup)
  also caught reuse of old pairs after an early setup failure. The
  revised checks run before the first module is configured in that
  replay. A [configuration replay](research.md#pz13-speaker-setup-packets)
  preserved the stereo parameters at both widths and blocked all 440
  simulated exchange failures. These checks have not run on hardware.
  The installed VI firmware rejects the public excursion
  frame counter query.
  [Event replay tests](research.md#calibration-events-and-stale-results)
  reproduced and fixed stale result reuse in the private candidate.
  The emulated module still reported success after losing the final
  150 ms of feedback on either side. A [host check of raw feedback](research.md#checking-calibration-against-raw-feedback)
  rejected these losses and all 16 single-input substitutions in the
  last 50 ms. Steady scaling errors can pass. A [Linux reader prototype](research.md#linux-feedback-monitor-prototype)
  adds an endpoint to the reference graph in an offline test.
  A [shutdown test](research.md#feedback-reader-shutdown) reproduced
  early port release during a callback. The revised host replay
  waited for the callback and rejected late reads. A separate
  [DSP reply test](research.md#matching-dsp-replies-to-speaker-requests)
  showed that another graph's unmap reply could report success.
  The private candidate retained the buffer and blocked reopening
  on uncertain teardown. The [routed feedback test](research.md#routing-feedback-replies-during-calibration)
  caught 12 simulated cases where invalid feedback had reached normal
  setup. The revised monitor rejected all 12 in host tests.
  In [emulation](research.md#where-the-feedback-timestamp-comes-from)
  the feedback module preserved the timestamp provided to its output.
  [Firmware replay](research.md#which-sample-the-dsp-reports) confirmed
  the 56-byte reply layout and first-frame timestamp. Using that
  timestamp as its own reference missed a 20 ms shift in all 12 tests.
  [Codec replay](research.md#codec-interrupt-time-and-linux-delivery)
  retained the timestamp flag on a failed clock read. A private
  [packet timing test](research.md#separating-linux-delivery-time-from-feedback-age)
  isolated a simulated 20 ms Linux dispatch delay. Earlier delays
  still looked like stale feedback. In [one silent PZ13 run](research.md#feedback-timestamps-on-virx1220)
  all 250 timestamps paired and advanced in 20 ms steps. Linux
  dispatch took 5–429 µs. [Four on-battery pulses](research.md#four-pulses-on-virx1220)
  confirmed both feedback pairs on the bypass route. Electrical
  response lagged playback by 7.271–8.022 ms across 16 edges.
  [Quiet speech and music](research.md#quiet-speech-and-music-on-virx1220)
  tracked both pairs on that route. A lower activity threshold
  covered 44 of 80 speaker windows. All 132 substitutions of quiet
  readings in those windows were detected after playback.
  A private [sample age check](research.md#checking-speaker-feedback-age-before-sending-audio)
  blocked one-block delays in host tests. Exact copies from 500 ms
  earlier passed with fresh timestamps. A separate [startup check](research.md#bounding-the-first-feedback-timestamp)
  caught simulated first frames dated before capture started.
  The [revised reader](research.md#reading-the-first-frame-time-after-start)
  obtains the reference after Start in simulation. A [silent hardware
  check](research.md#first-feedback-relative-to-the-capture-command)
  put the first timestamp about 1.2–2.0 ms after the likely Start
  send on the bypass graph, assuming matching clocks and packet
  identities. The [emulated push endpoint](research.md#can-a-second-capture-endpoint-verify-the-clock)
  could silently substitute a counter reading for a missing timestamp.
  On [one stereo pattern](research.md#short-stereo-pattern-on-virx1220)
  all four readings matched their 16 expected pitches. The test
  detected 32 repeated blocks in RAM copies. In [firmware replay](research.md#where-the-pitch-test-loses-visibility)
  it missed repeats between the DSP modules. An independent hardware
  reference, timing, mapping and acceptance of the protection graph
  remain unverified.
  The [emulated playback module](research.md#matching-playback-and-feedback-channel-counts)
  rejected stereo tuning with four playback channels. Native stereo
  matched the factory playback and feedback formats in host tests.
  The [stereo EQ simulation](research.md#native-stereo-eq-and-diagnostic-playback)
  matched the active four-slot samples on both sides. On viwatch1219-cut
  direct ALSA rejected two channels before playback. The speaker PCM
  topology fixed both channel limits at four. Lowering just the minimum
  on a [one-shot boot](build-validation.md#december-19-2026-direct-stereo-boot)
  allowed direct stereo. Both amplifier feedback pairs tracked the
  intended side at 800 and 1,200 Hz. A separate [native stereo EQ
  check](research.md#native-stereo-eq-at-the-amplifiers) measured both
  voltage and current within 0.11 dB of the predicted change on each
  side at those pitches. In a [paired check](research.md#comparing-filtered-playback-with-amplifier-feedback)
  all 72 steady windows passed. After accounting for the actual filtered
  drive, both speakers' median responses agreed with direct playback
  within 0.08 dB. With [both speakers playing together](research.md#simultaneous-stereo-through-the-speaker-eq),
  the normalized medians stayed within 0.054 dB of isolated playback.
  A userspace analyzer rejected 432 altered copies of the measurements.
  An [offline check with speech and music](research.md#what-ordinary-playback-can-tell-us-about-feedback)
  found that the two sides often carried too much of the same signal
  to detect exchanged feedback pairs. Keep the separate channel tests.
  The installed four-slot EQ remains in place.
  In [two native stereo checks](research.md#userspace-stereo-stop-on-viwatch1219-cut)
  a userspace monitor detected simulated loss of either current reading.
  Both amplifiers reported stopped within 4.2 ms of the ALSA Stop
  request. That kernel delivered feedback about every 120 ms. The kernel watchdog
  stayed off. The [20 ms feedback candidate](research.md#shorter-feedback-reads)
  passed host simulations, [three minimal VM boots](build-validation.md#december-20-2026-fast-feedback-vm)
  and [four full-kernel VM boots](build-validation.md#december-20-2026-full-20-ms-diagnostic-kernel)
  with synthetic feedback. In [one PZ13 boot](research.md#twenty-millisecond-feedback-on-vi201220)
  the first block was rejected. A later five-second run accepted 250
  consecutive blocks during digital silence, averaging 20.002 ms
  between reads. A [second silent run](research.md#checking-for-copied-inputs-before-playback)
  showed no likely copies among the four inputs in 249 complete
  blocks checked after Stop. Reliable startup and automatic protection during
  ordinary playback remain open.
  [Both speakers together](research.md#four-channel-feedback-check-on-vitop1219)
  passed all 960 scored voltage and current windows. Linux received
  blocks about every 120 ms. Host tests showed that even empty DSP
  completions can trigger a capture notification.
  During [digital silence](research.md#quiet-feedback-and-stale-samples-on-vitop1219)
  all four readings varied. An offline check detected all 888 simulated
  freezes and repeats. On [vicheck1219](research.md#feedback-driver-on-vicheck1219)
  the stricter capture driver accepted 86 periods across two opens
  and all 960 stereo windows passed. The first reply on each open was
  56 bytes. Both runs started playback first. With playback closed,
  the driver rejected the first feedback block after 124 ms. The driver
  can stop diagnostic capture but cannot attenuate the speakers.
  In [offline DSP tests](research.md#emulated-playback-with-stale-temperature-readings)
  a simulated hot reading on either side reduced both tones by 12 dB.
  With no temperature updates from startup, all 11 seconds of output
  matched the cool reference in both sample formats. With a
  [louder signal and a last reading of 85 °C](research.md#heat-prediction-with-a-frozen-temperature),
  the playback library cut both channels by 5.17 dB even after updates
  stopped. Gain reduction alone cannot verify sensor delivery.
  In [paired DSP replay](build-validation.md#both-feedback-links-at-the-speaker-processor)
  the receiver reported success and continued copying VI data
  while missing a simulated supply dip. Output was up to 5.35 dB
  higher than with both links. The tablet later responded to
  simulated changes on both links. Live delivery from both physical
  sensors to this processor remains unverified.
  Through the [factory module interface](build-validation.md#speaker-protection-through-the-module-interface),
  stale supply readings reproduced the steady-supply output even
  during a simulated drop. The offline thermal model now uses the
  ASUS derivative setting. It matched 32,000 channel requests with
  internal detector inputs. On four cool music trials the peak gain
  error stayed below 0.28 dB with fresh millisecond readings. The
  [20 ms observer](build-validation.md#supply-changes-during-a-peak)
  can miss the start of that change.
  In [5 ms simulations](build-validation.md#five-millisecond-speaker-feedback),
  the median wait for a supply drop fell from 13 to 5.5 ms at a
  256-frame graph quantum. Checking every packet caught 160 of 160
  brief dips. Taking only the latest missed ten. These are host
  simulations. [Both physical inputs on TICK1221](build-validation.md#short-reads-on-the-running-20-ms-driver)
  rejected 5 ms and retained 20 ms wakeups even with smaller reads.
  All 180 slices reconstructed from real feedback matched the
  long-packet replay in memory.
  On [FIVE1222](build-validation.md#five-millisecond-physical-feedback)
  both physical inputs delivered 200 packets per second. Four quiet
  pulses reproduced the 20 ms magnitudes within 0.25%. Opening
  one input first gave it an 18 ms lead. Pairing the inputs by
  packet number alone would misalign them.
  In the [silent restart comparison](build-validation.md#does-the-music-predict-a-change-in-supply),
  both amplifier supply readings fell by about 0.17 V between
  starts and recovered during silence. Predicting short-term changes
  from the quiet music improved RMS error by less than 1% per side.
  Adding the [factory PCM converters](build-validation.md#pcm-conversion-around-the-protection-modules)
  preserved all eight simulated music results, including the gain
  changes from heat and supply dips. On [PAD1222](build-validation.md#opening-the-memory-only-graph-on-the-pz13)
  the tablet DSP opened the graph, reported all three modules
  disabled and acknowledged Close. No stream started. Earlier
  intermittent read failures remain unexplained.
  On [CFG1222](build-validation.md#checking-speaker-configuration-before-audio-starts)
  the disconnected graph accepted all 28 factory settings. The 20
  readable settings matched byte for byte before format setup.
  The other eight have only write acknowledgments on the tablet.
  No changes to the installed playback path or amplifier limits.
  [RUN1222](build-validation.md#first-disconnected-speaker-stream)
  processed 100 ms on the tablet DSP without a speaker endpoint.
  All 1,600 simulated voltage/current words were returned intact.
  Program peaks and sample checksums matched the emulator in all
  five periods with cool loads and steady supply.
  [HOT1222](build-validation.md#speaker-response-to-simulated-supply-and-load-changes)
  processed 6.4 s in memory on the tablet. Changing the simulated
  supply and then the left and right loads reduced both channels
  together. Level differences from the combined replay stayed below
  0.066 dB over 320 windows. Only 61 windows matched byte for byte.
  A [timing comparison](build-validation.md#supply-timing-inside-a-dsp-period)
  distinguishes a 1 ms shift of the long dip from the tablet result.
  Feeding 20 updates before processing audio reproduced the same
  long dip in emulation but missed 19 of 20 short ones.
  [PHASE1222](build-validation.md#phase1222-on-the-tablet) failed
  the 40-event timing test on the disconnected tablet DSP. Eight
  blocks showed a clear cut, already underway at the scheduled tick.
  Letting supply updates run ahead of playback reproduced this
  pattern offline. [PHASE1222-s](build-validation.md#one-millisecond-per-transfer)
  passed all 40 events by waiting for each millisecond's results
  before submitting the next. This took 39.53 s for 11.2 s of
  audio. [PHASE1222-sync](build-validation.md#synchronizing-the-three-speaker-inputs)
  grouped all three feeds in the DSP. It finished in 5.31 s with
  20 ms transfers. All 40 onsets were on time and all 560 stereo
  blocks matched the aligned emulator exactly.
  [PHASE1222-h2](build-validation.md#synchronized-thermal-and-stereo-replay)
  matched all 320 thermal and 240 stereo blocks on the tablet.
  [Keeping each supply limit with its own channel](build-validation.md#matching-a-supply-reading-to-its-channel)
  eliminated an extra 3.63 dB cut in three offline trials.
  [FLOW1223-s](build-validation.md#live-amplifier-feedback-through-the-onboard-dsp)
  played a quiet stereo sequence through the onboard speaker processor
  using both live feedback feeds. Both speakers followed the pitch
  swap. The host still relayed sensor and output buffers. Four of
  34 separate simulated starts in the selected order returned an
  empty first VI read. Normal-volume protection remains unverified.
  [FLOW1223-n](build-validation.md#direct-dsp-sensor-inputs-and-gain)
  moved both sensor feeds onto the DSP and repeated the pitch swap.
  Twelve in-memory gain measurements matched emulation within 0.05 dB.
  The host still copied the processed audio to the speaker PCM for
  the quiet trial. The installed speaker profile did not change.
  [FLOW1223-w](build-validation.md#inline-speaker-processing-on-flow1223-w)
  connected the playback PCM and both sensor feeds to the onboard
  processor. Quiet stereo playback worked without host relaying.
  Separate controls found a 3 dB step in each louder channel's
  readings downstream of the processor. A later [microphone
  check](build-validation.md#checking-the-gain-step-with-the-built-in-microphones)
  measured a corresponding 3.04 dB drop in the test tones.
  A [stereo Music filter](build-validation.md#music-filter-without-the-fixed-trim)
  replaces the fixed trim in the isolated PipeWire test. Its short
  digital renders measured within 0.4 LU of the ARM64 Music replay.
  On [FLOW1223-c](build-validation.md#stock-pipewire-through-the-onboard-speaker-processor)
  the driver started both sensor streams internally. Stock PipeWire
  ran Music into the onboard DSP at quiet test levels. The ALSA
  copy matched the standalone filter within rounding.
  [FLOW1223-d](build-validation.md#recovering-a-stalled-speaker-stream)
  stopped both amplifiers on a stalled silent stream and recovered
  automatically when the private PipeWire process continued.
  [FLOW1223-e](build-validation.md#loading-speaker-tuning-with-the-sound-card)
  loaded the tuning with the sound card. WirePlumber discovered
  stereo automatically with a separate UCM profile and ran the
  Music filter without a privileged loader. The driver still
  limited playback to 96 counts. The desktop still uses the earlier EQ.
  [FLOW1223-f](build-validation.md#measuring-the-speaker-gain-by-level)
  found a reversible step with the stream running. A later
  [384-count pulse](build-validation.md#earlier-gain-change-at-384-counts)
  failed its post-run mean check. The gain change moved into the
  measurement window. The cause of the shift in the mean remains
  unconfirmed. The [stereo profile](build-validation.md#selecting-the-stereo-speaker-profile-and-measuring-queue-depth)
  selected Music separately from the four-channel EQ in a private
  configuration. Two periods lost samples. The test keeps eight.
  [Through the same emulated speaker processor](build-validation.md#comparing-both-music-renders-through-the-same-speaker-processor),
  the Linux and Windows Music mode renders were within 0.1 LU at unity
  on three clips, including with [simulated heat and supply changes](build-validation.md#matching-music-while-protection-reduces-output).
  The [stereo test profile](build-validation.md#music-dynamics-at-different-volume-settings)
  now adjusts the band thresholds with the desktop volume. The
  virtual sink passed live volume, balance and mute checks. This
  correction has no effect at full volume. Adding the separate
  [Windows stream effect](build-validation.md#separating-windows-stream-processing-from-the-music-mix)
  to the offline reference changed speech by +2.1 LU and music by
  ±0.1 LU at unity. The stored 6 dB boost is inactive in Music.
  The [adaptive setting](build-validation.md#adaptive-tone-in-the-stereo-music-filter)
  brought a separate 16-second passage closer to the combined
  Windows render. Mean short-window level error fell from 2.09
  to 0.46 dB. During [protected listening](build-validation.md#protected-listening-on-aud1223)
  the listener still heard a possible dip after a kick. Applying
  [stream peak control before Music](build-validation.md#the-dip-after-the-kick)
  reduced the error further to 0.38 dB in software. The revised filter
  adds 7.33 ms with whole blocks, compared with 3.67 ms for mode alone.
  In the protected replay on the tablet at 25% to 30% the listener
  reported the dip was gone or much smaller. Only the prepared audio
  was tested on hardware. The [isolated stereo rule](build-validation.md#starting-music-with-the-stream-effect-enabled)
  starts with both stages. Its virtual output reproduced both listening
  levels exactly on the PZ13, with gaps on other attempts. During live
  volume changes the filter sometimes learned of the new level one
  block after the fader moved. The desktop still uses the previous EQ.
  **The listening profile is retired.** It used test resistance and
  temperature values. The [saved Windows references](build-validation.md#testing-the-saved-windows-speaker-references)
  preserved every sample at the modeled listening levels and gave
  thermal reductions in all four simulated hot cases. The test
  references missed three. The replacement passed five virtual boots.
  A [disconnected test on the PZ13 DSP](build-validation.md#distinguishing-the-two-speaker-references-on-the-dsp)
  matched all 560 output blocks using the saved pairs. None of 21
  alternatives matched. A [subsequent stereo test](build-validation.md#speaker-gain-during-a-calibrated-stereo-listen)
  used the saved pairs at 25% to 30% with both sensor paths active.
  The measured gain changed by about 6 dB on 25 occasions per side
  during the music. The first change on the left preceded the right
  by 215 ms. The three levels across speech and music agreed with
  the Linux compander table. A [repeat on external power](build-validation.md#checking-audio-startup-order-and-active-amplifier-settings)
  reproduced all 25 changes per side and the same 215 ms separation.
  The sampled amplifier gain selectors stayed fixed. Physical thermal
  limits and the amplifier response to Windows gain commands remain
  unverified.
  A [memory-only test on the tablet](build-validation.md#stop-idle-power-and-the-suspend-reply)
  held both simulated speaker loads hot across a pause. Leaving the
  graph running preserved 12 dB of reduction but kept the DSP awake.
  Stop allowed the DSP to sleep and erased the reduction. Suspend
  preserved it and let the DSP sleep for 83% of the measured gap.
  All connections remained in place in that test. The
  [driver must handle the output connection](build-validation.md#keeping-protection-across-a-connection-change)
  as well as the audio application closing.
  The [offline motion check](build-validation.md#current-feedback-with-a-moving-speaker)
  gave similar results for both renders at unity. Without the gain
  reduction observed at quiet levels, both crossed the factory
  model's reserved program budget. The [feedback timing check](build-validation.md#quiet-speech-before-a-loud-start)
  also found cases where that could happen before the next reading
  reached Linux. At unity, the [level estimate](build-validation.md#estimating-the-gain-from-the-protected-output)
  ran outside the measured range for roughly 85% of each comparison.
  A [20 ms DSP resume fade](build-validation.md#when-the-20-ms-resume-fade-starts)
  aligned to the processed audio kept all 48 selected Linux starts
  inside the model's program budget with the estimated gain.
  Without the assumed gain reduction, 18 still exceeded that budget.
  Full-volume use remains unverified.
  In the [comparison with both Windows effects](build-validation.md#how-close-is-the-linux-speaker-mix-to-windows),
  the installed EQ model was within 0.1 LU overall on Heartstring
  at unity but 3.4 dB lower in the midrange. Both stereo settings
  also tracked the change in midrange level after three bass hits
  more closely than the installed profile.
  [Short gaps](build-validation.md#short-gaps-and-the-end-of-a-sound)
  now carry silence in the virtual output. The [smart filter](build-validation.md#preserving-the-end-of-a-sound-on-stock-pipewire)
  preserved the end of six unpadded clips that reached its input.
  An asynchronous player can still drop samples before the filter.
  Acoustic gain at listening levels and the Windows
  amplifier state during playback remain unverified.
  [Replaying Windows speaker volume](build-validation.md#windows-speaker-volume-from-the-driver-to-the-dsp)
  showed that a 0 dB write replaced the −6.06 dB starting level.
  The [factory endpoint](build-validation.md#selecting-the-windows-speaker-gain-table)
  selects the two-route table in replay. Its separate receive gain
  request is −1 dB, compared with −2.5 dB read on Linux.
  [Replaying startup through unmute](build-validation.md#windows-speaker-startup-and-battery-limiting)
  with this tablet's codec revision also identified a battery limiter
  selected by the ASUS board record. Both Linux channels had its
  enable bits clear. The Windows data source and actual attenuation
  remain unverified.
  The [extra processor on the Media routes](build-validation.md#windows-playback-modes-and-the-second-volume-message)
  preserved every sample with the supplied settings.
  The [3 dB fall](build-validation.md#comparing-the-gain-step-with-the-factory-model)
  affected both program and pilot. A [register check on Image74](build-validation.md#reading-both-timing-banks-on-the-pz13)
  found both amplifiers using a compander offset of 0 where the
  Windows driver requests 7. With the aggregate change, both banks
  on both speakers read back 7 on the PZ13. During a subsequent
  [protected pulse test](build-validation.md#live-gain-and-soundwire-timing)
  both offsets still matched. The stronger pulse fell 2.97 dB on the
  left and 3.11 dB on the right. All direct gain register samples
  showed fixed gain selected. The [separate boost port](build-validation.md#boost-port-timing-in-the-windows-driver-and-linux)
  still reads 0 at both amplifiers where the controller and the
  Windows driver request 31. The Linux correction
  for this port has only been simulated. On a separate diagnostic boot with
  the older timing, [switching one digital compander at a time](build-validation.md#isolating-the-3-db-step-on-each-speaker)
  removed the 3 dB step on just that side. Disabling it also cost
  about 18 dB of initial gain. Both switches were restored.
  With that weaker pilot in [factory DSP replay](build-validation.md#when-the-factory-processor-accepts-a-reading),
  a simulated hot speaker lost valid readings even though the cool
  test passed. The stronger pilot passed both checks in simulation.
  A [playback reset in emulation](build-validation.md#thermal-state-across-speaker-restarts)
  cleared the processor's reduction for a simulated hot load.
  This [recurred on every burst](build-validation.md#repeated-bursts-with-one-simulated-hot-speaker).
  The [Windows pause sequence](build-validation.md#windows-pause-and-speaker-graph-stop)
  avoided a graph stop. In [offline tests](build-validation.md#keeping-protection-across-a-connection-change),
  placing the mixer before protection and waiting for the speaker
  output before resuming preserved the simulated temperature history.
  After a reset with [missing current](build-validation.md#missing-speaker-readings-across-a-restart),
  both music excerpts could still trigger the full 12 dB reduction
  using a stale reading. The [diagnostic driver](build-validation.md#checking-the-two-speaker-feedback-pairs)
  now checks for an idle lane beside an active one and for all
  four going quiet during a predicted pilot. In simulation, the
  latter check [missed 712 losses with nonzero input remaining](build-validation.md#how-much-playback-remained-after-feedback-loss)
  and could take 505 ms. It cannot guarantee timely shutdown.
  [Recreating the modules](build-validation.md#recreating-the-speaker-processor-after-a-hot-stop)
  also erased the prior reduction in emulation. [Starting with a high
  estimate](build-validation.md#starting-with-a-high-temperature-estimate)
  still allowed a surge on the simulated hot load. The
  [last write completion](build-validation.md#observing-the-last-completed-speaker-period)
  cannot establish when sound stopped. [Replaying three Music
  clips](build-validation.md#restarting-music-with-a-simulated-hot-speaker)
  with a simulated hot load took 776–911 ms to regain the reduction
  after playback reset. With only noise coming back it never returned
  during the second 1.8 s clip. [Switching tracks](build-validation.md#switching-tracks-with-a-warm-speaker)
  preserved the reduction in emulation when both peers were ready
  before resume. A full Stop lost it even with the earlier 40 ms
  gain change. A hot restart after last close remains open.
  [Image74 is back in use](build-validation.md#return-to-the-installed-speaker-profile)
  with the original speaker settings and fixed trim.
  [Stock PipeWire on TICK1221](build-validation.md#speaker-sensor-timing-with-a-private-pipewire-output)
  used live readings from silent playback to process music in RAM.
  All 377 filter callbacks took less than 5.33 ms. A later
  [quiet hardware test](build-validation.md#live-supply-limits-during-quiet-speaker-playback)
  applied live supply limits during two starts. All 42,943 frames
  on each start matched replay with the same readings. The second
  start measured 0.162 dB below the fixed reference. On a
  [longer passage with live feedback](build-validation.md#reference-music-with-live-supply-feedback),
  mean absolute differences from the cool factory replay were 0.066
  and 0.134 dB per 10 ms before final volume, after matching level.
  Closed-loop voice-coil thermal control remains unverified.
  [Separate tones in replay](build-validation.md#stereo-isolation-during-gain-changes)
  retained their channel separation while attenuation tracked
  within 0.008 dB. The tablet test above used two distinct tones.
  The silent and inverted right channels remain emulator cases.
  [Converting the paired capture layout](build-validation.md#converting-paired-sensor-periods-for-dsp-replay)
  requires reordering both feeds and exchanging the voltage and
  current halves at TOP_CFG1 zero. In emulation, exchanging speaker
  planes yielded apparently valid temperatures of 51 and 72 °C
  for a 100 and 25 °C model. The linked thermal request went from
  −12 to 0 dB. A separate offline assignment check rejected all
  23 incorrect permutations on synthetic bypass pulses.
  [On a second TICK1221 boot](build-validation.md#replaying-the-pz13-sensor-readings-on-the-tablet-cpu)
  the CPU emulator received all 48,000 VI and 144,000 supply/die
  words from a three-second physical capture. All four assignments
  matched. This was an offline replay. With the [modeled pilot
  removed](build-validation.md#pilot-loss-after-a-valid-reading),
  the final thermal request depended on the preceding estimate.
  Both hot trials reached −12 dB and both cool trials stayed at 0 dB.
  [Reduced 40 Hz probes](build-validation.md#reduced-pilot-on-both-pz13-speakers)
  on this tablet favored Windows registry order. With the same
  physical readings the emulator estimated 36.50 and 36.47 °C in
  saved order, versus 19.98 and 54.08 °C reversed. Opposing scale
  errors near 3.2% could change the ranking. Both sensors also
  tracked a reduced factory pilot during a quiet stereo test. The
  offline replay reproduced the scaled waveform exactly without
  thermal attenuation. Absolute calibration remains unverified.
  With [quiet music and a reduced pilot](build-validation.md#thermal-estimates-with-music-and-a-weak-pilot),
  factory replay of tablet readings agreed with the separate calculation
  within 0.3 °C on average per side. At the same pilot level a simulated
  100 °C load on either side gave no valid hot-side reports and no
  thermal cut. The same simulation with a 328-count pilot detected
  the hot side in all four trials and requested −12 dB. Missing
  readings cannot establish that a speaker is cool.
  The [factory routing and volume comparison](build-validation.md#volume-placement-and-the-sensing-pilot)
  puts a tagged volume stage upstream of speaker protection on ten
  paths. At 25% using the Linux slider law, applying volume there
  preserved all 1,400 simulated hot-side readings per side. Scaling
  the finished mix including its sensing tone lost every reading.
  At 16% even the upstream placement left gaps of up to 121 ms.
  With [feedback from the rendered program](build-validation.md#temperature-updates-across-volume-changes),
  the factory controller ignored estimates during pilot transitions.
  Omitting that check changed simulated attenuation by up to 5.65 dB.
  The [Linux render with a 6 dB reserve](build-validation.md#feeding-the-linux-render-back-into-the-factory-estimator)
  matched the linked thermal request within 0.012 dB with synchronous
  estimates. A 20 ms delay increased the error to 2.43 dB. Music
  could produce valid reports even with the pilot removed, so the
  model cannot certify sensor operation.
  The [native temperature estimator](build-validation.md#from-speaker-readings-to-thermal-gain)
  now starts from simulated voltage and current. All 432,000
  per-speaker validity decisions matched the reference. On the tablet
  the worst level error across five simulated packet alignments was
  0.392 dB against previously recorded DSP output levels. In a
  [virtual PipeWire graph](build-validation.md#thermal-feedback-inside-a-virtual-pipewire-graph),
  a simulated 100 °C load on either side triggered 12 dB of attenuation.
  Raising the simulated current reading by 3% reduced that cut to
  less than 1 dB. Actual scale error is unknown. The desktop audio
  path still has no live coil-temperature control.
  On [physical 5 ms feedback](build-validation.md#native-estimator-on-physical-feedback)
  isolated low-level estimates agreed with a 200 ms ratio measurement
  within 0.5 °C. At startup, digital silence produced 37 qualifying
  left readings. The separate pilot gate rejected them all.
  In a [two-stage factory replay](build-validation.md#calibration-error-and-current-drift),
  a shared 3% current error largely canceled between calibration
  and playback. A change after calibration could still hide a hot
  load. On the tablet the measured V/I ratio changed by 0.10% left
  and 0.21% right between two quiet levels. Long-term drift and
  absolute calibration remain unknown.
  [SHORT1222](build-validation.md#five-millisecond-dsp-replay)
  tested 960 five-millisecond blocks of music and synthetic sensor
  readings on the onboard DSP. Only the first transaction exceeded
  5 ms. The Linux filter's largest positive level error against
  that replay fell from 1.37 to 0.39 dB when simulated temperature
  batches shortened from 20 to 5 ms. Both comparisons account for
  the fixed 6 dB reserve. Physical sensors were disconnected from
  this graph. In a [separate stock PipeWire test](build-validation.md#five-millisecond-supply-updates-in-pipewire),
  two runs of 377 callbacks used live supply and die readings while rendering
  music to RAM. The speakers received digital silence. The voltage
  and current readings did not control the render. Earlier runs
  showed intermittent delivery delays. This remains experimental.
  The [combined file test](build-validation.md#independent-speaker-feedback-clocks)
  then used both live sensor feeds while the speakers received silence.
  Both startup orders completed 377 callbacks. The narrowest timing
  margin was 304 µs. A synthetic bass test then triggered the cutoff.
  [Reading at mixer boundaries](build-validation.md#refreshing-readings-during-a-speaker-callback)
  passed that stress test and left 2.015 ms of margin in a further
  silent hardware run. Simulated gaps in either feed still silenced
  file output. With [quiet music on the speakers](build-validation.md#matching-quiet-music-to-speaker-feedback),
  the file render tracked both feedback streams. A weak sensing tone
  could leave the temperature estimate stuck even with fresh packets.
  The file test rejects 100 ms of consecutive invalid estimates
  during a steady tone. The [updated guard](build-validation.md#intermittent-feedback-on-linked-speakers)
  also stopped both simulated streams when the weak signal switched
  sides every 75 ms. In a [quiet hardware test](build-validation.md#intermittent-feedback-stop-on-five1222),
  masking the validity flags in either order stopped playback before
  block 165. Both amplifiers reported idle within 19 ms of the ALSA
  stop request. The unmodified control completed all 375 blocks.
  The [post-mixer input check](build-validation.md#checking-stock-mixer-transfers)
  ran for 16 seconds in an isolated stock PipeWire graph on the tablet.
  A missing transfer, a duplicate or a nonzero spare slot stopped the
  null writer before the affected block. Feedback was simulated.
  At [application exit](build-validation.md#stopping-the-mixer-on-application-exit),
  the simulated temperature model could still be 43 ms behind
  despite matching writes. The test code now rejects incomplete
  history. One second of continued processing covered the final
  samples in the isolated graph. Desktop settings are unchanged.
  In [two quiet physical stops](build-validation.md#checking-queued-silence-on-five1222)
  with a padded reference, both amplifiers reported idle within
  19 ms of the drop request. The final test checked all 1,440
  potentially queued frames for zero samples, including the pilot.
  [Unpadded playback](build-validation.md#ending-unpadded-playback-on-five1222)
  passed with one quiet music player and with two players separated
  by 94 ms of mixer silence. Correcting a one-frame error in the
  diagnostic ALSA adapter also resolved a startup timeout in the
  simulator. The second player joined the same running graph.
  In a [separate physical restart](build-validation.md#restoring-heat-after-physical-stop)
  the private test owner closed the PCMs, restarted the graph and
  restored both temperature estimates exactly before rendering.
  Both sides required 100 consecutive valid milliseconds before
  accepting a lower estimate. When the [first player requested
  playback](build-validation.md#starting-on-the-first-player-request)
  before physical startup, the first nonzero writes took 662 ms
  from the request and 597 ms on reopen. All twelve voltage checks
  matched within one sample at 8 kHz. [Overlapping meter warmup
  with the clock check](build-validation.md#overlapping-speaker-startup-checks)
  brought those times to 608 and 546 ms with the same clock sample
  counts. The shortest estimated queue lead was 8.8 ms. These were
  isolated quiet trials. An earlier simulated start missed a relay deadline.
  Desktop startup, normal volume and restart after loss of the
  owner remain unverified.
  In an earlier [guarded physical trial](build-validation.md#guarded-speaker-writes-with-two-live-feeds)
  the filter supplied all 96,000 frames of a fixed quiet reference
  with live feedback. Weakening a software copy of either current
  signal stopped playback. Both amplifiers reported idle in both
  trials. A [separate attenuation test](build-validation.md#measuring-linked-attenuation-at-the-amplifiers)
  used simulated resistance changes while playing quiet music.
  The voltage readings tracked the commanded reduction within
  0.21 dB in four comparisons. An [isolated stock PipeWire graph](build-validation.md#streaming-speaker-history-in-stock-pipewire)
  then used the actual filtered stream as its history. Quiet music
  passed with unity thermal gain. Changing either current signal in
  software reduced both outputs, with voltage tracking within 0.52 dB.
  These short checks used timing markers and a separate bounded writer.
  [Clock-based startup](build-validation.md#speaker-timing-without-chirps)
  then aligned quiet music without chirps. On five completed starts
  the predicted position was within two 8 kHz samples of the measured
  one. Other starts stopped before music on late sensor replies or
  uncertain timing. [Waiting for playback readiness](build-validation.md#starting-feedback-when-playback-is-ready)
  brought the first nonzero write to 549–584 ms after ALSA Start
  in two quiet trials. Both sides also tracked a pause within the
  stream. One other start stopped in silence when replies arrived
  together despite regular DSP timestamps. [Discarding an early pair](build-validation.md#discarding-a-delayed-pair-before-speaker-playback)
  recovered from a deliberately buffered copy on either feed.
  A separate kernel timeout stopped the test before music.
  [Opening both sensors first](build-validation.md#checking-sensor-values-before-music)
  produced four consecutive quiet readings on each feed within
  30 ms of observing playback start in two silent trials.
  In four quiet music trials with a check for frozen readings,
  amplifier feedback matched the predicted position within 0.125 ms
  on both sides. The first nonzero write still took 527–586 ms.
  The [rolling reference](build-validation.md#rolling-pilot-reference-in-stock-pipewire)
  ran through 21.5 seconds of music and pauses on a private PipeWire
  sink with modeled readings. Loss of either feed silenced the graph.
  In [two six-second hardware tests](build-validation.md#two-slot-handoff-through-a-four-second-pause),
  both channels retained the same timing offset across four seconds
  of silence. Shortening the test pilot's fade-in reduced the longest
  wait for usable readings from 92 to 83 ms.
  On [reopening a private file sink](build-validation.md#reopening-the-paired-speaker-filter),
  two music plays separated by silence matched byte for byte. Old
  simulated readings blocked playback even after filter recreation
  when the test owner retained the fault. With a simulated hot load,
  a fresh filter without that veto played about 250–410 ms of music
  before thermal gain reduction returned.
  [Keeping the controller history](build-validation.md#keeping-speaker-heat-across-player-changes)
  preserved the cut on both simulated hot restarts. The cool control
  produced identical files before and after the pause.
  [Interrupted transfers](build-validation.md#interrupted-speaker-state-transfers)
  left nine replacement players silent in isolated file tests.
  The [isolated writer](build-validation.md#checking-session-ownership-at-the-speaker-writer)
  withheld pending audio on process exit or a changed grant. When
  the grant disappeared immediately after a write, ALSA null had
  already accepted one additional 256-frame block before Drop.
  A trusted owner is still required across restarts.
  The controller remains experimental.
  Normal desktop playback, thermal calibration and electrical shutdown
  remain unverified for this path.
  [TAP1222](build-validation.md#pz13-sensor-replay-on-the-onboard-dsp)
  replayed a second capture on the tablet DSP after closing the
  physical streams. All 150 output blocks matched the emulator byte
  for byte. Fixed or zero VI readings also matched in emulation.
  [Longer synthetic trials](build-validation.md#repeating-the-probe-with-synthetic-feedback)
  exposed a linked cut on both channels and a dependence on how
  many valid readings preceded the change. Keep independent checks
  for stale data. A [reduced pilot check](build-validation.md#weak-pilot-and-noisy-sensor-loss)
  caught all 3,200 single-input loss simulations on copies of a
  tablet capture. It missed a 25 ms delay during steady playback.
  Comparing the start and end of a second probe exposed that delay
  offline in all 16 trials. A [probe with frequency markers](build-validation.md#finding-stale-speaker-readings-inside-a-burst)
  also exposed delays that cleared before the falling edge. On the
  second capture the revised check rejected all 560 delayed copies
  and 56 late replacements. These checks run after playback.
  A [passive check using music](build-validation.md#checking-feedback-against-music)
  matched all four readings together in 37 of 49 windows without
  adding a test signal. No substituted reading passed, but 737 of
  20,188 were inconclusive. The 100 ms gap in music identification
  occurred while both feeds still delivered within 20.52 ms.
  The [raw feedback check](build-validation.md#speaker-feedback-copied-between-packet-boundaries)
  caught all 46,080 tested copies with exact or periodic changes
  but missed all 7,680 with fresh random noise. Two silent desktop
  starts and stops passed with the observer running separately.
  The 30 ms deadline applies to each feed's receipts.
  The listener preferred the [rendered comparison](build-validation.md#speaker-protection-listening-preview)
  on Image74 with both level matches and on an additional reference
  track. A [stock PipeWire replay](build-validation.md#streaming-the-listening-comparison-on-stock-pipewire)
  reproduced the kick recovery closely in a private file sink.
  The [mixer check](build-validation.md#checking-the-final-mixer-during-playback)
  now accounts for gain changes and jumps separated by at least
  256 frames. It passed the skipped and repeated block simulations
  with 6 dB of fixed headroom. [Reusing the forecast](build-validation.md#speaker-filter-timing-under-load)
  reduced median CPU use from 15.18% to 7.16% of one core in four
  paired runs of the direct benchmark.
  A [quiet live test](build-validation.md#streaming-music-with-a-feedback-deadline)
  streamed the filtered output through a separate diagnostic writer.
  Both speakers tracked the music. On simulated loss of either feed,
  waiting for its deadline cut the observed time to request ALSA Stop
  from 37–39 ms to 30.12 ms. A [direct PipeWire test](build-validation.md#direct-pipewire-playback-with-speaker-feedback)
  delivered all 76,913 quiet frames to the speaker PCM unchanged
  from the virtual replay. With a simulated stale receipt, the
  transfer check still left 10.7–19.4 ms of earlier frames queued
  at the original test margin. Smaller margins stretched playback.
  An [independent Stop test](build-validation.md#stopping-the-speaker-pcm-independently-of-transfers)
  requested ALSA Drop with audio already queued. Both amplifiers
  reported idle on two checks while the player remained connected.
  The temporary adapter blocked further transfers. A fresh silent
  session passed. A [separate watchdog](build-validation.md#when-the-playback-process-or-its-watchdog-stalls)
  also stopped playback while the test server was paused. Delaying
  that watchdog exposed a feedback rejection and a DSP Stop timeout
  during recovery. [Moving the check before device preparation](build-validation.md#blocking-recovery-before-the-driver)
  kept retries out of the driver on the tablet. Both amplifiers reported
  idle, the affected player received one error and a fresh private
  session delivered all 76,913 reference frames.
  On a [normalized kick passage](build-validation.md#driving-the-speaker-dynamics-before-the-mixer)
  the mean absolute whole-mix gain difference from the simulated
  factory chain was 0.030 dB over the middle 1.4 seconds. A
  [short sound](build-validation.md#starting-a-short-sound-with-both-watchdogs)
  reached the speaker PCM intact on two starts in one private session.
  Readiness took 116 and 104 ms with the sensor streams already open.
  Starting the sensors on demand took 182 and 178 ms from a suspended
  SoundWire controller. All six PCMs closed between starts.
  [Overlapping loopback creation](build-validation.md#overlapping-speaker-startup-and-measuring-playback-delay)
  reduced request-to-ready time by 22 ms in a paired comparison.
  A [late trigger](build-validation.md#speaker-startup-at-a-feedback-block-boundary)
  reproduced a startup rejection with digital silence. Scheduling the
  trigger close to an idle feedback receipt kept the same rejection
  rule. Four quiet starts matched the virtual render, including two
  that waited for a new reading.
  The installed desktop chain still uses EQ and peak limiting.
  Actual spacing between jumps, electrical
  shutdown and protection at normal listening levels remain unverified.
  In [clock recovery tests](build-validation.md#split-filter-clock-recovery)
  the experimental filter now mutes at unsupported graph rates and
  resumes at 48 kHz. Ordinary 44.1, 48 and 96 kHz sources played
  through the 48 kHz graph. A forced midstream clock change could
  still drop one channel for a block before the EQ.
  [Playback reports](build-validation.md#which-playback-reports-reveal-a-supply-change)
  tracked gain reduction in the emulator, but could not distinguish
  steady supply readings from a frozen feed.
  The [driver replay](build-validation.md#incomplete-supply-buffer-writes)
  caught missing halfword writes to the supply buffer. With the
  [revised fill and consumer](build-validation.md#bounding-a-missing-supply-byte),
  simulated low-byte omissions raised the capped limit in zero of
  235,796 cases, down from 14,303. Thirteen clean cases received
  a lower limit. A full rewrite of stale readings still passes.
  In the [telemetry tests](research.md#playback-telemetry-and-output-after-silence)
  the thermal packet counter advanced even with no updates. With the
  [VI and playback libraries paired](research.md#from-voltage-and-current-faults-to-playback),
  zeroing one input produced a fault code in 75–78 ms. With cool
  inputs, output matched the healthy control throughout the three-second
  fault. [Losing voltage feedback with thermal attenuation active](research.md#losing-feedback-while-gain-is-reduced)
  raised both tones by up to 6.27 dB during the fault and 11.96 dB
  after restoration relative to control. The host diagnostic caught
  simulated near-zero inputs too late to exclude an initial change.
  Repeating one lane went undetected by the emulated VI library.
  A [separate check before VI processing](build-validation.md#repeated-milliseconds-in-speaker-feedback)
  caught 1,600 small repeating faults in the emulator. The [host
  comparison](build-validation.md#one-sensor-returning-noise) caught
  800 simulated losses to varying noise with the other input driven.
  Output had already changed in each case. Both inputs falling to noise
  together can pass. Neither check has run on the tablet.
  [Thermal replay](research.md#playback-history-in-the-thermal-controller)
  found that earlier playback on the same channel changed attenuation
  even after a 1.5 s quiet interval. A model of the internal power
  history matched the emulated detector within 0.0002 W using its
  filtered inputs. [Reconstruction from rendered PCM](research.md#which-samples-reach-the-thermal-detector)
  matched within 0.00043 W on separate trials. The factory model used
  only half of each block. A 24-sample shift changed its gain reduction
  by up to 2.19 dB in the coupled replay. The [offline thermal controller](research.md#thermal-gain-and-stereo-linking)
  matched 96,000 individual gain requests using internal power and
  temperature readings. The lower request governed both sides.
  [Combined replay](build-validation.md#applying-thermal-gain-to-the-speaker-waveform)
  reproduced the separate amplitude and thermal ramps. With supplied
  thermal inputs, the C model matched all 51,200 linked decisions.
  After compensating for the fixed 6 dB trim, mean absolute level
  error on 1.91 seconds of music was 0.04 dB. With
  [power estimated from its own output](build-validation.md#power-from-the-rendered-program)
  the replay averaged 0.045 dB error on the same heated music.
  Delaying the synthetic coil readings by 20 ms let the thermal gain
  exceed the reference by up to 0.93 dB. These tests do not verify
  physical heating or enable live protection.
  [Offline control tests](research.md#factory-thermal-and-excursion-controls-in-emulation)
  identified 90 °C thermal targets and 0.42 / 0.45 mm modeled travel
  limits. After the [pilot and DC margins](research.md#travel-reserved-by-the-factory-limiter)
  the stereo model leaves 0.371 / 0.398 mm for program audio.
  In a [full-scale simulation](research.md#when-the-bass-gain-floor-wins)
  the factory bass gain floor allowed the DSP's own modeled peaks to
  reach 0.498 / 0.461 mm. A [980 ms burst](build-validation.md#short-peaks-missing-from-travel-reports)
  reached both peaks without a single above-target report. The
  [offline checker](research.md#reported-and-modeled-speaker-travel)
  detected both. We have no independent measurement of physical travel.
  In [two EQ-filtered excerpts](build-validation.md#factory-gain-on-speech-and-music)
  at original levels, the factory bass and amplitude gains stayed at
  unity. Normalizing speech before EQ triggered bass reduction.
  The [offline C model](build-validation.md#stereo-travel-model-on-arm64)
  constrained the 980 ms burst to 0.420 / 0.397 mm in a separate
  full-rate calculation. It ran on private buffers on the PZ13.
  [Testing either calibration order](build-validation.md#speaker-travel-with-uncertain-record-order)
  caught a 650 Hz case that exceeded the alternate travel budget by
  29%. The revised replay left the original speech and DJ samples unchanged.
  [Comparing the two records](build-validation.md#speaker-motion-at-arbitrary-sample-boundaries)
  showed that the stricter limit depends on frequency. The offline
  check applies both records to each waveform.
  With [changing load and retained filter state](build-validation.md#speaker-motion-with-changing-load),
  the tighter simulated bound fell from 4,934 to 4,375 counts. Both
  original listening samples passed unchanged in replay. This bound
  covers the model only and is not enabled on the tablet.
  [Retaining position and velocity](build-validation.md#carrying-speaker-position-and-velocity-between-samples)
  gave a less restrictive modeled limit for each channel. At a
  [simulated 94% volume](build-validation.md#speaker-travel-at-different-playback-volumes)
  14 of 25 music passages at their decoded levels exceeded the modeled
  travel budget. At 85% all passed, but a 200 Hz square wave on an
  isolated file sink exceeded both models' budgets. The installed
  peak limiter alone cannot enforce the modeled travel limit.
  A [split-band prototype](build-validation.md#split-band-speaker-replay-through-pipewire)
  ran through a private PZ13 PipeWire file sink with 95 frames of
  algorithmic delay. It reduced the dip after a test burst to 0.024 dB
  in offline replay. [Accounting for whole-mix gain](build-validation.md#linked-bass-and-whole-mix-gain)
  brought the opposite channel within 0.11 dB of the factory processor
  during the right-side 650 Hz burst at a simulated 3 V. The replay
  checks decay after a cut. Downstream unmute and reordered audio
  can still exceed the model's travel budget. The prototype remains offline.
  With a [bass-first sample limit](build-validation.md#bass-first-limiting-before-buffer-repeats)
  the repeated 480-frame period reached 12.4% of the modeled budget
  instead of 152.7%. On one speaker the post-burst dip fell from
  5.5–5.7 dB to 0.86–0.88 dB in simulation. A private ALSA file test
  preserved more signal at half volume. A [combined EQ and mute gate](build-validation.md#muting-the-split-band-speaker-filter)
  silenced all 190,976 muted channel samples on private file output.
  That experiment patched volume handling. The [stock PipeWire
  comparison](build-validation.md#split-filter-on-stock-pipewire)
  kept volume and mute in the final mixer. It matched the patched
  render at unity, with more attenuation at lower volume.
  [Streaming after that mixer](build-validation.md#streaming-after-the-stock-mixer)
  through a temporary ALSA plug-in brought the kick window within
  0.001 dB of factory replay at 25%, 50% and 75% after accounting
  for the fixed 6 dB reserve. The post-mixer file test shortened the
  longest mute tail from 22.4 to 4 ms. No physical output was connected.
  [Adding both simulated feeds after volume](build-validation.md#paired-feedback-after-the-stock-mixer)
  kept the kick within 0.013 dB of the steady-supply reference at
  four volumes after the same compensation. Changing one modeled
  supply for 75 ms reduced the stereo kick by about 4.6 dB on the
  left-supply trial and 3.4 dB on the right-supply trial. The
  thermal history now includes the fade. The [isolated writer](build-validation.md#stopping-a-block-already-handed-to-the-writer)
  now checks for queue failure before and after each write. A
  delayed first block stopped before program audio. A separate
  8.81 ms callback gap interrupted a virtual run at half volume.
  With the private audio thread at the desktop's round-robin
  priority, [simulated feedback at actual mixer levels](build-validation.md#speaker-feedback-at-mixer-levels)
  passed four short runs. Both channels attenuated when the
  simulated resistance increased on either side. The test used
  file output and cannot establish live timing or physical limits.
  In a [quiet hardware check after the stock mixer](build-validation.md#live-feedback-after-the-stock-mixer),
  the PZ13 completed silence and a short music reference on battery.
  Both speaker voltage readings matched their own channels at the
  predicted sample in all six windows. The oldest feedback through
  write was 6.053 ms. Only the reduced diagnostic copy reached the
  speakers. [Removing one queued period](build-validation.md#removing-one-speaker-period)
  gave an estimated median lead of 18.45 ms on the ALSA clock for
  the quiet reference. Both voltage channels matched within one
  sample at 8 kHz. A simulated 50 ppm clock mismatch exhausted the
  queue margin in under five minutes. Stock PipeWire subsequently
  [followed a simulated speaker PCM](build-validation.md#following-a-simulated-speaker-clock)
  with matching block fingerprints at different clock rates. The
  revised writer check passed all 8,206 positions at ±500 ppm.
  In [two short runs following the physical playback clock](build-validation.md#following-the-physical-playback-clock),
  both channels matched the quiet reference at the predicted sample
  in all six voltage windows. Median write lead was 14.93 ms.
  In [16 seconds of live tracking](build-validation.md#sustained-speaker-feedback-and-volume)
  the reference after 14 seconds of silence matched within one
  8 kHz sample. With continuous music on null output, reducing
  program volume before adding the pilot kept feedback usable.
  Reducing the whole signal to a quarter of its amplitude stopped
  the test. [Replaying the codec packing step](build-validation.md#codec-packing-and-the-minimum-usable-sensing-signal)
  gave identical output words for equivalent 16-bit and wide inputs.
  The quiet test budget cannot sustain a measurable 40 Hz pilot
  for 15 seconds in the steady-sine model. Sustained physical music playback with this processing
  and end-to-end latency remain unverified. The desktop still uses its
  existing EQ and peak limiter.
  With [simulated amplifier
  feedback](build-validation.md#split-band-replay-with-simulated-amplifier-feedback),
  a supply dip on either side reduced both channels. An invalid sensor
  word silenced the remaining 96,256 frames. Live thermal protection
  and physical calibration remain unresolved.
  During [quiet music on Image74](build-validation.md#amplifier-supply-during-quiet-music)
  amplifier supply codes corresponded to 4.19–4.26 V. In a
  [separate factory replay](build-validation.md#supply-changes-during-a-peak)
  keeping each supply reading with its amplifier while checking both
  load records reduced the worst gain error from 1.99 to 0.32 dB.
  This required millisecond updates. With simulated 20 ms batches
  the model missed the start of a voltage drop in all 20 alignments.
  The change stays offline.
  A [virtual streaming test](build-validation.md#speaker-motion-after-an-abrupt-stop)
  checked modeled decay after every sample with no added frames.
  Short clips acquired extra blocks at a fixed 128-frame graph quantum.
  All 240 clips had the expected marker spacing at 256 frames. The
  virtual file output cannot establish physical speaker protection.
  The [speaker timing rule](build-validation.md#speaker-graph-timing-on-image74)
  now sets 256 frames on Image74. All 48 short starts in the final
  silent test had zero reported xruns. An earlier driver error remains
  unexplained.
  [Verbose console output](build-validation.md#speaker-startup-and-console-logging)
  delayed speaker startup by about a second. Honoring the console
  threshold on Image74 brought six silent starts down to 104–116 ms
  from launch to first graph cycle. A one-shot boot of the revised
  kernel with normal console settings took 103–112 ms across twelve
  silent starts with no reported xruns. Image74 remains the default.
  A [local Image74 startup rule](build-validation.md#image74-console-policy-for-speaker-startup)
  now restores the console threshold automatically. After reboot,
  the first graph cycle arrived in 49.6 ms with two silent players
  and no reported xruns. After an s2idle wake, the same check took
  60.0 ms with both amplifiers reporting zero errors and no xruns
  across 1,439 cycles.
  [Eight quiet pulses](build-validation.md#stereo-response-after-the-image74-restart)
  produced repeatable, distinct left and right microphone responses
  at both test frequencies. Speech matched the reference on both
  microphones. The bass-heavy DJ excerpt was inconclusive. After wake,
  a second passage with more energy at 400–3,450 Hz matched on both
  microphones at the same input peak. A [low-frequency check](build-validation.md#low-frequency-speaker-response-on-image74)
  distinguished the two paths at 337.5 and 800 Hz. A longer test with
  opposite-polarity pairs also distinguished them at 212.5 Hz. One
  earlier capture clipped. The 137.5 Hz result remains inconclusive.
  The [factory high-pass alone](build-validation.md#factory-high-pass-alone-across-speech-and-music)
  increased modeled motion on six of eight speech passages and
  remains disabled in the Linux EQ.
  A [bass shelf on stock PipeWire](build-validation.md#bass-shelves-and-interrupted-playback)
  brought continuous playback of the full DJ set within the fixed
  models. A repeated buffer still exceeded the budget, and a deeper
  cut failed on two synchronized copies. Neither shelf is installed.
  The [complete digital comparison](build-validation.md#full-listening-comparison-on-the-installed-image74-filters)
  matched the preferred fixed EQ sample for sample on both channels
  for 11.28 seconds of speech and 16 seconds of music before the
  original listening trim.
  [During playback](build-validation.md#speaker-buffering-during-playback),
  the native client's median ALSA queue was 18 ms. A per-process
  libpulse setting saved 448 frames in a separate silent test.
  A [microphone comparison](build-validation.md#speaker-response-to-the-libpulse-buffer-setting)
  measured a 9.01 ms median improvement with the 20 ms process
  setting on Image74. Absolute output latency remains unknown.
  The [offline volume-change model](build-validation.md#speaker-motion-when-volume-changes)
  limits the predicted transient on unmute. It left the original
  speech and DJ samples unchanged.
  A [separate model for missing and repeated blocks](build-validation.md#speaker-motion-across-missing-and-repeated-blocks)
  preserved both original excerpts on the tablet's isolated file
  output. It reduced the normalized music by 3.43 dB. Smaller 32-frame
  groups covered aligned 480-frame periods in replay and ran on a
  private tablet file sink. Moving the 32-frame cuts by 16 frames
  exceeded one model's budget.
  A [separate burst calculation](build-validation.md#short-speaker-peaks-across-unaligned-edits)
  allows any offset with at least 32 frames between edits. It preserved
  the two original excerpts on an isolated Image74 file output. A
  synthetic sequence of single-sample repeats exceeded the model.
  The [Qualcomm playback queue test](build-validation.md#qualcomm-playback-queue-and-write-retries)
  saw only whole periods submitted. It cannot rule out shorter repeats
  inside the DSP. A VM reproduced a skipped submission on a second
  prepare and an incorrect buffer index on retry. Review 72 addresses
  both in simulation and requires a reopen after a send failure.
  A [simulated out-of-order DSP reply](build-validation.md#qualcomm-playback-completions)
  let ALSA overwrite an outstanding period. Review 73 rejected that
  write. Actual DSP ordering and physical cutoff remain unverified.
  Live playback uses the fixed EQ and digital limiter. The
  [input check](build-validation.md#malformed-float-input-on-the-speaker-chain)
  now discards nonfinite and extreme float samples before the EQ.
  Image74 passed stereo and surround silence through the updated chain.
  A private player missed deadlines at a forced 96 kHz graph clock
  with both plugin versions. Ordinary 96 kHz files passed on the
  default 48 kHz graph.
  The [factory amplitude threshold](research.md#factory-amplitude-and-power-limits)
  is 0.901 of digital full scale on both channels. The [peak detector](research.md#how-the-factory-dsp-measures-amplitude)
  operates on two internal signals per side. A [burst test](research.md#amplitude-threshold-stereo-balance-and-recovery)
  reached 0.902. After a simulated supply recovery the linked gain
  regained 89% of the drop in 100 ms. An [optional Linux filter](build-validation.md#linked-digital-peak-limiter)
  prevented digital clipping on virtual outputs and left two audio
  excerpts unchanged. It is [installed on the test tablet](build-validation.md#limiting-the-mix-on-the-pz13)
  and remains opt-in for image builds. It has no physical feedback.
  A [graph clock change](build-validation.md#speaker-limiter-across-graph-clock-changes)
  could drop the original limiter until the graph was recreated. The
  updated plugin is loaded in both Image74 sessions. It matched the
  old output exactly at 48 kHz in a direct binary comparison.
  The default and
  stereo records leave the separate 8 W power limiter off. The
  [factory supply limiter](research.md#factory-supply-and-die-temperature-limiter)
  selected a voltage and die-temperature table in replay. Its
  [highest entry](research.md#when-the-supply-table-wins) gave a
  tighter internal limit than 0.901 on both sides. Two invalid
  supply inputs removed its extra attenuation. A [frozen supply
  feed](research.md#loss-of-supply-and-die-temperature-feedback)
  held the old limit for the full 6.9 seconds observed. The
  [stereo replay](research.md#how-the-supply-limit-links-both-speakers)
  applied the lower gain to both channels. A short second input kept
  the counter advancing but missed 4.81 dB of attenuation. These were
  synthetic inputs. The [Windows port replay](research.md#one-master-port-for-two-supply-feeds)
  selected offsets 0 and 25 by fixed amplifier ID on the 2.0.0
  controller path. [Simulated errors](build-validation.md#speaker-feedback-setup-and-error-returns)
  showed that setup can return success after a failed write.
  The [Linux graph tests](research.md#separate-dsp-inputs-for-speaker-feedback)
  reproduced the factory DMA settings for both feeds offline.
  The [revised layout](build-validation.md#keeping-both-microphone-inputs-with-speaker-feedback)
  preserved both microphone inputs offline. The [codec change](build-validation.md#separate-amplifier-capture-ports)
  separated both sensor ports from playback in host tests. The
  [paired controller and links](build-validation.md#combined-speaker-sensor-transport)
  passed simulated stream transitions. On [PAIR1221](build-validation.md#pair1221-on-the-tablet)
  both sensor streams delivered simultaneous readings during digital
  silence. With playback off both streams returned constant values.
  Two runs stopped on 1 µs timestamp discrepancies. With the
  [revised timing check](build-validation.md#tick1221-paired-feedback-on-hardware),
  both streams completed 12 paired opens on one boot. All four quiet
  responses agreed with earlier measurements within 0.2%. The supply
  and die codes matched 64 out of 64 amplifier observations and none
  with the channels reversed. Monitoring continued through PipeWire's
  five-second idle delay. At 800 and 1,200 Hz the [installed EQ and
  volume](build-validation.md#stereo-through-the-installed-speaker-eq)
  predicted the measured current and voltage ratios within 0.6%.
  A [separate diagnostic player](build-validation.md#paired-playback-startup-and-stop-on-tick1221)
  stopped on simulated faults with both sensors running. In
  [50 silent desktop starts](build-validation.md#speaker-feedback-at-desktop-startup)
  both feeds supplied two complete quiet blocks within 65 ms of
  observed PCM start. A [short, low-level test](build-validation.md#short-quiet-onset-checks)
  submitted the first source period in 77.6–78.2 ms.
  A [passive desktop monitor](build-validation.md#continuous-monitoring-during-desktop-playback)
  tracked two clients sharing one playback session and two separate
  playback starts. It detected all six simulated faults per start.
  The [revised diagnostic](build-validation.md#feedback-during-speaker-shutdown)
  keeps playback blocked until both feeds sustain idle after Stop.
  It blocked early reopens when the simulated reader died. On stock
  PipeWire, [pending players](build-validation.md#pending-players-during-speaker-shutdown)
  received errors on all four simulated sensor faults. All 100 virtual
  restart pairs completed, with two possible short clips. Neither
  feed independently verifies amplifier shutdown.
  A [virtual cutoff](build-validation.md#digital-cutoff-on-a-virtual-speaker)
  stayed closed through a second player and an unmute. A [temporary
  ALSA cutoff](build-validation.md#required-alsa-step-on-tick1221)
  interrupted a quiet tone on both speakers when either current lane
  was cleared in a software copy. The first quiet feedback block arrived
  about 40 ms after detection with a 20 ms playback buffer. A private
  [WirePlumber startup test](build-validation.md#short-clips-through-the-diagnostic-pcm)
  preserved two short clips through the cutoff and EQ. With a 30 ms
  buffer and 10 ms of headroom it sustained the requested rate in
  short tests. Both simulated current failures produced a quiet
  feedback block about 40 ms later. Normal playback still has no
  automatic feedback cutoff. An [immediate restart during idle](build-validation.md#on-demand-speaker-feedback-on-tick1221)
  failed on the diagnostic boot. Both amplifiers subsequently reported
  errors even without sensing. Rebooting Image74 restored the normal
  status bytes during silence. On a fresh diagnostic boot,
  [closing playback before the readers](build-validation.md#closing-playback-before-the-sensor-readers)
  passed two consecutive silent starts. A simulated sensor error
  stopped the player and both amplifiers passed an ordinary playback
  check afterward. The virtual diagnostic still intermittently lost
  the final 128 frames of a short clip. [Paired client tests](build-validation.md#short-clips-and-pipewire-client-drain)
  localized the loss before the EQ. Across two virtual comparisons,
  21 of 220 clips lost the last block with the original library and
  none of 220 with a delayed drain notification. The library change
  remains uninstalled. All [540 short clips](build-validation.md#short-clips-on-the-installed-software-path)
  passed on a virtual output using the installed desktop filters
  without the diagnostic PCM. A [startup check](build-validation.md#amplifier-checks-before-releasing-a-player)
  accepted both amplifiers during ordinary digital silence and blocked
  six simulated failures before releasing any client samples.
  On [TICK1221 with live feedback](build-validation.md#live-amplifier-checks-and-transfer-rejection),
  a delayed result on the second start kept playback silent. After
  reopening, independent speaker responses matched the EQ prediction
  within 0.9% at quiet drive. The cause of the earlier amplifier
  fault and electrical shutdown timing remain unknown. Keep the
  experimental route disabled.
  The [revised startup check](build-validation.md#quiet-feedback-before-releasing-playback)
  passed six starts on TICK1221. One repeat showed a 72° shift in
  left feedback while the digital signal stayed steady. The next
  start [blocked playback after both amplifiers detached](build-validation.md#detached-amplifiers-during-soundwire-resume).
  Image74 restored both devices and passed a desktop silence check.
  On [WAKE1221](build-validation.md#wake1221-soundwire-restart), both
  amplifiers stayed attached across ten desktop silence starts and
  five prepare-only opens. The trial omitted both feedback readers.
  Only simulated detachments exercised the driver's refusal path.
  On return to [Image74](build-validation.md#image74-cache-sync-before-reattachment),
  both devices briefly detached without feedback capture. One codec
  reported a successful cache sync before its next attach callback.
  The [VM replay](build-validation.md#cache-replay-with-linux-runtime-pm)
  reproduced a lost setting when the simulated bus discarded a write.
  The guard allowed a clean retry. Direct readback still missed
  persistently stale replies. Hardware write loss remains unconfirmed.
  On [GUARD1221](build-validation.md#guard1221-dual-feedback-and-amplifier-restart),
  both sensor streams returned idle values until playback started.
  Both reader orders worked during digital silence. All 20 active
  register snapshots matched the cache. Four quiet simultaneous stereo
  starts passed with at most 2.3° end-to-end phase shift. Both codecs
  stayed attached across 12 controller restarts, leaving recovery
  from an actual disconnect unverified.
  In a [SoundWire reconnect simulation](build-validation.md#soundwire-presence-after-interrupt-clear)
  the original driver selected the wrong codec when a returning device
  took its peer's old number. Rechecking presence alone increased the
  number of wrong selections. Review 62 withholds conflicting slots,
  which can leave audio unavailable. No such address swap has been
  observed on the tablet. The change remains outside the build.
  On [two prepare-only opens](build-validation.md#two-prepare-only-opens-on-image74)
  57 ms apart, Image74 ran the codec resume callbacks only once.
  In [stereo setup tests](build-validation.md#amplifier-checks-before-joining-a-playback-stream),
  review 63 blocked setup in 62 simulated fault cases and released the first port in
  all 29 partial starts. Two resets during the final identity read
  passed undetected. The check remains offline. On Image74 the
  [prepared playback ports](build-validation.md#playback-slots-at-prepared-on-image74)
  had distinct left and right DAC offsets in both banks. Only the
  active bank had enabled channels. An [offline prepare check](build-validation.md#soundwire-cleanup-after-a-rejected-prepare)
  rejected 128 simulated read faults. In a separate close test the
  driver reported success after a simulated port disable failed,
  leaving SoundWire's stream state enabled. Physical amplifier
  behavior in that case is unknown.
  On [START1221](build-validation.md#speaker-ports-after-stop-and-hardware-release)
  both amplifiers reported idle after Stop with the channels still
  assigned. Hardware release cleared all 16 peripheral channel masks.
  [Reviews 64 and 65](build-validation.md#speaker-retries-after-soundwire-errors)
  blocked retries after seven simulated teardown failures and 192
  simulated read faults. Neither ran on the tablet. A stale zero
  can pass and a transient error can disable further speaker starts.
  A [passive readback on RELEASE1221](build-validation.md#speaker-port-checks-inside-hardware-release)
  found all 16 masks clear inside the release callback five times,
  including once through PipeWire. Reading both devices took
  9.26–9.32 ms per release. Physical shutdown remains unverified.
  In a [paired driver replay](build-validation.md#speaker-and-sensor-retries-on-one-bus)
  the sensor driver allowed speaker retries after a sensor failed to
  close. Review 66 blocked those retries. [Reviews 67–68](build-validation.md#rejected-speaker-starts-and-pause-retries)
  preserved pause counts and blocked 84 simulated reactivations before
  unmute. Two separate ALSA frontends sharing a running backend can
  skip this check in simulation. [Two ordinary PipeWire players](build-validation.md#two-players-on-the-installed-image74-route)
  shared a single MultiMedia2 playback PCM on Image74. The installed
  profile disables MultiMedia1 for the speakers. Reviews 66–68 have
  not run on the tablet.
  The [capture driver proposal](build-validation.md#dual-feedback-pcm-constraints)
  preserved both rates in simulation. [Reply validation](build-validation.md#packed-feedback-reply-validation)
  rejected stale and crossed replies in host tests. The [SoundWire
  capture experiment](build-validation.md#pz13-supply-capture-transport)
  matched all 20 requested Windows register values offline. The
  [TX2 proposal](build-validation.md#pz13-tx2-capture-link) compiled
  with both amplifier inputs and preserved the existing audio routes
  in offline topology tests. The [shutdown proposal](build-validation.md#pz13-supply-capture-shutdown)
  cleared both banks after 432 simulated single failures. An uncertain
  bank switch can block playback until controller reinitialization.
  The [graph command test](research.md#confirming-both-ends-of-the-feedback-graph)
  caught missing replies at open and close. The [VM kernel](build-validation.md#cps56-virtual-boots)
  linked and booted four times with simulated checks in userspace.
  On [CPSD1221](build-validation.md#cpsd1221-startup-diagnostics) both
  supply and die codes matched the expected amplifier in 265 of 270
  timed comparisons during digital silence. Swapping sides gave zero
  joint matches. [Repeated sensor values](research.md#reading-the-two-supply-channels)
  were common. Two [earlier captures](build-validation.md#cps1221-on-the-tablet)
  stopped early. All 28 starts on the diagnostic follow-up completed.
  During [silent PipeWire playback](build-validation.md#speaker-supply-readings-during-pipewire-playback)
  sensor data continued for about five seconds after player exit
  until the hardware stream closed.
  The cause of the earlier stops, absolute accuracy and sensor freshness
  remain open. Changing the separate
  CPS2 12 W field had no effect in that mode. These values do not
  establish a safe speaker rating. The [Windows boost
  configuration](research.md#windows-speaker-gain-and-boost-requests)
  selects a different current-limit field from Linux on the successful
  setup path. Both clear the override bit. The [board record](research.md#which-supply-profile-fits-the-pz13)
  sets the supply selector ceiling to 3 and nominal load to 8 Ω.
  Both Linux amplifiers reported 3 before and during digital silence.
  Windows can also select 3 after a failed read. The resulting gain
  and current remain unmeasured. The [stereo factory model](research.md#checking-the-factory-gain-model-against-linux)
  predicted Linux voltage feedback within 0.14 dB across 12 quiet
  tone comparisons in the proposed order. At that level the [DSP replay](build-validation.md#quiet-and-full-scale-supply-comparison)
  gave identical output with and without supply limiting. The ratio
  cannot establish terminal voltage or justify a higher gain. Without excursion records
  from startup, a 500 Hz test gave
  7.38 dB more output than with updates. The limiter still operated
  with both input pairs zeroed when records continued to arrive.
  [Emulating the shared-memory reader](research.md#feedback-delivery-inside-the-dsp)
  reproduced the same difference with disconnected playback despite
  working raw feedback. At the quiet test level all four tones gave
  identical samples with and without the link.
  In a [second replay](research.md#pilot-on-the-other-speaker), the
  DSP generated peaks of 327–328 counts on the channel fed zeros
  during a 96-count pulse on the other input. The earlier input
  limit and quiet-side test apply only to the bypass path.
  [Factory playback of speech and music](research.md#recognizing-program-audio-behind-the-pilot)
  defeated a constant pilot model. A waveform comparison identified
  1,258 of 1,312 single-input substitutions on eligible windows
  in emulation. Most windows at the quiet test level lacked enough
  signal for this check.
  [Silent startup](research.md#does-waiting-in-silence-establish-thermal-protection)
  gave no evidence of load temperature.
  In a [memory-only replay](research.md#measuring-speaker-output-without-a-hardware-route),
  one excursion record during the first millisecond of silence
  brought the later 500 Hz output within 0.21 dB of continuous
  feedback. Attenuation alone cannot verify a working link.
  A [muted simulation](research.md#checking-both-feedback-paths-with-zero-playback)
  varied the modeled resistance on each side. The playback reports
  distinguished all eight controls from 128 simulated routing and
  delivery faults. Linux [located the DSP command endpoint](research.md#finding-the-audio-dsp-diagnostic-endpoint)
  on two diagnostic boots. A [firmware replay](build-validation.md#diagnostic-channel-startup)
  waited for a separate data service before returning to the event loop.
  With data advertised first, Linux [received the predicted capability
  offer](build-validation.md#live-audio-dsp-capability-offer) on virx1220.
  Linux sent no reply and requested no logs.
  [Buffered reports](build-validation.md#speaker-diagnostic-feature-and-id-replies)
  required a source ID in emulation when ID negotiation was enabled.
  [Log selection readback](build-validation.md#reading-back-the-diagnostic-log-selection)
  could miss changes to a second table. In [offline tests](build-validation.md#how-the-audio-process-refreshes-the-speaker-log-selection)
  the audio process could also retain its old speaker log setting
  after a refresh returned success. A reversible live test remains open.
  [Module peak queries](build-validation.md#checking-the-speaker-paths-with-module-queries)
  detected 72 simulated routing and delivery faults without changing
  shared DSP logging. They also passed with 19 of every 20 updates
  missing. A [processed audio comparison](build-validation.md#checking-estimate-delivery-through-processed-audio)
  distinguished all 88 sustained dropout cases in emulation but
  missed an 80 ms thermal interruption. Neither check proves
  continuous feedback.
  [Restarting module reports](build-validation.md#speaker-report-timing-after-an-interruption)
  paired different measurement windows under one packet number
  in 16 simulations. The receiver now rejects this on arrival.
  The [factory reporting settings](research.md#which-log-carries-the-speaker-reports)
  produced one set of reports every 100 ms in emulation. The
  [routing check passed with 19 of 20 updates missing](research.md#can-the-speaker-reports-hide-skipped-updates).
  A separate offline check localized intermittent delivery on
  synthetic inputs. [Millisecond playback reports](research.md#looking-for-repeated-updates-in-playback-reports)
  exposed all 512 repeated estimates in a muted simulation with
  varying sensor inputs. Periodic inputs can also match. Live
  delivery and shutdown under load remain unverified.
  In [single-speaker simulations](research.md#per-speaker-calibration-and-temperature-errors)
  a 100 °C input reduced both outputs by 12 dB with matching saved
  calibration. The backup settings estimated 75–79 °C and gave no
  additional reduction. [Windows pairs temperatures and resistances by
  position](research.md#how-windows-pairs-resistance-and-temperature).
  The physical order of the saved calibration remains provisional.
  The [combined driver test](research.md#matching-the-speaker-board-to-the-feedback-monitor)
  preserved left and right in 234 synthetic temperature messages.
  The private monitor accepted the PZ13 stream layout and rejected
  16 altered layouts in a VM. Live DSP mapping remains untested.
  The [private calibration reader](research.md#calibration-event-order-on-the-two-speakers)
  rejected 36 conflicting or malformed event sequences in host tests
  and accepted all 12 controls. It has not run on the tablet.
  A [per-speaker pilot check](research.md#checking-each-resistance-against-the-pilot)
  blocked all 140 altered results in replay. A current measurement
  biased by 5% from startup still fooled both calculations.
  The [normal playback prototype](research.md#feedback-during-normal-playback-on-graph-105)
  now requires a feedback reader and requested Stop in 31 simulated
  input and transport failures at each playback width. Its 20 ms
  reads and physical shutdown remain untested on this graph.
  [Waiting for the playback trigger](research.md#waiting-for-the-first-speaker-write)
  avoided 336 premature timeouts in 560 simulated starts. The
  test supplied the clock reference. No live source is connected.
  The [playback frontend](research.md#matching-replies-on-the-playback-frontend)
  now rejects a stale Stop reply in host tests. Losing both the
  Start and cleanup Stop replies left the simulated DSP active
  while Linux blocked reopening.
  The [fixed buffer replay](research.md#verifying-the-fixed-playback-buffer)
  rejected stale mapping replies and used the verified playback buffer.
  Simulated removal after a failed Unmap retained the cleared buffer.
  Safe reclamation and hardware shutdown remain unverified.
  The [speaker format check](research.md#confirming-the-speaker-format)
  rejected stale replies on both command routes in simulation.
  The combined driver objects compiled. DSP behavior remains untested
  with this revision.
  [PipeWire's ALSA sink](research.md#preparing-stereo-playback-in-pipewire)
  queued 960 frames at both stereo widths in a VM after a fix for
  repeated Prepare calls. The installed four-slot profile remains
  unchanged.
  [Closing the supervised PCM on idle](research.md#reopening-the-speaker-after-an-idle-interval)
  let two consecutive players start in the VM. The modeled feedback
  wait added about 720 ms per open. [One continuous stream](research.md#short-gaps-between-speaker-sounds)
  paid that cost once across two clips. Delaying close after client
  exit let cancelled samples through in two of three VM trials.
  [Reporting whole completed
  periods](research.md#counting-completed-speaker-frames) fixed a
  false underrun after a delayed start in the VM. A true underrun
  still required closing the player. Pausing PipeWire mid-clip
  disturbed the filtered peak in two of four trials.
  [Slow feedback](research.md#slow-drift-in-speaker-feedback) could
  fall 499 ms behind in 500 blocks without tripping the earlier
  check. The revised reader detected this in simulation. Its clock
  tolerance remains unverified on the tablet.
  The [startup replay](research.md#when-can-the-first-speaker-buffer-leave-alsa)
  accepted a full ALSA ring and withheld audio until 36 quiet blocks
  passed, adding 720 ms at the requested cadence. In the
  [threaded replay](research.md#releasing-queued-speaker-audio-from-feedback)
  Stop prevented additional submissions once it acquired the stream
  lock. An in-flight send could finish. A [separate silence buffer
  test](research.md#keeping-the-first-audio-samples-through-speaker-startup)
  preserved the first application samples in replay. Simulated cold
  starts took 722–767 ms. A [queue limit](research.md#limiting-queued-audio-during-feedback-loss)
  reduced new submissions after feedback loss from up to 200 ms to
  40 ms at simulated playback rates. Late feedback could cause gaps.
  [Checking feedback before each write](research.md#resuming-speaker-writes-after-a-gap)
  held all 252 overdue refills in replay. A persistent backlog
  triggered a simulated stop. When [both paths stalled](research.md#when-playback-and-feedback-stall-at-different-times),
  scheduling the earliest active deadline removed up to 40 ms of
  extra wait in simulation. Physical cutoff remains unmeasured.
  [Waiting for feedback after the final silence acknowledgment](research.md#waiting-for-feedback-after-the-last-silence-acknowledgment)
  caught 912 simulated faults before the first write. The additional
  wait took 0–20 ms in replay. The [quiet history check](research.md#recognizing-quiet-samples-after-music-starts)
  caught 2,400 copies of earlier quiet readings after playback began.
  Copies between live inputs still passed, and periodic synthetic
  noise produced false stops in the existing repeat detector.
  [Marking the feedback buffer](research.md#incomplete-writes-to-the-feedback-buffer)
  caught all 10,240 simulated missing samples. A missing byte could
  still pass. Startup and physical stop timing remain unverified on
  this graph.
  [Swapping only the resistance references](research.md#does-registration-order-change-the-calibration)
  made a modeled 100 °C left speaker read 78.3 °C with no additional
  limiting. The codec's temperature order cannot identify those references.
  The private [board adapter](research.md#matching-the-two-amplifier-temperature-readings)
  pairs temperatures by SoundWire identity. It compiled with the feedback
  driver and rejected simulated channel swaps and resets during sampling.
  [Restore tests](research.md#restoring-the-amplifier-after-a-temperature-read)
  found that repeated lost writes and false zero replies can still
  conceal an active bypass. Automatic calibration remains disabled.
  A [temperature query after a failed stop](build-validation.md#temperature-queries-after-a-failed-stop)
  changed controls while the simulated PA was still enabled. Review
  patch 48 rejects visible activity and incomplete samples. Stale
  replies can still defeat it. The patch is outside the kernel series.
  The [initial temperature conversion](research.md#preserving-the-initial-temperature-in-the-dsp-message)
  now retains 1/64 °C units through the simulated DSP message.
  No tablet run or change to the public kernel.
  A [second frequency](research.md#can-the-feedback-establish-coil-temperature)
  exposed a frozen pilot in simulation but missed shared current
  errors. The physical limits still need independent measurements.
  A [raw pilot check](build-validation.md#stopping-on-a-hot-simulated-pilot)
  stopped all 32 nominal hot loads in a driver replay. A 3% current
  overread hid all 32. The check had no usable reading in 828 of
  2,304 simulated speech and music windows.
  The [factory current trim](research.md#what-the-amplifier-trim-can-establish)
  matches the Linux request but supplies no independent scale.
  In a [codec replay](build-validation.md#amplifier-setup-and-mute-errors)
  Linux reported ready after failed setup writes. A private candidate
  surfaced all 660 injected errors across setup, power-up and mute
  transitions. Silent write loss could still leave an amplifier on.
  [Paired checks](build-validation.md#stereo-trigger-rollback-and-readback)
  rolled back all 160 simulated start faults and cleared both
  amplifiers in 160 one-time stop faults. Persistent write loss
  could still leave one side active, and stale status could hide
  it. No amplifier settings or public kernel changes from these tests.
  In the [PZ13 sleep replay](build-validation.md#pz13-speaker-suspend-dispatch)
  the pinned machine driver did not request a mute through the PCM
  or card suspend callbacks. A private change reached both amplifiers
  through the running playback stream. [Cancelling sleep](build-validation.md#cancelling-sleep-after-a-speaker-mute-failure)
  restored access to the simulated card only with explicit recovery.
  A persistent write failure could still leave an amplifier enabled.
  Physical cutoff during sleep with playback open remains unverified.
  In a [two-graph replay](build-validation.md#stopping-both-playback-graphs),
  stopping the playback stream left the output graph running.
  Even two DSP acknowledgments could coincide with a failed
  amplifier mute. A [second digital mute](build-validation.md#speaker-digital-mute-on-the-qualcomm-macro)
  held through simulated route and mixer changes when the macro
  accepted the writes. In a [clock loss replay](build-validation.md#speaker-mute-across-clock-loss),
  a fault during suspend left the mute unset after resume. The
  SoundWire driver also attempted register writes after clock
  failure. Review patch 43 stops those accesses in the simulation.
  It is outside the build. A [private resume change](build-validation.md#restoring-the-digital-mute-on-resume)
  restored the mute in simulation when writes succeeded. With
  retained registers, simultaneous losses of amplifier and digital
  mute writes could leave both paths enabled on one side even after
  both DSP stop replies. Electrical cutoff remains unverified.
  The [HiFi profile replay](build-validation.md#speaker-input-selectors-after-a-mute-fault)
  also showed that enabling Speaker repeats both input selections.
  After a simulated override to ZERO, these writes could reconnect
  the inputs without ALSA reporting a control change. A one-time
  selector write cannot serve as a persistent mute.
  A separate [playback watchdog](research.md#playback-watchdog-with-simulated-feedback-loss)
  stopped ALSA playback and requested a DSP stop on simulated feedback
  loss in an ARM64 VM. On [viwatch1219](research.md#silent-playback-watchdog-on-viwatch1219)
  the tablet stopped silent playback when feedback closed and after
  2.003 seconds when feedback never opened. Both DSP stop requests
  returned success. With [both streams open](research.md#silent-tests-with-both-streams-open),
  the tablet tripped the watchdog 363 ms after the last allowed update
  and 0.584 ms after a simulated repeat of one current reading.
  The DSP acknowledged both stops. A subsequent [VM-only check](research.md#when-a-single-feedback-input-falls-to-noise)
  detected one input dropping to noise while its partner stayed active.
  A [second simulation](research.md#checking-for-loss-of-both-readings-on-a-driven-speaker)
  caught both readings dropping to noise during sustained test tones.
  Delayed healthy feedback also triggered false stops in the model.
  The [tablet's silent PCM check](research.md#silent-pcm-timing-on-viwatch1219-stall)
  measured roughly 20 ms between playback advances and 120 ms between
  feedback reads. [Eight isolated pulses](research.md#matching-quiet-pulses-to-feedback-on-viwatch1219-stall)
  matched the expected sides. Median relative signal delay was 6.5 ms.
  Full-block reads lagged their capture pointers by another 120 ms.
  A Mac microphone detected no queued tone after [two ordinary
  playback stops](research.md#queued-audio-after-an-ordinary-playback-stop).
  Feedback capture failed after both stops. In [four silent checks](research.md#amplifier-status-during-silent-watchdog-stops)
  both amplifiers' live status matched ordinary Stop when feedback
  never started, watchdog updates stopped or one reading repeated.
  In a [host replay](research.md#matching-the-dsp-reply-to-the-current-stop),
  a late stop reply from another graph allowed playback to reopen.
  Matching each supervised stop to its own reply fixed the simulation.
  A [missing start reply](research.md#losing-the-playback-start-reply)
  also let playback reopen without an explicit stop. The revised
  simulation blocks retries but cannot stop a DSP that ignores commands.
  The [possible shared speaker shutdown line](research.md#can-linux-shut-down-both-speakers-without-the-audio-dsp)
  uses clocks that can require DSP requests. In a host replay,
  reattaching a codec could restore its cached amplifier enable
  before enabling the PDM watchdog. A [lost mute](research.md#amplifier-enable-and-watchdog-order)
  also let Linux disable that watchdog with the amplifier still enabled
  in simulation. Stale readback defeated the experimental checks.
  Physical shutdown through this line remains unverified.
  [Review 70](build-validation.md#shared-speaker-reset-and-the-gpio-proxy)
  reproduced deferred probe with two reset consumers and the GPIO
  sharing module absent. Loading the module let both simulated codecs
  bind automatically. With both holding the line, either could release
  it without resetting the other. A lost final write could still leave
  the line high. Image74 retains the original single owner.
  [Review 71](build-validation.md#checking-the-shared-speaker-reset)
  corrected the failed first start in a VM and blocked new starts
  after detectable shutdown errors. Stale input still hid a missed
  shutdown until a fresh read at the next probe.
  [Review 69](build-validation.md#stale-amplifier-replies-before-and-after-mute)
  kept amplifier starts out of cache replay in an ARM64 VM. It blocked
  restart when an amplifier unexpectedly reported off before mute.
  Stale replies starting after the write still hid a lost mute on
  each side. The revision kept the watchdog enabled and prevented
  temperature queries from changing protection controls in both cases.
  [Checking the gain-enable transition](build-validation.md#checking-the-gain-transition-during-mute)
  reduced false mute successes from 16 to six in 256 simulated
  combinations per boot. Selectively stale PA replies still hid an
  active amplifier. Idle watchdog behavior and electrical cutoff are
  unverified. The running tablet and the public series are unchanged.
  In a [reconnect replay](build-validation.md#soundwire-address-reuse-on-reconnect),
  temporary reuse of a detached speaker's address sent eight cached
  enable requests to the wrong side in 96 sequences. In a separate
  simulation, checking both codecs before unmute blocked 48 starts
  after missed resets. Stale replies defeated the check. No address
  change was observed on the current diagnostic boot.
  The codec driver ignores mute write errors. [Review patch 44](build-validation.md#reported-wsa884x-mute-errors)
  recovered from one-time reported errors in the stereo replay.
  Persistent errors and silent losses could still leave a PA enabled.
  The patch is outside the build. A [simulated retry](research.md#amplifier-events-and-unconfirmed-stops)
  recovered transient write loss but could miss a stuck amplifier
  when the bus returned stale status. Both amps had clear event and
  error bytes in [one silent stereo run](research.md#amplifier-status-around-a-normal-stereo-stop).
  Prepared and stopped readings were identical. A [SoundWire retry
  simulation](research.md#soundwire-retries-and-false-zero-readings) also
  reproduced a false clear when an empty queue returned zero. The
  controller's actual empty read behavior remains unknown.
  On [vird1220](build-validation.md#vird1220-silent-timing-repeat)
  both amplifiers returned the expected active settings and reported
  stopped status within 18.3 ms of Drop during a silent repeat.
  The [original reconnect](build-validation.md#vird1220-first-hardware-readback)
  did not recur. The feedback stream stayed closed. In a
  [host simulation](build-validation.md#wsa884x-initialization-after-cache-restore),
  the expected gain and enable bytes could survive a failed gain
  update, so those readings alone cannot certify initialization.
  In the [ARM64 restart tests](build-validation.md#retained-speaker-enable-during-restart),
  excluding PA enable from the cache prevented automatic re-enabling.
  An unreadable PA register then prevented a masked shutdown write.
  Both tested policies accepted stale replies while the simulated
  amplifier remained on. The [board sensor inventory](research.md#independent-speaker-power-measurements)
  found no independent per-speaker voltage or current measurement.
  Neither policy is ready for deployment. The [lab brief](speaker-validation.md)
  lists two replacement speaker sets for one HT5306QA model. The
  installed assembly and whether both share one specification remain
  unconfirmed.
  [All nine virx1220 feedback sessions](research.md#soundwire-register-dumps-and-underflows)
  logged FIFO underflows. The diagnostic register dump itself reads
  the reply FIFO. The revised observer avoids that dump and still
  needs a live check. Review patches 45 and 46 are outside the build.
  An [offline response
  check](research.md#checking-both-speaker-responses-before-playback)
  caught swapped speakers and a reversed current signal. Reversing
  voltage and current together remained undetected.
  On [viwatch1219-cut](research.md#watchdog-stop-during-quiet-playback)
  the watchdog stopped quiet playback twice per side on a simulated
  loss signal. Both amplifiers reached their stopped state. A separate
  microphone did not detect the queued tone in either repeat. The
  [native stereo tests on virx1220](research.md#stereo-watchdog-stops-on-virx1220)
  also stopped both amplifiers when either side was tested.
  The DSP replied in 3.09–3.24 ms. No acoustic check on this boot.
  The watchdog is off. Loss detection under load, terminal power, thermal
  protection and excursion protection remain unverified.
  Keep both PA settings at −6 dB pending feedback and calibration tests.
  The listener preferred the [fixed 22-filter speaker
  EQ](research.md#factory-speaker-curve-and-kick-timing) without compression
  or profile switching. The [WirePlumber rule](../userspace/README.md#built-in-speaker-eq)
  loaded on the tablet's built-in output at 48 kHz. [Single tones
  on merge1219](research.md#speaker-channel-identities) matched the
  installed stereo map in all three trials. A separate
  [downmix hook](../userspace/README.md#multichannel-playback) prevented
  digital clipping in a [5.1 stress test](build-validation.md#speaker-downmix-and-digital-headroom)
  on virtual outputs, including [changes between stereo, 5.1 and 7.1](build-validation.md#live-format-changes-on-virtual-outputs)
  and [players that also offer stereo](build-validation.md#surround-with-a-stereo-fallback).
  A [restart check](build-validation.md#moving-a-running-player-after-a-policy-restart)
  caught normalization persisting on USB. The revised hook restored
  the original setting on virtual outputs with the player still open.
  The [installed policy](build-validation.md#installed-pz13-downmix-policy)
  passed virtual playback on the PZ13. In a 5.1 summation test the
  number of samples at an integer limit fell from 7,500 of 12,000
  to zero per side. The [channel range and list update](build-validation.md#players-with-a-choice-of-channel-counts)
  and [mixed PCM and AC-3 offer fix](build-validation.md#pcm-playback-with-an-encoded-alternative)
  are installed. A silent player switched layouts across virtual
  speaker and USB outputs on the tablet. With the installed rules,
  [both EQ gains](build-validation.md#speaker-eq-after-reopening-the-output)
  held across a virtual sink reopen and a private WirePlumber restart.
  [ALSA and SDL3](build-validation.md#game-and-alsa-channel-order)
  routed both 5.1 orders correctly. The [installed file-output test](build-validation.md#speaker-balance-and-mono-playback)
  also passed mono balance, 44.1 and 96 kHz stereo and both labeled
  7.1 layouts. [Unlabeled WAV files](build-validation.md#wav-playback-with-and-without-a-channel-map)
  lost dialogue in one player. Supplying the known channel map restored
  it in a virtual output. [Two simultaneous loud streams](build-validation.md#simultaneous-stereo-playback)
  clipped with the EQ alone. The [installed limiter](build-validation.md#limiting-the-mix-on-the-pz13)
  removed all 5,250 clipped samples per side in the same full-volume
  file test. It can also reduce loud mixes at low slider settings.
  An [opt-in PipeWire patch](build-validation.md#speaker-volume-between-eq-and-limiting)
  moved the mixer before the limiter in an ARM64 file test. This
  reduced unnecessary attenuation at partial volume. At full volume
  the experimental low ceiling still produced a pronounced dip after
  music. The patch and lower threshold remain offline.
  A [speaker-only volume cap](build-validation.md#speaker-volume-after-the-limiter)
  prevented clipping after the limiter at 105–150% in a virtual
  test. Both desktop sessions on Image74 now cap the applied sink
  gain at unity.
  Physical surround playback remains untested.
  Ordinary stereo keeps the existing EQ. Earlier listening tests
  gave conflicting results. External output
  bypass was tested with simulated nodes. During a [watched AO wake](research.md#full-ubuntu-test-with-queued-usb-retry)
  both tones returned without service restarts. The first post-wake capture
  reached full scale, then a quiet retry had no clipping.
- **Cameras.** Both color cameras streamed through PipeWire at 1280×720
  after a [user-session fix](../userspace/README.md#pz13-cameras-at-graphical-login)
  on private kernel AO. See the [desktop tests](research.md#desktop-camera-discovery).
  An isolated [libcamera candidate](../userspace/README.md#camera-tuning)
  tested low-light rendering on both cameras, front color smoothing and
  one rear focus scan per stream. The front has fixed focus. Continuous rear
  autofocus and daylight tuning remain unvalidated. The next
  [camera quality checks](research.md#camera-quality-follow-up) start with
  saved photos and preview differences. The IR sensor is unsupported.
- **Hibernation and long-term battery behavior:** not validated by this release.

The November 13 read-only check found the development tablet running Image74;
Image85/p11 remained in a separate boot entry. Installed boot-slot selection
must not be confused with the test results above. This repository never selects
or overwrites a boot entry automatically.

## November 14 public-source boot check

A native ARM64 GCC 15 build of the public sources booted through a separate
GRUB entry with a generated initramfs and the p11 DTB. The local configuration
used a unique release name and bootloader-supplied arguments. This confirms
boot on the development tablet, not full device or suspend reliability.

The unattended session ended at a suspend attempt after about 15 minutes at the
login screen. Its last journal messages confirm that the sensor service was
stopped and WoWLAN was disabled. A subsequent boot returned to Image74 through
the preserved fallback entry; the user reported no manual restart. No pstore
record survived, so the exact failing suspend phase and reset mechanism remain
unknown. Disabling WoWLAN alone did not prevent this incident.

The boot also exposed missing SquashFS extended-attribute support: Snap's
launcher could not obtain its required file capabilities. The public
configuration now enables `CONFIG_SQUASHFS_XATTR`. Revision 2 boot verification
confirmed that Snap file capabilities are readable and the earlier launcher
capability error is gone. On revision 3, `snap run thunderbird --version` also
completed successfully. This verifies a basic application launch, not full
confinement or GUI operation. The prompting client reaches a separate unsupported
AppArmor notification-interface error; the pinned upstream kernel lacks that
interface despite AppArmor being enabled and loading profiles. Snap reports
partial confinement support, so full Ubuntu Snap integration remains open.
The installed Snap 2.77.1 feature detector expects a `network` feature directory;
this kernel advertises `network_v8` and `network_v9` instead. This explains its
partial-support classification, but does not validate confinement behavior.
The absent `.notify` interface is a separate missing implementation, not a
disabled configuration option; see the [userspace requirements](firmware.md).
Bluetooth's initial firmware lookup failed before the root
filesystem was available, then succeeded later in boot. An installation's
initramfs should include the board's Bluetooth firmware as well as its DSP,
GPU, Wi-Fi and audio firmware.

Revision 2's initramfs includes the Bluetooth patch and board-specific NVM;
both early firmware loads now succeed. A two-second silent PipeWire playback
completed with successful speaker-codec runtime resume and no new playback
errors. This does not verify audible output. The test boot's sleep mask blocked
another 15-minute idle suspend request; suspend itself remains unvalidated.
The mask alone still allowed logind's preparation notification to briefly
disconnect NetworkManager before sleep failed. A transient sleep inhibitor was
added for this test boot to prevent those idle requests before preparation.

Revision 3 exposed a separate audio-startup problem: the login screen had only
a dummy output, while the background user session had the expected HiFi speaker
and microphone profiles. Restarting only the login screen's WirePlumber restored
its HiFi profile. Two-second silent playback through the real speaker sink then
completed successfully in each session, without new DSP errors. No microphone
capture or audible-output check was performed. The startup log includes graph
open status 24, defined as a duplicate subgraph or connection in
[AudioReach's error definitions](https://github.com/AudioReach/audioreach-engine/blob/5562c141d04d0e2c7dffe0432daff4c9bfb52445/ar_osal/api/ar_osal_error.h).
The failing startup sequence remains unexplained; this runtime recovery does
not establish a lasting fix or justify attributing it to concurrent sessions.
A subsequent overlapping restart of both idle WirePlumber instances, with
temporary debug logging, loaded both HiFi profiles without DSP errors. One
instance waited for a busy ALSA device and recovered. Normal logging was
restored; the boot-time failure was not reproduced by this test.

A subsequent authorized revision 3 reboot captured the profile failure with
targeted userspace startup logging. This time the background user session had
only a dummy output while the greeter had HiFi. Both WirePlumber instances
probed the speaker PCM concurrently: the greeter opened it, the other received
`Device or resource busy`, and PipeWire marked that session's HiFi profile
unsupported. This identifies the immediate cause of the lost profile; it does
not explain the separate DSP duplicate-graph errors. Restarting the affected
user's WirePlumber restored its speaker profile. The diagnostic removed its
logging fragment, restored normal logging and disabled its timer successfully.
PipeWire 1.6.2's ALSA enumeration checks whether PCMs are busy before exposing
the card, but another process can open a PCM between that check and UCM probing.
After a card has been exposed, its device-close notifications do not recreate
the profile set. Thus the existing busy-device wait does not cover this race.
Both sessions can access the hardware because the background user belongs to
the `audio` group. Logged-out audio is required on the test device, so that
access policy is retained.

An earlier [PipeWire retry candidate](../userspace/README.md#pipewire-startup-audio-candidate)
recovered the profile after a transient busy error without changing access
permissions. Controlled failure tests and synchronized real probes distinguish
the original failure from recovery with the candidate. It also passed a
temporary test in both actual WirePlumber sessions, including silent playback,
without new kernel warnings. On a later private AO session the persistent
override loaded the retry plugin after a service restart. Both WirePlumber
processes loaded it at boot on mic1219. Desktop audio worked despite an
early MultiMedia1 playback routing warning. Recovery under actual boot-time
contention and general DSP concurrency remain unverified.
On December 22, a [WirePlumber discovery rule](../userspace/README.md#recovering-a-missing-hifi-profile)
replaced that override on Image74. Both sessions now run Ubuntu's
WirePlumber, PipeWire and ALSA SPA libraries. [Three synchronized
collisions](build-validation.md#recovering-hifi-with-stock-wireplumber)
on a simulated card recovered both profiles. A [normal
restart](build-validation.md#missing-adapters-after-hifi-recovery)
then exposed a second race. Both sessions had HiFi, but each lacked
one audio node. The revised rule checks both nodes and restored the
missing adapters in paired simulations. On the next physical boot
the greeter retried HiFi once and both sessions passed stereo and 5.1
digital silence without manual recovery. No adapter retry was needed
on that boot. A [follow-up trace](build-validation.md#multimedia1-during-profile-discovery)
reproduced the MultiMedia1 warning during WirePlumber's raw device
probe. The HiFi speaker uses MultiMedia2. Both sessions retained
their speaker and microphone, and Pro Audio remains available.

The power-profile daemon's initial D-Bus timeout was a startup-ordering delay:
its unit waits for `multi-user.target`, which waited about 30 seconds for
NetworkManager. It subsequently started and answered requests. Its only platform
backend is `placeholder`, with balanced and power-saver profiles and no
performance profile. CPU scaling operates independently through SCMI and
`schedutil`: a two-second CPU load in each cluster reached 3.2448 GHz without new
kernel errors. This does not validate the desktop profiles' battery savings or
long-term thermal behavior; a hardware power-profile backend remains absent.

Wi-Fi logs show unsuccessful roaming from a working 5 GHz WPA2 connection to a
6 GHz WPA3 access point, followed by reconnection to 5 GHz. A temporary,
runtime-only 5 GHz candidate filter saw no disconnects in the first four
minutes, but a blocked idle-sleep request then disconnected NetworkManager and
cleared the filter. Reconnection again failed on 6 GHz before succeeding on
5 GHz. This interrupted observation does not establish a roaming fix; the
saved network profile remains unchanged.
The client advertises SAE support, its configured authentication list includes
SAE, and the 6 GHz access point advertises SAE with hash-to-element support.
The client's `sae_pwe=2` permits that method. A WPA2-only profile is therefore
not an adequate explanation for these failures. No driver firmware crash was
recorded during the observed reconnect.

A subsequent five-minute diagnostic trace caught a voluntary roam to 6 GHz
because the supplicant estimated higher throughput there. It selected SAE,
hash-to-element and required management-frame protection, but authentication
timed out before a response reached userspace. The working 5 GHz connection
returned about 20 seconds later. This narrows the failure to authentication;
it does not distinguish an AP, radio/firmware, or receive-path fault.

With the sleep inhibitor active, the runtime 5 GHz filter was reinstated. A
scan found the same 6 GHz candidate, explicitly excluded its frequency, and
kept the existing connection: no authentication attempt or deauthentication
was recorded during that 90-second check. This is a temporary workaround;
restarting or reconfiguring the supplicant clears it. It does not restore
6 GHz support or prove long-term Wi-Fi stability.

A later scan with driver management-frame logging enabled triggered firmware
recovery, a workqueue dependency warning, and WMI command timeouts. This was
a different diagnostic condition from the earlier uninstrumented roaming
failures. The boot entry forced debug messages onto the console, and log
timestamps show substantial printing delays; the role of instrumentation in
the recovery trigger is not established. The control socket also timed out,
so the diagnostic's automatic restoration failed. Normal logging and the
5 GHz filter were subsequently restored and verified manually.

The warning identifies a concrete flaw in the recovery-workqueue flags:
`ath12k_core_reset` ran on a `WQ_MEM_RECLAIM` queue while flushing MHI's
non-reclaim queue. The only producer is the MHI crash callback; this is not
a memory-reclaim work item. The public patch now retains `WQ_FREEZABLE` and
ordering without `WQ_MEM_RECLAIM`. Revision 3 booted successfully with this
correction, working early Bluetooth firmware loads, and its sleep inhibitor
active from startup. The recovery path has not yet been exercised on that
revision, so boot alone does not validate recovery. Normal Wi-Fi selection
still timed out on 6 GHz before connecting on 5 GHz. This change is not a fix
for the firmware recovery trigger, 6 GHz authentication, or suspend reset.
At the subsequent 15-minute login-screen idle timeout, logind rejected the
suspend request with `BlockedByInhibitorLock`. No sleep-preparation network
disconnect or restart accompanied that request. This validates the test boot's
idle-sleep guard, not suspend/resume.

A short revision 3 scan trace with console debug printing disabled reproduced
the 6 GHz timeout without firmware recovery or a kernel warning. Firmware
reported successful completion of all three authentication transmissions, but
no received authentication frame appeared in the management-frame trace;
the following 5 GHz attempt received a response and connected. This does not
distinguish AP behavior from a firmware receive-path fault. The retained
Image74 fallback journal also contains failed authentication attempts to the
same 6 GHz candidate, so these logs do not establish a new-build regression.
Normal automatic band selection remains enabled on revision 3.
An uninstrumented recurrence later in the same boot failed authentication on
6 GHz and restored the 5 GHz connection about 19 seconds after the attempt
began, without a recorded kernel warning or firmware crash. The user describes
intermittent failure and recovery rather than a consistently working baseline.
These captures have not demonstrated a successful 6 GHz connection; recovery
on 5 GHz must not be mistaken for successful 6 GHz authentication.
During the five-second authentication wait, the driver received 16 beacons on
the 6 GHz channel, all with zero receive-error status. No other management
receive event was logged in that interval. This rules out total loss of beacon
reception during that capture, but does not establish where the authentication
response was lost or whether the AP sent one.
For unicast frames requiring acknowledgement, the pinned ath12k driver maps
the observed zero transmit-completion status to `IEEE80211_TX_STAT_ACK`.
This is firmware-reported link-layer acknowledgement, not a successful SAE
exchange or an independent over-the-air capture.
A subsequent four-hour log review recorded 35 authentication attempts to the
main 6 GHz candidate and 11 to another candidate previously observed on that
band, with no successful association to either. All 21 successful associations
were to the 5 GHz access point. NetworkManager completed initial startup after
about 72 seconds, exceeding its wait-online service's default 60-second limit.
The failed wait-online unit therefore reflects the delayed connection; hiding
that unit failure would not repair the wireless problem.

The reported access point is Google Nest Wifi Pro model G6ZUC, running
3.78.518349. On November 14, Google's
[firmware version table](https://support.google.com/googlehome/answer/13800967?hl=en)
still listed that version as current. Its
[October 29 release notes](https://support.google.com/googlehome/answer/15962877?hl=en)
mention client-steering and supplicant stability improvements without identifying
a firmware build or a matching 6 GHz authentication fix. These notes do not
establish that the router is outdated or explain the captured failure.

## Infrared-camera investigation

The board-source notes identify a Himax HM1092, but the pinned tree contains
neither its driver nor a sensor node. A proposed
[October 25 HM1092 v8 series](https://lists.openwall.net/linux-kernel/2026/10/25/619)
provides a Qualcomm/devicetree configuration tested by its authors on a
different ASUS model. In an isolated copy of this project's pinned source,
all three patches applied and the sensor and V4L2 CCI helper objects compiled
with `W=1`. This is source compatibility evidence, not PZ13 hardware support;
the candidate is not part of the public patch series or installed kernel.

The candidate selects `V4L2_CCI_I2C`, which the current configuration omits.
PZ13 integration still needs verified CSI routing and power sequencing. The
unused IR bus currently specifies 1 MHz; the
[HM1092 specifications](https://www.himax.com.tw/products/cmos-image-sensor/image-sensors/hm1092/)
limit its I²C interface to 400 kHz. The other board's device-tree example is
not a substitute for verifying this tablet's supplies, clock and endpoint.
