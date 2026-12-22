set(formats Standalone VST3)
if(APPLE)
 list(APPEND formats AU)
endif()
# Keep the existing bundle and plug-in IDs for host recall and macOS preferences.
juce_add_plugin(U220Emulator
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/AppIcon.png"
  COMPANY_NAME "MIDI Vintage"
 BUNDLE_ID "org.rolandmidi.u220emulator" PLUGIN_MANUFACTURER_CODE Rmid
 PLUGIN_CODE Utwo PRODUCT_NAME "U-220 Emulator"
 IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE
 COPY_PLUGIN_AFTER_BUILD FALSE FORMATS ${formats})
if(APPLE)
    # Only the app owns its Dock tile. Never set a DAW's application icon.
    target_sources(U220Emulator_Standalone PRIVATE DockIcon.mm)
    set_source_files_properties(DockIcon.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
include(../cmake/StandaloneStateFile.cmake)
include(../cmake/MacStandaloneWindow.cmake)
use_mac_standalone_window(U220Emulator_Standalone "${standalone_include_dir}")
add_custom_target(u220_build_revision
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${PROJECT_SOURCE_DIR}"
        "-DHEADER=${CMAKE_CURRENT_BINARY_DIR}/BuildRevision.h"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/BuildRevision.cmake"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/BuildRevision.h" VERBATIM)
add_dependencies(U220Emulator u220_build_revision)
set_property(SOURCE EditorSettings.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}")
target_sources(U220Emulator PRIVATE
    Processor.cpp ProcessorIdle.cpp ProcessorDefaults.cpp ProcessorAudio.cpp ProcessorFirmware.cpp ProcessorState.cpp
    FrontPanelEditor.cpp EditorSettings.cpp EditorDefaults.cpp
    NativeSession.cpp NativeBoot.cpp StateCodec.cpp NativeSysexPorts.cpp SysexLifecycle.cpp SysexInput.cpp SysexOutput.cpp SysexWorker.cpp MidiBackend.cpp)
if(APPLE)
    set_property(SOURCE MidiBackend.cpp APPEND PROPERTY COMPILE_OPTIONS -fblocks)
    target_link_libraries(U220Emulator PRIVATE "-framework CoreMIDI")
endif()
target_compile_features(U220Emulator PRIVATE cxx_std_20)
target_compile_definitions(U220Emulator PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(U220Emulator PRIVATE u220_core juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
if(BUILD_TESTING)
 find_package(Python3 REQUIRED COMPONENTS Interpreter)
 add_test(NAME u220_state_compatibility COMMAND u220_shell_test --compatibility
          "${CMAKE_CURRENT_SOURCE_DIR}/../tests/compatibility")
 set(identity_args "$<TARGET_FILE_DIR:U220Emulator_VST3>/../Resources/moduleinfo.json")
 if(APPLE)
  list(APPEND identity_args "$<TARGET_BUNDLE_DIR:U220Emulator_AU>/Contents/Info.plist")
 endif()
 add_test(NAME u220_plugin_identity COMMAND Python3::Interpreter
          "${CMAKE_CURRENT_SOURCE_DIR}/../tests/plugin_identity.py" ${identity_args})
 set_tests_properties(u220_plugin_identity u220_state_compatibility PROPERTIES LABELS compatibility)
 add_executable(u220_shell_test ../tests/shell_test.cpp ../tests/release_benchmark.cpp ../tests/state_compatibility.cpp ../tests/audio_handoff_test.cpp
  ../tests/startup_test.cpp ../tests/editor_test.cpp ../tests/state_codec_test.cpp
  ../tests/factory_host_test.cpp ../tests/native_sysex_test.cpp ../tests/user_default_test.cpp)
 target_compile_features(u220_shell_test PRIVATE cxx_std_20)
 target_link_libraries(u220_shell_test PRIVATE U220Emulator u220_core juce::juce_audio_utils)
 add_test(NAME u220_shell COMMAND u220_shell_test)
 if(U220_TEST_ROM_DIR)
  if(EXISTS "${U220_TEST_ROM_DIR}/roland_u220_waverom4_(sn-u110-08).bin" AND
     EXISTS "${U220_TEST_ROM_DIR}/roland_u220_waverom5_(sn-u110-09).bin")
   add_test(NAME u220_card_relink COMMAND u220_shell_test --cards "${U220_TEST_ROM_DIR}")
   add_test(NAME u220_session_soak COMMAND u220_shell_test --session-soak "${U220_TEST_ROM_DIR}")
   set_tests_properties(u220_card_relink u220_session_soak PROPERTIES LABELS rom TIMEOUT 600)
  endif()
  add_test(NAME u220_startup_recovery COMMAND u220_shell_test --startup "${U220_TEST_ROM_DIR}")
  add_test(NAME u220_user_defaults COMMAND u220_shell_test --user-defaults "${U220_TEST_ROM_DIR}")
  add_test(NAME u220_idle_handoff COMMAND u220_shell_test --idle-service "${U220_TEST_ROM_DIR}")
  add_test(NAME u220_paused_panel COMMAND u220_shell_test --panel-tap "${U220_TEST_ROM_DIR}")
  add_test(NAME u220_panel_midi COMMAND u220_shell_test --panel-midi "${U220_TEST_ROM_DIR}")
  add_test(NAME u220_au_direct COMMAND u220_shell_test --au-direct "${U220_TEST_ROM_DIR}")
  set(U220_TEST_SYSEX_MIDI "" CACHE FILEPATH "Optional external U-220 recorded MIDI fixture")
  if(U220_TEST_SYSEX_MIDI AND NOT EXISTS "${U220_TEST_SYSEX_MIDI}")
   message(WARNING "Recorded AU test fixture missing: ${U220_TEST_SYSEX_MIDI}. Set U220_TEST_SYSEX_MIDI to an existing MIDI file.")
  endif()
  if(U220_TEST_SYSEX_MIDI)
   add_test(NAME u220_au_recorded COMMAND u220_shell_test --au-direct "${U220_TEST_ROM_DIR}" "${U220_TEST_SYSEX_MIDI}")
   set_tests_properties(u220_au_recorded PROPERTIES LABELS rom TIMEOUT 120)
  endif()
  set_tests_properties(u220_user_defaults u220_au_direct u220_startup_recovery u220_idle_handoff u220_paused_panel u220_panel_midi
   PROPERTIES LABELS rom TIMEOUT 120)
 endif()
endif()
if(APPLE AND BUILD_TESTING)
    target_sources(u220_shell_test PRIVATE ../tests/hosted_click_mac.mm)
    add_test(NAME u220_hosted_click COMMAND u220_shell_test --hosted-click)
endif()

if(APPLE)
    include(../cmake/HostedMouse.cmake)
endif()
