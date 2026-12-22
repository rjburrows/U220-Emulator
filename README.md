# Roland U-220 emulator

![U-220 Emulator front panel showing P-01 Acoust Piano on MIDI channel 1 and two empty PCM card slots](docs/images/u220-panel.png)

An independent, firmware-driven Roland U-220 emulator. **Version 0.0.44 is an experimental test build.** The original firmware runs the front panel, patch editor and MIDI processing. You can play six melodic parts and a rhythm part, store 64 patches, add chorus and reverb, and use two PCM cards.

This preview is for personal exploration and demonstration. Roland Corporation has no affiliation with this project and has neither endorsed nor sponsored it. Credit for the original instrument, firmware, sounds, branding and documentation belongs to Roland Corporation and the respective rights holders.

**Bring your own authorized ROM dumps.** The project supplies and downloads no Roland ROMs, PCM card images, factory banks or original manuals. See [copyright and licenses](docs/licensing.md).

[User guide](docs/user-guide.md) · [Preview notes](docs/preview-notes.md) · [Troubleshooting](docs/troubleshooting.md) · [Documentation](docs/README.md)

## Availability

| Platform | Standalone | AU | VST3 |
|---|---|---|---|
| macOS 11 or later, Apple Silicon or Intel | Yes | Yes | Yes |
| Windows x64 | Yes | — | Yes |


The universal Mac build includes both architectures. Logic Pro uses the Audio Unit (AU). The installers are unsigned. The macOS package is not notarized. Validate your host on a copy of your project before upgrading. See [known limitations](docs/known-limitations.md).

### Downloads

Open [GitHub Releases](https://github.com/rjburrows/U220-Emulator/releases) and look for **U-220 Emulator 0.0.44** under pre-releases. Expand **Assets**. Choose the universal `.pkg` for macOS or the x64 `-Setup.exe` for Windows. For manual installation, choose the platform ZIP. The automatic source archives contain code only.

Check the matching SHA-256 file before installing. Both installers are unsigned and the Mac build is not notarized. Back up projects and saved defaults before updating. [Installation, updates and removal](docs/installation.md) · [Preview notes](docs/preview-notes.md)

If the preview is not listed yet, see [Build and test](#build-and-test).

## First sound

1. Put one supported U-220 program ROM and all six internal wave ROMs in one folder. Check the [filenames and SHA-256 values](docs/installation.md#rom-selection). You can leave the PCM card slots empty.
2. Open the standalone app or insert the instrument in your DAW. In Logic Pro, choose **MIDI Vintage → U-220 Emulator → Stereo**. Open **Config** and select your ROM folder.
3. Wait for **U220 Ready**. With initialized memory, the display reads **P-01: Acoust Piano**. Press **Audition** or play a note on MIDI channel 1.
4. To start new instances with your own bank, choose **SysEx → Load .syx**. Wait for the transfer to finish, check the sound, then choose **Config → Save Current State as Default**. Existing projects keep their saved sounds.

Initialized memory can differ from a factory bank. Empty patch slots do not by themselves indicate missing ROMs. See [Standalone audio and MIDI](docs/standalone.md) and [saving your work](docs/standalone.md#save-a-session-or-bank).

## Playing and recording

Use **Config → Zoom** to scale the editor from 75% to 250%. See [panel shortcuts and editing](docs/user-guide.md#using-the-front-panel).

- **Patches and parts.** Select patches with **VALUE ▲ / ▼**. The control channel is normally 16. Each part has its own receive channel. [Play multiple parts and rhythm](docs/user-guide.md#six-parts-in-one-daw-instance)
- **Separate outputs.** Select the multi-output AU or enable the VST3 output buses. Use Mix, Direct 1 and Direct 2 as three stereo pairs. Disabled direct buses fold into Mix. [Output routing](docs/host-multi-output.md)
- **PCM cards.** Extract ZIPs first. All 19 supported libraries accept standard and reversed-page dumps. Right-click a slot or use **Config → PCM cards**. Choose a medium and tone in **EDIT → Timbre → Tone**. Keep the image files available for project recall. [Card setup](docs/pcm-cards.md)
- **Startup and recall.** Standalone normally resumes your last session. Choose **On launch: Use startup default** to start with the same bank as new plug-in instances. Each firmware revision has its own default. [Startup guide](docs/startup-defaults.md) · [Saved-state compatibility and recovery](docs/state-compatibility.md)

## Logic Pro and SysEx

For a recorded dump, send an External MIDI track to a dedicated IAC bus. In the U-220 AU choose that bus under **SysEx → SysEx MIDI In**. Keep notes and controllers on the instrument track. While a direct input is selected the AU ignores host SysEx to prevent duplicate transfers. Choose **None** to receive host SysEx again.

All three formats can use virtual or physical ports. Match the device ID and enable reception before sending a bank. Use **Save .syx** to export complete messages captured from a firmware dump. [Logic Pro and native SysEx setup](docs/midi-and-sysex.md#sending-sysex-to-the-logic-pro-software-instrument) · [Patch editors](docs/midi-and-sysex.md#connecting-a-patch-editor)

## Origins and thanks

This project builds on the D-20 and U-110 emulator work. Thanks to the Di-111 and MAME contributors for the processor foundation, The Usual Suspects and contributors for the LP and RCC implementations, and Helge Thorsten Kautz for the IC25 reference. The [source register](docs/upstream.md) distinguishes the active engine from research and test code.

## AI Coding Assist Note

I developed this emulator with AI coding assistance from Codex. My background is in programming and building technical systems. I didn’t write every line by hand. I’ve focused on CPU and memory use, reliable operation and testing. If something goes wrong, please [report the problem](CONTRIBUTING.md) with the error message and the steps to reproduce it.

## Development

[Documentation](docs/README.md) · [Test results](docs/release-readiness.md) · [Build and test](#build-and-test) · [Installer workflow](docs/packaging.md) · [Development history](docs/release-history.md)

Please read [Contributing](CONTRIBUTING.md) and [Security](SECURITY.md) before submitting a report. Keep ROMs, sound banks, personal projects and saved memory private.

Project code is licensed under [GNU AGPLv3](LICENSE). Imported components retain their own [notices and licenses](docs/licensing.md).

## Build and test

<details>
<summary>Build from source and run the tests</summary>

Use CMake 3.22 or later, Python 3.9 or later and a C++17 compiler for the core. The plug-in build needs C++20 and the pinned JUCE revision.

```sh
cmake -S . -B build/core -DCMAKE_BUILD_TYPE=Release -DU220_BUILD_PLUGIN=OFF
cmake --build build/core --parallel 4
ctest --test-dir build/core --output-on-failure
```

This builds the core only. Follow [the full build instructions](docs/testing.md#build-all-three-formats) for the macOS app and plug-ins or [packaging](docs/packaging.md) for release targets. Private integration tests skip without authorized test media.

</details>

### Standalone application icon

The standalone app uses its model-specific front-panel icon in Finder and the macOS Dock, including when minimized. Dock display was verified manually on macOS.
