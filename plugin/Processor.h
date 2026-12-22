#pragma once

#include <future>
#include "NativeSession.h"
#include "UserDefault.h"
#include "NativeSysexPorts.h"
#include <juce_audio_utils/juce_audio_utils.h>

class Processor final : public juce::AudioProcessor {
    WorkerSignal idleWake; // Outlives both producers.
public:
    explicit Processor(juce::File romDefaults = {}, std::shared_ptr<MidiTransferBackend> backend = {});
    const juce::String getName() const override { return "U-220 Emulator"; }
    ~Processor() override;
    // Published only during preparation. The editor never takes the firmware lock.
    std::atomic<int> diagnosticRateHz{0}, diagnosticBlockSize{0};
    void prepareToPlay(double rate, int maximumBlockSize) override;
    void enableIdleService();
    void requestAudition() noexcept {
        audition.store(true);
        idleWake.notify();
    }
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processTimedBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&, std::int64_t& lockWaitNanoseconds);

    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 10; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return getName(); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    void restoreState(const void*, int, const juce::String& fileName);
    void selectFirmware(const juce::String& path, unsigned revision);
    void initializeBlank(std::uint64_t confirmedRecovery = 0);
    std::uint64_t recoveryTicket();
    bool discardUnresolved(std::uint64_t confirmedTicket);
    bool saveResume(juce::PropertySet&);
    enum class DefaultAction { save, enable, disable, restore, clear };
    u220::startup::DefaultInfo defaultInfo(unsigned rev) const;
    juce::String changeDefault(DefaultAction, unsigned rev, bool confirmed = false,
                               const u220::startup::DefaultInfo* expected = nullptr);
    bool defaultChanged(unsigned rev, const u220::startup::DefaultInfo&) const;
    bool transferBusy() const noexcept {
        return sysexPorts.inputInFlight() || settling.load(std::memory_order_acquire);
    }
    bool resumeOnLaunch() const;
    bool setResumeOnLaunch(bool);
    void warmBoot();
    std::pair<juce::String, unsigned> configuredRoms();
    struct FirmwareScan {
        std::vector<bool> matches;
        std::string error;
    };
    std::future<FirmwareScan> scanFirmware(juce::String, bool selectFolder);
    juce::String status();
    std::uint64_t statusRevision() const noexcept {
        return session.statusRevision() * 2 + unsigned(hostRateSupported.load());
    }
    std::future<juce::String> exportSysex(juce::File, bool allowIncomplete);

    NativeSession session;
    NativeSysexPorts sysexPorts;
    unsigned editorZoom = 100;
    std::atomic<bool> audition{false};
    std::atomic<float> gain{.75f};
    std::atomic<unsigned> midiRecoveries{0}, lateBlocks{0}, sysexDeferrals{0}, mirrorLimitHits{0};
    std::atomic<std::int64_t> maximumWaitUs{0};

private:
    friend struct RestoreTestAccess;
    const juce::File settingsPath;
    bool skipInitialResume = false;
    struct RenderBlock {
        float* left = nullptr;
        float* right = nullptr;
        u220::DirectOutputs direct{};
        int offset = 0;
    };

    SavedSound soundFromSnapshot(const SoundSnapshot&) const;
    void processAudioBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&, std::int64_t* lockWait);
    void beginAudioBlock() noexcept;
    void deliverDueSysex() noexcept;
    void renderUntil(RenderBlock&, int end) noexcept;
    bool beginFirmwareBlock() noexcept;
    void deliverHostMidi(RenderBlock&, int samples, const juce::MidiBuffer&) noexcept;
    void finishFirmwareBlock(RenderBlock&, int samples, bool publish = true) noexcept;
    void idleLoop();
    bool hasIdleWork() const noexcept;
    void stopAudition() noexcept;
    void recoverMidiOverload() noexcept;
    void advanceMidiRecovery() noexcept;

    // Called under mutex so the configured identity and submitted boot agree.
    std::uint64_t submitBoot(NativeSession::BootRequest);

    std::mutex mutex;
    juce::String folder;
    unsigned revision = 2;
    std::uint64_t configurationRevision = 0;
    std::uint64_t startupDefaultGeneration = 0;
    std::atomic<bool> restoringOverDefaults{false};
    struct PendingRestore {
        SavedSound sound;
        NativeSession::RestoreSource source;
        juce::MemoryBlock state;
        std::uint64_t generation;
        std::uint64_t discardOnColdBoot = 0;
    };
    std::optional<PendingRestore> pendingRestore;
    // An engaged empty block marks invalid input outside the retention limit.
    std::optional<juce::MemoryBlock> rejectedState;
    std::uint64_t restoreSequence = 0;
    void saveStateLocked(juce::MemoryBlock&);
    bool recoveryLocked() const noexcept { return rejectedState.has_value() || hasUnresolvedRestore(); }
    bool hasUnresolvedRestore() const noexcept; // Under mutex.
    void bootFromConfig(const juce::String&, unsigned, std::unique_ptr<u110::RomInspection> = {});
    std::atomic<bool> standaloneStarting{true};
    std::atomic<bool> hostRateSupported{true};
    // Cap work already in flight when a suspended host resumes. Keep the
    // 5 ms worker cadence unchanged so this does not add timer wake-ups.
    static constexpr int maxIdleSliceFrames = 16;
    static int idleSliceSize(int hostFrames) noexcept;
    int idleSliceFrames = maxIdleSliceFrames;
    double hostRate = 48000;
    int auditionRemaining = -1;
    int sysexRemaining = 0;
    bool waitingForSpace = false;
    static int serviceFrames(int slice, bool longSuspension) noexcept {
        return longSuspension ? slice * 2 : slice;
    }
    // The firmware owner alone counts samples. Config only reads the gate.
    std::atomic<bool> settling{false};
    int quietFrames = 0;
    void updateTransferGate(int samples) noexcept;
    enum class MidiRecovery { none, waitForQueue, releasing };
    MidiRecovery midiRecovery = MidiRecovery::none;
    // Zero marks the interval while the audio thread replaces the live trim.
    std::atomic<std::uint64_t> gainGeneration{0};
    std::uint64_t audioGeneration = 0;
    float gainNow = .75f;
    juce::ThreadPool& backgroundFiles(); // Under mutex.
    std::unique_ptr<juce::ThreadPool> filePool;

    // One firmware owner at a time. The worker releases after each short slice.
    std::mutex firmwareMutex;
    std::atomic<bool> hostWaiting{false}, stopIdle{false}, idleEnabled{false}, pendingFirmwareTail{false};
    std::atomic<std::int64_t> lastHostBlock{0}, idleThresholdMs{250};
    std::atomic<std::uint64_t> cleanupGeneration{0};
    void releaseCompletedRestore();
    std::thread idleWorker;
};
