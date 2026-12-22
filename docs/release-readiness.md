# U-220 experimental preview checklist

## Unreleased changes based on 0.0.44

The public download remains 0.0.44. Local tests of the working tree do not certify a packaged release. See [recovery](state-compatibility.md) and [test procedures](testing.md).

### Local validation of the working tree

- All 21 CTest cases passed on Apple silicon with firmware 1.02 and private test media. All 17 Python checks passed for source review, benchmark controls, macOS preflight and packaging. The installer workflow was parsed locally. Neither hosted job ran.
- Ten further consecutive soak runs passed. Together they covered 320 reloads, 320 SysEx requests, 640 card changes, 640 editor lifetimes and 80 additional instances.
- The factory test passed P-38 effect decay, patch recall and discrete output routing. See the [68-case performance comparison](performance.md) for limitations and two follow-up cases.
- The actual macOS AU and VST3 binaries from both published releases wrote test states in an isolated local host. The local builds read those states. Firmware readback retained a written P-01 name edit and the saved volume matched in all four cases. The AU test called the factory directly. No DAW project was loaded.
- In a separate initialized-memory comparison, the first 28 KiB matched the original releases reopening their own saves. The last 4 KiB differed in places after the firmware ran. The ROM-free codec tests compare all 32 KiB before firmware execution. These checks do not establish identical audio.
- AU, VST3 and Standalone contained both macOS architectures. Duplicate numbered metadata files were present in a reused local VST3 build directory. Clean validation copies without those extras passed strict ad hoc signature checks. Do not distribute that reused directory.

### Required before publishing

- [ ] Pick the release number, update all version references and review the exact source commit. Include the new test inputs and recovery screenshot in the source audit.
- [ ] Build from a clean checkout. Run the two mandatory compatibility checks, the remaining public suite and the private ROM suite. Check checksums, architecture, bundle contents and signatures against the final downloads.
- [ ] Test clean installation and in-place upgrade from 0.0.44 on macOS and Windows. Confirm the reported build revision and check for duplicate manual installations.
- [ ] Test Logic Pro AU and a VST3 DAW on copies of real projects from 0.0.42 and 0.0.44 following [the upgrade matrix](testing.md#daw-upgrade-matrix). Record OS, host, format, source version, candidate commit and results.
- [ ] Check Standalone resume, both startup choices, MIDI and IAC transfers, two missing cards, and separate Direct outputs. Document outstanding platform limitations.
- [ ] Review the release notes, support links and licence notices. Obtain publication approval.

### Earlier evidence

The following results describe previous releases. They do not replace testing the candidate.

## Revised 0.0.42 candidate

Local tests were reported successful before the revised installer run. The universal macOS build passed all 15 automated tests. Confirm the exact build revision when recording further installer and DAW results. These checks do not establish clean Windows or Intel Mac installation.

## First 0.0.42 installer run

[Run 50305872126](https://github.com/rjburrows/U220-Emulator/actions/runs/50305872126) at `a968736` passed the macOS and Windows jobs and collected both platforms. For the revised candidate, compare the **Tools** build revision with the start of the source commit in `Build-info.json`. Check both Config layouts (Standalone launch policy and plug-in host recall), and verify the Windows checksum file on macOS.

## Previous build evidence

The [installer run](https://github.com/rjburrows/U220-Emulator/actions/runs/50096081195) built commit `a5e6fc7`. The macOS and Windows jobs and combined checksum check passed. Independent checks matched the archive digest, both installers, both manual ZIPs and the two source snapshots. The Mac package check covered 93 files, four components and three universal signatures. The Windows ZIP check covered 83 files. The installed Mac build record matched the commit.

This record predates the documentation refresh. Rebuild before distributing revised guides. Windows installer extraction and clean-machine host acceptance remain separate checks.

## Earlier preparation

The following checks began on 15 December at `d802edb`. Later builds include executable changes.

| Phase | Evidence |
|---|---|
| 1. Terminology | [README](../README.md) uses the D-20 experimental test build wording and a ROM-free render from the U-220 editor. The host program name is U-220 Emulator. Existing identifiers and legacy state tag remain compatible. |
| 2. Attribution | [Licenses](licensing.md), [source register](upstream.md) and pinned dependency notices. Original imported headers and notices are preserved. |
| 3. Instructions | [Installation](installation.md), [playing](user-guide.md), [SysEx](sysex-input.md), [defaults](session-persistence.md), [history](history.md) and [limitations](known-limitations.md). |
| 4. Repository | Reviewed tracked paths, history, candidate files, author metadata, notice hashes, historical imports and Git exclusions. A Windows path in an inherited CPU comment belongs to upstream provenance. The audit pins each reviewed editor image by path and digest. |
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
2. Validate the installed [Windows payload](packaging.md), then review hosted builds, architecture coverage, checksums, signing disclosure and installation on clean machines. Intel and Windows are unverified.
3. Run [manual acceptance](development-plan.txt) in Logic Pro and a VST3 DAW. Cover fresh insertion, paused clicks, project recall, multi-output routing, real IAC and physical MIDI, both card slots, factory banks and rhythm voice sharing. Retest all firmware revisions. Record performance at practical buffer sizes.
4. Review open issues and known limitations. Choose the release number and obtain explicit approval before publication.

## GitHub publication checks

- Before changing visibility, review the exact release commit, author metadata, tracked media, Git history and Actions logs and artifacts. Confirm the two issue templates are on the default branch.
- Once public, enable [private vulnerability reporting](https://docs.github.com/en/code-security/how-tos/report-and-fix-vulnerabilities/configure-vulnerability-reporting/configure-for-a-repository). Confirm the reporting option is available to a non-maintainer before announcing the release.
- Verify the issue chooser, release links, installer filenames, source commit and checksums from a signed-out browser. Keep the experimental build marked as a pre-release.

## Universal macOS follow-up

The [universal preflight](packaging.md#universal-macos-preflight) used checkout `8db0aad` with no private test media. All three 0.0.41 bundles passed inventory, identity, library and minimum OS checks for arm64 and x86_64 targeting 11.0. Ad hoc signatures on temporary copies verified. Six public tests passed natively on Apple Silicon. A one-off diagnostic also ran six tests under Rosetta. Translation is outside the release requirements. Two private CTest cases skipped as expected. The translated editor run logged macOS view-bridge connection errors but returned success. Repeat in a real DAW.

The direct AU factory probe initialized three outputs and closed on both slices. The VST3 test host enabled Direct 2. Native Intel hardware, macOS 11 runtime, Windows and signing for distribution remain outstanding.

## Local installer acceptance — 15 December 2026

The user confirmed the macOS installation from commit `8b4da84`. The system-wide app, AU and VST3 report 0.0.41. All three contain both architectures and passed strict signature verification. No duplicates were found at the corresponding user paths. The installed build record matches the local preview commit. See the [draft notes](preview-notes.md).

Retest freshly generated packages before publication. The installed preview has some links to third-party notices that require opening the matching source ZIP. Subsequent packaging includes those files directly. This review covers the notice inventory and source provenance. Platform-specific distribution terms and dependency source availability still require a final check.
