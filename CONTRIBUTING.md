# Contributing to U-220 Emulator

For a functional bug, give the version or commit, macOS version, CPU, host and host version, plug-in format, firmware revision, sample rate, buffer size, output layout and shortest reproduction. Include expected and observed behavior. State whether the project was new or restored. For SysEx include routing, device ID, pacing, counts and the operation that failed. Redact paths and device names from Tools diagnostics.

Use original synthetic examples. Never submit ROMs, card dumps, factory SysEx, personal MIDI recordings, saved states, DAW projects, credentials, manuals or unredacted diagnostic archives. Report sensitive issues through [Security](SECURITY.md).

For changes, keep the scope focused, describe evidence and limitations, and add a regression test that can run without private media whenever possible. Run the [public checks](docs/testing.md). Identify optional checks you could not run. Distinguish simulated input, physical equipment and host tests.

Keep firmware behavior native. Avoid patches to ROMs, guessed RAM writes, invented hardware responses and blocking work on the audio thread. Preserve plug-in IDs, saved-state compatibility and earlier author notices. Document upstream modifications and licensing. Keep JUCE overlays in this project. Submit only material you are authorized to contribute under the applicable licenses.
