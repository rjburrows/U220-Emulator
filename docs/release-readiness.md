# U-220 experimental preview checklist

**0.0.41 · local source preparation · 15 December 2026**

This is a local review record. No public distribution or installer is authorized by this checklist. The build tested here uses the source at `d802edb`. Later documentation, notices and audit tooling do not change the executable.

## Completed preparation

| Phase | Evidence |
|---|---|
| 1. Terminology | [README](../README.md) uses the D-20 experimental test build wording and a ROM-free render from the U-220 editor. The host program name is U-220 Emulator. Existing identifiers and legacy state tag remain compatible. |
| 2. Attribution | [Licenses](licensing.md), [source register](upstream.md) and pinned dependency notices. Original imported headers and notices are preserved. |
| 3. Instructions | [Installation](installation.md), [playing](user-guide.md), [SysEx](sysex-input.md), [defaults](session-persistence.md), [history](history.md) and [limitations](known-limitations.md). |
| 4. Repository | Reviewed tracked paths, history, candidate files, author metadata, notice hashes, historical imports and Git exclusions. A Windows path in an inherited CPU comment belongs to upstream provenance. Only the reviewed editor image is allowed as binary content. |
| 5. Input handling | Bounded ROM settings reads, state XML preflight, stricter numeric fields, synthetic negative cases, source gate and sanitizer checks. See [security reporting](../SECURITY.md). |
| 6. Clean source build | Fresh local Git clone, external JUCE 8.0.15, macOS arm64, Apple Clang 21, CMake 4.4.5. All three Release targets built. No application or installed plug-in replacement. |

## Validation scope

- Public core build passed four tests. Two private tests skipped as expected.
- Public JUCE build passed six tests including shell and hosted mouse. Two private tests skipped as expected.
- Firmware 1.02 and a separate ten-message U-220 recording enabled all 15 tests. All passed, including direct input simulation and readback with safe pacing on and off. No private test files are tracked.
- ASan and UBSan passed six core tests including native firmware and retention, plus the shell and hosted-click tests.
- Locally signed validation copies passed strict signature checks. Direct AU factory loading returned three output buses and completed initialization and shutdown. The VST3 test host enabled Direct 2 independently.
- The SDK reported three distinct managed Metal storage deprecations inside JUCE. The shared dependency was not edited.
- This establishes a clean build and scoped tests, not byte-for-byte reproducibility, a formal legal review, comprehensive security assurance or a hardware comparison.

## Before any public binary release

1. Recheck the exact commit, notice inventory, platform-specific components and corresponding source. Verify all extracted archive contents and the private reporting route. The [source audit](testing.md#source-archive-check) is one safeguard.
2. Validate [Windows packaging](packaging.md), then review hosted builds, architecture coverage, checksums, signing disclosure and installation on clean machines. Intel and Windows are unverified.
3. Run [manual acceptance](development-plan.txt) in Logic Pro and a VST3 DAW. Cover fresh insertion, paused clicks, project recall, multi-output routing, real IAC and physical MIDI, both card slots, factory banks and rhythm voice sharing. Retest all firmware revisions. Record performance at practical buffer sizes.
4. Review open issues and known limitations. Choose the release number and obtain explicit approval before publication.

## Universal macOS follow-up

The [universal preflight](packaging.md#universal-macos-preflight) used checkout `8db0aad` with no private test media. All three 0.0.41 bundles passed inventory, identity, library and minimum OS checks for arm64 and x86_64 targeting 11.0. Ad hoc signatures on temporary copies verified. Six public tests passed natively on Apple Silicon. A one-off diagnostic also ran six tests under Rosetta. Translation is outside the release requirements. Two private CTest cases skipped as expected. The translated editor run logged macOS view-bridge connection errors but returned success. Repeat in a real DAW.

The direct AU factory probe initialized three outputs and closed on both slices. The VST3 test host enabled Direct 2. Native Intel hardware, macOS 11 runtime, Windows and signing for distribution remain outstanding.

## Local installer acceptance — 15 December 2026

The user confirmed the macOS installation from commit `8b4da84`. The system-wide app, AU and VST3 report 0.0.41. All three contain both architectures and passed strict signature verification. No duplicates were found at the corresponding user paths. The installed build record matches the local preview commit. See the [draft notes](preview-notes.md).

Retest freshly generated packages before publication. The installed preview has some links to third-party notices that require opening the matching source ZIP. Subsequent packaging includes those files directly. This review covers the notice inventory and source provenance. Platform-specific distribution terms and dependency source availability still require a final check.
