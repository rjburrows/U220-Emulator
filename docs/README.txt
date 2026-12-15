U-220 documentation

The three emulators run original Roland firmware using ROMs supplied by the user. The firmware handles instrument operations such as panel edits and MIDI messages. Each project's host adapter connects its emulated instrument to the editor, audio outputs and host session. The sound hardware differs by model.

The U-220 combines native PCM voices with IC25 mixing and effects. Part assignments feed Mix and two optional stereo Direct pairs. Host sessions retain sound SRAM and the selected patch.

Start with ../README.md, installation.md and user-guide.md.
See licensing.md, upstream.md, testing.md and release-readiness.md for source
and preview status. Historical notes below describe their original revisions.

Using the instrument

- Native SysEx and editor zoom (native-sysex-and-zoom.txt)
- U220 sound memory and patch selection — 0.0.3 (sound-memory-003.txt)

How the emulator works

- Processor ownership, timing and failure recovery (threading.txt)
- Native mix pilot 0.0.2 (native-mix-002.txt)

Validation and development

Public tests use synthetic inputs. ROM-backed checks exercise the firmware. Host and physical-hardware observations apply to the versions and setups recorded in each report.

- Release-candidate checklist and bring-up history (development-plan.txt)
- U-220 factory SysEx and initial performance validation (factory-and-performance.txt)
- Local processor timing for 0.0.41 (timing-041.txt)
