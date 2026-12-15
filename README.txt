Roland U-220 emulator

Version 0.0.41 for Apple Silicon macOS

The plug-in manufacturer is MIDI Vintage. Existing projects can recall the
plug-in under its original AU and VST3 identifiers.

Host audio supports sample rates from 8 to 192 kHz.

AI Coding Assist Note

This code was produced by myself co-engineering with AI tools (specifically
Codex). However, this is not a 'vibe-coded' application. I have a technical
background as both a programmer an technical system builder. As much as possible
I have tried to ensure CPU/RAM efficiency, robust code deployment and secure and
reliable operations. I did not write every line of code by hand myself, but I
have taken every care possible in its build and operational testing. That said -
nothing is perfect. So as you find issues - please log issues with the error and
steps to reproduce.

First sound

The AU, VST3 and Standalone versions run original U-220 firmware with native
PCM synthesis and IC25 effects. In Config, choose your ROM folder and firmware
revision. Cold boot initializes Acoust Piano in patch P-01 and timbre T-001.
Use Audition to play C4, or send notes on MIDI channel 1.

Current features and limits

Patches and factory sounds

Use VALUE or a channel-16 MIDI program change to select a stored patch.
To keep a patch edit, write it to a slot with Data/Write/Patch.

To load factory sounds, boot the firmware and choose SysEx > Load .syx.
Select your own factory capture, set the firmware receive device ID to match
the capture (17 for U220Factory.SYX), and leave safe pacing enabled until the
transfer finishes. The SysEx page shows packets delivered to the firmware input
and packets queued. Finish the active file or use Reset input before choosing
another. Save the host project to retain the bank.

Effects and outputs

Enable the global Chorus and Reverb switches in Edit/Setup/Effect and set
each part's output assignment in Edit/Patch/Part/Output. The emulated IC25
provides mixing, reverb, delay, chorus and flanger. In a DAW, enable the
optional stereo Direct 1 and Direct 2 buses for discrete outputs. A disabled
Direct pair folds into Mix. Master trim applies to Mix.

PCM expansion cards

Click or right-click either front-panel card slot, or open Config > PCM cards. Select
Insert PCM card and choose a recognized 512 KiB SN-U110 .bin or .rom image.
The slot displays its card number, and both menus show the library name.
Insert into an occupied slot to replace its card. Use Remove PCM card to eject.
The emulator checks the file contents and rejects duplicate assignments.

In the U-220's Edit > Timbre > Tone page, select the card's media number and
tone. Keep the edit through the firmware's Data > Write > Timbre command.
Card changes leave the running firmware and current sound memory in place.

DAW projects and Standalone sessions store both slots' paths and image
fingerprints. Fresh instances have empty slots unless a default supplies cards. A missing or
changed image shows as unavailable, and the other slot can still load. Use
Insert PCM card to select the image again. Card dumps remain external.

Session memory

Config loads a candidate on a worker and keeps the active engine if loading fails.
A ROM folder and firmware selected successfully in Config become the defaults
for new instances. Fresh AU and VST3 instances use initialized Acoust Piano
memory unless you choose Config > Save Current State as Default. This saves
a shared starting sound for the current firmware. Standalone resumes its last
session unless you select On launch: Use startup default. See
docs/startup-defaults.txt for setup, restore and reset instructions.
After SysEx, wait for the sender to finish and Save to become available.
New saves protect the complete default with SHA-256. Existing defaults load
unchanged until saved or switched. Update all formats together because
earlier builds cannot open the new default format.
Reopening a DAW project restores the
project's own sound state and ROM selection. After a successful project restore,
the AU and VST3 footer shows U220 Ready | Firmware and sound ROMs Running |
Loaded Previous state. If the saved ROM location is missing, Config can
relink it to a folder with the same verified firmware revision. Saving while
a restore is pending or has failed retains the original saved sound. An
explicit Cold boot discards the pending restore after blank memory boots successfully.
Standalone saves its sound state on normal quit and
adds the local save date and time when it restores the state on launch.
Options > Load a saved state uses the selected filename in the same message.
Patch names appear on the LCD.
The first successful standalone resume can also supply the shared ROM
location when there is no saved default yet.
Saved host sessions now retain full sound SRAM, selected patch and master trim,
with exact-size/hash/firmware checks. Restoration boots that SRAM through the
original firmware; running notes and editing-page cursor restart. Same-revision
folder reloads retain current sound RAM. Config also offers an explicit blank-memory
initialization. ROM bytes are never serialized. Captured SRAM stays out of releases.

Panel controls

For two-key front-panel combinations, Command-click MARK or JUMP to hold it,
then click the second key normally. Command-click the highlighted key again to
release it, or Command-click the other modifier to switch. For example,
Command-click JUMP and click VALUE + to open ROM Play. The firmware can service
panel input and file transfers while the host transport is stopped, including
when the host pauses audio callbacks.

MIDI and SysEx

SysEx also provides live firmware transfers via host MIDI, selected MIDI ports,
and .SYX files, plus capture/export of firmware output. A capture with dropped data is
marked incomplete and export requires confirmation to save the captured prefix. To play a SysEx region
in Logic Pro, send it from an External MIDI track over an IAC bus and select
that bus under SysEx MIDI In inside the U-220 AU. Selecting a direct input
replaces AU host SysEx until you select None. File imports remain available.
Keep notes and CCs on the Software Instrument track. See “Logic Pro AU playback through IAC” in
docs/native-sysex-and-zoom.txt for the setup. Config > Zoom offers 75%–250%
in 25% steps.

Documentation

See docs/README.txt for the shared emulator approach, model-specific guides
and the distinction between historical checkpoints and current validation.

Build and test

Build core and public tests (no Roland data required):
  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
  cmake --build build -j 4
  ctest --test-dir build --output-on-failure
Add -DU220_ENABLE_SANITIZERS=ON to a separate local build to run the tests
with AddressSanitizer and UndefinedBehaviorSanitizer.

Private regression (your own external ROMs):
  cmake -S . -B build -DU220_TEST_ROM_DIR=/path/to/roms
  cmake --build build -j 4
  ctest --test-dir build -L rom --output-on-failure

Set -DU220_TEST_FIRMWARE_102_ONLY=ON if the folder has only firmware 1.02.
With the plug-in build enabled, the same ROM setting also registers startup,
relink, idle handoff and paused-panel checks. Clear U220_TEST_ROM_DIR to
return to the public test configuration.
The audio probe is available as build/u220_audio_probe ROM_FOLDER NEW_WAV_FILE.

Keep a clean JUCE 8.0.15 checkout at a persistent location outside this
repository. Set U220_JUCE_SOURCE_DIR in the environment for new build trees
or pass it explicitly as below. When changing JUCE paths use a new build
directory so nested CMake caches do not retain the old checkout.

Build all three macOS variants together (AU, VST3 and Standalone):
  cmake -S . -B build-plugin -DU220_BUILD_PLUGIN=ON \
    -DU220_JUCE_SOURCE_DIR=/path/to/JUCE-8.0.15 -DCMAKE_BUILD_TYPE=Release
  cmake --build build-plugin -j 6

For state recovery, paused-host firmware and callback timing on firmware 1.02:
  build-plugin/plugin/u220_shell_test --startup /path/to/roms
  build-plugin/plugin/u220_shell_test --user-defaults /path/to/roms
  build-plugin/plugin/u220_shell_test --idle-service /path/to/roms
  build-plugin/plugin/u220_shell_test --handoff-timing /path/to/roms

For the extended timing run with 1, 4, 8 and 16 instances at 32–256 frames:
  build-plugin/plugin/u220_shell_test --timing-matrix /path/to/roms

For P-38 effects, patch write, processor save/reopen and Direct 2 using only
firmware 1.02 and a single complete factory dump (see docs/factory-and-performance.txt):
  build-plugin/plugin/u220_shell_test --factory-102 /path/to/roms /path/to/U220Factory.SYX

For the full three-revision processor checks with your local factory capture:
  build-plugin/plugin/u220_shell_test /path/to/NEW-panel.png \
    /path/to/roland_u110_u220_source /path/to/U220Factory.SYX

Local build and validation

Version 0.0.41 splits audio, firmware configuration and session persistence
into separate processor files. See docs/threading.txt for worker ownership.
The editor, SysEx queues and restore cleanup reduce repeated work and memory
retention. Tools reports whether a fault occurred in idle or host rendering.
Submitted counts frames queued to firmware. Sent to MIDI Out counts outbound frames. Check the receiving instrument
before assuming the data was applied.

With U220_TEST_ROM_DIR configured, CTest exercises simulated direct input
and AU host echoes. Optionally set U220_TEST_SYSEX_MIDI to an external
MIDI file with the ten-message Roland U-220-Bulk track for firmware readback.
Keep all private test data outside the repository.

Earlier 0.0.41 checks passed all ten registered tests with firmware 1.02,
the factory bank test including Power Brass, and installed VST3 save/reopen
and discrete routing. Logic Pro 13.0.1 showed 0.0.41 as compatible. Standalone
reopened with SN-U110-08 and -09. Live CoreMIDI and interactive Logic project
recall still need validation. See docs/timing-041.txt for the timing limits.

Earlier results

Version 0.0.38 was installed locally as AU, VST3 and Standalone. The public
processor tests passed a near-limit synthetic SysEx replay and incomplete
export checks. Firmware 1.02 passed missing-ROM relink and rate recovery,
card playback in both slots, and a six-channel comparison after advancing
without output. A separate render matched 0.0.37 sample for sample. The VST3
test host loaded the installed bundle and enabled Direct 2 independently.
Logic listed the new AU as compatible. Interactive relink in Logic and
factory-bank validation still need a complete run.

The processor timing harness used one and eight instances, 48 kHz, and
32- and 64-sample buffers. At 32 samples and eight instances, shortening
the idle worker's ownership slices reduced measured p99 mutex wait from
104 to 50 microseconds. Total callback time varied, and the eight-instance
run exceeded the 32-sample deadline. These figures describe the harness.

Version 0.0.31 was installed locally as AU, VST3 and Standalone. Logic Pro
and the VST3 test host displayed the project restore footer on reopen.
Processor tests also checked fresh AU and VST3 instances and the Standalone
date and filename notices.

Version 0.0.30 was installed locally as AU, VST3 and Standalone. The
SN-U110-08 and -09 images played in both positions through firmware 1.02.
Standalone was checked through Config and the front-panel context menu,
including mounting, removal and restore after relaunch. Processor tests
verified duplicate and invalid-image handling, missing-image restore, and
allocation-free card updates. Logic continued to list the cached 0.0.29 AU
after a rescan, so card playback in that host still needs verification.

Version 0.0.29 was installed locally as AU, VST3 and Standalone. The CPU
guard checks the decoded opcode, superseded boots yield, and state and
settings operations do less redundant work. Six-channel captures matched
0.0.28 byte for byte in the offline comparison. Factory-bank, retained
memory, native MIDI and VST3 save/reopen regressions passed.

Version 0.0.27 was installed locally as AU, VST3 and Standalone. The
standalone footer was verified after restoring a saved session.

Version 0.0.26 was built and installed locally as AU, VST3 and Standalone.
Logic's Plug-in Manager listed the 0.0.26 AU with a compatibility check.
The installed standalone resumed its existing sound state and displayed the
saved date and time alongside the ROM-ready status.

Version 0.0.25 was built for arm64 and installed locally as AU, VST3 and
Standalone. All three installed bundles passed ad-hoc signature verification.
ROM hashing works on the existing bytes, and inspection screens candidate
sizes before reading. The engine checks PCM banks after bank or voice-enable
writes, at the next native sample boundary. File replay and host MIDI share
complete SysEx frame validation. A six-channel render matched 0.0.24 byte for
byte at idle and with 30 active voices.

With firmware 1.00, 1.01 and 1.02, the native regression tests passed boot,
MIDI note and release, stereo mixing, software MIDI loopback and retained
patch recall. The processor tests passed factory SysEx replay and capture,
P-38 effects tail decay, and overlapping Config selection and host restore.
The VST3 test host passed project save/reopen and discrete output routing.

Logic previously opened the multi-output AU and retained aux assignments on
0.0.4. During the 0.0.23 check, Logic still listed 0.0.22 after a rescan and
reported the AU unavailable. The 0.0.24 rescan still showed the cached 0.0.23
entry. Logic timed out during the 0.0.25 check. Playback and multi-instance
performance in Logic remain open. Bitwig and
Standalone factory-bank acceptance, physical MIDI I/O and comparisons with
analog hardware also remain open. Patch Write
can briefly display binary characters. In the P-38 regression, the Write prompt
returns and the patch name survives reboot.

See docs/development-plan.txt for the service-test results and outstanding
release checks, including hardware card diagnostics.
Public installer packaging and notarization are deferred.
