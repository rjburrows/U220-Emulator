# Installation and ROM requirements

[macOS](#install-on-macos) · [Windows](#windows-x64-preview) · [Verify download](#verify-a-download) · [Required files](#rom-selection) · [First launch](#first-launch) · [Updates and removal](#updates-and-uninstallation)

Choose the installer or manual ZIP for your platform from [preview downloads](../README.md#downloads). If you have a combined test archive, extract it first. Keep the files together for offline links. In packages built with these guides, open **Documentation/Guides.md**. In earlier builds look for the user guide under **Documentation/docs**.

## Preview packages

Use the appropriate installer or ZIP below. For a source build, follow [Building and testing](testing.md).

## Verify a download

Both installers are unsigned. Verify the package before opening it. Use a trusted build and check the downloaded file against its platform’s SHA-256 manifest. On macOS run `shasum -a 256 "installer.pkg"`, or in Windows PowerShell run `Get-FileHash .\installer.exe -Algorithm SHA256`. Substitute the actual filename. If the digest differs, stop and obtain a fresh copy.

## Install on macOS

Quit the standalone app and all DAWs. Back up older copies. Choose one
installation method to avoid duplicate plug-ins.

- **Installer** — Open the universal macOS package. Use **Customize** to select
  the standalone app, AU for Logic Pro or VST3. Documentation is installed in
  `/Library/Application Support/U220Emulator/`.
- **Manual ZIP** — Extract the archive and copy each complete bundle to the
  user folder below. In Finder, choose Go → Go to Folder to open a destination.

| Bundle | Installer (all users) | Manual (current user) |
| --- | --- | --- |
| U-220 Emulator.app | `/Applications/` | `~/Applications/` |
| U-220 Emulator.component | `/Library/Audio/Plug-Ins/Components/` | `~/Library/Audio/Plug-Ins/Components/` |
| U-220 Emulator.vst3 | `/Library/Audio/Plug-Ins/VST3/` | `~/Library/Audio/Plug-Ins/VST3/` |

When switching from manual copies to the installer, move the three user
bundles to a backup folder outside the scanned locations. Leave ROMs and
preferences in place. To reinstall the same package, run it again.

All three macOS formats are universal. Each includes native Apple Silicon
(arm64) and Intel (x86_64) code. Run your DAW normally. The build targets
macOS 11 or later. Check the requirements of your DAW and drivers as well.
The local build uses an ad hoc signature. It has no Apple notarization.
If macOS blocks it, verify the source and build locally. Keep system protections enabled.

## Windows x64 preview

The x64 installer requires Windows 10 build 14393 or later and administrator access. Check your DAW and driver requirements separately. Close your DAW and Standalone before installing. The Windows build passed automated tests. Installation and DAW testing on Windows are pending.

- **Installer** — Run the file ending in `-Setup.exe`. Choose Standalone, VST3 or both. Confirm the VST3 folder your DAW scans. The Start menu group includes **Installation instructions**.
- **Manual ZIP** — Extract the standalone executable to an application folder. Copy the entire `U-220 Emulator.vst3` folder to `C:\Program Files\Common Files\VST3` or another folder scanned by your host. Rescan plug-ins.

## ROM selection

### Required ROMs

The minimum is **seven files** in one folder. Select one 128 KiB U-220 firmware image and all six 512 KiB wave images. The SN-U110-08 and SN-U110-09 sounds are built into this instrument, so their images are required even when both expansion slots are empty.

- **Firmware** — Keep several supported revisions together if you wish. Config shows a label for a single matching revision and a selector for multiple versions. When choosing a new folder, the highest available revision is preferred if the previous selection is missing. The main test revision is 1.02.
- **Folder scan** — Up to 128 `.bin` or `.rom` candidates directly in the selected folder. Unreadable or oversized unrelated candidates can be skipped with a warning.
- **File recognition** — The names below are examples. Size and SHA-256 identify renamed images. Remove duplicates and files with a required name but incorrect contents. U-110 firmware cannot substitute for U-220 firmware.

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

1. Open Standalone, choose **Config → ROM folder** and select the folder above.
2. Wait for **U220 Ready**. Press **Audition**. With initialized memory you should hear **P-01 Acoust Piano**. Other locations can be empty.
3. If needed, [select an audio device and keyboard](standalone.md). For factory patches, [load your own dump](midi-and-sysex.md) and [save a starting bank](startup-defaults.md).
4. Reopen the DAW. In Logic choose **MIDI Vintage → U-220 Emulator** under AU Instruments. Choose Stereo for Mix or [multi-output](host-multi-output.md) for Direct 1 and Direct 2.

## Updates and uninstallation

Before changing computers or upgrading, [back up your settings and media](startup-defaults.md#backing-up-your-settings).

Quit Standalone and all DAWs. Back up projects and banks before changing installations. Keep your ROMs, card images, user defaults and preferences. They are separate from the software.

### Update

No factory reset or manual removal is required for an in-place update. Use the same installation method and destinations as before. The installer replaces the selected components at those locations. For a manual update, replace each whole bundle or application. If switching methods, move the previous copies outside the folders your host scans. Reopen your DAW and check a copy of a saved project.

### Remove on macOS

In Finder, use **Go → Go to Folder** and the [installation table](#install-on-macos) to locate the copies you installed. Move only **U-220 Emulator.app**, **U-220 Emulator.component** and **U-220 Emulator.vst3** to the Trash. Remove the installed documentation folder `/Library/Application Support/U220Emulator/` if you no longer need it.

Keep `~/Library/Application Support/U-220 Emulator/` to retain your ROM folder choice and user defaults. The leading `~` identifies your home folder.

### Remove on Windows

Open **Start → U-220 Emulator → Uninstall U-220 Emulator**. If the shortcut is hidden, open **Settings → Apps**, find **U-220 Emulator** under **Installed apps** or **Apps & features**, and choose **Uninstall**. For manual copies, remove the standalone executable and the complete U-220 VST3 folder from the locations you chose. Leave the shared VST3 folder and other instruments in place.

[User guide](user-guide.md) · [Troubleshooting](troubleshooting.md)
