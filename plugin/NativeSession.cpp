#include "NativeSession.h"
#include <algorithm>

void NativeSession::captureSound(const u220::Engine& engine, SoundSnapshot& snapshot) noexcept {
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

std::uint64_t NativeSession::requestCard(unsigned slot, std::string path, std::string expectedDigest) {
    if (slot >= u220::pcmCardSlotCount) return 0;
    std::uint64_t requestId;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!loaded || busy || fault || (path.empty() && cardSlots[slot].path.empty())) return 0;
        const bool relink = !expectedDigest.empty();
        if (relink && (path.empty() || cardSlots[slot].mounted || cardSlots[slot].sha256 != expectedDigest))
            return 0;
        setMessageLocked(path.empty() ? "Removing PCM card..." : "Checking card...");
        pendingCardRequest = CardRequest{slot, relink, std::move(path)};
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
    if (revision == cardRevision.load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> lock(mutex);
    slots = cardSlots;
    revision = cardRevision;
    return true;
}

std::string NativeSession::status() {
    std::lock_guard<std::mutex> lock(mutex);
    return message;
}

void NativeSession::setPanelButtons(std::uint16_t buttons, bool chord, std::uint16_t cancelled,
                                    std::uint16_t tapped) noexcept {
    panelButtons.set(buttons, chord, cancelled, tapped);
    if (idleWake) idleWake->notify();
}

bool NativeSession::needsFirmwareService() const noexcept {
    return pending.load(std::memory_order_acquire) || nextCards.load(std::memory_order_acquire) ||
           (panelButtons.pending() && loaded.load() && !fault.load());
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
    const auto panelRevision = audio->panelRevision();
    const auto midiLed = audio->midiLed();
    if (generation != publishedDisplayGeneration || panelRevision != checkedPanelRevision ||
        midiLed != publishedDisplay.midiLed) {
        const auto lcd = audio->panelLcd();
        const bool changed = generation != publishedDisplayGeneration || midiLed != publishedDisplay.midiLed ||
                             !lcd.samePanelContent(publishedDisplay.lcd);
        if (!changed) {
            checkedPanelRevision = panelRevision;
        } else if (displayMailbox.publish([&](PanelDisplay& frame) { frame = {lcd, midiLed}; })) {
            publishedDisplay = {lcd, midiLed};
            publishedDisplayGeneration = generation;
            checkedPanelRevision = panelRevision;
            displaySequence.fetch_add(1, std::memory_order_release);
        }
        // Failed mailbox claims leave the revision pending for the next block.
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
    setMessageLocked(std::move(error));
}
