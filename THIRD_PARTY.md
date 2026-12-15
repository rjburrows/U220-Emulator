# Third-party provenance

See [copyright and licenses](docs/licensing.md) and the [source register](docs/upstream.md).
The project uses GNU AGPLv3. Imported code retains its original terms.
The records in references/reuse.json describe the U-110 import snapshot.
The current src/hash.* and src/roms.* files are adaptations. Their retained
u110 namespace identifies their origins. The source audit checks today's
vendored files against references/vendor-sha256.json.

third_party/mcs96 retains the Di-111/MAME CPU interpreter, generated opcode tables,
original notices and BSD-3-Clause text. The Di-111 upstream import was commit
72cb03e29a58181327355dd5d50b40a0b67f0bc8. Its D20 peripheral extensions were
inherited through U110. Original copied files remain byte-identical.

CMake generates processor adaptations for ADC timing, indexed multiply,
divide, bounded dispatch, external word access, MIDI timing and opcode
decoding. The input files in third_party/mcs96 remain unchanged.
The current firmware and panel tests do not establish complete hardware
equivalence.

The U220 catalog, reset wrapper and shell
are new adaptations. references/FrontPanel.* preserves the U110 drawn-panel
reference; the shell adapts its colors, dimensions, cap style and LCD metrics.
The original U110 front-panel references retain historical includes and do not
compile as part of this project.

JUCE 8.0.15 is an external dependency, used under its AGPL option. JUCE and its
AudioUnitSDK/VST3SDK dependency notices must accompany binary redistribution.
The source build requires an external JUCE source checkout. The JUCE version and
commit are recorded in references/juce-baseline.json.
No Roland ROMs, decoded waves, manuals, photographs or user sound RAM are included.


Version 0.0.2 adds the unchanged GPL-v3 88emu LP reference copied from the U110
snapshot (third_party/88emu-lp, original license/NOTICE retained), an adapted
U110 LCD model and triple-buffer mailbox, and the BSD-3-Clause IC25 mixer header
by Helge Thorsten Kautz. Exact IC25 source/blob/hash is in references/ostrich220.json.
The U220 wiring was cross-checked against Ostrich220's BSD native-core source;
that framework/core and its approximate effects are not imported or compiled.
The separate generated CPU derivative in cmake/Mcs96Unaligned.cmake implements odd
external word accesses for the P8098, with dedicated synthetic regression tests.

Version 0.0.7 uses 88emu RCC for the active audio signal path. Its source and
original license are in third_party/88emu-rcc. The BSD IC25 mixer remains
available to the historical offline probes.

Version 0.0.8 adapts the U-110 settings overlay from plugin/SettingsOverlay.h
(source SHA-256 85ba4794b2f511e577b872c1db7f664deeba2588ba3265f7911d903fdd9f7a77).
The U-220 editor binds the overlay to its own ROM, restart and SysEx paths.

Version 0.0.30 adapts the U-110 card catalogue, slot menus and live LP backing
store change. The card catalogue uses the external SN-U110 identities from
MAME's hash/u110_card.xml. cmake/LpCardWaveMap.cmake generates the change from
pinned LP sources. The U-220 gate-array detection and two wave windows follow
the U-220 schematic and the independent native reference described above.

Version 0.0.41 keeps the pinned RCC sources intact. At configure time
cmake/RccVoiceProducts.cmake generates the shared sign extension for both
voice multiplier legs, preserving the 24-bit operand and signed 8-bit gain.
