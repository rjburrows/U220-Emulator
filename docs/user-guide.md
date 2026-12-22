# Playing the U-220

![U-220 front panel with Acoust Piano selected](images/u220-panel.png)

## First sound

1. [Install the emulator](installation.md). Open Standalone or insert the AU or VST3 on an instrument track.
2. Choose **Config → ROM folder**. Select [one program ROM and six wave ROMs](installation.md#rom-selection). Both optional card slots can stay empty.
3. Wait for **U220 Ready**. With initialized memory you should see **P-01 Acoust Piano**. Press **Audition** or play middle C on channel 1. A restored session can open on a different patch.
4. Try **VALUE ▲** and **VALUE ▼** in Play mode. Empty slots are expected before loading a bank. If the keyboard is silent, check [audio and MIDI](standalone.md).

For a keyboard, audio interface or saved session, follow [Standalone setup](standalone.md). A factory bank is separate from the firmware. [Load your own bank](midi-and-sysex.md) if the initialized sounds differ from what you expect.

## Using the front panel

**Config → Zoom** scales the editor from 75% to 250%.

| Control | What it does |
|---|---|
| EDIT and EXIT | Enter editing or back out of a menu. |
| DATA and ENTER | Open data operations or confirm the displayed choice. |
| CURSOR ◀ / ▶ | Move between pages or fields. |
| VALUE ▼ / ▲ | Change a selection or value. |
| PART / INST ◀ / ▶ | Select a part or rhythm instrument where applicable. |
| MIDI MESSAGE | Shows activity. Verify changes on the instrument. |
| VOLUME | Adjust Mix. Use the host faders for Direct 1 and Direct 2. |

Command-click **MARK** or **JUMP** on macOS, or Ctrl-click on Windows. Click the second key normally. Only one modifier can be held. Repeat the modified click to cancel or choose the other modifier to switch. Try **JUMP** with **VALUE ▲** for ROM Play.

## Editing and writing a patch

A tone supplies the recorded sound. A timbre sets how that tone plays. A patch combines parts that refer to timbres, so changing a shared timbre can affect several patches.

1. Back up the sounds you want to keep. Select a patch and use **EDIT → Patch → Part** to choose a part. Check its assigned timbre and change its level or pan. Listen before writing.
2. For a different source sound, use **EDIT → Timbre → Tone** to select the medium and tone. If saving a modified timbre, choose **DATA → Write → Timbre**. Verify the destination and make sure the part references the intended timbre.
3. Choose **DATA → Write → Patch**. Check the destination before confirming with **ENTER**. Return to Play and recall the patch to check it.

Write edits before switching patches. To preserve the instrument in a song, save the DAW project too. See [saving choices](standalone.md#save-a-session-or-bank).

## Six parts in one DAW instance

Route two MIDI tracks to the same plug-in on channels 1 and 2. Give two active melodic parts those receive channels and different timbres. Test each track alone. Use the same channel on two parts for a layer. Repeat with additional channels for up to six melodic parts.

The rhythm part has its own receive channel and setup. For example, set it to channel 10 and send the drum track there. Check the actual assignment after loading a bank. The control channel, normally 16, selects whole patches by Program Change.

If adding drums cuts off sustained chords, mute rhythm and replay the same bars. Check layered sounds, voice reservations and the rhythm setup referenced by the patch. A performance dump may omit that setup or the timbres it needs. Compare against a known complete bank in a separate instance before changing reservations.

## Recording separate outputs

Enable the multi-output instrument in the host. Assign parts under **EDIT → Patch → Part → Output**. Keep the melody on Mix, try bass on Direct 1 and route a third part to Direct 2. See the [Logic and VST3 walkthrough](host-multi-output.md).

## Effects and output routing

Enable the global switches under **EDIT → Setup → Effect**. Check the patch’s chorus and reverb settings and each part’s output assignment. For a first comparison, listen to one part in Mix while toggling each effect separately.

## PCM cards

Click or right-click a slot, or choose **Config → PCM cards**. Select **Insert PCM card** and choose a recognized raw image. For a missing assignment, choose **Locate saved PCM card...** instead. Select the medium and tone under **EDIT → Timbre → Tone**. See [card setup and recovery](pcm-cards.md).

## Moving sounds and saving your setup

- [Load a bank or send a dump](midi-and-sysex.md). Check the destination before saving.
- **Config → Save Current State as Default** prepares new instances for the selected revision. A saved DAW project keeps its own sound.
- Standalone normally resumes the previous session. See [startup and recovery](startup-defaults.md).
- **Warm boot** keeps sound memory. **Cold boot** initializes memory and can discard unsaved edits.

[Get help](troubleshooting.md) · [Preview notes](preview-notes.md) · [Documentation](README.md)
