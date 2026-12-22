---
name: Bug report
about: Report a reproducible problem with installation, playback, MIDI or project recall.
title: "[Bug] "
---

For a suspected vulnerability, follow SECURITY.md instead. Leave out ROMs, card images, dumps, saved states, personal recordings and DAW projects.

## What happened?

What did you expect to hear or see? What happened instead? Include any error or LCD message.

## Steps to reproduce

1. Start with a new instance, restored session or saved project. Which one?
2. Describe the smallest sequence of actions that triggers the problem.
3. Does it happen every time? Does Audition still play?

## Setup

- Emulator version and commit if known (see Build-info.json)
- Operating system, CPU and firmware revision
- Standalone, AU or VST3, plus DAW and version if applicable
- For audio problems, sample rate, buffer size, active instances and output routing
- For SysEx, file or port route, device ID, pacing and transfer counts

## Optional diagnostics

Use **Tools → Copy diagnostics** before restarting. Review the text and remove any identifying information. For recall issues include the previous version, the State recovery and SysEx interruption lines, and whether you moved the ROMs or cards. Text or synthetic examples are enough.
