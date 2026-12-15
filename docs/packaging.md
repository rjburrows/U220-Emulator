# Distribution preparation

No installers, hosted jobs or public downloads are provided by this source preview. [Local build](testing.md) and [manual installation](installation.md) are available.

Before packaging, select a reviewed commit, verify a fresh complete clone, run the source audit and repeat public tests without private media. Record the commit, platform, architectures, deployment target, compiler, JUCE revision, CMake options and file checksums. Verify output independently of installed copies. A successful rebuild establishes a working recipe. Binary identity requires a separate comparison.

For each platform, allow only intended executables and resources, instructions, build metadata, license notices and matching source. Include the [license register](licensing.md), applicable original license texts and local build transformations. Confirm corresponding source availability for the actual dependencies. Exclude test media, user settings, captures, private logs, DAW data and personal paths. Review the final extracted contents, verify signatures and test install, update and removal on clean machines.

Universal macOS, Windows x64, installer production, distribution archive auditing, signing policy and GitHub Actions belong to subsequent release work. Do not present a locally signed bundle as a notarized download.
