#include "Processor.h"
#include "StartupSettings.h"
#include "StandaloneStateFile.h"
using BootReason = NativeSession::BootReason;
SavedSound Processor::soundFromSnapshot(const SoundSnapshot& snapshot) const {
    SavedSound saved;
    const auto& source = snapshot.source;
    saved.folder = juce::String::fromUTF8(source.directory.data());
    saved.revision = source.revision;
    // A save can land between adoption and the first published block.
    // Keep the snapshot trim unless the live knob still belongs to its engine.
    saved.gain = source.gain;
    if (gainGeneration.load() == source.generation) {
        const float liveGain = gain.load();
        if (gainGeneration.load() == source.generation) saved.gain = liveGain;
    }
    saved.memory = std::make_shared<u220::BatteryImage>(snapshot.memory);
    saved.cards = u220::unpackCards(snapshot.cards);
    return saved;
}

void Processor::getStateInformation(juce::MemoryBlock& buffer) {
    SavedSound saved;
    {
        std::lock_guard<std::mutex> lock(mutex);
        saved.gain = gain.load();
        const bool unresolved = hasUnresolvedRestore();
        if (pendingRestore && unresolved) {
            buffer = pendingRestore->state;
            return;
        }
        SoundSnapshot snapshot;
        const bool haveSnapshot = session.snapshot(snapshot);
        // JUCE may save on quit while a restore is still booting. Keep the
        // supplied SRAM until that boot, or a newer successful boot, can replace it.
        if (pendingRestore &&
            (!haveSnapshot || snapshot.source.generation < pendingRestore->generation)) {
            buffer = pendingRestore->state;
            return;
        }
        pendingRestore.reset();
        if (haveSnapshot) {
            saved = soundFromSnapshot(snapshot);
            if (wrapperType == wrapperType_Standalone) saved.savedAtMs = juce::Time::currentTimeMillis();
        } else {
            saved.folder = folder;
            saved.revision = revision;
        }
    }
    buffer = encodeSound(saved);
}

void Processor::setStateInformation(const void* data, int size) {
    restoreState(data, size, {});
}

void Processor::restoreState(const void* data, int size, const juce::String& fileName) {
    const bool startup = wrapperType == wrapperType_Standalone && standaloneStarting.exchange(false);
    if (startup && fileName.isEmpty() && skipInitialResume) return;
    SavedSound saved;
    juce::String error;
    if (!decodeSound(data, size, saved, error)) {
        session.reportError("Saved state rejected: " + error.toStdString());
        return;
    }
    auto reason = BootReason::projectRestore;
    NativeSession::RestoreSource restoreSource;
    juce::MemoryBlock restoreStateImage;
    if (wrapperType == wrapperType_Standalone) {
        reason = fileName.isEmpty() ? BootReason::standaloneResume : BootReason::stateFile;
        if (reason == BootReason::stateFile) {
            restoreSource =
                NativeSession::RestoreFile{fileName.replaceCharacters("\r\n\t", "   ").toStdString()};
        } else if (saved.memory) {
            if (startup && saved.savedAtMs == 0)
                saved.savedAtMs =
                    u220::startup::standaloneSettingsFile().getLastModificationTime().toMilliseconds();
            restoreSource = NativeSession::RestoreDate{saved.savedAtMs};
        }
        if (saved.memory) restoreStateImage = encodeSound(saved);
    } else if (saved.memory) {
        restoreSource = NativeSession::RestoreProject{};
        restoreStateImage = juce::MemoryBlock(data, std::size_t(size));
    }

    std::lock_guard<std::mutex> lock(mutex);
    pendingRestore.reset();
    if (saved.folder.isEmpty()) {
        gain.store(saved.gain);
        if (!session.loaded && !folder.isEmpty())
            submitBoot({BootReason::projectRestore, folder.toStdString(), revision, {}, saved.gain});
        return;
    }
    const auto ticket = submitBoot({.reason = reason,
                                    .folder = saved.folder.toStdString(),
                                    .revision = saved.revision,
                                    .memory = saved.memory,
                                    .gain = saved.gain,
                                    .restoreSource = restoreSource,
                                    .cards = saved.cards});
    if (startupDefaultGeneration) restoringOverDefaults.store(true);
    if (!restoreStateImage.isEmpty())
        pendingRestore.emplace(
            PendingRestore{std::move(saved), std::move(restoreSource), std::move(restoreStateImage), ticket});
}

bool Processor::hasUnresolvedRestore() const noexcept {
    if (!pendingRestore) return false;
    const auto& restore = *pendingRestore;
    return session.lastCompletedRestore() < restore.generation &&
           (!restore.discardOnColdBoot || session.lastCompletedColdBoot() < restore.discardOnColdBoot);
}

bool u220::loadStandaloneStateFile(juce::AudioProcessor& processor, const juce::File& file) {
    auto& u220Processor = static_cast<Processor&>(processor);
    juce::FileInputStream input(file);
    if (!input.openedOk()) return false;

    const auto length = input.getTotalLength();
    if (length <= 0 || length > maxSavedStateBytes) {
        u220Processor.session.reportError("Saved state rejected: State size is invalid");
        return true;
    }

    // Read one extra byte so a file that grows after the size check is rejected.
    juce::MemoryBlock data(std::size_t(length) + 1);
    int count = 0;
    while (count < int(data.getSize())) {
        const int received =
            input.read(static_cast<char*>(data.getData()) + count, int(data.getSize()) - count);
        if (received <= 0) break;
        count += received;
    }
    if (!input.getStatus().wasOk() || count != length) {
        u220Processor.session.reportError("Saved state rejected: File changed or could not be read completely");
        return true;
    }
    u220Processor.restoreState(data.getData(), count, file.getFileName());
    return true;
}
