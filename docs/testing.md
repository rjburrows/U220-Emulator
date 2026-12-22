# Building and testing 0.0.44

Start with a complete local clone of the commit under review and an empty build directory. Keep test media outside the checkout. These commands assume the repository root. Use CMake 3.22 or later, a C++17 compiler for the core, C++20 for the JUCE integration and Python 3.9 or later for the audit. The macOS build also needs Xcode command line tools. The macOS release target is universal (arm64 and x86_64). Run tests natively on each available Mac.

## Offline source audit

Run `python3 tools/audit_source.py` from a full clone. Review `git status --short --ignored` and `git diff --check` separately. The audit checks reachable Git trees, current tracked and nonignored files, known text patterns, reviewed notice and vendor hashes, and the reviewed panel and settings screenshots. It cannot detect every encoded asset, validate rights or examine files outside the checkout. Check each staged change before publishing. Avoid uploading build or working directories.

## Public core tests

```sh
cmake -S . -B build/core -DCMAKE_BUILD_TYPE=Release -DU220_BUILD_PLUGIN=OFF
cmake --build build/core --parallel 4
ctest --test-dir build/core --output-on-failure
```

The CPU, mixer, word bus and snapshot mailbox use synthetic inputs. Two additional native tests skip without private ROMs. A skip is not a hardware pass.

## Build all three formats

Use the external [JUCE 8.0.15 source](https://github.com/juce-framework/JUCE/tree/91ad83ae34a81e0833b1a2b0866f54846370ae53) pinned in [the baseline](../references/juce-baseline.json). Use the exact commit and a persistent path. Check `git -C "$JUCE" rev-parse HEAD` for a Git checkout. CMake checks the version and required source patterns, not the full dependency tree. Use a fresh build directory if the dependency moves.

```sh
JUCE="/absolute/path/to/JUCE"
cmake -S . -B build/juce -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' -DU220_BUILD_PLUGIN=ON \
  -DU220_JUCE_SOURCE_DIR="$JUCE"
cmake --build build/juce --parallel 4
ctest --test-dir build/juce --output-on-failure
```

This builds Standalone, AU and VST3 together. Run in a graphical macOS session for editor and embedded mouse checks. The synthetic shell covers legacy state decoding, malformed input, default compatibility, concurrent card sharing, editor controls and SysEx queues. The hosted mouse check exercises native events in a test host. To render the unloaded editor into a new file, run `build/juce/plugin/u220_shell_test "$PWD/build/panel.png"`.

## Optional private integration

```sh
cmake -S . -B build/juce -DU220_TEST_ROM_DIR="/absolute/path/to/roms" \
  -DU220_TEST_FIRMWARE_102_ONLY=ON \
  -DU220_TEST_SYSEX_MIDI="/absolute/path/to/recording.mid"
cmake --build build/juce --parallel 4
ctest --test-dir build/juce --output-on-failure
```

The recorded test expects a track named `Roland U-220-Bulk` with ten valid U-220 DT1 messages in the reference layout. Omit the MIDI option if unavailable. Clear its cached value with `-DU220_TEST_SYSEX_MIDI=`. Recorded tests compare the simulated AU input with isolated firmware readback under both pacing choices. This does not run Logic or physical IAC routing. Use a separate fresh tree for ROM-free checks.

With all firmware revisions supplied, set `U220_TEST_FIRMWARE_102_ONLY=OFF`. The host integration cases still use firmware 1.02. [Factory tests](factory-and-performance.txt) require a separate full bank. [Host tests](hosted-mouse.md) and [timing measurements](timing-041.txt) are distinct.

## Sanitizers

```sh
cmake -S . -B build/sanitized -DCMAKE_BUILD_TYPE=Debug -DU220_ENABLE_SANITIZERS=ON
cmake --build build/sanitized --parallel 4
ASAN_OPTIONS=halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  ctest --test-dir build/sanitized --output-on-failure
```

To include the native engine, set the same ROM options at configure time. For the processor harness use a separate build with JUCE and sanitizers enabled. Build `u220_shell_test` and run `ctest -R '^u220_(shell|hosted_click)$'` in that build directory. Do not distribute instrumented binaries. Sanitizer checks cover executed paths only.

[Manual acceptance and remaining release work](release-readiness.md)

## Source archive check

Run from a complete, clean checkout. The ZIP here is a local test of the Git source export only. Use a fresh output path outside the repository.

```sh
python3 -B tests/source_audit.py
scratch=$(mktemp -d)
git archive --format=zip -o "$scratch/source.zip" HEAD
python3 tools/audit_source.py --source-zip "$scratch/source.zip"
```

The check compares every source file with HEAD and rejects extra files, links, duplicate entries, missing content and altered bytes. It does not validate installer formats. Check those separately when packaging is implemented.

## Multi-instance and media regressions

The firmware-backed idle handoff test boots eight independent processors and resumes them together three times at 48 kHz with 64-frame buffers. It checks that each stays loaded, produces finite output and reports no engine fault. It then exercises the suspended panel and SysEx path. The separate timing harness deliberately calls instances sequentially so that its combined playback durations can be compared with earlier measurements.

For a shorter timing run use `u220_shell_test --handoff-timing "$ROM_FOLDER"` with the firmware 1.02 folder. Collect old and new results on the same quiet machine. Avoid running tests or builds concurrently. Compare lock wait, restart and playback separately. Scheduling outliers matter at small buffers. These measurements cannot establish a safe DAW track count.

The ROM-free shell case exercises Unicode paths, missing and invalid preferences, skipped oversized files, strict required-file checks, PCM load diagnostics, status revisions and raw card buffer release. The native engine test exercises mounted card reuse and slot changes when matching images are available. The SysEx tests cover output reselection during driver calls and partial-frame rejection across generations.

### Suspended processing and MIDI pressure

Run `u220_shell_test --timing-matrix "$ROM_FOLDER"` on the same machine before and after changing the idle scheduler. The extended run measures 1, 4, 8 and 16 instances with 32, 64, 128 and 256 sample buffers. Compare the maximum and 99th percentile lock waits, restart times and playback times against the buffer deadline.

On macOS and other POSIX systems the matrix also samples process CPU time in four 1.5 second windows at 48 kHz with a 64 sample buffer. These cover quiet suspension, a panel tap, audition MIDI and the period after the audition tail. The percentage is the total across all threads and instances, with 100% representing one core. Windows omits this measurement because MSVC clock() measures elapsed time.

The paused-panel test checks display updates, rejected short MIDI messages and a SysEx request queued behind a nearly full UART during audition and host MIDI. Startup recovery checks rate changes during the settling countdown. The CPU test checks that JNC branches after both clear instructions. The firmware 1.02 native tests cover patch and six-part timbre writes and exchanges, including cancellation examples.

### Session soak

Run `u220_shell_test --session-soak "$ROM_FOLDER"` with 1.02 and the standard SN-U110-08 wave image filename. This optional test keeps one processor alive for 32 restores or firmware reloads, alternating slots through 64 card operations and editor lifetimes. On macOS it reports resident memory every eight cycles and fails if growth after warm-up exceeds 64 MiB. It detects large retained allocations. A passing run cannot rule out small leaks.

## DAW upgrade matrix

Use disposable copies on a test machine. Never save over an original project during these checks. Record each source version separately.

| Host | 0.0.42 → candidate | 0.0.44 → candidate |
|---|---|---|
| Logic Pro on macOS, AU | Pending | Pending |
| macOS VST3 DAW | Pending | Pending |
| Windows x64 VST3 DAW | Pending | Pending |

1. In the earlier build, create two tracks with different patches, a written edit and different volumes. Assign cards to both slots, enable Direct 1 on one track and Direct 2 on the other, and record the routing and MIDI channels.
2. Close the host, upgrade all installed formats together and reopen a duplicate project. Verify instance identity, patch and timbre names, card numbers, volume and per-output audio. Test MIDI while stopped and playing. Close and reopen the editor.
3. Save under a new name, quit, reopen and compare again. Repeat with the media folder moved. Save a copy while unresolved, restore the matching firmware and locate the cards by checksum. Try an incorrect image before the correct one.
4. On a separate copy test a live transfer through one input route, an interrupted transfer and a successful replay. Check the sound before saving. Separately verify that a cancelled Standalone file transfer leaves its previous resume intact.
5. Test restoring a Standalone file on the other OS when available. Confirm relocated paths persist on the next save. Host-specific project and routing formats are separate from instrument data.

## Repeatable performance and stability checks

The optional `u220_card_relink` and `u220_session_soak` tests register when the two standard wave 4 and wave 5 images are present under `U220_TEST_ROM_DIR`. The soak also submits 32 firmware SysEx requests and opens eight independent processors. Run longer checks with `ctest --test-dir build/juce -R '^u220_session_soak$' --repeat until-fail:10 --no-tests=error --output-on-failure`.

Use the same release compiler flags, machine, JUCE revision, firmware 1.02 and [single-bank test input](factory-and-performance.txt) for each comparison. Add the identical benchmark harness to a disposable historical checkout when it predates the harness. Run sequentially on an idle machine. Alternate order, repeat at least three times and keep raw reports outside the source tree.

```sh
"$TEST_BINARY" --release-benchmark "$ROM_FOLDER" "$FACTORY_SYX" > "$REPORT"
python3 -B tools/compare_benchmark.py --before old1.csv old2.csv old3.csv --after new1.csv new2.csv new3.csv
```

The comparison requires 68 matching cases and checks block counts and audio peaks. It flags CPU increases above 10%, resident growth above 8 MiB or new late blocks for investigation. These are review thresholds, not real-time guarantees. CPU time sums threads on macOS. MSVC clock measures elapsed time, and resident bytes are reported only on macOS. An editor exists during the editor case without a real window compositor. Run `--factory-102` with the same two inputs for separate P-38 feedback, flanger and short-delay decay tests.
