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
    const std::lock_guard lock(mutex);
    saveStateLocked(buffer);
}

void Processor::saveStateLocked(juce::MemoryBlock& buffer) {
    if (rejectedState) {
        buffer = *rejectedState;
        return;
    }
    SoundSnapshot snapshot;
    const bool haveSnapshot = session.snapshot(snapshot);
    if (pendingRestore && (hasUnresolvedRestore() || !haveSnapshot ||
                           snapshot.source.generation < pendingRestore->generation)) {
        // A manual import has a separate source file. On failure the live
        // instrument is still the user's sound, not the rejected import.
        if (!haveSnapshot || !std::holds_alternative<NativeSession::RestoreFile>(pendingRestore->source)) {
            buffer = pendingRestore->state;
            return;
        }
    } else {
        pendingRestore.reset();
    }
    SavedSound saved;
    if (haveSnapshot) {
        saved = soundFromSnapshot(snapshot);
        if (wrapperType == wrapperType_Standalone) saved.savedAtMs = juce::Time::currentTimeMillis();
    } else {
        saved.folder = folder;
        saved.revision = revision;
        saved.gain = gain.load();
    }
    buffer = encodeSound(saved);
}

bool Processor::saveResume(juce::PropertySet& settings) {
    const std::lock_guard lock(mutex);
    // The firmware worker can change status while the snapshot is encoded.
    const auto safeToSave = [this] {
        return resumeOnLaunch() && !recoveryLocked() && !session.busy && !session.fault &&
               !transferBusy() && session.loaded && !sysexPorts.interruption();
    };
    if (!safeToSave()) return false;
    juce::MemoryBlock data;
    saveStateLocked(data);
    const auto encoded = data.toBase64Encoding();
    if (!safeToSave() || encoded.isEmpty()) return false;
    settings.setValue("filterState", encoded);
    return true;
}

std::uint64_t Processor::recoveryTicket() {
    const std::lock_guard lock(mutex);
    return recoveryLocked() ? restoreSequence : 0;
}

bool Processor::discardUnresolved(std::uint64_t confirmedTicket) {
    const std::lock_guard lock(mutex);
    if (!confirmedTicket || confirmedTicket != restoreSequence || session.busy || !recoveryLocked())
        return false;
    rejectedState.reset();
    pendingRestore.reset();
    session.reportError("Unresolved state discarded. Future saves use the current sound.");
    return true;
}

void Processor::setStateInformation(const void* data, int size) {
    restoreState(data, size, {});
}

void Processor::restoreState(const void* data, int size, const juce::String& fileName) {
    const std::lock_guard lock(mutex);
    const bool manual = fileName.isNotEmpty();
    if (manual && recoveryLocked()) {
        session.reportError("Resolve or discard the previous state in Config before loading a file.");
        return;
    }
    const bool startup = wrapperType == wrapperType_Standalone && standaloneStarting.exchange(false);
    if (startup && fileName.isEmpty() && skipInitialResume) return;
    SavedSound saved;
    juce::String error;
    if (!decodeSound(data, size, saved, error)) {
        if (!manual) {
            ++restoreSequence;
            // Never allocate based on a rejected, unbounded size. Retain a
            // previous recoverable payload if the replacement was truncated.
            if (data && size > 0 && size <= maxSavedStateBytes) {
                rejectedState.emplace(data, std::size_t(size));
                pendingRestore.reset();
            } else if (!recoveryLocked()) {
                rejectedState.emplace();
            }
        }
        session.reportError("Saved state rejected: " + error.toStdString() +
                            (manual ? "" : " Open Config for recovery."));
        return;
    }
    auto reason = BootReason::projectRestore;
    NativeSession::RestoreSource restoreSource;
    juce::MemoryBlock restoreStateImage(data, std::size_t(size));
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
    } else if (saved.memory) {
        restoreSource = NativeSession::RestoreProject{};
    }

    ++restoreSequence;
    rejectedState.reset();
    pendingRestore.reset();
    if (saved.folder.isEmpty() && !saved.memory &&
        saved.cards[0].path.empty() && saved.cards[1].path.empty()) {
        gain.store(saved.gain);
        if (!session.loaded && !folder.isEmpty())
            submitBoot({BootReason::projectRestore, folder.toStdString(), revision, {}, saved.gain});
        return;
    }
    // A foreign drive or root must not become a relative lookup on this host.
    // Reuse a local folder only with the revision recorded in the state.
    if (saved.folder.isEmpty() || !u220::pathFromUtf8(saved.folder.toStdString()).is_absolute()) {
        if (folder.isEmpty() || !u220::pathFromUtf8(folder.toStdString()).is_absolute()) {
            pendingRestore.emplace(PendingRestore{std::move(saved), std::move(restoreSource),
                                                  std::move(restoreStateImage), UINT64_MAX});
            session.reportError("Saved sound needs a ROM folder. Select it in Config.");
            return;
        }
        saved.folder = folder;
    }
    const auto ticket = submitBoot({.reason = reason,
                                    .folder = saved.folder.toStdString(),
                                    .revision = saved.revision,
                                    .memory = saved.memory,
                                    .gain = saved.gain,
                                    .restoreSource = restoreSource,
                                    .cards = saved.cards});
    if (startupDefaultGeneration) restoringOverDefaults.store(true);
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
    if (!input.openedOk()) {
        u220Processor.session.reportError("Could not open the selected state file.");
        return false;
    }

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

void u220::restoreResume(juce::AudioProcessor& processor, const juce::String& encoded) {
    if (encoded.isEmpty()) return;
    // JUCE MemoryBlock uses a decimal length followed by its own six-bit
    // alphabet. Bound the prefix before JUCE can allocate from it.
    const auto prefix = encoded.substring(0, 7).upToFirstOccurrenceOf(".", false, false);
    juce::MemoryBlock data;
    if (prefix.length() <= 6 && prefix.containsOnly("0123456789")) {
        const int length = prefix.getIntValue();
        if (length > 0 && length <= maxSavedStateBytes && prefix == juce::String(length) &&
            encoded.length() == prefix.length() + 1 + (8 * length + 5) / 6 &&
            data.fromBase64Encoding(encoded) && data.toBase64Encoding() == encoded) {
            processor.setStateInformation(data.getData(), length);
            return;
        }
    }
    processor.setStateInformation(nullptr, 0);
}

void u220::saveResume(juce::AudioProcessor& processor, juce::PropertySet& settings) {
    static_cast<Processor&>(processor).saveResume(settings);
}

bool u220::allowStandaloneReset(juce::AudioProcessor& processor) {
    auto& unit = static_cast<Processor&>(processor);
    if (!unit.recoveryTicket() && !unit.session.busy) return true;
    unit.session.reportError("Finish loading or discard unresolved state in Config before resetting.");
    return false;
}
