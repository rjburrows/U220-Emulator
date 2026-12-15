# Installation and ROM setup

## Local macOS build

Each universal bundle runs natively on Apple Silicon and Intel. Use your DAW in native mode. Hardware testing so far covers Apple Silicon. Use the [source build instructions](testing.md) and quit your DAWs before replacing local bundles. There is no public installer or notarized download for this revision.

In `build/juce/plugin/U220Emulator_artefacts/Release`, open the appropriate format folder. Back up the previous bundles before replacing them. Avoid merging bundle contents.

| Format | User installation location |
|---|---|
| Standalone | `~/Applications/U-220 Emulator.app` |
| AU | `~/Library/Audio/Plug-Ins/Components/U-220 Emulator.component` |
| VST3 | `~/Library/Audio/Plug-Ins/VST3/U-220 Emulator.vst3` |

Use a clean local build folder. If macOS reports Finder information or a resource fork, recreate a clean copy from the trusted build using `ditto --norsrc --noextattr` and verify it with `codesign --verify --deep --strict`. Local signature validation does not establish notarization. Restart the DAW and rescan the instrument if needed. Remove the three bundles to uninstall. Keep settings and user states unless you intentionally want to remove them.

## Required ROMs

You need seven files in one directory. Choose **one** 128 KiB firmware revision and supply **all six** 512 KiB wave images. The embedded SN-U110-08 and SN-U110-09 sounds are required even when both external slots are empty. A U-110 program ROM cannot substitute for U-220 firmware.

Use your own authorized dumps. Config checks regular `.bin` and `.rom` files directly in the selected directory. Renaming is supported when the byte length and SHA-256 match. Remove duplicate images and incorrectly named substitutes. Keep the directory dedicated to these files. The scanner accepts up to 128 candidates and rejects files over 512 KiB.

### Firmware — choose one

| Filename | Bytes | SHA-256 |
|---|---:|---|
| `roland_u220_pgm_v1-00.bin` | 131072 | `d77803b2f0b6a2dc644d6b29ef0fde0ec0fd158da931c8163239cf3834a5e10c` |
| `roland_u220_pgm_v1-01.bin` | 131072 | `476aff5a6d52fc5a6c2474405430c5d417cf5e4bac132f0fa33927a2f8291c10` |
| `roland_u220_pgm_v1-02_(15209245_LH530847).bin` | 131072 | `e46221934f1cb7d194f9f496af71c94ce75971810a51c1b12f2ba8030eb35bac` |

### Wave ROMs — supply all six

| Filename | Bytes | SHA-256 |
|---|---:|---|
| `roland_t110_u110_u220_waverom0.bin` | 524288 | `45b9985957fb2109759c2358dac41c9f451f2da48f0a0ccbe2f39c597d748617` |
| `roland_t110_u110_u220_waverom1.bin` | 524288 | `c9511904c41823ce024629892be56bd9b2ffaf1c774a13521642add0e92b9762` |
| `roland_t110_u110_u220_waverom2.bin` | 524288 | `b5fe5ab6844f9f5d2131bae77f4741aafc62386174a6aec8d1cf22433f4d5036` |
| `roland_t110_u110_u220_waverom3.bin` | 524288 | `38863ca237af77ede27f26b6f8bb53c10477939d796c7306fd900ae124f60aa9` |
| `roland_u220_waverom4_(sn-u110-08).bin` | 524288 | `fe8eb62e08e70048a0a8b225eb765df3a8afef4f5bbf1fac3e1eaa997aa33a53` |
| `roland_u220_waverom5_(sn-u110-09).bin` | 524288 | `c964b871570ea2792154c4e3aa52b390cf7a0d580aa8c7bc206e8a7ca21e1602` |

Compare a local dump with `shasum -a 256 "/path/to/image.bin"`. [Machine-readable catalogue](../references/rom-manifest.json).

## First launch

Choose the folder under Config. Only verified installed revisions appear. If the previous choice is unavailable on folder selection, the highest available revision is preferred. Firmware 1.02 is the main test target. Press Audition and confirm an audible piano on initialized memory.

For factory sounds, set the firmware receive ID to match your own dump. Choose SysEx → Load .syx, leave safe pacing on and wait for completion. Confirm the expected patch, timbres and rhythm setup before saving. [Using defaults](session-persistence.md) · [Troubleshooting](user-guide.md#troubleshooting)

## Preview packages

The 0.0.41 macOS installer was tested locally on Apple Silicon. Quit the standalone app and all DAWs before installing.

**Moving from a manual Mac installation** — Check the three user locations above. Move any existing U-220 bundles into a backup folder outside the plug-in folders first. The system-wide installer leaves those copies in place, which can cause a DAW to load an older version. Keep your settings, ROMs and saved states. If you already have a system-wide installation, back it up before upgrading. In-place upgrades still need testing.

- **macOS universal** — Customize selects the application in `/Applications`, AU in `/Library/Audio/Plug-Ins/Components` and VST3 in `/Library/Audio/Plug-Ins/VST3`. Documentation goes in `/Library/Application Support/U220Emulator`. For manual ZIPs use the user locations above instead. To uninstall remove the selected U-220 bundles and documentation.
- **Windows x64 (planned, unverified)** — Select standalone and/or VST3. The default shared location is `C:\Program Files\Common Files\VST3`. For a manual copy keep the entire `U-220 Emulator.vst3` directory together. Rescan in your DAW. Remove a setup installation using Installed apps, or remove only the manually copied files.

Preserve your ROM library, saved sounds and configuration. The preview recipes produce unsigned installers. No public downloads are available yet.
