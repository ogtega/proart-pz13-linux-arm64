<!-- SPDX-License-Identifier: MIT -->
# ASUS ProArt PZ13 HT5306QA speaker validation

**Request for ASUS or an audio engineering lab.** Can you identify the
speaker assembly fitted to this unit, supply its operating limits and
independently measure what reaches both loads when playback stops or
feedback fails? Retain the current gain limits. Leave calibration and
experimental protection disabled on the owner's speakers.

## Parts and limits

[EMPR's HT5306QA-LX004W catalogue](https://store.emprgroup.com.au/asus-101384-ht5306qa-lx004w.aspx)
lists two speaker sets for one model.

| ASUS part | ASAP reference |
| --- | --- |
| [04072-05460000](https://store.emprgroup.com.au/p-676209-04072-05460000-asus-ht5306qa-speaker-setasap-nb02-034011-073h.aspx) | `NB02-034011-073H` |
| `04072-05460100` | `NB02-034011-073H1` |

Please identify the actual assembly and revision from the factory
build record or service history. Do the two assemblies share the
same electrical, thermal and mechanical limits and the same DSP
calibration? If so, please supply the common specification and its
revision. [ASUS's repair parts lookup](https://www.asus.com/support/faq/1057526/)
describes compatible parts and prices. Compatibility alone cannot
establish which set was fitted.

The [ASUS service manual, page 54](https://dlcdnets.asus.com/pub/ASUS/nb/HT5306QA/E24014_HT5306QA_SM_WEB.pdf#page=54)
shows the pair on a common harness. The physical mapping of the two
Windows calibration records is unconfirmed. The
[Windows package analysis](research.md#speaker-assembly-selection-in-windows)
found one stereo tuning with two channel records. It does not establish
the load ratings of either assembly.

Please provide the source and revision for the load specification,
cold resistance tolerance at a stated temperature, voltage and current
limits with duration, coil temperature and excursion limits, and
allowed fault response time and residual output. Flag unavailable
limits as unknown. Neither a DSP tuning value nor a Linux timeout
establishes a speaker rating.

## Measurements requested

Use a qualified bench with independently instrumented substitute loads
for fault tests. Agree on load ratings, test levels and stop criteria
before driving them. No deliberate heating, overdrive or fault test
on the tablet's speaker units is requested.

| Check | Evidence to return |
| --- | --- |
| Channel identity | Identify left and right facing the screen with the keyboard below. Correlate each output with its physical connector, amplifier ID and voltage/current pair. Record both sides even when only one is driven. |
| Scale and polarity | Compare independent voltage and current magnitude and phase with the corresponding feedback at 800 and 1,200 Hz at two approved levels. Include polarity conventions and measurement uncertainty. |
| Gain during playback | On substitute loads, compare terminal gain at onset, after settling and after 40 and 290 ms gaps. Track the program and the 40 Hz pilot separately on each side. Record whether the [3 dB change](build-validation.md#comparing-the-gain-step-with-the-factory-model) persists across approved levels, with the same tests on Windows if available. |
| Normal stop | Record both outputs from a known active state through Stop and the next start. Report the last driven sample and residual output on each side. |
| Loss of feedback | Compare missing, frozen and disconnected feedback on each side separately while audio is queued. Time the fault, detection, stop request and actual output decay separately. Mark any untested case. |
| Restart | Check for unwanted drive during reconnect and cache restoration, including after a failed stop. Record whether a new, explicit playback request was required. |
| Thermal state | On a substitute load with simulated hot feedback, compare a short pause with resetting or reopening the playback graph. Record the first output level, the time to recover the prior reduction, and any [loss of temperature history](build-validation.md#thermal-state-across-speaker-restarts). |

Return synchronized traces or a report with a common time reference,
sample rate, bandwidth, noise floor, load, temperature, hardware and
software versions. Include maximum output and cutoff delay per side.
If the amplifier's enable state can be independently observed, report it
separately. Zero terminal voltage during digital silence alone cannot
distinguish an enabled amplifier from a disabled one.

## Existing evidence and decision

On December 21, 2026, a local search of the tablet's SMBIOS and
device tree, saved ACPI tables, Windows audio drivers and registry
extracts, calibration database, Dolby configuration and audio traces
found neither full assembly identifier. The search ignored case,
NUL bytes and common separators. Partial numeric matches in the traces
were timestamps and unrelated values. A lookup by binary key could
escape this search. No serial number was submitted to a parts service.
The [board record](research.md#which-supply-profile-fits-the-pz13)
specifies a nominal 8 Ω load. It does not distinguish these parts.

Linux [feedback measurements](research.md#feedback-transport-on-vitop1219)
support left ID 0 and right ID 1. In one [silent timing test](build-validation.md#vird1220-silent-timing-repeat)
the stopped register reads finished 9.396 and 18.263 ms after the
stop request. Those are observation times, **not cutoff targets**.
[Simulated stale replies](build-validation.md#retained-speaker-enable-during-restart)
could indicate a successful stop with the amplifier still enabled.

The [two full-volume simulations](build-validation.md#current-feedback-with-a-moving-speaker)
depended on the gain after the speaker processor. A change in gain
just before a peak can matter [before the next feedback packet
arrives](build-validation.md#quiet-speech-before-a-loud-start).
Compare the earliest and highest terminal gain as well as the steady
value. A single average for the passage would hide that distinction.

Keep the current limits if ratings, side assignment or independent
measurements are missing or contradictory. Electrical stop tests on
substitute loads cannot verify coil temperature or mechanical excursion.
Those require separate validation against the fitted assembly's limits.
