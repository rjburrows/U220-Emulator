#include "../plugin/Processor.h"
#include "../plugin/EditorSettings.h"
#include "../plugin/StandaloneStateFile.h"
#include "../plugin/UserDefault.h"

void check(bool, const char*);

namespace {
#if JUCE_WINDOWS
constexpr bool IS_WINDOWS = true;
#else
constexpr bool IS_WINDOWS = false;
#endif
using Block = juce::MemoryBlock;
constexpr juce::int64 timestamp = 1700000000123LL;

Block fixture(const juce::File& dir, const char* name) {
    juce::MemoryOutputStream out;
    const auto text = dir.getChildFile(name).loadFileAsString().trim();
    check(text.isNotEmpty() && juce::Base64::convertFromBase64(out, text), "read frozen fixture");
    return out.getMemoryBlock();
}

SavedSound readSound(const Block& data) {
    SavedSound sound;
    juce::String error;
    check(decodeSound(data.getData(), int(data.getSize()), sound, error), "read saved state");
    return sound;
}

void verify(const SavedSound& sound, unsigned revision, juce::String folder,
            juce::int64 date = 0, std::string prefix = {}) {
    check(sound.folder == folder && sound.revision == revision && sound.gain == .375f &&
          sound.savedAtMs == date && sound.memory && sound.memory->size() == 32768, "saved values");
    for (unsigned i = 0; i < sound.memory->size(); ++i)
        check((*sound.memory)[i] == std::uint8_t(11 * i + 7), "saved RAM byte");
    for (unsigned i = 0; i < 2; ++i) {
        const auto& card = sound.cards[i];
        if (prefix.empty()) check(card.path.empty(), "unexpected card");
        else check(card.path == prefix + (i ? "two.rom" : "one.bin") && card.number == 8 + i &&
                   card.sha256 == std::string(64, i ? 'b' : 'a') && !card.mounted, "card identity");
    }
}

void checkDefault(const Block& data) {
    juce::TemporaryFile file;
    const auto path = file.getFile();
    check(path.replaceWithData(data.getData(), data.getSize()), "create default");
    u220::startup::UserDefault store(path);
    SavedSound sound;
    check(!store.read(1, sound).valid && !sound.memory, "wrong revision is transactional");
    for (int pass = 0; pass < 2; ++pass) {
        const auto info = store.read(2, sound);
        check(info.valid && info.enabled, "default mode");
        verify(sound, 2, {}, timestamp);
        if (!pass) check(store.write(sound, true).isEmpty(), "rewrite default");
    }
}

void checkRouting(Processor& unit) {
    check(unit.getParameters().isEmpty(), "published parameter list is empty");
    auto layout = unit.getBusesLayout();
    check(layout.inputBuses.isEmpty() && layout.outputBuses.size() == 3, "published bus count");
    const auto stereo = juce::AudioChannelSet::stereo();
    const auto off = juce::AudioChannelSet::disabled();
    const char* names[]{"Mix", "Direct 1", "Direct 2"};
    for (int i = 0; i < 3; ++i)
        check(unit.getBus(false, i)->getName() == names[i] &&
              layout.outputBuses[i] == (i ? off : stereo), "bus order and initial layout");
    for (int mask = 0; mask < 4; ++mask) {
        layout.outputBuses.set(1, mask & 1 ? stereo : off);
        layout.outputBuses.set(2, mask & 2 ? stereo : off);
        check(unit.setBusesLayout(layout), "stereo output routing");
        for (int i = 0; i < 3; ++i) {
            auto invalid = layout;
            invalid.outputBuses.set(i, juce::AudioChannelSet::mono());
            check(!unit.isBusesLayoutSupported(invalid), "reject mono bus");
        }
    }
    layout.inputBuses.add(stereo);
    check(!unit.isBusesLayoutSupported(layout), "reject audio input");
    layout.inputBuses.clear();
    layout.outputBuses.set(0, off);
    check(!unit.isBusesLayoutSupported(layout), "Mix required");
}

void checkRecovery(const Block& manual, const Block& filter) {
    auto host = std::make_unique<Processor>();
    checkRouting(*host);
    const auto routing = host->getBusesLayout();
    Block saved;
    host->setStateInformation(manual.getData(), int(manual.getSize()));
    host->getStateInformation(saved);
    check(saved == manual && routing == host->getBusesLayout(), "pending restore retains host routing and data");
    for (int i = 0; i < 500 && host->session.busy; ++i) juce::Thread::sleep(10);
    host->getStateInformation(saved);
    check(!host->session.busy && saved == manual && host->recoveryTicket(), "missing ROM recovery");
    host = std::make_unique<Processor>();
    auto noPath = readSound(manual);
    noPath.folder.clear();
    const auto orphan = encodeSound(noPath);
    host->setStateInformation(orphan.getData(), int(orphan.getSize()));
    host->getStateInformation(saved);
    check(saved == orphan && host->recoveryTicket(), "folderless RAM survives save");
    noPath.folder = IS_WINDOWS ? "/Unavailable/Roms" : "Z:\\Unavailable\\Roms";
    const auto foreign = encodeSound(noPath);
    host->setStateInformation(foreign.getData(), int(foreign.getSize()));
    host->getStateInformation(saved);
    check(!host->session.busy && saved == foreign && host->recoveryTicket(),
          "hold foreign ROM path for local relink");
    auto xml = juce::AudioProcessor::getXmlFromBinary(manual.getData(), int(manual.getSize()));
    xml->setAttribute("schema", 999);
    Block unknown;
    juce::AudioProcessor::copyXmlToBinary(*xml, unknown);
    host->setStateInformation(unknown.getData(), int(unknown.getSize()));
    const auto old = host->recoveryTicket();
    host->setStateInformation(nullptr, 0);
    host->getStateInformation(saved);
    check(old && saved == unknown && !host->discardUnresolved(old), "opaque state and stale confirmation");
    check(host->discardUnresolved(host->recoveryTicket()), "confirmed discard");
    host->setStateInformation("x", maxSavedStateBytes + 1);
    host->getStateInformation(saved);
    check(host->recoveryTicket() && saved.getSize() == 0, "oversize cannot become factory state");

    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    auto app = std::make_unique<Processor>();
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    juce::PropertySet settings;
    const auto original = juce::String::fromUTF8(static_cast<const char*>(filter.getData()), int(filter.getSize()));
    check(original == manual.toBase64Encoding(), "historical resume encoding");
    for (const auto& input : {juce::String("9999999999.a"), original.dropLastCharacters(1), original}) {
        settings.setValue("filterState", input);
        u220::restoreResume(*app, input);
        u220::saveResume(*app, settings);
        check(!u220::allowStandaloneReset(*app) && settings.getValue("filterState") == input,
              "resume cannot overwrite unresolved settings");
    }
    app->getStateInformation(saved);
    check(saved == manual, "standalone restores original bytes");
}
} // namespace

void checkRecoveryControls(const char* preview) {
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    auto unit = std::make_unique<Processor>();
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    SavedSound synthetic;
    synthetic.memory = std::make_shared<u220::BatteryImage>();
    const auto bytes = encodeSound(synthetic);
    unit->setStateInformation(bytes.getData(), int(bytes.getSize()));
    std::unique_ptr<juce::AudioProcessorEditor> editor(unit->createEditorAndMakeActive());
    auto* menu = dynamic_cast<juce::Button*>(editor->findChildWithID("menu.config"));
    check(menu, "Config button");
    menu->onClick();
    auto* settings = dynamic_cast<EditorSettings*>(editor->findChildWithID("settings.dialog"));
    check(settings && settings->isVisible(), "open recovery settings");
    auto* page = settings->findChildWithID("settings.page.0");
    check(page, "recovery page");
    auto* discard = page->findChildWithID("config.discardState");
    auto* allow = page->findChildWithID("config.allowResume");
    check(discard && discard->isVisible() && discard->isEnabled() && allow && !allow->isVisible(),
          "unresolved session exposes discard only");
    if (preview) {
        juce::FileOutputStream out{juce::File(juce::String::fromUTF8(preview))};
        check(out.openedOk() && out.setPosition(0) && out.truncate().wasOk(), "preview file");
        check(juce::PNGImageFormat().writeImageToStream(
                  settings->createComponentSnapshot(settings->getLocalBounds()), out), "recovery preview");
    }
    unit->sysexPorts.resetInput(true);
    settings->updateSettings(false, false, false, unit->status());
    check(allow->isVisible() && !allow->isEnabled() && !allow->getBounds().intersects(discard->getBounds()),
          "interruption cannot override unresolved state");
    check(unit->discardUnresolved(unit->recoveryTicket()), "discard simulated state");
    settings->updateSettings(false, false, false, unit->status());
    check(!discard->isVisible() && allow->isVisible(), "separate SysEx acknowledgement");
    unit->editorBeingDeleted(editor.get());
}

void testStateCompatibility(const char* path) {
    checkRecoveryControls(nullptr);
    const juce::File dir(juce::String::fromUTF8(path));
    Block legacy;
    juce::AudioProcessor::copyXmlToBinary(juce::XmlElement("U220Prototype"), legacy);
    for (auto data : {legacy, fixture(dir, "empty.txt")}) {
        for (int pass = 0; pass < 2; ++pass) {
            const auto sound = readSound(data);
            check(!sound.memory && sound.revision == 2 && sound.gain == .75f &&
                  sound.folder.isEmpty() && !sound.savedAtMs, "legacy initial values");
            data = encodeSound(sound);
        }
    }
    unsigned revision = 0;
    for (auto name : {"bank100.txt", "bank101.txt", "bank102.txt", "manual.txt"}) {
        const auto sound = readSound(fixture(dir, name));
        for (const auto& s : {sound, readSound(encodeSound(sound))})
            verify(s, std::min(2u, revision), "/U220-Missing", revision == 3 ? timestamp : 0);
        ++revision;
    }
    auto data = fixture(dir, "default.txt");
    check(data.getSize() > 69, "default envelope size");
    checkDefault(data);
    checkDefault(Block(static_cast<const char*>(data.getData()) + 5, data.getSize() - 69));
    for (const auto windows : {true, false}) {
        auto cards = readSound(fixture(dir, windows ? "win.txt" : "mac.txt"));
        const auto prefix = windows ? "Z:/U220-Missing/" : "/U220-Missing/";
        verify(cards, 2, {}, 0, prefix);
        u220::prepareCards(cards.cards);
        for (const auto& slot : cards.cards)
            check(!slot.mounted && !slot.loadError.empty(), "missing media reported");
        verify(readSound(encodeSound(cards)), 2, {}, 0, prefix);
        if (windows != IS_WINDOWS)
            check(!u220::validPcmCardPath(cards.cards[0].path), "foreign path is metadata only");
    }
    checkRecovery(fixture(dir, "manual.txt"), fixture(dir, "filter.txt"));
}
