# Investigation history

This is a curated summary. Raw journals, screenshots, network captures, machine
identifiers, and interactive session transcripts remain private.

| Period | Main results |
| --- | --- |
| Initial bring-up | Device tree, display/USB, input, storage, audio, sensors and camera streaming |
| Phase 10, October 19 | UCSI teardown, scan completion, and audio readiness changes; initial suspend-phase hypothesis remained unproven |
| Phase 11, October 20–21 | CDSP startup ordering and KVM USB re-probe fixes; improved recorder overturned late/noirq diagnosis |
| Phase 12, October 21–22 | Broader suspend matrix and GPU resume-order candidate; apparent Wi-Fi/USB interaction required more testing |
| Phase 13, October 22 | Further tests falsified several proposed mechanisms; p11 USB clocks fixed an observed dependency; WoW-off physical-wake pairs returned across three boots |

Do not treat historical patch numbering as an apply order. Withdrawn PCIe-link,
clock-reference, monitor-ring, and userspace-prewarm experiments are not part of
the public application series. The source export retains the current working
device-related implementation, including diagnostic code; it is not a set of
polished upstream submissions.

The strongest practical result is the WoW-off configuration described in
[status](status.md). The unexplained intermittent suspend-entry death and
Wi-Fi firmware/bus failures remain separate investigation questions.
