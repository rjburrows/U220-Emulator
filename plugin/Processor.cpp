#include "Processor.h"
#include "StartupSettings.h"
using BootReason = NativeSession::BootReason;
Processor::Processor(juce::File romDefaults, std::shared_ptr<MidiTransferBackend> backend)
    : AudioProcessor(BusesProperties()
                         .withOutput("Mix", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Direct 1", juce::AudioChannelSet::stereo(), false)
                         .withOutput("Direct 2", juce::AudioChannelSet::stereo(), false)),
      session(
          [romDefaults](const u220::NativeRoms& roms, NativeSession::RomPreference preference) {
              static std::mutex defaultsMutex;
              const std::lock_guard<std::mutex> lock(defaultsMutex);
              return romDefaults == juce::File{} ||
                     (preference == NativeSession::RomPreference::ifMissing && romDefaults.exists()) ||
                     u220::startup::writeRoms(romDefaults, juce::String(roms.directory), roms.revision);
          },
          &idleWake),
      sysexPorts(std::move(backend), &idleWake), settingsPath(romDefaults) {
    skipInitialResume = wrapperType == wrapperType_Standalone && !resumeOnLaunch();
    using u220::startup::PreferenceResult;
    PreferenceResult preference;
    if (const auto defaults = u220::startup::readRoms(romDefaults, preference))
        startupDefaultGeneration = submitBoot(
            {BootReason::startupDefault, defaults->folder.toStdString(), defaults->revision, {}, gain.load()});
    else if (preference == PreferenceResult::invalid)
        session.reportError("Saved ROM settings are invalid. Select your ROM folder again in Config.");
    else if (preference == PreferenceResult::unreadable)
        session.reportError("Cannot read saved ROM settings. Check permissions and select the folder in Config.");
}

Processor::~Processor() {
    stopIdle.store(true);
    idleWake.notify();
    if (idleWorker.joinable()) idleWorker.join();
    filePool.reset();
}

bool Processor::isBusesLayoutSupported(const BusesLayout& layout) const {
    const auto stereo = juce::AudioChannelSet::stereo();
    if (!layout.inputBuses.isEmpty() || layout.outputBuses.size() != 3 ||
        layout.getMainOutputChannelSet() != stereo)
        return false;

    for (int bus = 1; bus < 3; ++bus)
        if (!layout.outputBuses[bus].isDisabled() && layout.outputBuses[bus] != stereo) return false;
    return true;
}

juce::ThreadPool& Processor::backgroundFiles() {
    if (!filePool) filePool = std::make_unique<juce::ThreadPool>(1);
    return *filePool;
}

std::future<juce::String> Processor::exportSysex(juce::File file, bool allowIncomplete) {
    auto job = std::make_shared<std::packaged_task<juce::String()>>([this, file = std::move(file),
                                                                     allowIncomplete] {
        const auto capture = sysexPorts.captureSnapshot();
        if (capture.bytes.empty()) return juce::String("No firmware capture to save.");
        if (capture.incomplete && !allowIncomplete)
            return juce::String("Capture became incomplete. Choose Save again to export it explicitly.");
        if (!file.replaceWithData(capture.bytes.data(), capture.bytes.size()))
            return juce::String("Could not save the capture.");
        return juce::String(capture.incomplete ? "Partial firmware capture saved." : "Firmware capture saved.");
    });
    auto result = job->get_future();
    std::lock_guard<std::mutex> lock(mutex);
    backgroundFiles().addJob([job] { (*job)(); });
    return result;
}

juce::String Processor::status() {
    auto result = juce::String(session.status());
    if (wrapperType == wrapperType_Standalone && sysexPorts.interruption())
        result += " | SysEx interrupted. Automatic save paused. Review in Config.";
    if (!session.busy && recoveryTicket())
        result += " | Unresolved state. Open Config to relink or discard.";
    if (!hostRateSupported.load()) result += " | Host sample rate unsupported. Set the host to 8–192 kHz.";
    return result;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    auto processor = std::make_unique<Processor>(u220::startup::romSettingsFile());
    processor->enableIdleService();
    return processor.release();
}
