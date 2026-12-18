# U-220 Emulator 0.0.42

**Experimental test build** for personal exploration and demonstration. Back up important banks and test existing projects on copies.

## What changed

The revised candidate groups Config into ROM and power controls, two PCM slots and startup defaults. Tools shows the build revision, host, format, operating system, architecture, sample rate and maximum audio block size. Include the build revision when comparing installations.

Version 0.0.42 adds illustrated guides for setup, MIDI, audio routing and recovery. Open Documentation/Guides.md in the distribution. The instrument retains the engine from the final 0.0.41 build, which improves audio handover when a host resumes processing, shares decoded PCM card data and reports missing cards and ROM folder problems more clearly. Performance varies with workload. See [timing results](timing-041.txt).

## Platforms and testing

The first 0.0.42 [installer run](https://github.com/rjburrows/U220-Emulator/actions/runs/50305872126) passed both platform jobs and combined checksum verification. It predates the revised Config and Tools screens. Repeat installation and host checks with the new candidate.

| Platform | Formats | Validation |
|---|---|---|
| macOS 11 or later, Apple Silicon | Standalone, AU, VST3 | Universal build passed. Installation checked on Apple Silicon with 0.0.41. The minimum OS remains untested. |
| macOS, Intel | Standalone, AU, VST3 | Native Intel execution remains untested. |
| Windows x64 | Standalone, VST3 | Automated tests and packaging passed. Clean installation and DAW checks remain open. |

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
