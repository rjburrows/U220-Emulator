# PCM cards

The two slots accept optional PCM card images. The internal wave images for libraries 08 and 09 remain required even with both slots empty.

Both slot menus are available as soon as Config opens. During startup, **Loading...** changes to the card name or **Empty** automatically. If you opened a slot menu during loading, reopen that menu once the instrument is ready to insert or remove a card.

## Image formats

Use a raw `.bin` or `.rom` file. Roland cards are 512 KiB. Only the identified 128 KiB Musitronics Akkordeon dump is accepted at the smaller size. Extract ZIP archives first. The loader checks the standard layout first, then tries reversing address bits A8 through A15 within each 64 KiB bank. It accepts only recognized card images. Conversion happens in memory and leaves the original file unchanged.

**Tools → Diagnostics** shows the detected layout for each assigned slot. Both layouts give the same card fingerprint, so inserting another copy in a different slot counts as a duplicate. Keep the selected file at its original location for session recall.

## Move a card or change computers

Projects store the location, library number and checksum of each card. Keep your own copies of the images. A path from the other platform can be retained even when the file is unavailable.

1. Open a copy of the project. If necessary, use **Config → ROM folder** to locate the same firmware and sound ROMs.
2. Click the missing slot in **Config**, or open its front-panel menu. Choose **Locate saved PCM card...** and select the local .bin or .rom file. A renamed image or another supported layout of the same card is fine.
3. A mismatch leaves the existing reference intact. Choose **Replace PCM card** only if you intend to substitute another library. Repeat for the second slot if needed.
4. Check the sounds and save the copy to keep the new locations. Older builds may reject paths from another operating system. Relink every missing card before moving back to one of those builds.

## Supported libraries

The 15 SN-U110 cards use Tone Media 01 through 15. Four additional cards use these firmware numbers.

| Library | Tone Media | Test file stem |
| --- | --- | --- |
| SN-SPLA-01 Sound Elements Vol. 1 | 01 | `sn-spla-01` |
| Musitronics Akkordeon | 25 | `musitronics_akkordeon` |
| SN-MV30-02 Orchestral | 30 | `sn-mv30-02` |
| SN-MV30-01 Rhythm Section | 31 | `sn-mv30-01` |

SN-SPLA-01 and SN-U110-01 share Tone Media 01. Replace the card in the same slot or remove it first. Trying to mount both leaves the original assignment unchanged. If a saved configuration contains both, the lowest numbered slot wins. Check your patch after swapping these libraries because the same tone number selects different sounds.

The emulator mirrors the verified Akkordeon dump across the card address space. Sample playback passed in software. Physical hardware equivalence remains unverified.

## Insert or remove a card

1. Use **Config → PCM cards** or right-click a slot. Choose **Insert PCM card** and select an authorized raw `.bin` or `.rom` dump. The emulator checks its contents.
2. Confirm the library on the slot. Choose **EDIT → Timbre → Tone** and select the medium and tone. Play the assigned part, then [write the timbre and patch](user-guide.md#editing-and-writing-a-patch).
3. To change cards, insert another image into the occupied slot. Use **Remove PCM card** to eject it. Remove the original assignment before moving the same image to another slot.

## Recovery

Projects, sessions and defaults remember paths and fingerprints. Keep the images separately. If a card moves, select the matching image in the same slot and check affected parts before saving. The other valid slot remains usable. Recognition does not establish complete hardware compatibility.

[Config and defaults](startup-defaults.md) · [Troubleshooting](troubleshooting.md)


## Optional library test

Set `U220_TEST_ROM_DIR` and `U220_TEST_CARD_DIR` when configuring CMake with testing enabled. Supply paired files named `sn-u110-01.bin` and `sn-u110-01.rom` through number 15, one in each layout. Include both extensions for the four file stems listed above. Run `ctest -R card_library` in the build directory. The test checks both layouts, saved fingerprints, simultaneous cards, sample playback and removal. It samples one tone per library and does not establish complete hardware equivalence.
