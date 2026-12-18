# Recording separate outputs

The U-220 offers three stereo pairs. MIDI channels select parts. Audio outputs determine where you hear those parts.

| Bus | Example source | Level control |
|---|---|---|
| Mix | Piano and other parts assigned to Mix | VOLUME and the main channel strip |
| Direct 1 | Bass | First auxiliary fader |
| Direct 2 | Rhythm or a second melodic part | Second auxiliary fader |

## Logic Pro

1. Save a copy of your project. Select the multi-output U-220 AU instead of Stereo.
2. In the mixer, use the instrument strip’s **+** control to create two auxiliary strips. Check their input pairs and name them Direct 1 and Direct 2.
3. In **EDIT → Patch → Part → Output**, send one part to Direct 1. Play it alone and watch the first auxiliary meter. Repeat for Direct 2 with another part.
4. Check Mix separately. Write the patch to keep the assignments when changing patches. Save the project to retain host routing.

## VST3

Activate the optional Direct 1 and Direct 2 buses in the host’s instrument output settings. Route each to a separate mixer channel. Use the same one-part test as above.

## If routing sounds wrong

A disabled Direct pair folds into Mix. Muting an enabled auxiliary in the DAW can silence that signal without disabling its bus. Check **Tools** for active buses. Parts assigned to the same pair share a host fader. To record more independent feeds, make separate passes or use another instance.

[Playing the instrument](user-guide.md) · [Troubleshooting](troubleshooting.md)
