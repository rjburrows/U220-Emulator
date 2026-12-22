# Keep JUCE's Options menu and state dialogs. The stock load callback drops the
# selected filename when calling setStateInformation, so pass it through here.
set(standalone_header_path "juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h")
set(standalone_original "${U220_JUCE_SOURCE_DIR}/modules/${standalone_header_path}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${standalone_original}")
file(READ "${standalone_original}" standalone_code)
set(standalone_original_call [=[            MemoryBlock data;

            if (fc.getResult().loadFileAsData (data))
            {
                processor->setStateInformation (data.getData(), (int) data.getSize());
            }
            else]=])
set(standalone_named_call [=[            if (!u220::loadStandaloneStateFile (*processor, fc.getResult()))]=])
string(REPLACE "${standalone_original_call}" "${standalone_named_call}" standalone_patched "${standalone_code}")
if(standalone_code STREQUAL standalone_patched)
    message(FATAL_ERROR "Could not add the U-220 standalone state-file callback to JUCE")
endif()
# Modify only the private standalone include, never the JUCE checkout.
function(patch_resume original replacement)
    string(REPLACE "${original}" "${replacement}" patched "${standalone_patched}")
    if(patched STREQUAL standalone_patched)
        message(FATAL_ERROR "Unexpected JUCE standalone state handler: ${original}")
    endif()
    set(standalone_patched "${patched}" PARENT_SCOPE)
endfunction()
patch_resume([=[            MemoryBlock data;
            processor->getStateInformation (data);

            settings->setValue ("filterState", data.toBase64Encoding());]=]
             [=[            u220::saveResume (*processor, *settings.get());]=])
patch_resume([=[            MemoryBlock data;

            if (data.fromBase64Encoding (settings->getValue ("filterState")) && data.getSize() > 0)
                processor->setStateInformation (data.getData(), (int) data.getSize());]=]
             [=[            if (processor != nullptr)
                u220::restoreResume (*processor, settings->getValue ("filterState"));]=])
patch_resume([=[if (! fc.getResult().replaceWithData (data.getData(), data.getSize()))]=]
             [=[if (data.getSize() == 0 || ! fc.getResult().replaceWithData (data.getData(), data.getSize()))]=])
patch_resume([=[    void resetToDefaultState()
    {]=] [=[    void resetToDefaultState()
    {
        if (! u220::allowStandaloneReset (*pluginHolder->processor))
            return;]=])
set(standalone_include_dir "${CMAKE_CURRENT_BINARY_DIR}/standalone-include")
file(CONFIGURE OUTPUT "${standalone_include_dir}/${standalone_header_path}"
    CONTENT "#include \"StandaloneStateFile.h\"\n@standalone_patched@" @ONLY)
target_include_directories(U220Emulator_Standalone BEFORE PRIVATE
    "${standalone_include_dir}" "${CMAKE_CURRENT_SOURCE_DIR}")
