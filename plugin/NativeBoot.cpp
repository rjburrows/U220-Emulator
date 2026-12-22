#include "BootPolicy.h"
#include "NativeSession.h"
#include "UserDefault.h"
#include <algorithm>
#include <chrono>
#include <juce_core/juce_core.h>
#include <vector>
namespace {
using BootReason = NativeSession::BootReason;
using RomPreference = NativeSession::RomPreference;

using u220::startup::bootPolicy;

std::string readyStatus(const NativeSession::RestoreSource& source, const u220::PcmCardSlots& slots) {
    std::string result = "U220 Ready | Firmware and sound ROMs Running";
    if (const auto* defaults = std::get_if<NativeSession::DefaultStatus>(&source)) {
        result += defaults->loaded ? " | Loaded User Default" : " | Initialised Memory";
        if (defaults->rejected) result += " | User default invalid";
    } else if (const auto* file = std::get_if<NativeSession::RestoreFile>(&source)) {
        result += " | Loaded Previous state from " + file->name;
    } else if (std::holds_alternative<NativeSession::RestoreProject>(source)) {
        result += " | Loaded Previous state";
    } else if (const auto* date = std::get_if<NativeSession::RestoreDate>(&source)) {
        result += " | Loaded Previous state";
        if (date->millis > 0)
            result += " from " + juce::Time(date->millis).formatted("%d %b %Y %H:%M:%S").toStdString();
    }
    for (unsigned slot = 0; slot < slots.size(); ++slot)
        if (!slots[slot].path.empty() && !slots[slot].mounted) {
            result += " | PCM slot " + std::to_string(slot + 1) + " unavailable";
            if (!slots[slot].loadError.empty()) result += " (" + slots[slot].loadError + ")";
        }
    return result;
}

} // namespace

struct NativeSession::WorkerState {
    std::vector<std::unique_ptr<u220::Engine>> owned;
    u220::CardImages activeImages;
    std::shared_ptr<const u220::NativeRoms> activeRoms;
    RestoreSource activeRestoreSource;

    void destroy(u220::Engine* engine) {
        owned.erase(std::remove_if(owned.begin(), owned.end(),
                                   [engine](const auto& candidate) { return candidate.get() == engine; }),
                    owned.end());
    }
};

struct NativeSession::PreparedBoot {
    std::shared_ptr<const u220::NativeRoms> roms;
    u220::PcmCardSlots slots;
    u220::CardImages images;
    std::unique_ptr<u220::Engine> engine;
};

NativeSession::PreparedBoot NativeSession::prepareWithDefault(BootRequest& request, u220::PcmCardSlots slots,
                                                              const WorkerState& state, std::uint64_t ticket,
                                                              std::uint64_t engineGeneration) {
    const auto initialGain = request.gain;
    // Read on the firmware worker. A later project restore supersedes this
    // ticket even if native startup has already begun.
    if (!request.defaultPath.empty()) {
        SavedSound sound;
        auto info = u220::startup::UserDefault(juce::File(juce::String(request.defaultPath)))
                        .read(request.revision, sound);
        const bool use = info.valid && info.enabled;
        request.restoreSource = DefaultStatus{use, info.exists && !info.valid};
        if (use) {
            request.memory = std::move(sound.memory);
            request.cards = std::move(sound.cards);
            request.gain = sound.gain;
        }
    } else if (request.reason == BootReason::cold) {
        request.restoreSource = DefaultStatus{false, false};
    }
    // Validate and consume the folder inspection once, even on retained boot failure.
    const auto cancelled = [&] { return generation.load(std::memory_order_relaxed) != ticket; };
    std::shared_ptr<const u220::NativeRoms> roms;
    if (request.reuseGeneration) {
        for (const auto& candidate : state.owned)
            if (candidate->generation() == request.reuseGeneration) roms = candidate->sharedSource();
    }
    if (!roms)
        roms =
            u220::prepareRoms(u220::pathFromUtf8(request.folder), request.revision, request.inspection.get());
    if (cancelled()) return {};
    if (roms->directory.size() >= u220::romPathCapacity)
        throw std::runtime_error("ROM path exceeds state capacity");
    if (!request.memory) {
        std::lock_guard<std::mutex> lock(mutex);
        if (ticket != generation) return {};
        setMessageLocked("Running firmware...");
    }

    const bool useRequestedCards =
        bootPolicy(request.reason).useSavedCards ||
        (request.memory && std::holds_alternative<DefaultStatus>(request.restoreSource));
    if (useRequestedCards) slots = std::move(request.cards);
    auto images = u220::prepareCards(slots, useRequestedCards ? u220::CardImages{} : state.activeImages);
    const auto makeEngine = [&] {
        return std::make_unique<u220::Engine>(roms, request.memory.get(), engineGeneration, request.gain,
                                              u220::prepareCardMedia(*roms, slots, images, cardRevision + 1));
    };
    auto engine = makeEngine();
    bool ready = request.memory ? engine->bootRetained(cancelled) : engine->initializeBlank(cancelled);
    if (cancelled()) return {};
    if (!ready && request.memory && !request.defaultPath.empty() && request.reason != BootReason::userDefault &&
        engine->view().fault.empty()) {
        // Only a rejected automatic retained image permits blank initialization.
        // Never reinterpret ROM, engine, card or manual restore errors as bad defaults.
        engine.reset();
        request.memory.reset();
        request.gain = initialGain;
        request.restoreSource = DefaultStatus{false, true};
        slots = {};
        images = {};
        engine = makeEngine();
        ready = engine->initializeBlank(cancelled);
    }
    if (!ready) {
        if (cancelled()) return {};
        const auto view = engine->view();
        const auto detail = view.fault.empty() ? "Expected firmware display did not appear" : view.fault;
        throw std::runtime_error("Native boot failed: " + detail + " / " + view.lcd.row(0));
    }
    return {std::move(roms), std::move(slots), std::move(images), std::move(engine)};
}

bool NativeSession::commitBoot(PreparedBoot& boot, BootRequest& request, WorkerState& state,
                               std::uint64_t ticket) {
    u220::Engine* displaced = nullptr;
    std::unique_ptr<CardUpdate> oldCards;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (ticket != generation) return false;
        auto* candidate = boot.engine.get();
        state.owned.push_back(std::move(boot.engine));
        oldCards.reset(nextCards.exchange(nullptr, std::memory_order_acq_rel));
        state.activeImages = std::move(boot.images);
        state.activeRoms = boot.roms;
        state.activeRestoreSource = std::move(request.restoreSource);
        activeGeneration = candidate->generation();
        cardSlots = std::move(boot.slots);
        ++cardRevision;
        captureSound(*candidate, preparedState);
        havePrepared = true;
        if (bootPolicy(request.reason).restore) completedRestore.store(ticket);
        if (request.reason == BootReason::cold) completedColdBoot.store(ticket);
        displaced = pending.exchange(candidate, std::memory_order_acq_rel);
        startupFallback.reset();
    }
    if (displaced) state.destroy(displaced);
    if (idleWake) idleWake->notify();
    return true;
}

bool NativeSession::persistRomPreference(const BootRequest& request,
                                         const u220::NativeRoms& roms) const noexcept {
    const auto preference = bootPolicy(request.reason).preference;
    if (preference == RomPreference::unchanged || !saveRomLocation) return true;
    try {
        return saveRomLocation(roms, preference);
    } catch (const std::exception&) {
        return false;
    }
}

void NativeSession::run() {
    WorkerState state;
    std::string fallbackError;
    std::uint64_t fallbackTicket = 0;
    for (;;) {
        wake.wait();
        delete retiredCards.exchange(nullptr, std::memory_order_acq_rel);
        auto read = retiredRead.load(std::memory_order_relaxed);
        const auto write = retiredWrite.load(std::memory_order_acquire);
        while (read != write)
            state.destroy(retired[read++ % retired.size()]);
        retiredRead.store(read, std::memory_order_release);

        std::optional<BootRequest> request;
        std::optional<CardRequest> cardRequest;
        u220::PcmCardSlots slots;
        std::uint64_t ticket, engineGeneration = 0;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (stopping) return;
            ticket = generation;
            request.swap(pendingRequest);
            cardRequest.swap(pendingCardRequest);
            if (!request && !cardRequest) continue;
            slots = cardSlots;
            if (request) {
                engineGeneration = request->reason == BootReason::startupDefault ? startupGeneration : ticket;
                setMessageLocked(request->memory ? "Restoring saved session..."
                                                 : "Reading and verifying ROM files...");
            }
        }

        if (cardRequest) {
            try {
                const auto slot = cardRequest->slot;
                if (!cardRequest->relink) slots[slot] = {};
                slots[slot].path = std::move(cardRequest->path);
                auto images = u220::prepareCards(slots, state.activeImages, slot);
                auto update = std::make_unique<CardUpdate>(
                    CardUpdate{activeGeneration,
                               u220::prepareCardMedia(*state.activeRoms, slots, images, cardRevision + 1)});
                auto status = readyStatus(state.activeRestoreSource, slots);
                std::lock_guard<std::mutex> lock(mutex);
                if (ticket != generation) continue;
                state.activeImages = std::move(images);
                cardSlots = std::move(slots);
                ++cardRevision;
                delete nextCards.exchange(update.release(), std::memory_order_acq_rel);
                if (idleWake) idleWake->notify();
                latestCardResult = {CardOutcome::succeeded, {}};
                setMessageLocked(std::move(status));
                busy.store(false);
            } catch (const std::exception& error) {
                std::lock_guard<std::mutex> lock(mutex);
                if (ticket != generation) continue;
                latestCardResult = {CardOutcome::failed, error.what()};
                setMessageLocked("PCM card change failed: " + latestCardResult.detail);
                busy.store(false);
            }
            continue;
        }

        const bool restore = bootPolicy(request->reason).restore;
        const auto restoreFailure = fallbackTicket == ticket ? std::exchange(fallbackError, {}) : std::string{};
        std::string result;
        try {
            auto boot = prepareWithDefault(*request, std::move(slots), state, ticket, engineGeneration);
            if (!boot.engine) continue;
            result = readyStatus(request->restoreSource, boot.slots);
            if (!restoreFailure.empty()) result += " | " + restoreFailure;
            if (!commitBoot(boot, *request, state, ticket)) continue;
            if (!persistRomPreference(*request, *boot.roms))
                result += " | Could not save the default ROM location.";
        } catch (const std::exception& error) {
            result = "Load failed: " + std::string(error.what());
            if (restore && restoreFailure.empty()) {
                std::lock_guard<std::mutex> lock(mutex);
                if (ticket == generation && !havePrepared && startupFallback) {
                    fallbackError = result;
                    fallbackTicket = ticket;
                    pendingRequest = std::move(startupFallback);
                    startupFallback.reset();
                    wake.notify();
                    continue;
                }
            }
            if (!restoreFailure.empty()) result = restoreFailure + " | Default ROM boot: " + result;
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (ticket == generation) {
                setMessageLocked(std::move(result));
                busy.store(pendingRequest.has_value());
            }
        }
    }
}
