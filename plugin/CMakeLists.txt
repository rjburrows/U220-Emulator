set(formats Standalone VST3)
if(APPLE)
 list(APPEND formats AU)
endif()
# Keep the existing bundle and plug-in IDs for host recall and macOS preferences.
juce_add_plugin(U220Emulator COMPANY_NAME "MIDI Vintage"
 BUNDLE_ID "org.rolandmidi.u220emulator" PLUGIN_MANUFACTURER_CODE Rmid
 PLUGIN_CODE Utwo PRODUCT_NAME "U-220 Emulator"
 IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE
 COPY_PLUGIN_AFTER_BUILD FALSE FORMATS ${formats})
include(../cmake/StandaloneStateFile.cmake)
target_sources(U220Emulator PRIVATE
    Processor.cpp ProcessorAudio.cpp ProcessorFirmware.cpp ProcessorState.cpp
    FrontPanelEditor.cpp EditorSettings.cpp
    NativeSession.cpp StateCodec.cpp NativeSysexPorts.cpp MidiBackend.cpp)
if(APPLE)
    set_property(SOURCE MidiBackend.cpp APPEND PROPERTY COMPILE_OPTIONS -fblocks)
    target_link_libraries(U220Emulator PRIVATE "-framework CoreMIDI")
endif()
target_compile_features(U220Emulator PRIVATE cxx_std_20)
target_compile_definitions(U220Emulator PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(U220Emulator PRIVATE u220_core juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
if(BUILD_TESTING)
 add_executable(u220_shell_test ../tests/shell_test.cpp ../tests/state_codec_test.cpp
  ../tests/factory_host_test.cpp ../tests/native_sysex_test.cpp)
 target_compile_features(u220_shell_test PRIVATE cxx_std_20)
 target_link_libraries(u220_shell_test PRIVATE U220Emulator u220_core juce::juce_audio_utils)
 add_test(NAME u220_shell COMMAND u220_shell_test)
 if(U220_TEST_ROM_DIR)
  add_test(NAME u220_startup_recovery COMMAND u220_shell_test --startup "${U220_TEST_ROM_DIR}")
  add_test(NAME u220_idle_handoff COMMAND u220_shell_test --idle-service "${U220_TEST_ROM_DIR}")
  add_test(NAME u220_paused_panel COMMAND u220_shell_test --panel-tap "${U220_TEST_ROM_DIR}")
  set_tests_properties(u220_startup_recovery u220_idle_handoff u220_paused_panel
   PROPERTIES LABELS rom TIMEOUT 120)
 endif()
endif()
