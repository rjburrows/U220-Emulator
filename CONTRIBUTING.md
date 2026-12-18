# Contributing to U-220 Emulator

## Bugs and suggestions

Try [troubleshooting](docs/troubleshooting.md) and check [known limitations](docs/known-limitations.md). Search existing issues before [opening a report](https://github.com/rjburrows/U220-Emulator/issues/new/choose).

- **Bug report** — Give the shortest reproduction, expected and actual results, version, firmware, operating system, CPU and host. Say whether the instance was new or restored. For audio include format, routing, sample rate and buffer size. For SysEx include routing, device ID, pacing and counters.
- **Feature request** — Describe your workflow, what would improve it and how you would verify the result.
- **Security concern** — Follow [private reporting guidance](SECURITY.md). Keep technical details out of issues and pull requests.

Use **Tools → Copy diagnostics** before restarting if relevant. Remove names, file paths and device identifiers before sharing excerpts. Use synthetic examples. Keep ROMs, card images, dumps, personal recordings, saved memory, projects, credentials and original manuals private.

## Code and documentation changes

For changes, keep the scope focused, describe evidence and limitations, and add a regression test that can run without private media whenever possible. Run the [public checks](docs/testing.md). Identify optional checks you could not run. Distinguish simulated input, physical equipment and host tests.

Keep firmware behavior native. Avoid patches to ROMs, guessed RAM writes, invented hardware responses and blocking work on the audio thread. Preserve plug-in IDs, saved-state compatibility and earlier author notices. Document upstream modifications and licensing. Keep JUCE overlays in this project. Submit only material you are authorized to contribute under the applicable licenses.
