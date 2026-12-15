# MIDI and SysEx

For a single bank, choose **SysEx → Load .syx**. For a recorded performance, use one SysEx route at a time. Set the instrument's receive switch and device ID to match the recording. Firmware processes the original messages. A successful send alone does not confirm the patch has changed.

## Logic Pro AU playback through IAC

1. In Audio MIDI Setup, open MIDI Studio, put the IAC Driver online and create a dedicated bus such as `U220-In`.
2. Insert the U-220 AU on a software instrument track. In the plug-in's SysEx tab select that bus under **SysEx MIDI In**.
3. Route the recorded SysEx region through a Logic External MIDI track to that same bus. Keep notes, controllers, program changes and pitch bend on the instrument track.
4. Leave safe pacing enabled initially. Play the dump from its beginning, allow time for all messages, then inspect the patch and play it. Avoid routing the emulator's output back to its input.

In AU mode a selected direct input suppresses host SysEx before validation. This prevents duplicated or partial host events interrupting the IAC stream. Choose **None** to accept host SysEx again. In VST3 and Standalone the direct selection does not suppress the host path. Direct port selections are local to the instance. Recheck them when reopening a project.

## Capture and recovery

Select a separate output for an external receiver or capture firmware output without a direct port. Use the firmware DATA menus to send a dump. Export complete captures only. If input faults, stop the sender, use Reset input and resend from the start. An in-flight UART frame may finish.

A file or capture is limited to 128 KiB. A frame is limited to 266 bytes. Safe pacing adds 120 ms after Roland DT1 messages. Received, submitted and sent counters represent different stages. Verify the result by playing the patch or requesting readback. A partial dump may depend on sound data already in memory.

[Detailed MIDI behavior and zoom](native-sysex-and-zoom.txt)
