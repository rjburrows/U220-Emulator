# Reopening U-220 projects and sessions

Keep a backup before upgrading. Open a copy and check the firmware revision, patch, volume, cards and DAW outputs before saving. Successful recall preserves saved data. It does not guarantee identical audio across engine versions, firmware, media or host settings.

## Recovery

1. Wait for loading to finish. If the status mentions an unresolved state, keep the original project or state file. Avoid saving over your only copy.
2. For missing ROMs, choose **Config → ROM folder** and locate the same firmware revision and sound ROMs. The emulator retries with the retained memory. A different revision cannot substitute for the original.
3. For missing cards, open the slot menu in **Config** and choose **Locate saved PCM card...**. Select your local copy. A wrong image leaves the saved reference intact. Restore both slots and verify parts and rhythm before saving a copy. See [moving cards](pcm-cards.md#move-a-card-or-change-computers).
4. For damaged or newer data, try a backup or a version that understands the format. A failed manual file import leaves the live sound available. A bounded rejected host state is returned unchanged on save. Empty or oversized input may have no recoverable bytes. In that case a host may save an empty state.
5. Only if you intend to abandon recovery, choose **Config → Discard Unresolved State** and confirm. Subsequent saves use the current sound. This does not repair the original data.

Standalone skips automatic session writes during unresolved recovery, loading, transfer or fault, and while **On launch** uses the startup default. The previous resume entry can therefore predate the latest launch. Save an explicit file to keep a new session in that mode. See [startup priority and backups](startup-defaults.md).

![Standalone Config with a missing ROM folder and the discard option](images/u220-recovery.png)

## Interrupted SysEx

If Standalone reports **Automatic save paused**, stop the sender. Follow [the recovery steps](midi-and-sysex.md#recover-an-interrupted-transfer). Quitting without approval keeps the previous automatic session if one exists. This safeguard cannot undo edits already applied by the firmware. Explicit state files, User Default saves and DAW project saves are separate actions.

## Formats and limits

The application and state versions are independent. AU, VST3 and Standalone files use JUCE binary XML with a U220Prototype root, limited to 112 KiB. Standalone resume wraps it in JUCE's length-prefixed filterState encoding. No ROM or card image is embedded.

| Schema | Stored fields |
|---|---|
| 1 or absent | Folder, firmware index and volume. Omitted settings default to an empty folder, 1.02 and 0.75. No RAM. |
| 2 | Published baseline, with optional 32 KiB battery RAM, SHA-256 of RAM and firmware identity. A save time can identify a Standalone session. |
| 3 | Adds up to two card references with slot, absolute .bin or .rom path, library number and SHA-256. |

Both published writers use schema 2 without cards and 3 with cards. No new schema is required. Firmware indices 0–2 represent 1.00–1.02. Folder and card paths are limited to 1,023 and 4,096 UTF-8 bytes respectively. Duplicate images and conflicting Tone Media 01 assignments cannot share the slots. Older readers without schema 3 support need a separate copy saved without cards. Removing references can change the sound.

Shared defaults are per firmware. U22D version 1 stores a mode byte, timestamped state and a 64-character SHA-256 checksum. The older mode-plus-state form remains readable. Older software may not understand the newer envelope. The ROM preference and Standalone launch choice are separate from host state.

The published releases used the same writers. Earlier recovery could lose RAM with an empty folder, replace rejected host input on save or overwrite an unresolved resume. This version retains bounded input through recovery and validates defaults before applying them. It cannot reconstruct previously overwritten bytes.

## Release checks

- Compare historical inputs documented in `tests/compatibility/README.md` in the source tree and identities with every new published writer and checksum-verified macOS and Windows release archive.
- Build with plug-ins and tests enabled. Run both mandatory checks with `ctest --test-dir build/release -C Release -L compatibility --no-tests=error --output-on-failure` and run the full suite. The installer workflow requires each named check separately before packaging.
- Keep AU aumu/Utwo/Rmid, bundle org.rolandmidi.u220emulator and both VST3 class IDs pinned in the source test `tests/plugin_identity.py`. The processor publishes no custom automation parameters. Check wrapper and host controls separately in real DAWs.
- Verify stereo Mix, optional stereo Direct 1 and Direct 2, and no audio input. Output activation and routing belong to the host. Reopen copies of old AU and VST3 projects, including one with direct outputs, and test Standalone resume, manual files, missing media, interrupted loading and shared defaults on both platforms where applicable.
