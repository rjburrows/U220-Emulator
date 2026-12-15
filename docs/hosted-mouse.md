# U-220 hosted mouse input on macOS

The macOS build uses project-local Clang overlays in `cmake/HostedMouse.cmake`.
They target JUCE 8.0.15. Review the source matches on each JUCE upgrade.
The build generates the replacement files in its own directory and leaves
the shared JUCE source unchanged.

* When AppKit delivers a left press or release to an embedded view, the
  global window number can belong to the host. The peer skips the global
  window lookup only during that event for the matching window. Local
  bounds, view hit testing and enabled-state checks still apply.
* Logic may still be dismissing its New Track dialog when the AU editor
  attaches. The AU leaves the host's first responder in place unless the
  plug-in requests keyboard focus. Mouse movement registration stays active.
* JUCE queues a synthetic pointer refresh on reattachment. A click at the
  previous position can leave that refresh pending and produce an unintended
  drag. A plug-in left press cancels the pending refresh before dispatch.
  Real moves, drags and releases continue normally. Standalone skips this change.

## Automated checks

From a macOS build directory with testing enabled, run the following.
The firmware tests use an external U220_TEST_ROM_DIR with firmware 1.02.

```sh
ctest --output-on-failure
ctest -R '^u220_(hosted_click|paused_panel|idle_handoff)$' --repeat until-fail:10 --output-on-failure
ctest -R '^u220_panel_midi$' --output-on-failure -V
```

The AppKit test embeds an editor under a simulated host, checks its responder,
then dispatches clicks immediately after reattachment at unchanged coordinates.
It covers Config, VALUE+, disabled controls and foreign-window events.
The firmware tests cover interrupted presses, delayed audio callbacks, MIDI
overload recovery, and Command-click combinations using MARK or JUMP.

## Physical mouse check in Logic Pro

Restart Logic after replacing the AU. In an empty project, choose the U-220
instrument in New Track and allow the editor to open automatically. Before
clicking any other window, click Config with a physical mouse. Repeat from
a fresh project with VALUE+ as the first click and verify the LCD advances
once. Check a second click after reopening the editor.

The simulated host does not load Logic's remote AU service. Accessibility
activation can bypass native mouse delivery and cannot confirm the first click.
