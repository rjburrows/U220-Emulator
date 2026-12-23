# Release history

## 0.0.45

- Stops queued panel presses or audition requests from keeping the idle worker busy without usable firmware.
- Rechecks automatic save eligibility after encoding a standalone session.
- Adds recovery guidance to copied diagnostics and distinguishes unavailable PCM cards from mounted cards.
- Tests repeated Config openings and installer upgrade identities. Installer packaging rejects previously tagged versions.

## 0.0.44 Revision 2

- Keeps both PCM slots accessible during startup.
- Preserves recoverable state through failed loads and detected transfer interruptions.
- Adds checksum-verified card location across computers and a privacy-filtered diagnostic report.
- Tests historical states and plug-in identities before packaging.

## 0.0.44 experimental test build

Includes changes from the local 0.0.43 build. Updates patch and timbre editing, native macOS standalone controls, idle processing, MIDI buffering and diagnostics. See the [preview notes](preview-notes.md).

## 0.0.42 experimental release candidate

- Updated Config to the three-column layout. Tools includes build, host and audio configuration details. Windows checksum files now use LF endings for cross-platform verification.
- Added illustrated setup, routing, SysEx, startup and troubleshooting guides. Both installers include an offline guide index.
- Added issue templates, reporting guidance and checks for packaged links and approved screenshots.
- Preserved the instrument engine, plug-in identifiers and saved-state format from the final 0.0.41 build.

## 0.0.41 experimental builds

- The 17 December installer build (`a5e6fc7`) includes revised host handover, shared decoded PCM data, improved diagnostics and SysEx processing changes. [Read the timing results](timing-041.txt).
- Earlier 0.0.41 builds added shared startup defaults, direct AU input priority for SysEx and recovery when the host pauses audio. Back up defaults before moving between builds. [See compatibility details](startup-defaults.md).
- The documentation refresh follows that installer. It adds matching U-110 and U-220 guides, screenshots and an offline documentation index.

Include the commit from the installation’s `Build-info.json` when reporting an issue. Several test builds share the same version.

[Preview notes](preview-notes.md) · [Earlier development milestones](history.md)
