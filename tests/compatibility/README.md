# Frozen U-220 inputs

These are synthetic test vectors, not playable sessions. Each file is standard Base64 with one final LF. The source audit pins the exact text digests. Tests only read these files.

The published tags checked were v0.0.42 (`6920418ec9d4551c6236cdca6375ff076cf51728`) and v0.0.44 (`7c7867c9d67ac1c8fd863bd7295580b84ce4f73e`). We built each tag's StateCodec and UserDefault writers separately on macOS with JUCE 8.0.15, then compared the raw output of each pair before encoding it for the repository. All nine pairs were identical. Windows path syntax was supplied to the same writers. These are not captures from Windows or a DAW.

| File stem | Inputs and expectations |
|---|---|
| empty | Schema 2, no folder, firmware 1.02, gain 0.75, no memory |
| bank100, bank101, bank102 | Schema 2, firmware 1.00, 1.01, 1.02 respectively, synthetic missing folder /U220-Missing |
| manual | Same as bank102 with save time 1700000000123 ms since the Unix epoch |
| filter | The manual bytes wrapped by JUCE MemoryBlock::toBase64Encoding for filterState |
| default | Enabled User Default with manual memory and timestamp, empty folder and U22D v1 checksum |
| mac, win | Schema 3, firmware 1.02, empty ROM folder, two unavailable cards under /U220-Missing/ or Z:/U220-Missing/ |

All populated states use gain 0.375 and exactly 32,768 bytes. Byte i is (11 × i + 7) modulo 256, starting at zero. Card 8 uses one.bin and 64 lowercase a digits. Card 9 uses two.rom and 64 lowercase b digits. Only manual, filter and default carry a date. There are no ROMs, samples, captured banks or personal settings.

Schema 1 and the legacy mode-prefixed default are constructed controls, without a published writer sample. No separate public 0.0.43 tag was found. The test reads the native card path variant on each OS. For a future writer, add separately reviewed inputs from that release. Share fixtures only after comparing bytes. Never refresh expected results to fix a failing reader.
