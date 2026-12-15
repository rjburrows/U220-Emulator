# Distribution preparation

The public repository name is `U220-Emulator`. Preserve that capitalization in release links and clone instructions.

No installers, hosted jobs or public downloads are provided by this source preview. [Local build](testing.md) and [manual installation](installation.md) are available.

Before packaging, select a reviewed commit, verify a fresh complete clone, run the source audit and repeat public tests without private media. Record the commit, platform, architectures, deployment target, compiler, JUCE revision, CMake options and file checksums. Verify output independently of installed copies. A successful rebuild establishes a working recipe. Binary identity requires a separate comparison.

For each platform, allow only intended executables and resources, instructions, build metadata, license notices and matching source. Include the [license register](licensing.md), applicable original license texts and local build transformations. Confirm corresponding source availability for the actual dependencies. Exclude test media, user settings, captures, private logs, DAW data and personal paths. Review the final extracted contents, verify signatures and test install, update and removal on clean machines.

Windows x64, installer production, distribution archive auditing, signing policy and GitHub Actions belong to subsequent release work. Do not present a locally signed bundle as a notarized download.

## Universal macOS preflight

Use an empty external build directory and the JUCE source described in [testing](testing.md). This follows the D-20 deployment target. No install step is needed.

```sh
B="$(mktemp -d)"
cmake -S . -B "$B" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' \
  -DU220_BUILD_PLUGIN=ON -DU220_JUCE_SOURCE_DIR="$JUCE"
cmake --build "$B" --parallel 4
ctest --test-dir "$B" --output-on-failure
python3 -B tests/macos_preview.py
python3 tools/check_macos_preview.py "$B" > "$B/preflight.json"
```

The last command checks the three Release bundles, including their file lists, plug-in identities, architecture slices, linked libraries and deployment targets. It signs temporary copies ad hoc and verifies both slices. It leaves the originals and installed products untouched. The JSON records SHA-256 hashes of original files. Generate fresh distribution checksums after final signing and packaging.

On Apple Silicon with Rosetta, repeat the public tests from the build directory using the Intel slice.

```sh
(
  set -e
  cd "$B"
  for test in u220_tests u220_mixer_tests u220_word_bus_tests u220_snapshot_mailbox_tests; do
    arch -x86_64 "./$test"
  done
  arch -x86_64 ./plugin/u220_shell_test
  arch -x86_64 ./plugin/u220_shell_test --hosted-click
)
```

Record translated results separately. Check actual OS compatibility on the oldest supported system and repeat on Intel hardware before advertising support.
