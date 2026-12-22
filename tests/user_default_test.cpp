#include "../plugin/Processor.h"
#include "../plugin/StartupSettings.h"
#include "hash.h"
#include <iostream>
#include <thread>

namespace {
using namespace u220::startup;
using Action = Processor::DefaultAction;
using Host = juce::AudioProcessor;

void require(bool ok, const juce::String& detail) {
    if (!ok) throw std::runtime_error(detail.toStdString());
}

struct Sandbox {
    juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("u220-default-test-" + juce::Uuid().toString());
    juce::File settings = root.getChildFile("rom-location.xml");
    ~Sandbox() { root.deleteRecursively(); }
};

void awaitBoot(Processor& p) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
    while (p.session.busy && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    require(!p.session.busy && p.status().contains("U220 Ready"), p.status());
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    p.prepareToPlay(48000, 256);
    p.processBlock(audio, midi);
}

juce::String patch(Processor& p) {
    PanelDisplay d;
    require(p.session.display(d), "display available");
    return juce::String(d.lcd.row(0).substr(0, 4));
}

void change(Processor& p, Action action, bool confirm = false) {
    const auto error = p.changeDefault(action, 2, confirm);
    require(error.isEmpty(), error);
}

std::unique_ptr<Processor> create(const Sandbox& box, Host::WrapperType type) {
    Host::setTypeOfNextNewPlugin(type);
    auto p = std::make_unique<Processor>(box.settings);
    Host::setTypeOfNextNewPlugin(Host::wrapperType_Undefined);
    return p;
}
} // namespace

static void testMediaDiagnostics() {
    Sandbox box;
    require(box.root.createDirectory().wasOk(), "create media sandbox");
    PreferenceResult result;
    require(!readRoms(box.settings, result) && result == PreferenceResult::missing,
            "first launch has no preference");
    require(!readRoms(box.root, result) && result == PreferenceResult::unreadable,
            "a directory cannot be used as settings");
    require(box.settings.replaceWithText("<bad/>") && !readRoms(box.settings, result) &&
            result == PreferenceResult::invalid, "damaged preference distinguished from first launch");
    {
        Processor processor(box.settings);
        require(processor.status().contains("invalid"), "damaged preferences reported");
        const auto before = processor.statusRevision();
        processor.session.reportError("test status");
        const auto after = processor.statusRevision();
        processor.session.reportError("test status");
        require(after != before && processor.statusRevision() == after, "status changes only on new text");
        processor.prepareToPlay(1, 64);
        require(processor.statusRevision() != after, "sample rate warnings invalidate status");
    }
    auto folder = box.root.getChildFile(juce::String::fromUTF8("Piano-É-音"));
    require(folder.createDirectory().wasOk(), "create Unicode folder");
    const auto path = u220::pathFromUtf8(folder.getFullPathName().toStdString());
    require(u220::pathUtf8(path) == folder.getFullPathName().toStdString(), "Unicode folder roundtrip");
    require(writeRoms(box.settings, folder.getFullPathName(), 2), "save Unicode folder");
    const auto prefs = readRoms(box.settings, result);
    require(prefs && result == PreferenceResult::loaded && prefs->folder == folder.getFullPathName(),
            "restore Unicode folder");
    u220::PcmCardSlots slots;
    const auto renamed = folder.getChildFile("renamed.rom");
    slots[0].path = renamed.getFullPathName().toStdString();
    u220::prepareCards(slots);
    require(slots[0].loadError == "File missing", "missing card retained for relink");
    const u110::Bytes fixture{1, 2, 3, 4};
    require(renamed.replaceWithData(fixture.data(), fixture.size()), "write test ROM");
    u220::prepareCards(slots);
    require(slots[0].loadError.find("512 KiB") != std::string::npos, "wrong card size diagnostic");
    const std::vector<u110::RomSpec> specs{{"test", "required.bin", fixture.size(), u110::sha256(fixture)}};
    const auto large = folder.getChildFile("other.bin");
    juce::MemoryBlock oversized(u220::pcmCardSize + 1, true);
    require(large.replaceWithData(oversized.getData(), oversized.getSize()), "unrelated large file");
    u110::RomInspection scan(path, specs);
    require(scan.scanError(specs).find("Skipped other.bin") != std::string::npos &&
            scan.take(specs).front().bytes == fixture, "oversized unrelated candidate warns without blocking");
    require(large.moveFileTo(folder.getChildFile("required.bin")), "simulate invalid required file");
    bool rejected = false;
    try {
        u110::loadRoms(path, specs);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "invalid named ROM cannot hide behind renamed file");
}

void testDefaultStore() {
    testMediaDiagnostics();
    u220::NativeRoms roms;
    u220::PcmCardSlots slots;
    u220::CardImages images;
    images[0] = std::make_shared<u110::Bytes>(u220::pcmCardSize, 0x55);
    slots[0].sha256 = std::string(64, 'b');
    auto decode = [&] {
        auto banks = images;
        banks[0] = u220::decodeCard(slots[0].sha256, *images[0]);
        return u220::prepareCardMedia(roms, slots, banks);
    };
    auto concurrent = std::async(std::launch::async, decode);
    auto media = decode();
    require(media->banks[0] && concurrent.get()->banks[0] == media->banks[0],
            "concurrent instances share decoded PCM card data");
    std::weak_ptr<const u110::Bytes> raw = images[0];
    images = {};
    require(raw.expired() && media->banks[0], "mounted card releases raw bytes");
    Sandbox box;
    const auto path = UserDefault::path(box.settings, 2);
    require(box.root.createDirectory().wasOk(), "temporary preference directory");
    for (const auto& text : {juce::String::repeatedString("x", 8193),
                             juce::String("<!DOCTYPE U220RomLocation><U220RomLocation folder='/tmp' revision='2'/>"),
                             juce::String("<U220RomLocation folder='relative' revision='2'/>")}) {
        require(box.settings.replaceWithText(text) && !readRoms(box.settings), "reject invalid preferences");
    }
    require(writeRoms(box.settings, box.root.getFullPathName(), 2) && readRoms(box.settings).has_value(),
            "valid preferences after rejection");
    UserDefault store(path);
    SavedSound sound, decoded;
    require(!store.read(2, decoded).exists, "missing default");
    sound.savedAtMs = 123456;
    sound.memory = std::make_shared<u220::BatteryImage>();
    sound.gain = .42f;
    sound.cards[0].path = box.root.getChildFile("test.bin").getFullPathName().toStdString();
    sound.cards[0].number = 8;
    sound.cards[0].sha256 = std::string(64, 'a');
    require(store.write(sound, true).isEmpty(), "save synthetic default");
    auto info = store.read(2, decoded);
    require(info.valid && info.enabled && info.savedAt == sound.savedAtMs && decoded.gain == sound.gain &&
                decoded.cards[0].path == sound.cards[0].path &&
                decoded.cards[0].sha256 == sound.cards[0].sha256,
            "validated gain, timestamp and PCM references");
    require(!store.read(1, decoded).valid && !UserDefault::path(box.settings, 1).exists(),
            "revision isolation");
    juce::MemoryBlock bytes;
    require(path.loadFileAsData(bytes), "read versioned state");
    for (const auto index : {5, 10, int(bytes.getSize()) - 1}) {
        auto bad = bytes;
        bad[index] ^= 1;
        require(path.replaceWithData(bad.getData(), bad.getSize()) &&
                    store.read(2, decoded).error.contains("checksum"), "detect mode, payload and digest edits");
    }
    auto legacy = encodeSound(sound);
    const char mode = 1;
    legacy.insert(&mode, 1, 0);
    require(path.replaceWithData(legacy.getData(), legacy.getSize()) &&
                store.read(2, decoded).enabled && decoded.gain == sound.gain, "legacy 0.0.41 default");
    require(store.write(sound, false).isEmpty() && !store.read(2, decoded).enabled,
            "upgrade legacy default on next write");
    sound.memory.reset();
    require(store.write(sound, true).isNotEmpty() && store.read(2, decoded).valid,
            "failed write preserves default");
    juce::MemoryBlock oversized(maxSavedStateBytes + 128, true);
    require(path.replaceWithData(oversized.getData(), oversized.getSize()) &&
                store.read(2, decoded).error.contains("length"), "bounded default file");
    require(path.replaceWithText("bad") && !store.read(2, decoded).valid, "reject damaged state");
}

void testUserDefaults(const char* folder) {
    Sandbox box;
    require(writeRoms(box.settings, juce::String::fromUTF8(folder), 2), "write temporary ROM preference");
    auto first = create(box, Host::wrapperType_AudioUnit);
    awaitBoot(*first);
    first->gain = .29f;
    juce::MemoryBlock project;
    first->getStateInformation(project);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::programChange(16, 4), 0);
    for (int i = 0; i < 500; ++i)
        first->processBlock(audio, midi);
    require(patch(*first) == "P-05", "selected patch before save");
    first->gain = .46f;
    const juce::uint8 request[]{0xf0, 0x41, 0x10, 0x2b, 0x11, 0, 0, 0, 0, 0, 0x10, 0x70, 0xf7};
    midi.addEvent(request, sizeof request, 0);
    first->processBlock(audio, midi);
    require(first->changeDefault(Action::save, 2).isNotEmpty() && !first->defaultInfo(2).exists,
            "submitted host SysEx still blocks saving");
    for (int i = 0; i < 100; ++i) first->processBlock(audio, midi);
    change(*first, Action::save);
    require(first->defaultInfo(2).enabled && !first->defaultInfo(1).exists, "save enables matching revision");
    require(first->changeDefault(Action::save, 2).isNotEmpty() &&
                first->changeDefault(Action::clear, 2).isNotEmpty() &&
                first->changeDefault(Action::restore, 2).isNotEmpty(),
            "confirmation required");
    for (auto host : {Host::wrapperType_AudioUnit, Host::wrapperType_VST3, Host::wrapperType_Standalone}) {
        auto p = create(box, host);
        std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditorAndMakeActive());
        dynamic_cast<juce::Button*>(editor->findChildWithID("menu.config"))->onClick();
        auto* config = editor->findChildWithID("settings.dialog")->findChildWithID("settings.page.0");
        require(
            config && config->findChildWithID("default.save") && config->findChildWithID("default.clear") &&
                config->findChildWithID("default.restore") && config->findChildWithID("default.mode") &&
                (bool(config->findChildWithID("default.standalone")) == (host == Host::wrapperType_Standalone)),
            "Config controls follow wrapper");
        awaitBoot(*p);
        require(p->gain == .46f && patch(*p) == "P-05" && p->status().contains("Loaded User Default"),
                "shared startup patch and gain: " + patch(*p) + " " + p->status());
        for (const auto* id : {"config.card.1", "config.card.2"}) {
            auto* row = dynamic_cast<juce::Button*>(config->findChildWithID(id));
            require(row && row->isVisible() && row->isEnabled(), "first Config shows both slot menus");
        }
        auto* selector = dynamic_cast<juce::ComboBox*>(config->findChildWithID("rom.firmware"));
        auto* label = dynamic_cast<juce::Label*>(config->findChildWithID("rom.firmwareLabel"));
        require(selector && label, "Config has firmware controls");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!selector->getNumItems() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            juce::Timer::callPendingTimersSynchronously();
        }
        require(selector->getSelectedId() == 3 && (selector->getNumItems() == 1
                    ? !selector->isVisible() && label->getText() == "Firmware 1.02"
                    : selector->isVisible() && label->getText() == "Firmware"),
                "Config labels one installed revision and offers a selector for multiple revisions");
        for (const auto* id : {"config.card.1", "config.card.2"}) {
            auto* row = dynamic_cast<juce::Button*>(config->findChildWithID(id));
            require(row->getButtonText().contains("Empty") && row->isEnabled(),
                    "first Config shows empty slots after startup without reopening");
        }
        if (auto* launch = config->findChildWithID("default.standalone"))
            require(launch->getX() == config->findChildWithID("default.mode")->getX() &&
                    launch->getY() > config->findChildWithID("default.restore")->getBottom(),
                    "Standalone launch policy sits below the default actions");
        p->editorBeingDeleted(editor.get());
        editor.reset();
        p->setStateInformation(project.getData(), int(project.getSize()));
        awaitBoot(*p);
        require(p->gain == .29f && patch(*p) == "P-01" && p->status().contains("Loaded Previous state"),
                "host recall or resume takes priority");
        if (host == Host::wrapperType_Standalone) require(p->setResumeOnLaunch(false), "disable resume");
    }
    auto standalone = create(box, Host::wrapperType_Standalone);
    standalone->setStateInformation(project.getData(), int(project.getSize()));
    awaitBoot(*standalone);
    require(standalone->gain == .46f, "ignore automatic resume when disabled");
    juce::PropertySet previous;
    previous.setValue("filterState", project.toBase64Encoding());
    require(!standalone->saveResume(previous) && previous.getValue("filterState") == project.toBase64Encoding(),
            "disabled resume leaves the previous session intact");
    standalone->restoreState(project.getData(), int(project.getSize()), "manual.state");
    awaitBoot(*standalone);
    require(standalone->gain == .29f && standalone->status().contains("manual.state"), "explicit load wins");
    require(standalone->setResumeOnLaunch(true), "restore resume preference");
    auto race = create(box, Host::wrapperType_VST3);
    race->setStateInformation(project.getData(), int(project.getSize()));
    awaitBoot(*race);
    require(race->gain == .29f && first->gain == .46f, "early project recall and independent instances");
    const auto before = race->defaultInfo(2);
    change(*first, Action::disable);
    require(race->changeDefault(Action::clear, 2, true, &before).isNotEmpty() &&
                first->defaultInfo(2).valid, "stale confirmation must not clear another instance's changes");
    auto blank = create(box, Host::wrapperType_AudioUnit);
    awaitBoot(*blank);
    require(patch(*blank) == "P-01" && first->defaultInfo(2).valid, "disabled default retained");
    change(*blank, Action::restore, true);
    awaitBoot(*blank);
    require(patch(*blank) == "P-05" && !blank->defaultInfo(2).enabled, "manual restore while disabled");
    change(*first, Action::enable);
    blank->initializeBlank();
    awaitBoot(*blank);
    require(patch(*blank) == "P-01" && first->defaultInfo(2).enabled, "cold boot leaves default intact");
    require(UserDefault::path(box.settings, 2).replaceWithText("truncated"), "corrupt test fixture");
    auto fallback = create(box, Host::wrapperType_Standalone);
    awaitBoot(*fallback);
    require(patch(*fallback) == "P-01" && fallback->status().contains("User default invalid"),
            "warn and initialise");
    SavedSound rejected;
    rejected.memory = std::make_shared<u220::BatteryImage>();
    rejected.savedAtMs = 123456;
    rejected.gain = .12f;
    require(UserDefault(UserDefault::path(box.settings, 2)).write(rejected, true).isEmpty(),
            "create structurally valid uninitialized SRAM");
    Sandbox fresh;
    require(UserDefault(UserDefault::path(fresh.settings, 2)).write(rejected, true).isEmpty(),
            "create default before ROM selection");
    auto retry = create(fresh, Host::wrapperType_VST3);
    require(retry->scanFirmware(folder, true).get().error.empty(), "inspect ROMs for fallback");
    awaitBoot(*retry);
    require(retry->status().contains("User default invalid") && retry->gain != rejected.gain,
            "rejected retained boot reuses inspected ROMs for blank initialization");
    change(*first, Action::save, true);
    // The LCD may still show the temporary response to the read request.
    // Compare the entire live instrument image across Clear instead.
    SoundSnapshot prior, after;
    require(first->session.snapshot(prior), "capture live memory before clear");
    change(*first, Action::clear, true);
    require(!first->defaultInfo(2).exists && first->session.snapshot(after) &&
                prior.memory == after.memory && prior.source.generation == after.source.generation &&
                prior.source.gain == after.source.gain, "clear preserves active sounds");
    std::cout << "PASS: shared startup defaults, host recall, resume, manual load, cold boot and recovery\n";
}
