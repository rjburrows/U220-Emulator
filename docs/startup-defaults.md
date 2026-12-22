# Startup default

Config groups ROMs, power and zoom on the left, the two PCM slots in the middle and startup defaults on the right. The **On launch** menu appears only in Standalone. AU and VST3 use the host’s saved state when reopening a project.

![Config showing ROM selection, card slots and startup default](images/u220-config.png)

## Set up a starting bank

1. Check the firmware version in **Config**. If several revisions are available, choose one from the list. Wait for **U220 Ready**.
2. [Load your bank](midi-and-sysex.md) and let the transfer finish. Play the parts and check the rhythm setup, voice reserves and any required cards.
3. Write the timbres and patch you want to keep. Select your starting patch and volume.
4. Choose **Config → Save Current State as Default**. Confirm any replacement. Try a fresh instance with the same firmware and look for **Loaded User Default**.

When automatic resume is disabled, quitting leaves the earlier resume entry intact. Use **Options → Save current state** to keep a separate copy. When moving between computers, see [state recovery](state-compatibility.md).

## Startup priority

| Operation | Result |
|---|---|
| New AU or VST3 | The configured firmware's enabled User Default State, otherwise initialized memory |
| DAW project or host preset | Host state wins even during startup. Each instance retains its own memory. |
| Standalone launch | Resume the previous session when available, unless **On launch: Use startup default** is selected |
| Explicit standalone file load | Use that file, even with resume disabled |
| Warm boot | Restart with current sound memory and volume |
| Cold boot | Initialize blank memory. This can discard an unresolved restore. |

Save again to replace the shared copy. Select **Initialised Memory** to disable it without deleting it. **Restore User Default** applies it to this instance even when disabled. **Clear Default** removes this revision's copy without changing running instruments.

The app and plug-ins share the ROM selection and per-firmware defaults under `~/Library/Application Support/U-220 Emulator/` on macOS. Keep the `Defaults` folder private. State includes sound RAM, card references and gain. Active notes, cursor position, port choices, zoom and ROM bytes are excluded. If a project loses its ROM location, relink the same revision in Config before choosing Cold boot.

Back up existing defaults before upgrading. This revision reads earlier 0.0.41 defaults. Saving or changing the startup mode rewrites them with an additional checksum that older builds cannot read. Update all three formats together. The DAW state format is unchanged.

## Backing up your settings

- macOS — `~/Library/Application Support/U-220 Emulator/`
- Windows — `%APPDATA%\Application Support\U-220 Emulator`

Quit the app and host before copying the settings folder, including **Defaults**. These paths hold the ROM preference and user defaults. Use **Options → Save current state** for a portable copy of your Standalone session. Separately back up projects, [Standalone state files](standalone.md#save-a-session-or-bank), ROMs and card images. To migrate, keep a copy of the destination settings, restore the defaults for the same firmware, then select the ROM folder on the new machine. Reinsert missing card images in their original slots and check a copy of the project before saving.

## Recovery and shared defaults

An invalid default can leave you on initialized memory with a warning. Check the firmware revision and recover a known good copy before saving another default. If a project cannot load, keep the original, restore access to its ROMs and reopen a copy. Cold boot is disabled while recovery is pending. Use **Config → Discard Unresolved State** only if you are ready to abandon recovery.

[Detailed startup and recovery behavior](startup-defaults.txt) · [Troubleshooting](troubleshooting.md)
