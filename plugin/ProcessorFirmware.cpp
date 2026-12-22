#include "Processor.h"
#include "BootPolicy.h"
#include "catalog.h"
using BootReason = NativeSession::BootReason;
void Processor::bootFromConfig(const juce::String& path, unsigned rev,
                               std::unique_ptr<u110::RomInspection> inspection) {
    if (hasUnresolvedRestore() && pendingRestore->sound.revision == rev) {
        auto& restore = *pendingRestore;
        ++restoreSequence;
        restore.discardOnColdBoot = 0;
        restore.generation = submitBoot({.reason = BootReason::relink,
                                         .folder = path.toStdString(),
                                         .revision = rev,
                                         .memory = restore.sound.memory,
                                         .gain = restore.sound.gain,
                                         .inspection = std::move(inspection),
                                         .restoreSource = restore.source,
                                         .cards = restore.sound.cards});
        return;
    }
    SoundSnapshot snapshot;
    std::shared_ptr<const u220::BatteryImage> memory;
    if (session.snapshot(snapshot) && snapshot.source.revision == rev)
        memory = std::make_shared<u220::BatteryImage>(snapshot.memory);
    submitBoot({.reason = BootReason::config,
                .folder = path.toStdString(),
                .revision = rev,
                .memory = std::move(memory),
                .gain = gain.load(),
                .inspection = std::move(inspection)});
}

void Processor::selectFirmware(const juce::String& path, unsigned rev) {
    std::lock_guard<std::mutex> lock(mutex);
    if (hasUnresolvedRestore() && pendingRestore->sound.revision != rev) {
        session.reportError("Saved sound requires firmware " +
                            u220::firmwareVersion(pendingRestore->sound.revision) + ".");
        return;
    }
    bootFromConfig(path, rev);
}

std::uint64_t Processor::submitBoot(NativeSession::BootRequest request) {
    if (u220::startup::readsDefault(request.reason, bool(request.memory))) {
        request.defaultPath =
            u220::startup::UserDefault::path(settingsPath, request.revision).getFullPathName().toStdString();
    }
    ++configurationRevision;
    if (request.reason != BootReason::warm) {
        folder = juce::String(request.folder);
        revision = request.revision;
    }
    return session.request(std::move(request));
}

void Processor::initializeBlank(std::uint64_t confirmedRecovery) {
    SoundSource source;
    std::lock_guard<std::mutex> lock(mutex);
    if (rejectedState || (hasUnresolvedRestore() && confirmedRecovery != restoreSequence)) {
        session.reportError("Resolve or discard the saved state in Config before cold boot.");
        return;
    }
    const bool haveSource = session.soundSource(source);
    if (!haveSource && folder.isEmpty()) return;
    const auto ticket = submitBoot({BootReason::cold,
                                    haveSource ? source.directory.data() : folder.toStdString(),
                                    haveSource ? source.revision : revision,
                                    {},
                                    gain.load()});
    if (pendingRestore) pendingRestore->discardOnColdBoot = ticket;
}

void Processor::warmBoot() {
    SoundSnapshot snapshot;
    std::lock_guard<std::mutex> lock(mutex);
    if (session.snapshot(snapshot)) {
        const auto generation = snapshot.source.generation;
        const auto trim = snapshot.source.gain;
        const auto currentTrim = gainGeneration.load() == generation ? gain.load() : trim;
        submitBoot({BootReason::warm, snapshot.source.directory.data(), snapshot.source.revision,
                    std::make_shared<u220::BatteryImage>(snapshot.memory),
                    gainGeneration.load() == generation ? currentTrim : trim, generation});
    }
}

std::pair<juce::String, unsigned> Processor::configuredRoms() {
    std::lock_guard<std::mutex> lock(mutex);
    return {folder, revision};
}

std::future<Processor::FirmwareScan> Processor::scanFirmware(juce::String path, bool selectFolder) {
    std::lock_guard<std::mutex> lock(mutex);
    if (selectFolder) {
        folder = path;
        ++configurationRevision;
    }
    auto result = std::make_shared<std::promise<FirmwareScan>>();
    auto future = result->get_future();
    backgroundFiles().addJob([this, path, selectFolder, ticket = configurationRevision, result] {
        try {
            FirmwareScan scan;
            auto& matches = scan.matches;
            std::unique_ptr<u110::RomInspection> inspection;
            const auto& firmware = u220::firmwareCatalog();
            try {
                if (selectFolder) {
                    auto specs = u220::catalog();
                    specs.insert(specs.end(), firmware.begin(), firmware.end() - 1);
                    inspection = std::make_unique<u110::RomInspection>(u220::pathFromUtf8(path.toStdString()), specs);
                    matches = inspection->available(firmware);
                    scan.error = inspection->scanError(firmware);
                } else {
                    const u110::RomInspection discovery(u220::pathFromUtf8(path.toStdString()), firmware, 0);
                    matches = discovery.available(firmware);
                    scan.error = discovery.scanError(firmware);
                }
            } catch (const std::exception& error) {
                scan.error = error.what();
            }
            if (selectFolder) {
                std::lock_guard<std::mutex> guard(mutex);
                if (configurationRevision == ticket) {
                    const bool relinking = hasUnresolvedRestore();
                    auto selected = relinking ? pendingRestore->sound.revision : revision;
                    if (!relinking && (selected >= matches.size() || !matches[selected])) {
                        selected = unsigned(matches.size());
                        while (selected && !matches[selected - 1])
                            --selected;
                        selected = selected ? selected - 1 : unsigned(matches.size());
                    }
                    if (selected < matches.size() && matches[selected]) {
                        bootFromConfig(path, selected, std::move(inspection));
                    } else if (relinking && scan.error.empty()) {
                        scan.error = "Saved sound requires firmware " + u220::firmwareVersion(selected) + ".";
                        session.reportError(scan.error);
                    } else {
                        session.reportError(scan.error.empty()
                                                ? "No supported U-220 firmware found in the selected folder."
                                                : "ROM scan failed: " + scan.error);
                    }
                }
            }
            result->set_value(std::move(scan));
        } catch (...) {
            result->set_exception(std::current_exception());
        }
    });
    return future;
}
