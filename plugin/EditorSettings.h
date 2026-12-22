#pragma once

#include "SettingsOverlay.h"
#include "Processor.h"

class EditorSettings final : public SettingsOverlay {
public:
    EditorSettings(Processor&, std::function<void()> close, std::function<void()> zoom,
                   std::function<void()> refresh);
    void open(unsigned page);
    void updateSettings(bool loaded, bool busy, bool fault, const juce::String& status);
    void showCardMenu(unsigned slot, juce::Component&);
    bool updateCards();
    void updateCardNotice();
    const juce::String& cardNotice() const noexcept { return notice; }
    const u220::PcmCardSlot& cardSlot(unsigned slot) const { return displayedCards[slot]; }
    static juce::String cardNumber(unsigned number);
    static juce::String cardDescription(const u220::PcmCardSlot&);
    juce::String supportReport();
    bool isChoosing() const noexcept { return choosing; }

private:
    void refreshCardRows(bool loading);
    bool cardRowsLoading = false;
    void chooseCard(unsigned slot, std::string expectedDigest = {});
    void changeCard(unsigned slot, const juce::File&, std::string expectedDigest = {});
    static void place(juce::Component&, juce::Component&, const char*, juce::Rectangle<int>);
    static void heading(juce::Label&, const juce::String&);
    void bindLabels();
    void bindConfig();
    void bindDefaults();
    void refreshDefaults(unsigned revision);
    void defaultAction(Processor::DefaultAction);
    void bindSysEx();
    void bindTools();
    void updateConfig(bool busy);
    void updateSysex(bool loaded, bool busy, bool fault, const juce::String& status);
    void updateDiagnostics(bool loaded, bool fault);
    void refreshPorts();
    void selectPorts();
    void chooseSysexFile(bool exportFile, bool allowIncomplete = false);
    void refreshFirmware(const juce::String& folder, bool selectFolder = false);
    void applyFirmwareScan(unsigned preferred);
    void choose();
    void chooseRomFolder(const juce::String& folder);

    Processor& processor;
    std::function<void()> onZoom, onRefresh;
    std::unique_ptr<juce::FileChooser> chooser;
    bool choosing = false;
    juce::Label firmwareLabel, romHeading, powerHeading, portHeading, toolsHeading, paths, powerHelp, sysexHelp, portStatus,
        diagnostics, zoomLabel;
    juce::TextButton acceptSound{"Allow Automatic Save"};
    juce::TextButton discardState{"Discard Unresolved State"};
    juce::TextButton chooseFolder{"ROM folder..."}, cold{"Cold boot"}, warm{"Warm boot"};
    juce::TextButton refresh{"Refresh ports"}, resetInput{"Reset input"}, copyDiagnostics{"Copy diagnostics"};
    juce::TextButton loadSysex{"Load .syx"}, saveSysex{"Save .syx"}, clearCapture{"Clear capture"};
    juce::ComboBox firmware, zoom, input, output;
    juce::ToggleButton safePacing{"Safe incoming SysEx pacing (120 ms)"};
    juce::Array<juce::MidiDeviceInfo> inputs, outputs;
    // Observe progress only while the SysEx page is open. Never discard a
    // transfer merely because a DAW or MIDI sender paused.
    double lastTransferProgress = 0;
    std::uint64_t lastSubmitted = 0, lastDelivered = 0;
    struct Diagnostics {
        bool loaded, fault, direct1, direct2;
        int firmware, rateHz, blockSize;
        unsigned recoveries, late, deferred, mirrorLimits;
        std::int64_t waitUs;
        std::uint64_t received, submitted, sent, filePackets;
        std::size_t captureBytes;
        std::optional<u220::EngineFault> faultDetails;
        juce::String defaultError;
        bool transferring;
        std::uint64_t cardRevision;
        bool operator==(const Diagnostics&) const = default;
    };

    class CardMenuButton final : public juce::TextButton {
        void paintButton(juce::Graphics&, bool hovered, bool pressed) override;
    };
    juce::Label defaultHeading, defaultSummary;
    juce::TextButton saveDefault{"Save Current State as Default"}, restoreDefault{"Restore User Default"},
        clearDefault{"Clear Default"};
    juce::ComboBox startupMode, standaloneMode;
    juce::String safeDiagnostics;
    unsigned diagnosticRevision = UINT_MAX;
    u220::startup::DefaultInfo diagnosticDefault;
    double nextDefaultCheck = 0;
    unsigned defaultRevision = UINT_MAX;
    u220::startup::DefaultInfo defaultState;
    juce::Label cardHeading;
    std::array<CardMenuButton, u220::pcmCardSlotCount> cardButtons;
    u220::PcmCardSlots displayedCards;
    std::uint64_t displayedCardRevision = UINT64_MAX;
    std::uint64_t cardOperation = 0;
    double cardCheckUntil = 0, cardErrorUntil = 0;
    juce::String notice;

    std::optional<Diagnostics> lastDiagnostics;
    juce::String sysexFileStatus;
    std::future<juce::String> sysexExport;
    juce::String scannedRomFolder;
    std::future<Processor::FirmwareScan> firmwareScan;
    juce::String firmwareScanError;
};
