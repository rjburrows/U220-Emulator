#include "EditorSettings.h"
#include "catalog.h"
#include "BuildRevision.h"
#include <algorithm>

void EditorSettings::place(juce::Component& page, juce::Component& item, const char* id, juce::Rectangle<int> bounds) {
    page.addAndMakeVisible(item);
    if (id) item.setComponentID(id);
    item.setBounds(bounds);
}
void EditorSettings::heading(juce::Label& label, const juce::String& text) {
    label.setText(text, juce::dontSendNotification);
    label.setColour(juce::Label::textColourId, juce::Colour(0xff9ccfc2));
    label.setInterceptsMouseClicks(false, false);
}

EditorSettings::EditorSettings(Processor& p, std::function<void()> close, std::function<void()> zoomChanged,
                               std::function<void()> refreshUi)
    : SettingsOverlay(std::move(close)), processor(p), onZoom(std::move(zoomChanged)),
      onRefresh(std::move(refreshUi)) {
    bindLabels();
    bindConfig();
    bindSysEx();
    bindTools();
}

void EditorSettings::open(unsigned index) {
    lastTransferProgress = 0;
    defaultRevision = UINT_MAX;
    if (index == 0) {
        const auto [folder, revision] = processor.configuredRoms();
        refreshFirmware(folder);
    }
    if (index == 1) refreshPorts();
    show(index);
}

void EditorSettings::bindLabels() {
    for (auto* label : {&defaultSummary, &paths, &powerHelp, &sysexHelp, &portStatus, &diagnostics}) {
        label->setColour(juce::Label::textColourId, juce::Colours::lightgrey);
        label->setFont(juce::FontOptions(13.f));
        label->setJustificationType(juce::Justification::topLeft);
    }
}

juce::String EditorSettings::cardNumber(unsigned number) {
    if (number == u220::spla01) return "SN-SPLA-01";
    if (number == 25) return "Musitronics 25";
    if (number == 30) return "SN-MV30-02";
    if (number == 31) return "SN-MV30-01";
    return "SN-U110-" + juce::String(number).paddedLeft('0', 2);
}

juce::String EditorSettings::cardDescription(const u220::PcmCardSlot& card) {
    if (card.path.empty()) return "Empty";
    const auto name = u220::pcmCardLibrary(card.number);
    return cardNumber(card.number) + " " + juce::String::fromUTF8(name.data(), int(name.size())) +
           (card.mounted ? juce::String{} : " (" + juce::String(card.loadError.empty() ? "unavailable" : card.loadError) + ")");
}

void EditorSettings::CardMenuButton::paintButton(juce::Graphics& graphics, bool hovered, bool pressed) {
    auto& look = getLookAndFeel();
    look.drawButtonBackground(graphics, *this, findColour(buttonColourId), hovered, pressed);
    graphics.setFont(look.getTextButtonFont(*this, getHeight()));
    graphics.setColour(findColour(textColourOffId).withMultipliedAlpha(isEnabled() ? 1.f : .5f));
    graphics.drawFittedText(getButtonText(), getLocalBounds().reduced(12, 0), juce::Justification::centredLeft,
                            1);
}

namespace {
// The worker can finish before the first render or idle block adopts the engine.
bool cardsStarting(const NativeSession& session, bool busy) {
    return !session.loaded && (busy || session.needsFirmwareService());
}
} // namespace

bool EditorSettings::updateCards() {
    if (!processor.session.updateCardSlots(displayedCardRevision, displayedCards)) return false;
    refreshCardRows(cardsStarting(processor.session, processor.session.busy));
    return true;
}

// Loading can finish without a change in the slot assignments.
void EditorSettings::refreshCardRows(bool loading) {
    cardRowsLoading = loading;
    for (unsigned slot = 0; slot < displayedCards.size(); ++slot) {
        const auto& card = displayedCards[slot];
        const auto description = "Slot " + juce::String(slot + 1) + "   " +
                                 (loading ? juce::String("Loading...") : cardDescription(card));
        cardButtons[slot].setButtonText(description);
        cardButtons[slot].setTooltip(loading || card.path.empty() ? description
                                                       : description + "\n" + juce::String(card.path));
    }
}

void EditorSettings::showCardMenu(unsigned slot, juce::Component& target) {
    if (choosing) return;
    const auto& card = displayedCards[slot];
    const bool busy = processor.session.busy;
    const bool loaded = processor.session.loaded;
    const bool fault = processor.session.fault;
    const bool loading = cardsStarting(processor.session, busy);
    const bool ready = loaded && !busy && !fault;
    juce::PopupMenu menu;
    menu.addSectionHeader("Slot " + juce::String(slot + 1) + "   " +
                          (loading ? juce::String("Loading...") : cardDescription(card)));
    if (!ready)
        menu.addItem(4, busy || loading ? "Wait for loading to finish" : fault ? "Restart firmware in Config"
                                                                   : "Choose a ROM folder in Config", false);
    const auto missing = !card.mounted && !card.sha256.empty();
    if (missing) menu.addItem(3, "Locate saved PCM card...", ready);
    menu.addItem(1, missing ? "Replace PCM card" : "Insert PCM card", ready);
    if (!card.path.empty()) menu.addItem(2, "Remove PCM card", ready);
    juce::Component::SafePointer<EditorSettings> safe(this);
    const auto options = juce::PopupMenu::Options().withTargetComponent(target).withParentComponent(
        isVisible() ? this : getParentComponent());
    menu.showMenuAsync(options, [safe, slot, digest = card.sha256](int action) {
        if (!safe) return;
        if (action == 3) safe->chooseCard(slot, digest);
        if (action == 1) safe->chooseCard(slot);
        if (action == 2) safe->changeCard(slot, {});
    });
}

void EditorSettings::chooseCard(unsigned slot, std::string expectedDigest) {
    if (choosing || processor.session.busy || !processor.session.loaded || processor.session.fault) return;
    choosing = true;
    onRefresh();
    const auto& path = displayedCards[slot].path;
    const auto folder = processor.configuredRoms().first;
    const auto start = expectedDigest.empty() && u220::validPcmCardPath(path)
        ? juce::File(juce::String(path)).getParentDirectory()
        : (juce::File::isAbsolutePath(folder) ? juce::File(folder) : juce::File{});
    chooser = std::make_unique<juce::FileChooser>("Insert PCM card into slot " + juce::String(slot + 1), start,
                                                  "*.bin;*.rom;*.BIN;*.ROM");
    juce::Component::SafePointer<EditorSettings> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safe, slot, expectedDigest](const juce::FileChooser& dialog) {
                             if (!safe) return;
                             safe->choosing = false;
                             const auto file = dialog.getResult();
                             if (file != juce::File{})
                                 safe->changeCard(slot, file, expectedDigest);
                             else
                                 safe->onRefresh();
                         });
}

void EditorSettings::changeCard(unsigned slot, const juce::File& file, std::string expectedDigest) {
    const bool inserting = file != juce::File{};
    cardOperation = processor.session.requestCard(slot, inserting ? file.getFullPathName().toStdString()
                                                                  : std::string{}, expectedDigest);
    if (!cardOperation && !expectedDigest.empty())
        processor.session.reportError("Card selection changed. Reopen the slot menu and try again.");
    cardCheckUntil = cardOperation && inserting ? juce::Time::getMillisecondCounterHiRes() + 360 : 0;
    cardErrorUntil = 0;
    onRefresh();
}

void EditorSettings::updateCardNotice() {
    if (!cardOperation && notice.isEmpty()) return;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (cardOperation && now >= cardCheckUntil) {
        const auto result = processor.session.cardResult(cardOperation);
        if (result.outcome != NativeSession::CardOutcome::pending) cardOperation = 0;
        if (result.outcome == NativeSession::CardOutcome::failed) {
            cardErrorUntil = now + 1600;
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "PCM card",
                                                   juce::String(result.detail), "OK", getParentComponent());
        }
    }
    notice = cardOperation && cardCheckUntil > 0 ? "Checking card..."
             : now < cardErrorUntil              ? "Illegal CARD"
                                                 : "";
}

void EditorSettings::bindConfig() {
    auto& configPage = page(0);
    for (auto* label : {&defaultSummary, &paths, &powerHelp}) label->setMinimumHorizontalScale(1.f);
    heading(romHeading, "ROM locations");
    heading(powerHeading, "Power");
    heading(zoomLabel, "Zoom");
    heading(cardHeading, "PCM cards");
    place(configPage, cardHeading, nullptr, {358, 0, 334, 20});
    for (unsigned slot = 0; slot < cardButtons.size(); ++slot) {
        auto& button = cardButtons[slot];
        const auto id = "config.card." + juce::String(slot + 1);
        place(configPage, button, id.toRawUTF8(), {358, 26 + int(slot) * 44, 334, 34});
        button.onClick = [this, slot] { showCardMenu(slot, cardButtons[slot]); };
    }
    refreshCardRows(cardsStarting(processor.session, processor.session.busy));
    place(configPage, romHeading, nullptr, {0, 0, 338, 20});
    place(configPage, chooseFolder, "rom.choose", {0, 26, 338, 32});
    place(configPage, paths, "rom.active", {0, 70, 338, 30});
    heading(firmwareLabel, "Firmware");
    place(configPage, firmwareLabel, "rom.firmwareLabel", {0, 104, 112, 32});
    place(configPage, firmware, "rom.firmware", {124, 104, 170, 32});
    place(configPage, powerHeading, nullptr, {0, 150, 338, 20});
    place(configPage, cold, "power.cold", {0, 178, 161, 32});
    place(configPage, warm, "power.warm", {177, 178, 161, 32});
    place(configPage, powerHelp, nullptr, {0, 226, 338, 42});
    place(configPage, zoomLabel, nullptr, {0, 278, 64, 32});
    place(configPage, zoom, "view.zoom", {72, 278, 170, 32});
    place(configPage, discardState, "config.discardState", {358, 134, 334, 32});
    place(configPage, acceptSound, "config.allowResume", {358, 178, 334, 32});
    acceptSound.setVisible(false);
    acceptSound.onClick = [this] {
        const auto ticket = processor.sysexPorts.interruption();
        if (!ticket || choosing || processor.transferBusy()) return;
        choosing = true;
        juce::Component::SafePointer<EditorSettings> safe(this);
        juce::AlertWindow::showOkCancelBox(
            juce::MessageBoxIconType::WarningIcon, "Allow automatic save?",
            "A SysEx transfer was interrupted. Replay or restore the complete sound first. "
            "Allow the current sound to replace the previous session on exit?", "Allow", "Cancel", this,
            juce::ModalCallbackFunction::create([safe, ticket](int result) {
                if (!safe) return;
                safe->choosing = false;
                if (result && !safe->processor.transferBusy())
                    safe->processor.sysexPorts.acknowledgeInterruption(ticket);
                safe->onRefresh();
            }));
    };
    discardState.setVisible(false);
    discardState.onClick = [this] {
        const auto ticket = processor.recoveryTicket();
        if (!ticket || choosing) return;
        choosing = true;
        juce::Component::SafePointer<EditorSettings> safe(this);
        juce::AlertWindow::showOkCancelBox(
            juce::MessageBoxIconType::WarningIcon, "Discard unresolved state?",
            "Future saves will use the current sound instead of the recovered data. "
            "Keep a backup first. This cannot be undone.", "Discard", "Cancel", this,
            juce::ModalCallbackFunction::create([safe, ticket](int result) {
                if (!safe) return;
                safe->choosing = false;
                if (result) safe->processor.discardUnresolved(ticket);
                safe->onRefresh();
            }));
    };
    bindDefaults();
    firmware.setTooltip("Load an available firmware revision from this folder.");
    firmware.onChange = [this] {
        const auto id = firmware.getSelectedId();
        const auto folder = processor.configuredRoms().first;
        if (id > 0 && folder == scannedRomFolder && !processor.session.busy.load()) {
            processor.selectFirmware(folder, unsigned(id - 1));
            onRefresh();
        }
    };
    chooseFolder.onClick = [this] { choose(); };
    cold.onClick = [this] {
        processor.initializeBlank();
        onRefresh();
    };
    warm.onClick = [this] {
        processor.warmBoot();
        onRefresh();
    };
    powerHelp.setText("Cold boot initializes blank memory. Warm boot retains your sounds and temporary edits.",
                      juce::dontSendNotification);
    for (int percent = 75; percent <= 250; percent += 25)
        zoom.addItem(juce::String(percent) + "%", percent);
    zoom.setSelectedId(int(processor.editorZoom), juce::dontSendNotification);
    zoom.setTooltip("Scale the complete interface.");
    zoom.onChange = [this] {
        const auto selected = zoom.getSelectedId();
        if (selected >= 75 && selected <= 250) {
            processor.editorZoom = unsigned(selected);
            onZoom();
        }
    };
}

void EditorSettings::bindSysEx() {
    auto& sysexPage = page(1);
    heading(portHeading, "Direct SysEx ports");
    place(sysexPage, portHeading, nullptr, {0, 0, 692, 20});
    place(sysexPage, input, "sysex.input", {0, 26, 692, 34});
    input.setTooltip(processor.wrapperType == juce::AudioProcessor::wrapperType_AudioUnit
                         ? "A selected input replaces AU host SysEx. Select None for host SysEx. "
                           "Notes and controllers still come from your DAW."
                         : "Direct SysEx input. Use one route per transfer.");
    output.setTooltip("Send firmware replies and dumps to this port. Leave at None for one-way IAC playback.");
    place(sysexPage, output, "sysex.output", {0, 70, 692, 34});
    place(sysexPage, safePacing, "sysex.safePacing", {0, 110, 692, 30});
    place(sysexPage, sysexHelp, nullptr, {0, 148, 692, 62});
    place(sysexPage, refresh, "sysex.refresh", {0, 220, 160, 32});
    place(sysexPage, resetInput, "sysex.resetInput", {176, 220, 160, 32});
    place(sysexPage, loadSysex, "sysex.loadFile", {0, 264, 160, 30});
    place(sysexPage, saveSysex, "sysex.saveCapture", {176, 264, 160, 30});
    place(sysexPage, clearCapture, "sysex.clearCapture", {352, 264, 160, 30});
    place(sysexPage, portStatus, "sysex.status", {0, 296, 692, 22});
    sysexHelp.setText("Use the U-220 front panel for bulk dumps and receive settings.\n"
                      "Use one route per transfer. Performance notes use host MIDI.\n"
                      "Stop the sender before resetting input, then replay the complete transfer.",
                      juce::dontSendNotification);
    safePacing.setToggleState(processor.sysexPorts.safePacing(), juce::dontSendNotification);
    safePacing.onClick = [this] { processor.sysexPorts.setSafePacing(safePacing.getToggleState()); };
    refresh.onClick = [this] { refreshPorts(); };
    resetInput.onClick = [this] {
        sysexFileStatus.clear();
        processor.sysexPorts.resetInput(processor.transferBusy());
    };
    input.onChange = [this] { selectPorts(); };
    output.onChange = [this] { selectPorts(); };
    loadSysex.onClick = [this] { chooseSysexFile(false); };
    saveSysex.onClick = [this] { chooseSysexFile(true); };
    clearCapture.onClick = [this] {
        processor.sysexPorts.clearCapture();
        sysexFileStatus = "Capture cleared.";
        onRefresh();
    };
    refreshPorts();
}

namespace {
juce::String romPathStatus(const juce::String& folder, const SoundSource* source) {
    auto text = folder.isEmpty() ? juce::String("No ROM folder selected") : folder;
    if (source) {
        text += "\nActive firmware " + juce::String(u220::firmwareVersion(source->revision));
        const auto activeFolder = juce::String::fromUTF8(source->directory.data());
        if (activeFolder != folder) text += " (" + activeFolder + ")";
    }
    return text;
}
} // namespace
void EditorSettings::bindTools() {
    auto& toolsPage = page(2);
    heading(toolsHeading, "Diagnostics");
    place(toolsPage, toolsHeading, nullptr, {0, 0, 692, 20});
    place(toolsPage, diagnostics, "tools.diagnostics", {0, 22, 692, 256});
    place(toolsPage, copyDiagnostics, "tools.copyDiagnostics", {0, 282, 210, 32});
    copyDiagnostics.setTooltip("Copy technical details without file paths, port names or raw error messages.");
    copyDiagnostics.onClick = [this] { juce::SystemClipboard::copyTextToClipboard(supportReport()); };
}

juce::String EditorSettings::supportReport() {
    updateCards();
    updateDiagnostics(processor.session.loaded, processor.session.fault);
    const auto ports = processor.sysexPorts.view();
    juce::String guidance;
    if (!processor.session.loaded && !processor.session.busy)
        guidance += "\nCheck Config > ROM folder for firmware and six internal wave images.";
    if (processor.sysexPorts.interruption())
        guidance += "\nCheck the sender and input, then resend the complete SysEx transfer.";
    if (processor.recoveryTicket())
        guidance += "\nKeep the original state until recovery is complete. Check Config before saving.";
    return safeDiagnostics + "\nState recovery: " + (processor.recoveryTicket() ? "pending" : "clear") +
           " | SysEx interruption: " + (processor.sysexPorts.interruption() ? "detected" : "none") +
           "\nDirect input: " + (ports.inputOpen ? "open" : ports.inputError ? "error" : "closed") +
           " | Safe pacing: " + (processor.sysexPorts.safePacing() ? "on" : "off") +
           " | Capture incomplete: " + (ports.captureIncomplete ? "yes" : "no") + guidance;
}

void EditorSettings::updateSettings(bool loaded, bool busy, bool fault, const juce::String& status) {
    if (selectedPage() != 0) defaultRevision = UINT_MAX;
    if (selectedPage() == 1) {
        updateSysex(loaded, busy, fault, status);
        return;
    }
    if (selectedPage() == 0)
        updateConfig(busy);
    else
        updateDiagnostics(loaded, fault);
    setMessage(cardOperation && cardCheckUntil > 0 ? notice : status);
}

void EditorSettings::updateConfig(bool busy) {
    SoundSource source;
    const bool hasMemory = processor.session.soundSource(source);
    const auto [folder, revision] = processor.configuredRoms();
    if (folder != scannedRomFolder) refreshFirmware(folder);
    applyFirmwareScan(revision);
    const bool mismatch = hasMemory && (source.revision != revision ||
        juce::String::fromUTF8(source.directory.data()) != folder);
    auto text = romPathStatus(folder, mismatch ? &source : nullptr);
    if (firmwareScanError.isNotEmpty()) text += "\nROM scan: " + firmwareScanError;
    if (paths.getText() != text) {
        paths.setText(text, juce::dontSendNotification);
        paths.setTooltip(text);
    }
    chooseFolder.setEnabled(!choosing && !busy);
    firmware.setEnabled(chooseFolder.isEnabled() && firmware.getNumItems() > 0);
    const bool unresolved = processor.recoveryTicket() != 0;
    acceptSound.setVisible(processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone &&
                           processor.sysexPorts.interruption() != 0);
    acceptSound.setEnabled(acceptSound.isVisible() && !busy && !choosing && !unresolved && !processor.transferBusy() &&
                           !processor.sysexPorts.view().inputError);
    discardState.setVisible(unresolved);
    discardState.setEnabled(!busy && !choosing);
    cold.setEnabled(!choosing && !busy && hasMemory && !unresolved);
    warm.setEnabled(cold.isEnabled());
    const auto current = hasMemory ? source.revision : revision;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (!choosing && (current != defaultRevision || now >= nextDefaultCheck)) {
        nextDefaultCheck = now + 1000;
        if (current != defaultRevision || processor.defaultChanged(current, defaultState))
            refreshDefaults(current);
    }
    const bool ready = cold.isEnabled() && !processor.session.fault && !cardOperation;
    startupMode.setEnabled(!busy && !choosing && defaultState.valid);
    const bool canChange = ready && !processor.transferBusy();
    saveDefault.setEnabled(canChange);
    restoreDefault.setEnabled(canChange && defaultState.valid);
    clearDefault.setEnabled(!choosing && !busy && defaultState.exists);
    const bool loading = cardsStarting(processor.session, busy);
    if (cardRowsLoading != loading) refreshCardRows(loading);
    // Match the front-panel slots. The menu explains unavailable actions.
    for (auto& button : cardButtons) button.setEnabled(!choosing);
}

void EditorSettings::updateSysex(bool loaded, bool busy, bool fault, const juce::String& status) {
    const auto ports = processor.sysexPorts.view();
    loadSysex.setEnabled(loaded && !busy && !fault && !ports.fileActive && !choosing);
    if (sysexExport.valid() && sysexExport.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            sysexFileStatus = sysexExport.get();
        } catch (const std::exception& error) {
            sysexFileStatus = "Could not save the capture. " + juce::String(error.what());
        }
    }
    saveSysex.setEnabled(ports.captureBytes > 0 && !choosing && !sysexExport.valid());
    clearCapture.setEnabled(!choosing);
    portStatus.setText("Received " + juce::String(juce::int64(ports.received)) + " | Submitted " +
                           juce::String(juce::int64(ports.submitted)) + " | File delivered " +
                           juce::String(juce::int64(ports.fileDelivered)) + "/" +
                           juce::String(juce::int64(ports.filePackets)) + " queued | Captured " +
                           juce::String(juce::int64(ports.captureBytes)) + " bytes" +
                           (ports.captureIncomplete ? " (incomplete)" : ""),
                       juce::dontSendNotification);
    auto message = ports.message.empty() ? status : juce::String(ports.message);
    if (sysexFileStatus.isNotEmpty() && !ports.fileActive && !ports.inputError && !ports.outputError)
        message = sysexFileStatus;
    if (!ports.fileStatus.empty()) message += "\n" + juce::String(ports.fileStatus);
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (!processor.transferBusy() || !lastTransferProgress || ports.submitted != lastSubmitted ||
        ports.fileDelivered != lastDelivered) {
        lastTransferProgress = now;
        lastSubmitted = ports.submitted;
        lastDelivered = ports.fileDelivered;
    }
    if (fault)
        message = "Firmware stopped. Open Config, choose Warm boot and resend the complete transfer.";
    else if (!ports.inputError && processor.transferBusy() && now - lastTransferProgress >= 5000)
        message = "No SysEx progress for 5 seconds. Resume audio or pause other MIDI. "
                  "If still stalled, stop the sender, Reset input and resend the complete transfer.";
    setMessage(message);
}

void EditorSettings::updateDiagnostics(bool loaded, bool fault) {
    const auto ports = processor.sysexPorts.view();
    SoundSource source;
    const bool hasMemory = processor.session.soundSource(source);
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (hasMemory && (diagnosticRevision != source.revision || now >= nextDefaultCheck)) {
        nextDefaultCheck = now + 1000;
        if (diagnosticRevision != source.revision || processor.defaultChanged(source.revision, diagnosticDefault))
            diagnosticDefault = processor.defaultInfo(source.revision);
        diagnosticRevision = source.revision;
    }
    const Diagnostics state{loaded,
                            fault,
                            processor.getBus(false, 1)->isEnabled(),
                            processor.getBus(false, 2)->isEnabled(),
                            hasMemory ? int(source.revision) : -1,
                            processor.diagnosticRateHz.load(),
                            processor.diagnosticBlockSize.load(),
                            processor.midiRecoveries.load(std::memory_order_relaxed),
                            processor.lateBlocks.load(std::memory_order_relaxed),
                            processor.sysexDeferrals.load(std::memory_order_relaxed),
                            processor.mirrorLimitHits.load(std::memory_order_relaxed),
                            processor.maximumWaitUs.load(std::memory_order_relaxed),
                            ports.received,
                            ports.submitted,
                            ports.sent,
                            ports.filePackets,
                            ports.captureBytes,
                            processor.session.faultDetails(),
                            hasMemory ? diagnosticDefault.error : juce::String{},
                            processor.transferBusy(), displayedCardRevision};
    if (lastDiagnostics == state) return;
    lastDiagnostics = state;

    juce::String faultDetail;
    if (const auto& details = state.faultDetails) {
        faultDetail = "\nAudio fault detail: " +
                      juce::String::fromUTF8(details->reason.data(), int(details->reason.size())) +
                      " | Firmware " + juce::String(u220::firmwareVersion(details->firmware)) + " | PC 0x" +
                      juce::String::toHexString(int(details->pc)).toUpperCase() + " | CPU clocks " +
                      juce::String(juce::int64(details->ticks)) + " | " +
                      (details->idle ? "Idle service" : "Host render") +
                      "\nTry Config > Warm boot. If repeated, report the firmware and PC.";
    }
    if (state.defaultError.isNotEmpty()) faultDetail += "\nStartup default: " + state.defaultError;
    static const auto os = juce::SystemStats::getOperatingSystemName();
    static const juce::String host = juce::PluginHostType().getHostDescription();
    const auto wrapper = processor.wrapperType;
    const auto hostName = wrapper == juce::AudioProcessor::wrapperType_Standalone
        ? juce::String("Standalone")
        : host + " / " + juce::AudioProcessor::getWrapperTypeDescription(wrapper);
   #if JUCE_ARM
    constexpr auto architecture = "arm64";
   #else
    constexpr auto architecture = "x86_64";
   #endif
    const auto rate = state.rateHz > 0 ? juce::String(state.rateHz) + " Hz" : juce::String("unavailable");
    const auto block = state.blockSize > 0 ? juce::String(state.blockSize) + " samples" : juce::String("unknown");
    juce::String cardInfo;
    for (unsigned i = 0; i < displayedCards.size(); ++i) {
        const auto& card = displayedCards[i];
        if (!card.path.empty())
            cardInfo += "\nSlot " + juce::String(i + 1) + ": " + cardNumber(card.number) + " | " +
                        (card.mounted ? juce::String(card.layout()) : juce::String("Unavailable - check Config > PCM cards"));
    }
    safeDiagnostics =
        "U-220 Emulator " JucePlugin_VersionString " | Build " U220_BUILD_REVISION "\nHost: " +
            hostName + " | " + os + " (" + architecture + ")" +
            "\nSample rate: " + rate + " | Maximum block: " + block +
            "\nU-220 firmware | " +
            juce::String(state.loaded ? "ROMs loaded" : "ROMs not loaded") +
            (state.firmware >= 0 ? " | " + juce::String(u220::firmwareVersion(state.firmware))
                                 : juce::String{}) +
            "\nAudio fault: " + (state.fault ? "Yes" : "No") +
            " | MIDI overload recoveries: " + juce::String(state.recoveries) +
            "\nOver-budget callbacks: " + juce::String(state.late) +
            " | Peak lock wait: " + juce::String(juce::int64(state.waitUs)) + " us" +
            "\nSysEx deferrals: " + juce::String(state.deferred) +
            " | AU mirror limit hits: " + juce::String(state.mirrorLimits) +
            "\nHost buses: Mix enabled, Direct 1 " +
            (state.direct1 ? "enabled" : "disabled") + ", Direct 2 " +
            (state.direct2 ? "enabled" : "disabled") +
            "\nDisabled Direct pairs fold into Mix. Enable them in your host for separate audio." +
            "\nEffects: native IC25 reverb, delay, chorus and flanger" +
            "\nSysEx packets received (host, direct and file): " + juce::String(juce::int64(state.received)) +
            "\nSubmitted to firmware: " + juce::String(juce::int64(state.submitted)) +
            (state.transferring ? " (processing)" : "") +
            " | Sent to MIDI Out: " + juce::String(juce::int64(state.sent)) +
            "\nFile packets queued: " + juce::String(juce::int64(state.filePackets)) +
            "\nFirmware capture: " + juce::String(juce::int64(state.captureBytes)) + " bytes" + cardInfo;
    diagnostics.setText(safeDiagnostics + faultDetail, juce::dontSendNotification);
}

void EditorSettings::refreshPorts() {
    const auto selected = processor.sysexPorts.view();
    inputs = directMidiInputs();
    outputs = directMidiOutputs();
    const auto populate = [](juce::ComboBox& combo, const auto& devices, const juce::String& id,
                             const char* none) {
        combo.clear(juce::dontSendNotification);
        combo.addItem(none, 1);
        int selectedId = 1;
        for (int i = 0; i < devices.size(); ++i) {
            const auto& device = devices[i];
            const auto matches = std::count_if(devices.begin(), devices.end(),
                                               [&](const auto& d) { return d.name == device.name; });
            combo.addItem(device.name + (matches > 1 ? " [" + device.identifier + "]" : juce::String{}), i + 2);
            if (device.identifier == id) selectedId = i + 2;
        }
        if (id.isNotEmpty() && selectedId == 1) {
            selectedId = devices.size() + 2;
            combo.addItem("Unavailable [" + id + "]", selectedId);
        }
        combo.setSelectedId(selectedId, juce::dontSendNotification);
    };
    populate(input, inputs, selected.input, "SysEx MIDI In: None");
    populate(output, outputs, selected.output, "SysEx MIDI Out: None");
}
void EditorSettings::selectPorts() {
    const auto selected = processor.sysexPorts.view();
    const auto port = [](int id, const auto& devices, const juce::String& previous) {
        if (id <= 1) return juce::String{};
        return id - 2 < devices.size() ? devices[id - 2].identifier : previous;
    };
    sysexFileStatus.clear();
    processor.sysexPorts.configure(port(input.getSelectedId(), inputs, selected.input),
                                   port(output.getSelectedId(), outputs, selected.output));
}
void EditorSettings::chooseSysexFile(bool exportFile, bool allowIncomplete) {
    if (choosing || (exportFile && sysexExport.valid())) return;
    if (exportFile && !allowIncomplete && processor.sysexPorts.view().captureIncomplete) {
        choosing = true;
        onRefresh();
        juce::Component::SafePointer<EditorSettings> safe(this);
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, "Incomplete SysEx capture",
                                           "Some SysEx data could not be captured. Export the captured prefix?",
                                           "Export partial capture", "Cancel", this,
                                           juce::ModalCallbackFunction::create([safe](int result) {
                                               if (!safe) return;
                                               safe->choosing = false;
                                               if (result)
                                                   safe->chooseSysexFile(true, true);
                                               else
                                                   safe->onRefresh();
                                           }));
        return;
    }
    const char* title = exportFile ? "Export captured native SysEx" : "Send SysEx file to native firmware";
    choosing = true;
    onRefresh();
    chooser = std::make_unique<juce::FileChooser>(title, juce::File{}, "*.syx;*.SYX", true);
    juce::Component::SafePointer<EditorSettings> safe(this);
    const auto mode =
        exportFile ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                   : juce::FileBrowserComponent::openMode;
    chooser->launchAsync(mode | juce::FileBrowserComponent::canSelectFiles,
                         [safe, exportFile, allowIncomplete](const juce::FileChooser& c) {
                             if (!safe) return;
                             safe->choosing = false;
                             auto file = c.getResult();
                             if (file != juce::File{}) {
                                 safe->sysexFileStatus.clear();
                                 if (!exportFile)
                                     safe->processor.sysexPorts.importFile(std::move(file));
                                 else {
                                     safe->sysexExport =
                                         safe->processor.exportSysex(std::move(file), allowIncomplete);
                                     safe->sysexFileStatus = "Saving firmware capture...";
                                 }
                             }
                             safe->onRefresh();
                         });
}
void EditorSettings::refreshFirmware(const juce::String& folder, bool selectFolder) {
    scannedRomFolder = folder;
    firmwareScanError.clear();
    firmwareLabel.setText("Firmware", juce::dontSendNotification);
    firmware.setVisible(true);
    firmware.clear(juce::dontSendNotification);
    firmware.setEnabled(false);
    firmware.setTextWhenNothingSelected(folder.isEmpty() ? "Choose a ROM folder" : "Scanning firmware...");
    firmwareScan = {};
    if (folder.isEmpty()) return;
    try {
        firmwareScan = processor.scanFirmware(folder, selectFolder);
    } catch (...) {
        firmwareScanError = "Could not start firmware scan. Select the ROM folder again.";
        firmware.setTextWhenNothingSelected("ROM scan failed");
    }
}

void EditorSettings::applyFirmwareScan(unsigned preferred) {
    if (!firmwareScan.valid() || firmwareScan.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    Processor::FirmwareScan scan;
    try {
        scan = firmwareScan.get();
    } catch (...) {
        scan.error = "Firmware scan interrupted. Select the ROM folder again.";
    }
    const auto& matches = scan.matches;
    firmwareScanError = juce::String(scan.error);
    firmware.setTextWhenNothingSelected(firmwareScanError.isEmpty() ? "No supported firmware found"
                                                                    : "ROM scan failed");
    for (unsigned rev = 0; rev < matches.size(); ++rev)
        if (matches[rev])
            firmware.addItem(juce::String(u220::firmwareVersion(rev)), int(rev) + 1);
    if (firmware.getNumItems() > 0) firmware.setTextWhenNothingSelected("Select firmware");
    if (preferred < matches.size() && matches[preferred])
        firmware.setSelectedId(int(preferred) + 1, juce::dontSendNotification);

    // Keep the selector available for recovery when the saved revision is missing.
    if (firmware.getNumItems() == 1 && firmware.getSelectedId() != 0) {
        firmwareLabel.setText("Firmware " + firmware.getItemText(0), juce::dontSendNotification);
        firmware.setVisible(false);
    }
}

void EditorSettings::choose() {
    if (choosing) return;
    choosing = true;
    onRefresh();
    const auto folder = processor.configuredRoms().first;
    chooser = std::make_unique<juce::FileChooser>(
        "Choose your U-220 ROM folder", folder.isEmpty() ? juce::File{} : juce::File(folder), "", true);
    juce::Component::SafePointer<EditorSettings> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode |
                             juce::FileBrowserComponent::canSelectDirectories,
                         [safe](const juce::FileChooser& c) {
                             if (!safe) return;
                             safe->choosing = false;
                             const auto folder = c.getResult();
                             if (folder != juce::File{}) safe->chooseRomFolder(folder.getFullPathName());
                             safe->onRefresh();
                         });
}

void EditorSettings::chooseRomFolder(const juce::String& folder) {
    refreshFirmware(folder, true);
}
