# U-220 Emulator 0.0.41 — experimental test build

MIDI Vintage’s independent U-220 Emulator runs the original instrument firmware. The preview includes six melodic parts, a rhythm part, chorus and reverb, two PCM card slots and separate DAW output buses.

**You need your own supported firmware image and six sound ROMs.** Check the [ROM list](installation.md#required-roms) before starting. No Roland firmware, samples, card images or factory dumps are included or downloaded. This project is independent of Roland Corporation.

## Getting started

1. Close your DAW. If moving from a user-folder installation to the system-wide Mac installer, [back up and move the old copies](installation.md#preview-packages) first.
2. Choose the ROM folder in **Config**. On initialized memory, try **Audition** on P-01 Acoust Piano. Other patches can be empty until you load your own bank.
3. Use **SysEx → Load .syx** for a file. For recorded transfers in Logic Pro, follow the [IAC setup](sysex-input.md). Selecting a direct AU SysEx input gives it priority over host SysEx.
4. Save a [startup default](session-persistence.md) for new instances. Existing DAW projects recall their own state. Back up prior sessions before trying this build.

## Preview status

The macOS package includes the standalone app, Audio Unit and VST3 for Apple Silicon and Intel. Installation was tested on Apple Silicon. The installer is unsigned and the bundles are ad hoc signed. Native Intel hardware, macOS 11 runtime and Windows x64 still need validation. No public downloads are available yet.

See [known limitations](known-limitations.md) for polyphony, timing and host behavior. For feedback include your OS, host, format, sample rate, buffer size, firmware revision and steps to reproduce. Keep ROMs, private sessions and sound dumps out of reports.

[Installation](installation.md) · [User guide](user-guide.md) · [Credits and licences](licensing.md)
