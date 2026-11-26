# Userspace components

## CDSP startup

The kernel's CDSP auto-start is disabled by the startup-order change. The
provided systemd unit and helper were used to start it after the ADSP was
running. Without appropriate userspace integration the CDSP can remain offline.

These files are reference components, not an installation command. Review the
unit dependencies and install paths for your system. The helper assumes exactly
one ADSP and CDSP and polls for up to approximately 30 seconds; its existing
behavior attempts CDSP start even if that polling window expires. It should not
be advertised as a robust general remoteproc supervisor.

Additional sensor, audio and tablet-mode services used by the development
installation are not supplied by this component. See
[firmware and userspace requirements](../docs/firmware.md).

## PipeWire startup audio candidate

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

This remains a candidate pending a startup boot check. It adds at most five
100 ms waits per profile; it does not make permanently occupied hardware
shareable or prove audible output, microphone capture, or suspend recovery.
