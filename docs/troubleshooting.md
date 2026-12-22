# Troubleshooting

Start with **Audition**. If it plays, the emulator can produce sound. Check your incoming MIDI route and the selected patch next. If it is silent, start with the first row below.

| Symptom | What to check |
| --- | --- |
| No sound, even with Audition | Wait for **U220 Ready**. Check [ROM selection](installation.md#rom-selection), volume, the Standalone audio device or DAW track output, and the stereo Mix. Try the initialized piano on a fresh instance. |
| Audition plays but the keyboard is silent | Enable the keyboard in Standalone or monitor the instrument track in the DAW. Match its MIDI channel to an active part and check the key range. Direct SysEx ports carry patch data. Send notes to the instrument. |
| Logic Pro cannot find the instrument | Confirm the AU component is in one [Components folder](installation.md#install-on-macos). Close Logic before moving duplicate copies. Reopen Logic, find **MIDI Vintage → U-220 Emulator** in Plug-in Manager and rescan if needed. |
| No firmware listed | Check [required files](installation.md#rom-selection), hashes, duplicate images and folder access. A warning about an unrelated skipped file can coexist with a valid set. |
| Only Acoust Piano | Initialized memory can have empty slots. Load your own bank and [save a starting copy](startup-defaults.md). |
| Mix plays but an auxiliary is silent | Check [Direct bus activation](host-multi-output.md), the part assignment and the auxiliary fader. Disabled buses fold into Mix. |
| Notes disappear with drums | Isolate rhythm, review layering and voice reserves, then check that the dump included the correct rhythm setup. |
| Save is unavailable | Stop sending data and wait for queued messages and firmware processing to finish. |
| MIDI flashes but the patch does not change | Check receive settings and device ID. Confirm the destination by recalling the patch or requesting it back. |
| Logic shows SysEx events but nothing arrives | Use an [External MIDI track and IAC](midi-and-sysex.md#sending-sysex-to-the-logic-pro-software-instrument). Reselect the direct input after reopening the project. Use a single route for each transfer. |
| A transfer stops or reports a bad frame | Stop the sender first. Choose **SysEx → Reset input** and replay the entire transfer with safe pacing enabled. Earlier packets may already have changed memory. For output errors, reselect the port before sending again. |
| A file will not load | **Load .syx** accepts raw SysEx. Play a MIDI file containing SysEx through a sequencer. Check [file limits](midi-and-sysex.md#native-sysex) and file access. |
| Illegal, duplicate or unavailable card | Check the [card image](pcm-cards.md). Remove the existing copy before moving it to another slot. If a file moved, use **Insert PCM card** in the saved slot to locate it again. |
| An unexpected patch opens | Check the status bar for **Loaded Previous state** or **Loaded User Default**. See [startup priority](startup-defaults.md#startup-priority). |
| A project cannot restore its sound | Keep the original project. Relink the ROM folder in **Config** and reopen a copy. Avoid Cold boot while recovering saved sound memory. |

## Playback stopped

1. Stop playback and any incoming transfers. Open **Tools → Copy diagnostics** before restarting the engine.
2. Save any sounds you can still retrieve. Try **Config → Warm boot** to preserve sound memory.
3. If the fault returns, keep a backup before trying **Cold boot**. It resets the current sound memory, including unsaved edits. Restore your saved bank or user default afterward.

![Tools showing engine and transfer diagnostics](images/u220-tools.png)

This example shows a development build. Use the build number from your own Tools screen when reporting a problem.

For transport dropouts, try a larger buffer, then compare a single instance with the full project. See [latency and dropouts](standalone.md#latency-and-dropouts).

## Reporting a problem

Open **Tools** and check **Build**. It identifies the source commit for Git builds. A source archive without Git metadata displays **unversioned**. The host name is detected automatically and may be unknown in a remote plug-in host. The maximum block size is the value supplied by the host during preparation. Individual audio blocks can be smaller.

The updated **Copy diagnostics** report omits file paths, raw error messages, session names and MIDI port names. It includes recovery and transfer flags. Review the text before sharing, especially when using an older build. Include the version, firmware revision, operating system, processor, host, plug-in format, output layout, sample rate, buffer size and steps that reproduce the problem. Mention the LCD message and whether reopening the editor helped.

Follow [Contributing](../CONTRIBUTING.md) for ordinary reports and [Security](../SECURITY.md) for sensitive issues. Keep ROMs, dumps, saved memory and personal projects private.

[User guide](user-guide.md) · [Known limitations](known-limitations.md)

## Timing and transfer diagnostics

Open **Tools** and use **Copy diagnostics**. Counters cover the current instance since launch. Over-budget callbacks exceeded the duration of their audio buffer, including time waiting for the firmware lock. This is a warning sign, not a count of audible dropouts. Offline rendering is excluded. Try a larger buffer or fewer simultaneously active instances.

SysEx deferrals count periods when MIDI input was too full to safely accept a complete frame. An AU mirror limit hit means more than 4,096 mirrored packets arrived in one buffer while direct input was selected. The plug-in stops reading the rest of that host buffer and releases held notes after draining accepted MIDI. Check for duplicated MIDI routes.

If the SysEx page reports five seconds without progress, resume host audio and pause other MIDI traffic. The warning does not cancel a transfer. If it remains stuck, stop the sender, choose **Reset input**, then resend the complete transfer. For an audio fault, use **Config → Warm boot** before resending.
