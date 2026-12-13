#include "../plugin/Processor.h"

#include "../plugin/PanelLayout.h"
#include "../plugin/StateCodec.h"
#include "../src/factory_dump.h"
#include <chrono>
#include <iostream>
#include <future>
#include <stdexcept>
#include <thread>

namespace {
constexpr int blockSize = 256;
constexpr double sampleRate = 48000;

void check(bool passed, const char* message) {
    if (!passed) throw std::runtime_error(message);
}

void enableDirect2(juce::AudioProcessor& plugin) {
    check(plugin.getBusCount(false) == 3, "processor must expose three output pairs");
    auto layout = plugin.getBusesLayout();
    check(layout.outputBuses[0] == juce::AudioChannelSet::stereo(), "Mix must be stereo");
    check(layout.outputBuses[1].isDisabled() && layout.outputBuses[2].isDisabled(),
          "Direct buses must start disabled");
    layout.outputBuses.set(2, juce::AudioChannelSet::stereo());
    check(plugin.setBusesLayout(layout) && plugin.getTotalNumOutputChannels() == 4,
          "processor must enable Direct 2 independently");
}

void checkPowerBrassFeedback(const std::shared_ptr<const u220::NativeRoms>& roms,
                             const u220::BatteryImage& memory) {
    for (const auto* type : {"FB-Chorus", "Flanger", "Short Delay"}) {
        u220::Engine engine(roms, &memory);
        check(engine.bootRetained(), "boot the factory bank for the P-38 effects test");
        const std::uint8_t patch[]{0xcf, 37};
        check(engine.midi(patch, 2) && engine.runMilliseconds(500), "select Power Brass");
        check(engine.view().lcd.row(0).find("P-38: Power Brass") == 0, "P-38 is active");
        const auto tap = [&](unsigned key) {
            engine.panel(1u << key);
            check(engine.runMilliseconds(5), "press effects key");
            engine.panel(0);
            check(engine.runMilliseconds(300), "settle effects key");
        };
        for (unsigned key : {0u, 11u, 3u, 11u, 3u, 3u}) tap(key);
        check(engine.view().lcd.row(1).find("Type=FB-Chorus") != std::string::npos,
              "P-38 starts with factory Feedback Chorus");
        if (std::string(type) != "FB-Chorus") tap(13);
        if (std::string(type) == "Short Delay") tap(13);
        check(engine.view().lcd.row(1).find(std::string("Type=") + type) != std::string::npos,
              "select the requested chorus type");
        for (int field = 0; field < 7; ++field) tap(11);
        check(engine.view().lcd.row(1).find("Feedback=-9") != std::string::npos,
              "retain P-38's factory feedback value");
        for (int page = 0; page < 4; ++page) tap(2);

        const auto peak = [&](int blocks) {
            float maximum = 0.f;
            std::array<float, 128> left{}, right{};
            for (int block = 0; block < blocks; ++block) {
                check(engine.render(left.data(), right.data(), left.size(), 32000), "render Power Brass");
                for (auto sample : left) maximum = std::max(maximum, std::abs(sample));
                for (auto sample : right) maximum = std::max(maximum, std::abs(sample));
            }
            return maximum;
        };
        const std::uint8_t on[]{0x90, 60, 90}, off[]{0x80, 60, 0};
        check(engine.midi(on, 3) && peak(300) > .02f, "Power Brass sounds with the effect active");
        check(engine.midi(off, 3) && engine.runMilliseconds(4000), "allow the effects tail to decay");
        check(engine.view().activeVoices == 0 && peak(250) < .001f,
              "Power Brass effect must decay after both voices stop");
    }
    u220::Engine writeEngine(roms, &memory);
    check(writeEngine.bootRetained(), "boot the factory bank for Patch Write");
    const std::uint8_t patch[]{0xcf, 37};
    check(writeEngine.midi(patch, 2) && writeEngine.runMilliseconds(500), "select P-38 for Write");
    const auto key = [&](unsigned bit) {
        writeEngine.panel(1u << bit);
        check(writeEngine.runMilliseconds(5), "press Write key");
        writeEngine.panel(0);
        check(writeEngine.runMilliseconds(500), "settle Write key");
    };
    for (unsigned bit : {1u, 3u, 3u, 3u, 13u}) key(bit);
    check(writeEngine.runMilliseconds(3500) &&
          writeEngine.view().lcd.row(0).find("Data/Write/Patch") == 0 &&
          writeEngine.view().lcd.row(1).find("Temp:P-38") != std::string::npos,
          "Patch Write returns to the P-38 destination prompt");
    u220::Engine reopened(roms, &writeEngine.ram());
    check(reopened.bootRetained() && reopened.view().lcd.row(0).find("P-38: Power Brass") == 0,
          "written P-38 recalls with its name");
    std::cout << "PASS: factory P-38 feedback, flanger and short delay tails decay\n";
}

juce::MemoryBlock makeFactoryState(const char* romFolder, const char* capture) {
    auto roms = u220::prepareRoms(romFolder);
    u220::Engine engine(roms);
    check(engine.initializeBlank(), "initialize ROM fixture");
    u220::receiveFactoryDump(engine, capture);
    checkPowerBrassFeedback(roms, engine.ram());
    const std::uint8_t patchTwo[]{0xcf, 1};
    check(engine.midi(patchTwo, 2) && engine.runMilliseconds(1200), "select factory P-02");
    const auto press = [&](unsigned key) {
        engine.panel(1u << key);
        check(engine.runMilliseconds(5), "press native key");
        engine.panel(0);
        check(engine.runMilliseconds(1200), "settle native key");
    };
    // Edit / Patch / Part 1 / Output, followed by the native Write Patch command.
    for (unsigned key : {0u, 11u, 3u, 11u, 11u, 11u, 3u, 11u, 11u, 11u, 3u})
        press(key);
    for (unsigned step = 0; step < 5 && engine.view().lcd.row(1).find("Asgn=Dir2") == std::string::npos; ++step)
        press(13);
    check(engine.view().lcd.row(1).find("Asgn=Dir2") != std::string::npos, "assign P-02 Part 1 to Direct 2");
    for (unsigned key : {2u, 2u, 2u, 2u, 1u, 3u, 3u, 3u, 13u, 2u, 2u, 2u})
        press(key);
    const std::uint8_t patchOne[]{0xcf, 0};
    check(engine.midi(patchOne, 2) && engine.runMilliseconds(1200), "leave saved P-02");
    check(engine.midi(patchTwo, 2) && engine.runMilliseconds(1200), "recall saved P-02");
    SavedSound sound{romFolder, roms->revision, .42f,
                     std::make_shared<u220::BatteryImage>(engine.ram())};
    return encodeSound(sound);
}

void expectOutput(juce::AudioProcessor& plugin, bool direct) {
    juce::AudioBuffer<float> audio(4, blockSize);
    juce::MidiBuffer midi;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    float expectedPeak = 0.f, otherPeak = 0.f;
    const int expected = direct ? 2 : 0, other = direct ? 0 : 2;
    for (unsigned block = 0; expectedPeak <= .01f && std::chrono::steady_clock::now() < deadline; ++block) {
        audio.clear();
        if (block % 80 == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8{100}), 73);
        plugin.processBlock(audio, midi);
        midi.clear();
        expectedPeak = std::max({expectedPeak, audio.getMagnitude(expected, 0, blockSize),
                                audio.getMagnitude(expected + 1, 0, blockSize)});
        otherPeak = std::max({otherPeak, audio.getMagnitude(other, 0, blockSize),
                             audio.getMagnitude(other + 1, 0, blockSize)});
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(expectedPeak > .01f && otherPeak < 1e-6f,
          direct ? "expected only Direct 2 audio" : "expected only Mix audio");
    // Start the next observation with no held notes or release tails.
    for (int i = 0; i < 128; ++i) midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
    for (int i = 0; i < 1900; ++i) {
        audio.clear();
        plugin.processBlock(audio, midi);
        midi.clear();
    }
}

void selectPatch(juce::AudioProcessor& plugin, int program) {
    juce::AudioBuffer<float> audio(4, blockSize);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::programChange(16, program), 0);
    for (int i = 0; i < 225; ++i) {
        audio.clear();
        plugin.processBlock(audio, midi);
        midi.clear();
    }
}

// The caller leaves factory P-49 active on firmware 1.02. Reload a blank
// 1.00 bank while the host saves repeatedly on a separate thread.
void checkConcurrentReload(juce::AudioProcessor& plugin, const char* romFolder) {
    const auto firstRoms = u220::prepareRoms(romFolder, 2);
    const auto nextRoms = u220::prepareRoms(romFolder, 0);
    u220::Engine blank(nextRoms);
    check(blank.initializeBlank(), "initialize P-01 reload fixture");
    const auto next = encodeSound({romFolder, 0, .81f,
                                   std::make_shared<u220::BatteryImage>(blank.ram())});

    bool sawOld = false, sawNew = false;
    std::vector<SavedSound> distinct;
    auto save = [&] {
        juce::MemoryBlock data;
        plugin.getStateInformation(data);
        SavedSound saved;
        juce::String error;
        check(decodeSound(data.getData(), int(data.getSize()), saved, error) && saved.memory,
              "concurrent save must contain valid SRAM");
        check(saved.folder == romFolder, "concurrent save retains ROM folder");
        if (saved.revision == 2 && saved.gain == .42f) sawOld = true;
        else if (saved.revision == 0 && saved.gain == .81f) sawNew = true;
        else throw std::runtime_error("concurrent save mixed firmware and gain");
        for (const auto& known : distinct)
            if (known.revision == saved.revision && *known.memory == *saved.memory) return;
        distinct.push_back(std::move(saved));
    };

    save();
    check(sawOld, "start with active factory state");
    plugin.releaseResources();
    plugin.prepareToPlay(sampleRate, 4096);
    plugin.setStateInformation(next.getData(), int(next.getSize()));

    // During a long first block the old snapshot stays readable even after
    // the new engine has adopted its own gain.
    std::atomic<bool> stop{false};
    auto audioThread = std::async(std::launch::async, [&] {
        juce::AudioBuffer<float> audio(4, 4096);
        juce::MidiBuffer midi;
        while (!stop.load()) plugin.processBlock(audio, midi);
    });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    try {
        while (!sawNew && std::chrono::steady_clock::now() < deadline) save();
    } catch (...) {
        stop.store(true);
        audioThread.get();
        throw;
    }
    stop.store(true);
    audioThread.get();
    check(sawNew, "audio thread adopted and published the second firmware");
    for (const auto& saved : distinct) {
        const bool factory = saved.revision == 2;
        u220::Engine verify(factory ? firstRoms : nextRoms, saved.memory.get());
        check(verify.bootRetained(), "boot the concurrently saved patch");
        const auto display = verify.view().lcd.row(0);
        check(display.rfind(factory ? "P-49" : "P-01", 0) == 0 &&
              display.find(factory ? "Endymion" : "Acoust Piano") != std::string::npos,
              "saved patch must belong to the same firmware and gain");
    }
    std::cout << "PASS: concurrent project saves preserve patch, firmware and gain through reload\n";
}

}


void runFactoryHostTest(const char* romFolder, const char* capture, bool allFirmware) {
    const auto open = [] {
        std::unique_ptr<juce::AudioProcessor> processor(new Processor);
        enableDirect2(*processor);
        processor->prepareToPlay(sampleRate, blockSize);
        return processor;
    };
    auto processor = open();
    const auto state = makeFactoryState(romFolder, capture);
    processor->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    expectOutput(*processor, true);

    juce::MemoryBlock saved;
    processor->getStateInformation(saved);
    SavedSound reopened;
    juce::String error;
    check(decodeSound(saved.getData(), static_cast<int>(saved.getSize()), reopened, error) &&
          reopened.memory && reopened.gain == .42f, "saved project retains the factory bank and master trim");

    processor->releaseResources();
    processor = open();
    processor->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    expectOutput(*processor, true);
    selectPatch(*processor, 0);
    expectOutput(*processor, false);
    selectPatch(*processor, 1);
    expectOutput(*processor, true);
    // Factory P-49 uses the same custom divider on every part overview page.
    selectPatch(*processor, 48);
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditorAndMakeActive());
        auto* cursor = dynamic_cast<juce::Button*>(editor->findChildWithID("panel.key.11"));
        check(cursor && cursor->isEnabled(), "factory overview cursor is connected");
        juce::AudioBuffer<float> audio(4, blockSize);
        juce::MidiBuffer midi;
        for (unsigned page = 0; page < 5; ++page) {
            const auto panel = editor->createComponentSnapshot(editor->getLocalBounds());
            for (const unsigned col : {3u, 12u, 21u}) {
                using namespace u220::panel;
                const auto x = lcdTextLeft + float(col) * lcdCellPitch;
                const auto dotX = juce::roundToInt(x + 5.3f - .5f);
                const auto blankX = juce::roundToInt(x + .8f - .5f);
                for (unsigned dotRow = 0; dotRow < 8; ++dotRow) {
                    const auto y = juce::roundToInt(faceplateTop + lcdTop + 56.f + float(dotRow) * 2.8f);
                    const auto lit = panel.getPixelAt(dotX, y).getBrightness();
                    const auto unlit = panel.getPixelAt(blankX, y).getBrightness();
                    check(lit + .12f < unlit, "factory overview custom divider is visible");
                }
            }
            cursor->setState(juce::Button::buttonDown);
            processor->processBlock(audio, midi);
            cursor->setState(juce::Button::buttonNormal);
            for (unsigned block = 0; block < 80; ++block)
                processor->processBlock(audio, midi);
        }
        processor->editorBeingDeleted(editor.get());
    }
    if (allFirmware) checkConcurrentReload(*processor, romFolder);
    processor->releaseResources();
    std::cout << "PASS: custom divider pixels on all five factory part overview pages\n";
    std::cout << "PASS: factory SRAM and trim survive processor save/reopen; channel-16 patch changes recall discrete routing\n";
}
