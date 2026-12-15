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
        if (!slots[slot].path.empty() && !slots[slot].mounted)
            result += " | PCM slot " + std::to_string(slot + 1) + " unavailable";
    return result;
}

void captureSound(const u220::Engine& engine, SoundSnapshot& snapshot) noexcept {
    const auto* media = engine.cardMedia();
    const auto cardRevision = media ? media->revision : 0;
    if (snapshot.cardRevision != cardRevision) {
        snapshot.cards = media ? media->assignments : u220::CardAssignments{};
        snapshot.cardRevision = cardRevision;
    }
    const auto& revisions = engine.ramPageRevisions();
    if (snapshot.source.generation != engine.generation()) {
        const auto& source = engine.source();
        snapshot.source.directory.fill(0);
        std::copy(source.directory.begin(), source.directory.end(), snapshot.source.directory.begin());
        snapshot.source.revision = source.revision;
        snapshot.source.generation = engine.generation();
        snapshot.source.gain = engine.restoredGain();
        snapshot.memory = engine.ram();
        snapshot.pageRevisions = revisions;
        return;
    }

    // Each mailbox slot can be several blocks behind the publisher. Compare
    // its own page revisions so unchanged pages can be kept in place.
    for (std::size_t page = 0; page < revisions.size(); ++page) {
        if (snapshot.pageRevisions[page] == revisions[page]) continue;
        const auto offset = page * u220::batteryPageSize;
        std::copy_n(engine.ram().data() + offset, u220::batteryPageSize, snapshot.memory.data() + offset);
        snapshot.pageRevisions[page] = revisions[page];
    }
}
} // namespace

NativeSession::NativeSession(SaveRomLocation save, WorkerSignal* idle)
    : message("Choose your ROM folder in Config."), idleWake(idle), saveRomLocation(std::move(save)),
      worker([this] { run(); }) {
}

NativeSession::~NativeSession() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopping = true;
        ++generation;
    }
    wake.notify();
    worker.join();
    delete nextCards.exchange(nullptr);
    delete retiredCards.exchange(nullptr);
}

std::uint64_t NativeSession::request(BootRequest request) {
    std::uint64_t ticket;
    {
        std::lock_guard<std::mutex> lock(mutex);
        ticket = ++generation;
        if (request.reason == BootReason::startupDefault) {
            startupGeneration = ticket;
            startupFallback.emplace(
                BootRequest{BootReason::startupDefault, request.folder, request.revision, {}, request.gain});
        }
        pendingRequest = std::move(request);
        pendingCardRequest.reset();
        if (latestCardResult.outcome == CardOutcome::pending) latestCardResult = {CardOutcome::cancelled, {}};
        busy.store(true);
    }
    wake.notify();
    return ticket;
}

std::uint64_t NativeSession::requestCard(unsigned slot, std::string path) {
    if (slot >= u220::pcmCardSlotCount) return 0;
    std::uint64_t requestId;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!loaded || busy || fault || (path.empty() && cardSlots[slot].path.empty())) return 0;
        message = path.empty() ? "Removing PCM card..." : "Checking card...";
        pendingCardRequest = CardRequest{slot, std::move(path)};
        requestId = ++cardRequestId;
        latestCardResult = {CardOutcome::pending, {}};
        busy.store(true);
    }
    wake.notify();
    return requestId;
}

NativeSession::CardResult NativeSession::cardResult(std::uint64_t requestId) const {
    std::lock_guard<std::mutex> lock(mutex);
    if (requestId != cardRequestId) return {CardOutcome::cancelled, {}};
    return latestCardResult;
}

bool NativeSession::updateCardSlots(std::uint64_t& revision, u220::PcmCardSlots& slots) const {
    std::lock_guard<std::mutex> lock(mutex);
    if (revision == cardRevision) return false;
    slots = cardSlots;
    revision = cardRevision;
    return true;
}

std::string NativeSession::status() {
    std::lock_guard<std::mutex> lock(mutex);
    return message;
}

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
    if (!roms) roms = u220::prepareRoms(request.folder, request.revision, request.inspection.get());
    if (cancelled()) return {};
    if (roms->directory.size() >= 1024) throw std::runtime_error("ROM path exceeds state capacity");
    if (!request.memory) {
        std::lock_guard<std::mutex> lock(mutex);
        if (ticket != generation) return {};
        message = "Running firmware...";
    }

    const bool useRequestedCards =
        bootPolicy(request.reason).useSavedCards ||
        (request.memory && std::holds_alternative<DefaultStatus>(request.restoreSource));
    if (useRequestedCards) slots = std::move(request.cards);
    auto images = u220::prepareCards(slots, useRequestedCards ? u220::CardImages{} : state.activeImages);
    const auto makeEngine = [&] {
        return std::make_unique<u220::Engine>(
            roms, request.memory.get(), engineGeneration, request.gain,
            u220::prepareCardMedia(*roms, slots, images, cardRevision + 1));
    };
    auto engine = makeEngine();
    bool ready = request.memory ? engine->bootRetained(cancelled) : engine->initializeBlank(cancelled);
    if (cancelled()) return {};
    if (!ready && request.memory && !request.defaultPath.empty() &&
        request.reason != BootReason::userDefault && engine->view().fault.empty()) {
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
                message = request->memory ? "Restoring saved session..." : "Reading and verifying ROM files...";
            }
        }

        if (cardRequest) {
            try {
                const auto slot = cardRequest->slot;
                slots[slot] = {};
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
                message = std::move(status);
                busy.store(false);
            } catch (const std::exception& error) {
                std::lock_guard<std::mutex> lock(mutex);
                if (ticket != generation) continue;
                latestCardResult = {CardOutcome::failed, error.what()};
                message = "PCM card change failed: " + latestCardResult.detail;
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
                message = std::move(result);
                busy.store(pendingRequest.has_value());
            }
        }
    }
}
void NativeSession::setPanelButtons(std::uint16_t buttons, bool chord, std::uint16_t cancelled,
                                    std::uint16_t tapped) noexcept {
    panelButtons.set(buttons, chord, cancelled, tapped);
    if (idleWake) idleWake->notify();
}

bool NativeSession::needsFirmwareService() const noexcept {
    return pending.load(std::memory_order_acquire) || nextCards.load(std::memory_order_acquire) ||
           panelButtons.pending();
}
void NativeSession::clearPanelButtons() noexcept {
    panelButtons.clear();
}
float NativeSession::beginBlock() noexcept {
    float restoredGain = -1.f;
    const auto write = retiredWrite.load(std::memory_order_relaxed);
    const auto read = retiredRead.load(std::memory_order_acquire);

    // Leave the candidate pending until there is room to return the old engine.
    if (write - read < retired.size()) {
        if (auto* next = pending.exchange(nullptr, std::memory_order_acq_rel)) {
            if (audio) {
                retired[write % retired.size()] = audio;
                retiredWrite.store(write + 1, std::memory_order_release);
                wake.notify();
            }
            audio = next;
            restoredGain = audio->restoredGain();
            fault.store(false);
            loaded.store(true);
        }
    }

    if (!retiredCards.load(std::memory_order_acquire)) {
        if (auto* update = nextCards.exchange(nullptr, std::memory_order_acq_rel)) {
            if (audio && audio->generation() == update->generation) audio->swapCards(update->media);
            retiredCards.store(update, std::memory_order_release);
            wake.notify();
        }
    }

    const auto buttons = panelButtons.take();
    if (audio) audio->panel(buttons.keys(), buttons.cancelled);
    return restoredGain;
}

bool NativeSession::midi(const std::uint8_t* data, std::size_t size) noexcept {
    return audio && !fault.load() && audio->midi(data, size);
}

bool NativeSession::midiInputEmpty() const noexcept {
    return !audio || audio->midiInputEmpty();
}

std::uint64_t NativeSession::audioGeneration() const noexcept {
    return audio && !fault.load() ? audio->generation() : 0;
}
bool NativeSession::takeMidiOut(std::uint8_t& byte) noexcept {
    return audio && audio->takeMidiOut(byte);
}
bool NativeSession::takeMidiOutOverflow() noexcept {
    return audio && audio->takeMidiOutOverflow();
}
bool NativeSession::render(float* l, float* r, std::size_t n, double rate,
                           const u220::DirectOutputs& direct) noexcept {
    if (audio && !fault.load()) {
        if (audio->render(l, r, n, rate, direct)) return true;
        recordRenderFault();
    }
    std::fill_n(l, n, 0);
    std::fill_n(r, n, 0);
    for (auto* channel : direct)
        if (channel) std::fill_n(channel, n, 0);
    return false;
}
void NativeSession::recordRenderFault(bool idle) noexcept {
    faultMailbox.publish([&](u220::EngineFault& details) {
        details = audio->faultDetails();
        details.idle = idle;
    });
    fault.store(true);
}

void NativeSession::advanceWithoutOutput(std::size_t count, double rate) noexcept {
    if (audio && !fault.load() && !audio->advanceWithoutOutput(count, rate)) recordRenderFault(true);
}

void NativeSession::publish(float gain) noexcept {
    if (!audio) return;
    const auto generation = audio->generation();
    const auto& lcd = audio->lcd();
    const auto midiLed = audio->midiLed();
    if (generation != publishedDisplayGeneration || midiLed != publishedDisplay.midiLed ||
        !lcd.samePanelContent(publishedDisplay.lcd)) {
        if (displayMailbox.publish([&](PanelDisplay& frame) { frame = {lcd, midiLed}; })) {
            publishedDisplay = {lcd, midiLed};
            publishedDisplayGeneration = generation;
        }
    }
    const auto revision = audio->ramRevision();
    const auto* media = audio->cardMedia();
    const auto cardRevision = media ? media->revision : 0;
    if (generation == publishedGeneration && revision == publishedRamRevision &&
        cardRevision == publishedCardRevision && gain == publishedGain)
        return;
    if (soundMailbox.publish([&](SoundSnapshot& snapshot) {
            captureSound(*audio, snapshot);
            snapshot.source.gain = gain;
        })) {
        publishedGain = gain;
        publishedGeneration = generation;
        publishedRamRevision = revision;
        publishedCardRevision = cardRevision;
    }
}

bool NativeSession::display(PanelDisplay& frame) const noexcept {
    if (!displayMailbox.read([&](const PanelDisplay& current) { frame = current; })) return false;
    if (fault.load()) frame.midiLed = false;
    return true;
}

template <class Read> bool NativeSession::readSoundLocked(Read&& read) const {
    // Match a committed boot even if a paused host has yet to call
    // processBlock. Prefer live SRAM once that generation publishes.
    while (soundMailbox.hasValue()) {
        bool current = false;
        if (soundMailbox.read([&](const SoundSnapshot& live) {
                current = !havePrepared || live.source.generation == preparedState.source.generation;
                if (current) read(live);
            })) {
            if (current) return true;
            break;
        }
        std::this_thread::yield();
    }
    if (!havePrepared) return false;
    read(preparedState);
    return true;
}

bool NativeSession::snapshot(SoundSnapshot& snapshot) const {
    std::lock_guard<std::mutex> lock(mutex);
    if (!readSoundLocked([&](const SoundSnapshot& current) { snapshot = current; })) return false;
    // A paused host can save after a card operation completes, before the
    // next audio block adopts its media. Save the assignment for this engine.
    if (snapshot.source.generation == activeGeneration && snapshot.cardRevision != cardRevision)
        snapshot.cards = u220::packCards(cardSlots);
    return true;
}

bool NativeSession::soundSource(SoundSource& source) const {
    std::lock_guard<std::mutex> lock(mutex);
    return readSoundLocked([&](const SoundSnapshot& current) { source = current.source; });
}

std::optional<u220::EngineFault> NativeSession::faultDetails() const noexcept {
    if (!fault.load()) return std::nullopt;
    u220::EngineFault details;
    if (!faultMailbox.read([&](const u220::EngineFault& published) { details = published; }) || !fault.load())
        return std::nullopt;
    return details;
}

void NativeSession::reportError(std::string error) {
    std::lock_guard<std::mutex> lock(mutex);
    message = std::move(error);
}
