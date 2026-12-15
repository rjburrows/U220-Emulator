# Copyright and licenses

U-220 Emulator is an independent project from MIDI Vintage. This experimental test build is intended for personal exploration and demonstration. That description places no additional restrictions on rights granted by the software licenses.

Roland Corporation and the respective rights holders retain rights in the original instrument, firmware, PCM recordings, card libraries, factory sound data, branding and documentation. Roland, U-220, U-110, SN-U110 and RS-PCM identify the equipment and technology. Roland Corporation has no affiliation with this project and has neither endorsed nor sponsored it.

Supply compatible dumps you are authorized to use. This project does not include or fetch Roland ROM images, card data, factory dumps or original manuals. Filenames and checksums identify supported images. Keep personal sound memory and DAW sessions out of contributions.

## Software and credits

| Component | Terms and credit |
|---|---|
| U-220 Emulator | Project code uses [GNU AGPLv3](../LICENSE). Contributors retain credit for their contributions. D-20 and U-110 code provided the shared foundation. |
| JUCE 8.0.15 | The project uses the [AGPLv3 option](https://github.com/juce-framework/JUCE/blob/91ad83ae34a81e0833b1a2b0866f54846370ae53/LICENSE.md). See the [local license copy](../notices/juce-8.0.15/JUCE.txt) and [integration changes](upstream.md). |
| Di-111 / MAME MCS-96 | Di-111 is AGPLv3. Olivier Galibert's MAME processor work retains [BSD-3-Clause terms](../third_party/mcs96/MAME-BSD-3-Clause.txt) and the [import notice](../third_party/mcs96/NOTICE.md). |
| 88emu LP | The Usual Suspects, [GPLv3](../third_party/88emu-lp/LICENSE.md). [Original notice](../third_party/88emu-lp/NOTICE.md) acknowledges ValleyBell, InfoSecDJ and NukeYKT. |
| 88emu RCC | The Usual Suspects, [GPLv3](../third_party/88emu-rcc/LICENSE.md). See the [RCC notice](../third_party/88emu-rcc/NOTICE.md) for local changes. |
| IC25 reference | Helge Thorsten Kautz, [BSD-3-Clause](../third_party/ostrich220/BSD-3-Clause.txt). [Reference notice](../third_party/ostrich220/NOTICE.txt). |
| PCM catalogue | MAME's [u110_card.xml](https://github.com/mamedev/mame/blob/master/hash/u110_card.xml) identifies the catalogue metadata as CC0-1.0. Card samples remain separate. |
| AudioUnitSDK | Apple, [Apache 2.0](../notices/juce-8.0.15/AudioUnitSDK.txt). |
| VST3 SDK | Steinberg Media Technologies GmbH, [MIT](../notices/juce-8.0.15/VST3.txt). |

The [JUCE notices directory](../notices/juce-8.0.15) also records codec, graphics, text and LV2 notices. [Source paths and checksums](../notices/juce-8.0.15/sources.json) identify these upstream files. References inside the copied JUCE license are relative to the original JUCE checkout.

## Distribution checklist

Preserve original copyright and license notices and identify local changes. For a binary release, record the exact source commit and toolchain, include matching project source, build recipes and applicable notices, and make the corresponding source available alongside the binaries. Include or provide equivalent access to the exact dependency sources needed to rebuild. Verify the actual linked components and terms for each platform before distributing. A link to an upstream project alone is insufficient as a release checklist.

[Source register](upstream.md) · [Third-party history](../THIRD_PARTY.md) · [Build instructions](testing.md)
