# Known limitations

- **Platform.** The macOS build is universal. Installation was confirmed on Apple Silicon. The PKG is unsigned and unnotarized. Windows automated builds passed. Native Intel hardware, macOS 11 runtime, Windows DAW use and in-place upgrades still need validation. All formats use the same engine, but host MIDI and bus behavior vary.
- **Hardware fidelity.** Firmware execution and automated tests do not establish exact hardware timing, analog output, effects or service-test equivalence. Report patch, routing and effect parameters for sound differences.
- **Polyphony.** Layered sounds and rhythm share finite voices. Check reservations and rhythm setup before comparing banks. No claim of complete hardware parity is made.
- **Content.** Blank startup initializes Acoust Piano. The app has no bundled factory bank. Expansion support requires a recognized raw image. The card catalogue is wider than the set tested on physical media.
- **State.** The emulator preserves sound memory and references to external media. It does not resume sounding notes or the exact panel editing position. Earlier 0.0.41 builds cannot read newly saved defaults.
- **Performance.** Sequential eight-instance tests missed deadlines at 32 and 64 samples. Start with a larger buffer, measure your project and freeze tracks when needed. [Measured results](timing-041.txt) do not predict a safe Logic track count.
- **SysEx.** Incomplete transfers can leave partial data. A quiet interval cannot identify the end of a recording with long gaps. Confirm the final sound before saving. Physical MIDI and live Logic IAC acceptance remain separate from the automated checks.
