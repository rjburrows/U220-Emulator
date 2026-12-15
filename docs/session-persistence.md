# Which sound loads?

| Operation | Result |
|---|---|
| New AU or VST3 | The configured firmware's enabled User Default State, otherwise initialized memory |
| DAW project or host preset | Host state wins even during startup. Each instance retains its own memory. |
| Standalone launch | Resume the previous session when available, unless **On launch: Use startup default** is selected |
| Explicit standalone file load | Use that file, even with resume disabled |
| Warm boot | Restart with current sound memory and volume |
| Cold boot | Initialize blank memory. This can discard an unresolved restore. |

To create a shared starting bank, load your capture, check rhythm and voice reserves, write edits, choose the starting patch and volume, then use **Config → Save Current State as Default**. Save again to replace it. Select **Initialised Memory** to disable it without deleting it. **Restore User Default** applies it to this instance even when disabled. **Clear Default** removes this revision's copy without changing running instruments.

The app and plug-ins share the ROM selection and per-firmware defaults under `~/Library/Application Support/U-220 Emulator/` on macOS. Keep the `Defaults` folder private. State includes sound RAM, card references and gain. Active notes, cursor position, port choices, zoom and ROM bytes are excluded. If a project loses its ROM location, relink the same revision in Config before choosing Cold boot.

Back up existing defaults before upgrading. This revision reads earlier 0.0.41 defaults. Saving or changing the startup mode rewrites them with an additional checksum that older builds cannot read. Update all three formats together. The DAW state format is unchanged.

[Detailed startup and recovery behavior](startup-defaults.txt)
