#include "EditorSettings.h"
#include "catalog.h"
void EditorSettings::bindDefaults() {
    auto& config = page(0);
    heading(defaultHeading, "Startup default");
    place(config, defaultHeading, nullptr, {358, 117, 334, 20});
    place(config, startupMode, "default.mode", {358, 143, 334, 30});
    place(config, defaultSummary, "default.summary", {358, 180, 334, 43});
    place(config, saveDefault, "default.save", {358, 230, 334, 32});
    place(config, restoreDefault, "default.restore", {358, 272, 185, 32});
    place(config, clearDefault, "default.clear", {551, 272, 141, 32});
    startupMode.addItem("Initialised Memory (Acoust Piano)", 1);
    startupMode.addItem("User Default State", 2);
    startupMode.setTooltip(
        "Shared by new AU and VST3 instances and standalone startup. DAW project recall takes priority.");
    saveDefault.setTooltip(
        "Save sound memory, volume and card references for this firmware and enable the default.");
    restoreDefault.setTooltip("Load the saved default into this instance, even when automatic loading is off.");
    using Action = Processor::DefaultAction;
    startupMode.onChange = [this] {
        defaultAction(startupMode.getSelectedId() == 2 ? Action::enable : Action::disable);
    };
    saveDefault.onClick = [this] { defaultAction(Action::save); };
    restoreDefault.onClick = [this] { defaultAction(Action::restore); };
    clearDefault.onClick = [this] { defaultAction(Action::clear); };
    if (processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone) {
        place(config, standaloneMode, "default.standalone", {0, 285, 338, 30});
        standaloneMode.addItem("On launch: Resume previous session", 1);
        standaloneMode.addItem("On launch: Use startup default", 2);
        standaloneMode.onChange = [this] {
            if (!processor.setResumeOnLaunch(standaloneMode.getSelectedId() == 1)) {
                standaloneMode.setSelectedId(processor.resumeOnLaunch() ? 1 : 2, juce::dontSendNotification);
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                       "Standalone startup",
                                                       "Could not save the startup preference.", "OK", this);
            }
        };
    }
}

void EditorSettings::refreshDefaults(unsigned rev) {
    defaultRevision = rev;
    defaultState = processor.defaultInfo(rev);
    startupMode.setSelectedId(defaultState.enabled ? 2 : 1, juce::dontSendNotification);
    standaloneMode.setSelectedId(processor.resumeOnLaunch() ? 1 : 2, juce::dontSendNotification);
    juce::String text = "Firmware " + juce::String(u220::firmwareVersion(rev)) + "   |   ";
    if (defaultState.valid)
        text += "Saved " + juce::Time(defaultState.savedAt).formatted("%d %b %Y %H:%M");
    else
        text += defaultState.exists ? "Invalid user default" : "No user default saved";
    defaultSummary.setTooltip(defaultState.error);
    defaultSummary.setText(text + "\nShared by AU, VST3 and standalone.", juce::dontSendNotification);
}

void EditorSettings::defaultAction(Processor::DefaultAction action) {
    using Action = Processor::DefaultAction;
    const auto rev = defaultRevision;
    juce::String question;
    if (action == Action::save && defaultState.exists)
        question = "Replace the shared default for this firmware with the current sound memory?";
    if (action == Action::restore)
        question = "Replace this instance's current sound memory and volume with the saved user default?";
    if (action == Action::clear)
        question =
            "Delete the shared default for this firmware? Existing instances and projects keep their sounds.";
    juce::Component::SafePointer<EditorSettings> safe(this);
    const auto apply = [safe, rev, action, expected = defaultState, confirmed = question.isNotEmpty()](int result) {
        if (!safe) return;
        safe->choosing = false;
        juce::String error;
        if (result) error = safe->processor.changeDefault(action, rev, confirmed, &expected);
        safe->refreshDefaults(rev);
        safe->onRefresh();
        if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Startup default",
                                                   error, "OK", safe.getComponent());
    };
    if (question.isEmpty()) return apply(1);
    choosing = true;
    onRefresh();
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, "Startup default", question,
                                       action == Action::clear ? "Delete" : "Replace", "Cancel", this,
                                       juce::ModalCallbackFunction::create(apply));
}
