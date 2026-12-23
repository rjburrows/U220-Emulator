# U-220 Emulator 0.0.45

**Experimental test build** for personal exploration and demonstration. Back up important banks and test existing projects on copies.

## Changes since 0.0.44 Revision 2

- The idle worker sleeps when queued input cannot run because firmware is unavailable.
- Standalone checks again before replacing a resume state. If a transfer starts or a fault appears during encoding, the previous save is retained.
- **Tools → Copy diagnostics** suggests recovery steps for missing ROMs, unresolved state and interrupted SysEx. It marks unavailable cards without including paths.

## Upgrading from the original 0.0.44

Revision 2 introduced these safeguards. The emulator protects unresolved sessions, pauses Standalone automatic saving after detected SysEx interruptions and supports locating missing cards on another computer. **Tools → Copy diagnostics** excludes local paths. See [upgrade and recovery instructions](state-compatibility.md).

## Earlier changes in 0.0.44

- Empty sound names and the editing cursor render more clearly. Patch and timbre Write and Exchange confirmations identify the outgoing sound.
- The macOS standalone uses native window controls. Find **Options** in the macOS menu bar.
- The firmware worker adjusts its work during long suspensions. Tools reports callback timing and MIDI pressure. The SysEx page warns if a transfer stops progressing.
- The existing AU and VST3 identifiers and saved-state formats are unchanged.

## Platforms and testing

Check your specific audio interface, MIDI ports and DAW before relying on this build.

| Platform | Formats | Validation |
|---|---|---|
| macOS 11 or later, Apple Silicon | Standalone, AU, VST3 | Universal binary. The minimum OS remains untested. |
| macOS, Intel | Standalone, AU, VST3 | Native Intel execution remains untested. |
| Windows x64 | Standalone, VST3 | Clean installation and DAW checks remain open. |

Both installers are unsigned. The Mac bundles use ad hoc signatures without notarization. See [test scope](release-readiness.md).

## Getting started or updating

1. [Install the preview](installation.md) with your DAW closed. Back up older manual copies first.
2. Supply [one supported firmware and six wave images](installation.md#rom-selection). **Audition** should play Acoust Piano with initialized memory.
3. [Load your own bank](midi-and-sysex.md), then [save a starting state](startup-defaults.md). A factory bank is separate from the ROMs.

**Back up Defaults before switching builds.** Earlier 0.0.41 binaries cannot read defaults rewritten with the new checksum. Update all installed formats together. DAW project state remains compatible.

## Known limits

- Test rhythm and layered sounds with the intended timbres and rhythm setup.
- Very small buffers can cause dropouts with several instances.
- Physical MIDI, hardware timing and host behavior need further comparisons.

[User guide](user-guide.md) · [Known limitations](known-limitations.md) · [Troubleshooting and reports](troubleshooting.md#reporting-a-problem) · [Development history](release-history.md)
