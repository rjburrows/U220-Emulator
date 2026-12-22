#pragma once
#include "engine.h"
#include "PanelMailbox.h"
#include "PanelInput.h"
#include <atomic>
#include <functional>
#include "WorkerSignal.h"
#include <mutex>
#include <optional>
#include <thread>
#include <variant>
class NativeSession {
public:
    enum class RomPreference { unchanged, ifMissing, replace };
    using SaveRomLocation = std::function<bool(const u220::NativeRoms&, RomPreference)>;
    explicit NativeSession(SaveRomLocation = {}, WorkerSignal* idle = nullptr);
    bool needsFirmwareService() const noexcept;
    ~NativeSession();
    enum class BootReason {
        startupDefault,
        userDefault,
        projectRestore,
        standaloneResume,
        stateFile,
        relink,
        config,
        cold,
        warm
    };
    struct RestoreProject {};
    struct DefaultStatus {
        bool loaded;
        bool rejected;
    };
    struct RestoreDate {
        std::int64_t millis;
    };
    struct RestoreFile {
        std::string name;
    };
    using RestoreSource = std::variant<std::monostate, RestoreProject, RestoreDate, RestoreFile, DefaultStatus>;
    struct BootRequest {
        BootReason reason;
        std::string folder;
        unsigned revision;
        std::shared_ptr<const u220::BatteryImage> memory;
        float gain;
        std::uint64_t reuseGeneration = 0;
        std::unique_ptr<u110::RomInspection> inspection;
        RestoreSource restoreSource;
        u220::PcmCardSlots cards;
        std::string defaultPath;
    };
    std::uint64_t request(BootRequest);
    enum class CardOutcome { pending, succeeded, failed, cancelled };
    struct CardResult {
        CardOutcome outcome;
        std::string detail;
    };
    std::uint64_t requestCard(unsigned slot, std::string path, std::string expectedDigest = {}); // zero if declined
    CardResult cardResult(std::uint64_t requestId) const;
    bool updateCardSlots(std::uint64_t& revision, u220::PcmCardSlots&) const;
    bool snapshot(SoundSnapshot&) const;
    bool soundSource(SoundSource&) const;
    bool render(float*, float*, std::size_t, double, const u220::DirectOutputs&) noexcept;
    void advanceWithoutOutput(std::size_t count, double rate) noexcept;
    bool midi(const std::uint8_t*, std::size_t) noexcept;
    std::size_t midiInputSpace() const noexcept { return audio ? audio->midiInputSpace() : 0; }
    bool midiInputEmpty() const noexcept;
    std::uint64_t audioGeneration() const noexcept;
    bool takeMidiOut(std::uint8_t&) noexcept;
    bool takeMidiOutOverflow() noexcept;
    float beginBlock() noexcept; // returns newly adopted master gain, or -1

    // Firmware owner only, following publish().
    bool soundPublished() const noexcept {
        return audio && audio->generation() == publishedGeneration &&
               audio->ramRevision() == publishedRamRevision;
    }
    void publish(float gain) noexcept;
    std::string status();
    std::uint64_t statusRevision() const noexcept { return messageRevision.load(std::memory_order_acquire); }
    void reportError(std::string);
    std::uint64_t displayRevision() const noexcept { return displaySequence.load(std::memory_order_acquire); }
    bool display(PanelDisplay&) const noexcept;
    std::optional<u220::EngineFault> faultDetails() const noexcept;
    std::uint64_t lastCompletedRestore() const noexcept { return completedRestore.load(); }
    std::uint64_t lastCompletedColdBoot() const noexcept { return completedColdBoot.load(); }
    std::atomic<bool> loaded{false}, busy{false}, fault{false};
    void setPanelButtons(std::uint16_t buttons, bool chord = false, std::uint16_t cancelled = 0,
                         std::uint16_t tapped = 0) noexcept;
    void clearPanelButtons() noexcept;

private:
    // Control callers submit requests under mutex. The worker takes the latest
    // request and keeps the prepared snapshot available until audio publishes.
    mutable std::mutex mutex;
    WorkerSignal wake;
    bool stopping = false;
    std::string message;
    std::atomic<std::uint64_t> messageRevision{1};
    void setMessageLocked(std::string next) {
        if (next == message) return;
        message = std::move(next);
        messageRevision.fetch_add(1, std::memory_order_release);
    }
    static void captureSound(const u220::Engine&, SoundSnapshot&) noexcept;
    std::atomic<std::uint64_t> generation{0}, completedRestore{0}, completedColdBoot{0};
    std::uint64_t startupGeneration = 0;
    std::optional<BootRequest> startupFallback;
    std::optional<BootRequest> pendingRequest;
    struct CardRequest {
        unsigned slot;
        bool relink;
        std::string path;
    };
    std::optional<CardRequest> pendingCardRequest;
    std::uint64_t cardRequestId = 0;
    CardResult latestCardResult{CardOutcome::cancelled, {}};
    u220::PcmCardSlots cardSlots;
    std::atomic<std::uint64_t> cardRevision{0};
    std::uint64_t activeGeneration = 0;
    struct CardUpdate {
        std::uint64_t generation;
        std::unique_ptr<u220::CardMedia> media;
    };
    std::atomic<CardUpdate*> nextCards{nullptr}, retiredCards{nullptr};
    SoundSnapshot preparedState;
    bool havePrepared = false;

    PanelInput panelButtons;
    // The worker owns every engine. Exchanging pending transfers exclusive access
    // to its mutable state to the audio thread at a block boundary.
    std::atomic<u220::Engine*> pending{nullptr};
    u220::Engine* audio = nullptr;
    // Audio produces retired pointers. Only the worker drains them and destroys engines.
    std::array<u220::Engine*, 16> retired{};
    std::atomic<unsigned> retiredWrite{0}, retiredRead{0};

    // Audio publishes snapshots. Host and editor readers copy from a claimed slot.
    SnapshotMailbox<PanelDisplay> displayMailbox;
    PanelDisplay publishedDisplay{};
    std::atomic<std::uint64_t> displaySequence{0};
    std::uint64_t publishedDisplayGeneration = 0, checkedPanelRevision = 0;
    SnapshotMailbox<SoundSnapshot> soundMailbox;
    SnapshotMailbox<u220::EngineFault> faultMailbox;
    // Last successful publication, accessed only on the audio thread.
    float publishedGain = -1.f;
    std::uint64_t publishedGeneration = 0, publishedRamRevision = 0, publishedCardRevision = 0;

    void recordRenderFault(bool idle = false) noexcept;
    template <class Read> bool readSoundLocked(Read&& read) const;
    struct WorkerState;
    struct PreparedBoot;
    PreparedBoot prepareWithDefault(BootRequest&, u220::PcmCardSlots, const WorkerState&, std::uint64_t ticket,
                                    std::uint64_t engineGeneration);
    bool commitBoot(PreparedBoot&, BootRequest&, WorkerState&, std::uint64_t ticket);
    bool persistRomPreference(const BootRequest&, const u220::NativeRoms&) const noexcept;
    WorkerSignal* idleWake;
    SaveRomLocation saveRomLocation;
    std::thread worker;
    void run();
};
