# Selected review patches

These are original, numbered review references from the investigation. They
retain their upstream source context and licensing. **They are not a complete
or independently ordered patch series.**

Use the aggregate [kernel series](../kernel/patches/series) against the pinned
base when preparing a checkout. Do not apply these again on top of it.

| Reference | Change |
| --- | --- |
| 34 | UCSI connector teardown and synchronous ath12k scan completion |
| 35 | Audio readiness after callback registration |
| 36 | Userspace-controlled CDSP startup order |
| 38 | USB re-probe when DP-only ownership becomes known late |
| 40 | GPU runtime resume before restarting the scheduler |
| 41, ath12k | Freezable firmware-recovery workqueue |
| 41, device tree | USB aggregate-NoC AXI clock dependencies |
| [42](42-soundwire-qcom-validate-read-retries.patch) | SoundWire read retries and zero replies. Review only, excluded from the aggregate pending hardware validation |
| [43](43-soundwire-qcom-check-interface-clock.patch) | Stop probe, interrupt handling and resume on interface clock failure. Review only, based on the aggregate and excluded from the build |
| [44](44-asoc-wsa884x-handle-mute-errors.patch) | WSA884x shutdown attempt after a reported mute or unmute error. [Simulation only](../docs/build-validation.md#reported-wsa884x-mute-errors), excluded from the build |
| [45](45-soundwire-qcom-skip-reply-fifos.patch) | Skip reply FIFOs in Qualcomm SoundWire debugfs dumps. [Host test](../docs/build-validation.md#soundwire-register-dumps-and-interrupts) only, excluded from the build |
| [46](46-soundwire-qcom-enable-command-ignored.patch) | Enable and dispatch ignored-command interrupts on SoundWire v2.0.0. Review only, excluded from the build |
| [47](47-asoc-wsa884x-active-readback.patch) | Read active amplifier configuration on demand. [Diagnostic host test](../docs/build-validation.md#active-speaker-readback) only, excluded from the build |
| [48](48-asoc-wsa884x-check-hwmon-sample.patch) | Reject empty or incomplete WSA884x temperature samples and check for a running amplifier before measurement. [Host tests](../docs/build-validation.md#temperature-queries-after-a-failed-stop) only, excluded from the build |
| [49](49-soundwire-qcom-shared-ports.patch) | Reserve shared fixed SoundWire ports once and propagate allocation errors. [Host tests](../docs/build-validation.md#shared-soundwire-port-on-the-pz13) only. Does not implement CPS timing. Excluded from the build |
| [50](50-audioreach-pz13-feedback-graphs.patch) | [Offline AudioReach fixtures](../docs/build-validation.md#two-speaker-feedback-graphs) for separate VI and CPS capture. Requires free MultiMedia7 and MultiMedia8 slots. Applies to the topology source. No kernel or installation target |
| [51](51-asoc-pz13-feedback-pcm.patch) | [PZ13 capture constraints](../docs/build-validation.md#dual-feedback-pcm-constraints) for 20 ms VI and CPS reads. A separate [diagnostic kernel tested 5 ms](../docs/build-validation.md#five-millisecond-physical-feedback). Excluded from the aggregate. Requires additional hardware links and sample validation |
| [52](52-asoc-pz13-feedback-replies.patch) | [Packed capture replies](../docs/build-validation.md#packed-feedback-reply-validation) for the two inputs in reference 51 with [bounded timestamp variation](../docs/build-validation.md#quantization-of-paired-sensor-timestamps) and [incomplete supply write detection](../docs/build-validation.md#incomplete-supply-buffer-writes). Excluded from the aggregate |
| [53](53-soundwire-pz13-cps.patch) | [Shared supply capture](../docs/build-validation.md#pz13-supply-capture-transport) on SoundWire port 13. Standalone alternative to 49 for this port. Excluded from the aggregate |
| [54](54-asoc-pz13-cps-link.patch) | [PZ13 TX2 capture link](../docs/build-validation.md#pz13-tx2-capture-link) for reviews 51–53. Both amplifiers, SoundWire and the WSA macro. Excluded from the aggregate |
| [55](55-soundwire-pz13-cps-stop.patch) | [Supply capture shutdown](../docs/build-validation.md#pz13-supply-capture-shutdown) after 53–54. Blocks further stream changes on an uncertain bus. Excluded from the aggregate |
| [56](56-asoc-pz13-feedback-commands.patch) | [Capture graph replies](../docs/build-validation.md#feedback-graph-commands) after 51–52. Checks open through close for both feedback paths. Excluded from the aggregate |
| [57](57-asoc-wsa884x-feedback.patch) | [WSA884x capture ports](../docs/build-validation.md#separate-amplifier-capture-ports) after 53. Keeps voltage and supply sources separate from playback. Requires controller and TX0 link support. Excluded from the aggregate |
| [58](58-soundwire-pz13-dual.patch) | [Paired SoundWire inputs](../docs/build-validation.md#combined-speaker-sensor-transport) after 53–55 and 57. Handles four VI lanes and two CPS sources on the same controller. Excluded from the aggregate |
| [59](59-asoc-pz13-dual-link.patch) | [TX0 and TX2 board links](../docs/build-validation.md#combined-speaker-sensor-transport) for the two sensor graphs in 50. Requires 51–58. Excluded from the aggregate |
| [60](60-asoc-wsa884x-resume-attached.patch) | [Reject resume on a detached amplifier](../docs/build-validation.md#detached-amplifiers-during-soundwire-resume). Review only, excluded from the aggregate |
| [61](61-soundwire-qcom-observe-reattach.patch) | [Compare controller and cached status after clearing a SoundWire interrupt](../docs/build-validation.md#soundwire-reattachment-observer). Diagnostic only, excluded from the aggregate |
| [62](62-soundwire-qcom-rescan-presence.patch) | [Recheck SoundWire presence after interrupt clear](../docs/build-validation.md#soundwire-presence-after-interrupt-clear). Alternative to 61, tested in simulation and excluded from the aggregate |
| [63](63-asoc-wsa884x-check-playback-config.patch) | [Check both amplifier configurations during playback setup](../docs/build-validation.md#amplifier-checks-before-joining-a-playback-stream). Simulation only, excluded from the aggregate |
| [64](64-asoc-pz13-speaker-teardown.patch) | [Keep SoundWire errors across speaker retries](../docs/build-validation.md#speaker-retries-after-soundwire-errors). Simulation only, excluded from the aggregate |
| [65](65-asoc-pz13-check-released-ports.patch) | [Check released speaker ports on both banks](../docs/build-validation.md#speaker-retries-after-soundwire-errors) after 64. Simulation only, excluded from the aggregate |
| [66](66-asoc-pz13-shared-release.patch) | [Share release errors across speaker and sensor links](../docs/build-validation.md#speaker-and-sensor-retries-on-one-bus) on the paired diagnostic branch through 59. Alternative to 64–65, excluded from the aggregate |
| [67](67-asoc-dpcm-pause-retry.patch) | [Keep pause counts balanced after a failed resume](../docs/build-validation.md#rejected-speaker-starts-and-pause-retries). Independent ASoC review, excluded from the aggregate |
| [68](68-asoc-pz13-trigger-check.patch) | [Check before unmuting a prepared link](../docs/build-validation.md#rejected-speaker-starts-and-pause-retries) after 66–67. Simulation only, excluded from the aggregate |
| [69](69-asoc-wsa884x-guard-enable.patch) | [Guard amplifier starts and verify gain during mute](../docs/build-validation.md#checking-the-gain-transition-during-mute) after 60, alternative to 44 and 48. VM only. Retains the PDM watchdog and suppresses invasive temperature reads. Selectively stale replies can hide a failed stop. Excluded from the aggregate |
| [70](70-arm64-pz13-speaker-reset.patch) | [Share the speaker reset line](../docs/build-validation.md#shared-speaker-reset-and-the-gpio-proxy) in a trial copy of the PZ13 device tree with `CONFIG_GPIO_SHARED_PROXY=y`. Compiled and simulated only. Wiring unverified. Excluded from the aggregate |
| [71](71-asoc-wsa884x-check-shared-reset.patch) | [Check shared reset transitions](../docs/build-validation.md#checking-the-shared-speaker-reset) with the layout from 70. A stale input can hide a lost shutdown. VM only, excluded from the aggregate |
| [72](72-asoc-q6apm-playback-queue.patch) | [Keep playback submissions in order](../docs/build-validation.md#qualcomm-playback-queue-and-write-retries) on repeated prepare and require reopening after a failed send. Standalone VM experiment with a mock DSP. Excluded from the aggregate |
| [73](73-asoc-q6apm-playback-order.patch) | [Validate DSP playback replies](../docs/build-validation.md#qualcomm-playback-completions) before releasing each PZ13 period. Detached VM trial after 72, includes the router helper from 52. Excluded from the aggregate |
| [74](74-asoc-wsa884x-pz13-comp.patch) | [Match both COMP timing fields](../docs/build-validation.md#speaker-compander-transport) on DP2 of each PZ13 amplifier. Included in the aggregate |

The [CPS1221 hardware check](../docs/build-validation.md#cps1221-on-the-tablet)
used the experimental sources through 56 with a separate TX2 topology.
It exercised the supply path only. Two captures stopped early. Review
52 subsequently gained diagnostics for rejected blocks. [CPSD1221](../docs/build-validation.md#cpsd1221-startup-diagnostics)
completed 28 capture starts without reproducing either stop.

The aggregate also contains earlier display, PHY, audio, input and camera
bring-up work. Withdrawn drafts and raw experiments remain local-only.
Patch 40's causality is unproven by the successful controls; the clock patch
requires binding cleanup. See [status](../docs/status.md) before reusing them.
