#include "../plugin/Processor.h"
#include "../plugin/StandaloneStateFile.h"
#include "../plugin/PanelLayout.h"
#include "../src/catalog.h"
#include <iostream>
#include <thread>
void check(bool, const char*);

struct RestoreTestAccess {
    static void checkTransferTiming(Processor& processor) {
        check(Processor::serviceFrames(2, false) == 2 && Processor::serviceFrames(16, true) == 32,
              "long suspensions amortise firmware bookkeeping");
        processor.requestAudition();
        check(!processor.hasIdleWork(), "audition cannot keep an unbooted engine awake");
        processor.audition.store(false);
        processor.session.fault.store(true);
        processor.session.setPanelButtons(1, false, 0, 1);
        check(!processor.hasIdleWork(), "unserviceable panel input does not start an idle loop");
        processor.session.clearPanelButtons();
        processor.pendingFirmwareTail.store(true);
        check(!processor.hasIdleWork(), "faulted firmware ignores undrainable work");
        processor.pendingFirmwareTail.store(false);
        processor.session.fault.store(false);
        processor.prepareToPlay(48000, 64);
        processor.quietFrames = 2880;
        processor.sysexRemaining = 960;
        processor.auditionRemaining = 4800;
        processor.prepareToPlay(96000, 64);
        check(processor.quietFrames == 5760 && processor.sysexRemaining == 1920 &&
              processor.auditionRemaining == 9600, "rate change preserves pending durations");
        processor.prepareToPlay(44100, 32);
        check(processor.quietFrames == 2646 && processor.idleSliceFrames == 2,
              "short-buffer handoff and remaining 60 ms at 44.1 kHz");
        processor.quietFrames = 1;
        processor.prepareToPlay(96000, 256);
        check(processor.quietFrames == 1 && processor.idleSliceFrames == 16,
              "publication sentinel survives rate change");
        processor.quietFrames = processor.sysexRemaining = 0;
        processor.auditionRemaining = -1;
        processor.prepareToPlay(48000, 128);
        check(processor.quietFrames == 0 && processor.idleSliceFrames == 8, "inactive gate stays inactive");
    }

    static bool buffered(Processor& processor) {
        const std::lock_guard<std::mutex> lock(processor.mutex);
        return processor.pendingRestore.has_value();
    }
};

void checkStartupPersistence(const char* romFolder) {
    juce::TemporaryFile settings(".xml");
    const auto settingsFile = settings.getFile();
    const auto awaitIdle = [](Processor& processor) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
        while (processor.session.busy && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        check(!processor.session.busy, "native startup worker completes");
    };
    const auto awaitBoot = [&](Processor& processor) {
        awaitIdle(processor);
        check(processor.status().contains("U220 Ready"), "native startup boot succeeds");
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        processor.prepareToPlay(48000, 128);
        processor.processBlock(audio, midi);
    };
    const auto decode = [](const juce::MemoryBlock& state) {
        SavedSound saved;
        juce::String error;
        check(decodeSound(state.getData(), int(state.getSize()), saved, error), "decode startup state");
        return saved;
    };

    {
        Processor configured(settingsFile);
        RestoreTestAccess::checkTransferTiming(configured);
        check(!configured.scanFirmware(romFolder, true).get().matches.empty(), "scan selected ROM folder");
        awaitBoot(configured);
        check(settingsFile.existsAsFile(), "successful Config selection saves ROM location");
        const auto missing = configured.scanFirmware(settingsFile.getNonexistentSibling().getFullPathName(), true).get();
        check(missing.matches.empty() && missing.error.find("ROM directory does not exist") != std::string::npos,
              "missing directory reports its specific discovery failure");
        check(configured.status().contains("ROM directory does not exist"), "report unusable Config selection");
    }

    juce::MemoryBlock savedStandalone;
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
        Processor standalone(settingsFile);
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
        awaitBoot(standalone);
        // An unassigned patch name contains blank LCD glyphs, including NUL.
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::programChange(16, 4), 0);
        for (int block = 0; block < 700; ++block) standalone.processBlock(audio, midi);
        standalone.gain.store(.31f);
        standalone.getStateInformation(savedStandalone);
        const auto state = decode(savedStandalone);
        check(state.savedAtMs > 0 && state.memory && state.gain == .31f, "standalone stamps saved sound");
    }
    const juce::String ready = "U220 Ready | Firmware and sound ROMs Running";
    for (const auto wrapper : {juce::AudioProcessor::wrapperType_AudioUnit, juce::AudioProcessor::wrapperType_VST3}) {
        juce::AudioProcessor::setTypeOfNextNewPlugin(wrapper);
        Processor fresh(settingsFile);
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
        awaitBoot(fresh);
        juce::MemoryBlock state;
        fresh.getStateInformation(state);
        const auto defaults = decode(state);
        check(defaults.folder == juce::File(juce::String(romFolder)).getFullPathName() &&
              defaults.revision == 2 && defaults.gain == .75f && defaults.savedAtMs == 0,
              "new DAW instance starts with configured ROMs and fresh sound defaults");
        std::unique_ptr<juce::AudioProcessorEditor> editor(fresh.createEditorAndMakeActive());
        auto* status = dynamic_cast<juce::Label*>(editor->findChildWithID("status"));
        check(status && status->getText() == ready + " | Initialised Memory", "fresh DAW editor shows the ready footer");

        auto folderOnly = defaults;
        folderOnly.memory.reset();
        const auto folderState = encodeSound(folderOnly);
        fresh.setStateInformation(folderState.getData(), int(folderState.getSize()));
        awaitBoot(fresh);
        juce::Timer::callPendingTimersSynchronously();
        check(status->getText() == ready, "folder-only settings do not announce a sound restore");

        auto project = decode(savedStandalone);
        project.savedAtMs = 0;
        const auto projectState = encodeSound(project);
        fresh.setStateInformation(projectState.getData(), int(projectState.getSize()));
        const auto pausedDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
        while (fresh.session.busy && std::chrono::steady_clock::now() < pausedDeadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        check(!fresh.session.busy && fresh.gain == .75f, "restore prepared while audio callback is paused");
        fresh.getStateInformation(state);
        const auto pausedSave = decode(state);
        check(pausedSave.gain == project.gain && pausedSave.memory,
              "paused DAW save uses the newer prepared gain and SRAM");
        {
            juce::AudioProcessor::setTypeOfNextNewPlugin(wrapper);
            Processor reopened;
            juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
            reopened.enableIdleService();
            reopened.setStateInformation(state.getData(), int(state.getSize()));
            awaitBoot(reopened);
            check(reopened.gain == project.gain, "reopen project saved with audio paused");
            const auto cleanupDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            while (RestoreTestAccess::buffered(reopened) && std::chrono::steady_clock::now() < cleanupDeadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            check(!RestoreTestAccess::buffered(reopened), "release the adopted restore before another host save");
            juce::MemoryBlock resaved;
            reopened.getStateInformation(resaved);
            check(decode(resaved).gain == project.gain, "live snapshot remains usable after cleanup");
        }
        awaitBoot(fresh);
        juce::Timer::callPendingTimersSynchronously();
        check(fresh.gain == .31f && status->getText() == ready + " | Loaded Previous state",
              "DAW project restore updates the open editor without file or date metadata");
        fresh.editorBeingDeleted(editor.get());
        editor.reset();

        editor.reset(fresh.createEditorAndMakeActive());
        status = dynamic_cast<juce::Label*>(editor->findChildWithID("status"));
        check(status && status->getText() == ready + " | Loaded Previous state",
              "editor opened after DAW restore displays the same notice");
        fresh.editorBeingDeleted(editor.get());

        juce::AudioBuffer<float> faultAudio(2, 128);
        juce::MidiBuffer faultMidi;
        fresh.prepareToPlay(5000, 128);
        fresh.processBlock(faultAudio, faultMidi);
        check(!fresh.session.fault && fresh.status().contains("Host sample rate unsupported") &&
              faultAudio.getMagnitude(0, 128) == 0.f, "unsupported rate is silent with a specific status");
        fresh.prepareToPlay(48000, 128);
        const auto recoveredGeneration = fresh.session.audioGeneration();
        faultMidi.addEvent(juce::MidiMessage::programChange(16, 0), 0);
        for (int i = 0; i < 450; ++i) fresh.processBlock(faultAudio, faultMidi);
        faultMidi.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
        float peak = 0;
        for (int i = 0; i < 100; ++i) {
            fresh.processBlock(faultAudio, faultMidi);
            peak = std::max(peak, faultAudio.getMagnitude(0, 128));
        }
        check(peak > .001f && recoveredGeneration && fresh.session.audioGeneration() == recoveredGeneration &&
              !fresh.session.fault && !fresh.status().contains("Host sample rate unsupported"),
              "supported rate resumes the existing instrument without reboot");
    }
    for (const auto wrapper : {juce::AudioProcessor::wrapperType_AudioUnit, juce::AudioProcessor::wrapperType_VST3}) {
        juce::AudioProcessor::setTypeOfNextNewPlugin(wrapper);
        Processor fallback(settingsFile);
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
        auto missing = decode(savedStandalone);
        missing.folder = settingsFile.getNonexistentSibling().getFullPathName();
        const auto badState = encodeSound(missing);
        fallback.setStateInformation(badState.getData(), int(badState.getSize()));
        juce::MemoryBlock savedWhileRestoring;
        fallback.getStateInformation(savedWhileRestoring);
        check(savedWhileRestoring == badState, "host save during restore preserves the incoming state exactly");
        awaitBoot(fallback);
        SoundSource source;
        check(fallback.session.soundSource(source) && juce::String::fromUTF8(source.directory.data()) == juce::String(romFolder) &&
              fallback.gain == .75f && fallback.status().contains("Load failed:"),
              "failed project restore recovers previously configured startup defaults");
        juce::MemoryBlock afterFailure;
        fallback.getStateInformation(afterFailure);
        check(afterFailure == badState, "fallback piano cannot replace a DAW project's unrestored SRAM");
        fallback.selectFirmware(juce::String(romFolder), 1);
        juce::MemoryBlock afterWrongRevision;
        fallback.getStateInformation(afterWrongRevision);
        check(fallback.status().contains("Saved sound requires firmware 1.02") && !fallback.session.busy &&
              afterWrongRevision == badState, "wrong revision relink preserves the original project bytes");
        check(fallback.scanFirmware(romFolder, true).get().matches[missing.revision], "matching firmware found for relink");
        awaitBoot(fallback);
        juce::MemoryBlock afterRelink;
        fallback.getStateInformation(afterRelink);
        const auto relinked = decode(afterRelink);
        PanelDisplay relinkedPanel;
        check(fallback.session.display(relinkedPanel) && relinkedPanel.lcd.row(0).rfind("P-05", 0) == 0 &&
              fallback.status().contains("Loaded Previous state") && fallback.gain == missing.gain &&
              relinked.folder == juce::String(romFolder) && relinked.memory &&
              relinked.revision == missing.revision, "Config relinks the pending native sound and restores its trim");

        fallback.setStateInformation(badState.getData(), int(badState.getSize()));
        awaitIdle(fallback);
        check(fallback.status().contains("Load failed:"), "second missing-ROM restore fails on the running instance");
        fallback.initializeBlank(fallback.recoveryTicket());
        awaitBoot(fallback);
        juce::MemoryBlock afterColdBoot;
        fallback.getStateInformation(afterColdBoot);
        const auto cold = decode(afterColdBoot);
        check(afterColdBoot != badState && cold.folder == juce::String(romFolder) && cold.memory &&
              fallback.session.display(relinkedPanel) && relinkedPanel.lcd.row(0).rfind("P-01: Acoust Piano", 0) == 0,
              "successful cold boot replaces the pending restore with booted blank SRAM");
    }
    {
        Processor noDefault;
        auto missing = decode(savedStandalone);
        missing.folder = settingsFile.getNonexistentSibling().getFullPathName();
        const auto state = encodeSound(missing);
        const auto waitForFailure = [&] {
            awaitIdle(noDefault);
            check(noDefault.status().contains("Load failed:"),
                  "missing ROM causes a boot failure");
        };
        noDefault.setStateInformation(state.getData(), int(state.getSize()));
        waitForFailure();
        noDefault.initializeBlank(noDefault.recoveryTicket());
        waitForFailure();
        juce::MemoryBlock afterFailedColdBoot;
        noDefault.getStateInformation(afterFailedColdBoot);
        check(afterFailedColdBoot == state, "failed cold boot retains the pending restore bytes");
    }
    {
        juce::TemporaryFile missingDefaults(".xml");
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
        Processor restored(missingDefaults.getFile());
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
        restored.setStateInformation(savedStandalone.getData(), int(savedStandalone.getSize()));
        awaitBoot(restored);
        check(missingDefaults.getFile().existsAsFile(), "standalone startup seeds missing ROM defaults");
        const auto saved = decode(savedStandalone);
        std::unique_ptr<juce::AudioProcessorEditor> editor(restored.createEditorAndMakeActive());
        auto* status = dynamic_cast<juce::Label*>(editor->findChildWithID("status"));
        const auto date = juce::Time(saved.savedAtMs).formatted("%d %b %Y %H:%M:%S");
        check(restored.gain == saved.gain && status && status->getText() ==
              "U220 Ready | Firmware and sound ROMs Running | Loaded Previous state from " + date,
              "standalone warm restore displays the original save time beside ready");

        juce::TemporaryFile fixture("Live Set & Sounds.u220state");
        const auto stateFile = fixture.getFile();
        check(stateFile.replaceWithData(savedStandalone.getData(), savedStandalone.getSize()), "write state file");
        check(u220::loadStandaloneStateFile(restored, stateFile), "read state file");
        awaitBoot(restored);
        juce::Timer::callPendingTimersSynchronously();
        check(status->getText() ==
              "U220 Ready | Firmware and sound ROMs Running | Loaded Previous state from " + stateFile.getFileName(),
              "manual standalone restore displays filename instead of embedded save time");
        juce::TemporaryFile oversized(".u220state");
        juce::MemoryBlock tooBig(maxSavedStateBytes + 1, true);
        check(oversized.getFile().replaceWithData(tooBig.getData(), tooBig.getSize()), "write oversized state");
        check(u220::loadStandaloneStateFile(restored, oversized.getFile()) &&
              restored.status().contains("State size is invalid"), "reject oversized standalone file");
        juce::PropertySet properties;
        check(restored.saveResume(properties), "healthy session can resume");
        const auto original = properties.getValue("filterState");
        const std::uint8_t broken[]{0xf0, 0x41};
        check(!restored.sysexPorts.hostInput(broken, sizeof(broken)), "malformed input rejected");
        const auto firstFault = restored.sysexPorts.interruption();
        check(firstFault && !restored.saveResume(properties) && properties.getValue("filterState") == original,
              "input failure preserves previous session");
        restored.sysexPorts.resetInput();
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (restored.sysexPorts.interruption() == firstFault && std::chrono::steady_clock::now() < until) {
            juce::Thread::sleep(5);
            restored.sysexPorts.hostInput(broken, sizeof(broken));
        }
        check(!restored.sysexPorts.acknowledgeInterruption(firstFault), "stale consent rejected");
        restored.sysexPorts.resetInput();
        check(!restored.saveResume(properties) && properties.getValue("filterState") == original,
              "reset alone cannot enable autosave");
        check(restored.sysexPorts.acknowledgeInterruption(restored.sysexPorts.interruption()) &&
              restored.saveResume(properties), "approved sound can resume");
        properties.setValue("filterState", original);
        juce::MemoryBlock before, after;
        restored.getStateInformation(before);
        auto unavailable = saved;
        unavailable.folder = settingsFile.getNonexistentSibling().getFullPathName();
        unavailable.gain = .13f;
        const auto bytes = encodeSound(unavailable);
        restored.restoreState(bytes.getData(), int(bytes.getSize()), "missing.state");
        awaitIdle(restored);
        restored.getStateInformation(after);
        check(restored.recoveryTicket() && decode(after).gain == saved.gain &&
              *decode(before).memory == *decode(after).memory, "failed manual load preserves live state");
        check(!restored.saveResume(properties) && properties.getValue("filterState") == original,
              "failed manual restore protects last good resume");
        restored.editorBeingDeleted(editor.get());
    }
    std::cout << "PASS: AU/VST3 fresh and restored editor footers, dated standalone resume and named state-file restore" << std::endl;
}
