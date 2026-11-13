# CDSP startup component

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
