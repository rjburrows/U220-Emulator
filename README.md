# Roland U-220 emulator

![U-220 Emulator front panel before ROM selection](docs/images/u220-panel.png)

**0.0.41 is an experimental test build** of MIDI Vintage's independent, firmware-driven U-220 Emulator. It runs the original firmware for patch editing, front-panel operation and MIDI processing. The emulated sound engine provides RS-PCM playback, six melodic parts, a rhythm part, chorus and reverb.

This preview is intended for personal exploration and demonstration. Roland Corporation has no affiliation with this project and has neither endorsed nor sponsored it. Credit for the original instrument, firmware, sound data, branding and documentation belongs to Roland Corporation and the respective rights holders.

**Bring your own authorized ROM dumps.** This project supplies and downloads no Roland ROMs, card images, factory banks or original manuals. Software licenses apply separately. See [copyright and licenses](docs/licensing.md).

## Availability

The universal macOS build includes native Apple Silicon and Intel code in each format (Standalone, Audio Unit and VST3). The [experimental preview](docs/preview-notes.md) was installed locally on Apple Silicon. Native Intel hardware and Windows x64 validation are pending. There are no public downloads yet. [Build and install locally](docs/installation.md) or review the [remaining limitations](docs/known-limitations.md).

## First sound

1. Put one supported firmware image and all six sound ROMs in a folder. Check the [filenames and SHA-256 values](docs/installation.md#required-roms).
2. Open the app or insert the instrument in a host. In Logic Pro choose the MIDI Vintage AU. Select the folder in **Config**.
3. With initialized memory, expect **P-01 Acoust Piano**. Press **Audition** or play MIDI channel 1. Empty patch slots are normal before loading a bank.
4. To start new instances with your preferred bank, import your own capture with **SysEx → Load .syx**. After the transfer finishes, check the sound and choose **Config → Save Current State as Default**. Existing projects keep their own sound.

## Playing and recording

- [User guide](docs/user-guide.md) covers part outputs, effects, PCM slots, panel shortcuts and troubleshooting.
- [Logic Pro, IAC and SysEx](docs/sysex-input.md) explains recorded dumps. In the AU a selected direct input takes precedence for SysEx. Keep notes and controllers on the instrument track.
- [Session persistence](docs/session-persistence.md) explains project recall, standalone resume, cold boot and shared defaults.

## Origins and thanks

This project builds on the D-20 and U-110 emulator work. Thanks to the Di-111 and MAME contributors for the processor foundation, The Usual Suspects and contributors for the LP and RCC implementations, and Helge Thorsten Kautz for the IC25 reference. The [source register](docs/upstream.md) distinguishes the active engine from research and test code.

## AI Coding Assist Note

I developed this software with AI coding assistance from Codex. My background is in programming and building technical systems. I did not write every line by hand. I have focused on CPU and memory use, reliable operation and testing. Please report problems with the steps needed to reproduce them.

## Development

[Builds and tests](docs/testing.md) · [History](docs/history.md) · [Preview checklist](docs/release-readiness.md) · [Technical notes](README.txt)

Read [Contributing](CONTRIBUTING.md) and [Security](SECURITY.md) before submitting reports. Keep proprietary media, personal projects and saved sound memory private.

Project code is licensed under [GNU AGPLv3](LICENSE). Imported components retain their own [notices and licenses](docs/licensing.md).
