#include "Processor.h"
using BootReason = NativeSession::BootReason;
using u220::startup::UserDefault;

bool Processor::resumeOnLaunch() const {
    return settingsPath == juce::File{} || !settingsPath.getSiblingFile("start-with-default").existsAsFile();
}

bool Processor::setResumeOnLaunch(bool resume) {
    if (wrapperType != wrapperType_Standalone || settingsPath == juce::File{}) return false;
    const auto marker = settingsPath.getSiblingFile("start-with-default");
    return resume ? marker.deleteFile() : marker.create().wasOk();
}

u220::startup::DefaultInfo Processor::defaultInfo(unsigned rev) const {
    SavedSound sound;
    return UserDefault(UserDefault::path(settingsPath, rev)).read(rev, sound);
}

bool Processor::defaultChanged(unsigned rev, const u220::startup::DefaultInfo& info) const {
    return UserDefault(UserDefault::path(settingsPath, rev)).changed(info);
}

juce::String Processor::changeDefault(DefaultAction action, unsigned rev, bool confirmed,
                                      const u220::startup::DefaultInfo* expected) {
    if (settingsPath == juce::File{} || rev >= u220::firmwareCatalog().size()) return "No settings folder.";
    const auto file = UserDefault::path(settingsPath, rev);
    const UserDefault store(file);
    // UI operations only. Serialize competing editors, including remote AU hosts.
    juce::InterProcessLock lock("U220StartupDefault");
    if (!lock.enter(0)) return "Another instance is changing the default. Try again.";
    const juce::ScopeGuard release([&] { lock.exit(); });
    SavedSound sound;
    if (expected || action == DefaultAction::restore || action == DefaultAction::enable ||
        action == DefaultAction::disable) {
        const auto current = store.read(rev, sound);
        if (expected && (current.exists != expected->exists || current.identity != expected->identity ||
                         current.modified != expected->modified || current.size != expected->size))
            return "Another instance changed this default. Review the updated settings and try again.";
        if (action == DefaultAction::restore && !current.valid)
            return current.exists ? current.error : "User default unavailable.";
        if (action == DefaultAction::enable || action == DefaultAction::disable) {
            if (!current.valid) return "Save a valid user default first.";
            return store.write(sound, action == DefaultAction::enable);
        }
    }
    if (action == DefaultAction::clear) {
        if (!confirmed) return "Confirm clearing the user default.";
        return file.deleteFile() ? juce::String{} : "Could not clear the user default.";
    }
    if (action == DefaultAction::save && file.exists() && !confirmed)
        return "Confirm replacing the user default.";
    {
        std::lock_guard<std::mutex> guard(mutex);
        if (session.busy || session.fault || !session.loaded || hasUnresolvedRestore() ||
            transferBusy())
            return "Finish loading or transferring sound data first.";
        SoundSource source;
        if (!session.soundSource(source) || source.revision != rev) return "Firmware changed. Reopen Config.";
        if (action == DefaultAction::restore) {
            if (!confirmed) return "Confirm replacing the current sound.";
            // Pass the exact verified contents to the worker. Another instance
            // may replace the file immediately after we release the lock.
            submitBoot({.reason = BootReason::userDefault,
                        .folder = source.directory.data(),
                        .revision = rev,
                        .memory = std::move(sound.memory),
                        .gain = sound.gain,
                        .reuseGeneration = source.generation,
                        .restoreSource = NativeSession::DefaultStatus{true, false},
                        .cards = std::move(sound.cards)});
            return {};
        }
        SoundSnapshot snapshot;
        if (!session.snapshot(snapshot) || snapshot.source.generation != source.generation || transferBusy())
            return "No stable sound snapshot available.";
        sound = soundFromSnapshot(snapshot);
    }
    sound.folder.clear(); // ROM location always follows this machine's Config.
    sound.savedAtMs = juce::Time::currentTimeMillis();
    return store.write(sound, true);
}
