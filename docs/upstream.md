# Source register

| Source | Revision and local treatment |
|---|---|
| [JUCE](https://github.com/juce-framework/JUCE/tree/91ad83ae34a81e0833b1a2b0866f54846370ae53) | 8.0.15, [baseline](../references/juce-baseline.json). External dependency. [Hosted mouse](../cmake/HostedMouse.cmake) and [standalone file](../cmake/StandaloneStateFile.cmake) overlays generate local build files. The original tree stays unchanged. |
| D-20 and U-110 | [Historical import hashes](../references/reuse.json), [panel and sound references](../references/u110-reuse-003.json). Current ROM inspection, hashing, mailbox, panel and state handling include U-220 adaptations. Reference front-panel files are outside the build. |
| [Di-111](https://github.com/luginf/Di-111-synth/tree/72cb03e29a58181327355dd5d50b40a0b67f0bc8) | MCS-96 source inherited via D-20 and U-110. CMake generates ADC, arithmetic, dispatch, unaligned bus, MIDI timing and opcode changes in the build tree. |
| [Gearmulator LP](https://github.com/dsp56300/gearmulator/tree/be9d54a039f64fbedd4544cae0457b7bf95a715d/source/ronaldo/custom_chips/lp) | Imported voice engine. [Card mapping recipe](../cmake/LpCardWaveMap.cmake) changes backing data without resetting voice registers. |
| [Gearmulator RCC](https://github.com/dsp56300/gearmulator/tree/62f6a687af7f9b336d4df69e75fc688bccc35023/source/ronaldo/custom_chips/rcc) | Live IC25 effects path. The imported U-220 adaptation latches voice-31 destination addresses. [Voice arithmetic recipe](../cmake/RccVoiceProducts.cmake) operates on that pinned adaptation. |
| [IC25 reference](../references/ostrich220.json) | Kautz's BSD header supports offline probes and tests. The separate Ostrich220 framework was consulted for wiring and is outside the build. |
| [MAME catalogue](https://github.com/mamedev/mame/blob/master/hash/u110_card.xml) | Card names and CRC identities informed [card detection](../src/pcm_cards.cpp). No card audio is present. |

The inherited CPU notice links to `boot-timer1-mapping.md` and `panel-and-battery-mapping.md` in the original D-20 documentation. Those files are outside this project.

Historical notices may refer to earlier instruments, paths and experiments. Preserve them as received. In particular, the D-20 timer documentation links in the CPU notice refer to the originating D-20 project. The LP notice describes an earlier U-110 experiment. See [current licensing](licensing.md) and [engine ownership](threading.txt) for this build.
