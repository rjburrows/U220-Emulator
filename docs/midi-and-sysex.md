# MIDI and SysEx

Back up your sounds before receiving a dump. The firmware applies messages in sequence. A stopped transfer can leave earlier changes in memory.

![SysEx input, output, pacing and capture](images/u220-sysex.png)

## Native SysEx

1. Check the U-220 receive switch and device ID against the sender. Use **SysEx → Load .syx** for a raw dump. Play a recorded `.mid` file through a sequencer.
2. For a physical or virtual connection, choose **SysEx MIDI In** and send the dump once. Leave **Safe incoming SysEx pacing** enabled at first. Keep performance MIDI on the instrument track or Standalone keyboard input.
3. Wait for the sender to finish and the input queue to drain. Recall the destination patch and play it. A patch may refer to timbres, card tones or a rhythm setup absent from a partial dump.
4. Once the sound is correct, [save a starting bank](startup-defaults.md) or save the project.

A file or capture can hold 128 KiB. Each frame is limited to 266 bytes including F0 and F7. Safe pacing allows 120 ms after Roland DT1 messages.

### Recover an interrupted transfer

Stop the sender. If the input reports an error, select **Reset input**. Reconnect the port if needed. Resetting clears the input queue but cannot reverse data already written by the firmware.

Standalone pauses automatic saving after a detected interruption, including malformed input or cancellation of an active file. Replay the complete transfer from the beginning or load a known good state. Check the destination patches, timbres and rhythm setup. Once the transfer has settled, choose **Config → Allow Automatic Save** and confirm only if the sound is correct. The normal launch preference still applies. If unsure, quit without approval and reopen the previous session with resume enabled.

The emulator cannot detect every missing message. A sender that stops between valid frames can look like a completed transfer. In a DAW, protect the original project and check the sound before saving. A warning about an incomplete outgoing capture is separate from incoming data.

### Save a firmware dump

1. Save any earlier capture, then select **Clear capture**. Leave **SysEx MIDI Out** at **None** for file capture alone.
2. Start a bulk dump from the U-220 **DATA** menu. Wait for the firmware to finish and the capture count to settle.
3. Use **Save .syx** to export the completed messages. If data was dropped, clear the capture and repeat the dump. Save it before closing the instance.

## Sending SysEx to the Logic Pro software instrument

Logic can display recorded SysEx events without forwarding them to an AU. Use a dedicated IAC bus to deliver those events directly to the emulator.

1. In **Audio MIDI Setup → Window → Show MIDI Studio**, open **IAC Driver**, enable **Device is online** and create **U220-IN**. Apply the change. See [Apple’s IAC setup guide](https://support.apple.com/guide/audio-midi-setup/ams1013/mac).
2. Place the dump on an **External MIDI** track. Set **MIDI Output** to **U220-IN**, **MIDI Input** to **Off** and **MIDI Out Channel** to **All**. Keep notes and controllers on the Software Instrument track.
3. In the U-220 AU, open **SysEx**. Select **U220-IN** under **SysEx MIDI In** and leave **SysEx MIDI Out** at **None** for one-way playback. Use **Refresh ports** if needed.
4. Start playback before the first message. Leave enough time for the transfer to finish before the first notes. Verify the result on the U-220.

Selecting a direct input makes the AU ignore host SysEx to avoid duplicate or incomplete messages. Choose **None** to receive host SysEx again. Direct ports stay selected while the instance is open, even if you close its editor. Reselect them after reopening the project.

## Connecting a patch editor

Choose a U-220-compatible editor and match device IDs. For a two-way connection use two ports. Send from the editor to **U220-IN** and select that as the instrument input. Send the instrument output to **U220-OUT** and listen there in the editor. Disable echo, stop any competing sequencer and request a single patch before attempting a bank. Specific third-party editors require testing.

The direct input takes priority over host SysEx in the AU only. In Standalone and VST3, keep a single active sender to avoid duplicates. File loading remains available.

## Reading the counters

- **Received** shows incoming traffic. A count of ten does not guarantee ten accepted writes.
- **Submitted** counts packets passed to the firmware input. Check the queue if it lags behind Received.
- **Sent** tracks outgoing messages. **Captured** measures data available for export.
- To confirm a change, play the intended patch or request its contents back.

On Windows use separate input and return ports from your physical interface or installed virtual MIDI driver. Refresh the port list after connecting. The same routing principle applies on macOS.

```text
Instrument track  → notes and controllers → U-220 instrument
External MIDI     → U220-IN              → SysEx MIDI In
Optional receiver ← U220-OUT             ← SysEx MIDI Out
```

## If the transfer stops

Stop the sender, choose **Reset input**, then replay from the beginning. A message already entering the firmware can finish. Check the destination before saving. For output errors, reselect the output port and start a fresh capture.

[Detailed MIDI timing](native-sysex-and-zoom.txt) · [Troubleshooting](troubleshooting.md)
