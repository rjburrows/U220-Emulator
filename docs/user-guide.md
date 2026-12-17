# Playing the U-220

## Front panel

Select a firmware folder in Config. The display shows the current patch and part settings. Audition plays C4. VALUE changes the current selection. In patch play, select stored patches with VALUE or send a program change on the configured control channel (normally 16). Use Data → Write → Patch to keep edits in a slot before changing patches.

Command-click MARK or JUMP to hold it. Click the second key normally. Command-click the highlighted key again to release it, or Command-click the other modifier to switch. Only one modifier can latch. JUMP plus VALUE + opens ROM Play. Config → Zoom adjusts the display in 25% steps from 75% to 250%.

## Parts and effects

Assign MIDI receive channels to six melodic parts and rhythm. To diagnose notes dropping out, isolate rhythm, check layered parts and review voice reservations with the same bank loaded. A partial performance dump can depend on timbres or rhythm data already in memory.

Enable Chorus and Reverb under Edit → Setup → Effect. Set part routing under Edit → Patch → Part → Output. Enable Direct 1 or Direct 2 in a multi-output host for separate stereo feeds. Disabled pairs fold into Mix. The master trim controls Mix. These are three stereo pairs, so parts sharing a pair also share its host output.

## Optional PCM cards

Click or right-click either slot, or use Config → PCM cards. Choose **Insert PCM card** and select a recognized 512 KiB raw SN-U110 image. Choose **Remove PCM card** to eject. Duplicate assignments are rejected. In Edit → Timbre → Tone, select the medium and tone. Write the timbre before changing it. Projects store paths and fingerprints. Reinsert the matching image if a slot becomes unavailable.

## Troubleshooting

| Symptom | Check |
|---|---|
| No firmware listed | Check the [ROM table](installation.md#required-roms), extension, byte length, duplicates and access to the selected folder. |
| Only Acoust Piano | Blank initialization is expected. Load your own bank and prepare a [default](session-persistence.md). |
| MIDI activity but silence | Check receive channel, timbre, missing card, part level and host outputs. Try Audition on initialized memory in a new instance. |
| Dump received but no change | Check [SysEx routing](sysex-input.md), device ID and receive settings. Confirm the target patch or request readback. |
| Save disabled | Let the sender finish and stop sending MIDI. Wait for the processing indicator to clear. |
| Audio stopped | Inspect Tools, save your project and try Warm boot. Cold boot initializes blank memory. |
| Dropouts after transport restart | Increase the buffer and reduce active instances. Report the host and buffer details. |

### Troubleshooting media after a restore

If Config asks you to select the ROM folder again, check whether the saved settings were malformed or unreadable. Re-select the folder after restoring access. A skipped unrelated file in Config does not prevent a verified ROM set from loading. Incorrect files using a required ROM filename and duplicate matching dumps still prevent loading.

A saved PCM card can remain assigned to a slot while its file is missing or invalid. Inspect the slot in Config, restore the expected file or select the correct image, then check the affected parts. A valid second card can still be used. Slot errors are temporary and are not stored in your project.
