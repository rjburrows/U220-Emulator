# Distribution preparation

The public repository name is `U220-Emulator`. Preserve that capitalization in release links and clone instructions.

A local preview PKG and manual ZIP were validated. The [GitHub workflow](https://github.com/rjburrows/U220-Emulator/actions/runs/50096081195) packaged both platforms at `a5e6fc7`. For internal testing, sign in and download **U220Emulator-installers** from a [successful workflow run](https://github.com/rjburrows/U220-Emulator/actions/workflows/package.yml). For public distribution, attach the verified files to the matching [release](https://github.com/rjburrows/U220-Emulator/releases). [Local build](testing.md) and [manual installation](installation.md) are available.

### Version policy

Development builds use the Git revision in Tools. Increment the CMake version for each public binary update. Reserve revision suffixes for repackaging unchanged binaries. Fetch all tags with `git fetch --tags` before local distribution builds. The installer command checks the checkout’s tags, including revision tags, and rejects a reused version. GitHub Actions checks out full history. Dry runs remain available for historical builds.

Before packaging, select a reviewed commit, verify a fresh complete clone, run the source audit and repeat public tests without private media. Record the commit, platform, architectures, deployment target, compiler, JUCE revision, CMake options and file checksums. Verify output independently of installed copies. A successful rebuild establishes a working recipe. Binary identity requires a separate comparison.

For each platform, allow only intended executables and resources, instructions, build metadata, license notices and matching source. Include the [license register](licensing.md), applicable original license texts and local build transformations. Confirm corresponding source availability for the actual dependencies. Exclude test media, user settings, captures, private logs, DAW data and personal paths. Review the final extracted contents, verify signatures and test install, update and removal on clean machines.

Windows compilation and automated tests passed. Validate the installed Windows payload, upgrades and real host behavior separately. Do not present a locally signed bundle as a notarized download.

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

Distribute one universal build per format. Use both native architectures in the installer host list (`arm64,x86_64`). Run tests in the host's native architecture. Check the oldest supported system and Intel hardware separately. No translation layer is required for the emulator.

## Manual release workflow

The [first 0.0.42 run](https://github.com/rjburrows/U220-Emulator/actions/runs/50305872126) passed both packaging jobs and the combined artifact check. New manifests use UTF-8 and LF on both platforms. Run `shasum -a 256 -c <manifest>` from the extracted downloads directory, substituting the actual manifest name.

The local workflow in `.github/workflows/package.yml` uses manual dispatch only. It has read-only repository permissions. The two jobs build macOS universal and Windows x64 with JUCE 8.0.15 pinned by commit. The collector verifies the four downloads against two SHA-256 manifests. Platform artifacts expire after seven days and the combined `U220Emulator-installers` artifact after fourteen days. There is no release upload or automatic publication.

From a clean full clone run `python3 -B tools/package_release.py --build "$B"` to stage and inspect a temporary payload. This dry run verifies the current source archive and existing binaries separately. It does not prove an existing build was compiled from HEAD. For distribution use a fresh build of that commit with a clean pinned JUCE Git checkout. The explicit `--installers` flag enables installer and manual ZIP creation under a new `packages` directory inside the build tree. Use Inno Setup 6.3 or later on Windows with ISCC.exe on PATH. Configure Visual Studio 2022 x64 with `U220_STATIC_MSVC_RUNTIME=ON`.

The expected stems are `U220Emulator-<version>-macOS-universal` and `U220Emulator-<version>-Windows-x64`. The Mac bundles receive ad hoc signatures for testing. Both installers are unsigned. Inspect the expanded files, confirm matching dependency sources, and test install, update, removal and host scanning before distribution. No ROMs or user sessions belong in these builds.

For offline preparation, pass `--juce-archive /path/to/source.tar.gz` to the packaging tool. The archive must match the exact digest recorded in `references/juce-baseline.json`. Every dependency file in the build tree is compared against that archive before packaging. Hosted builds use the pinned Git checkout.

Run `python3 -B tools/verify_macos_package.py "$B/packages"` on trusted local outputs from the current commit. This expands the PKG into temporary storage, checks its destinations, compares the installed files to the manual ZIP, verifies source and release checksums, and validates both architecture slices. It does not install anything.
