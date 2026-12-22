// Private, opt-in measurement. Never write sound data or paths to the report.
#include "../plugin/Processor.h"
#include "../src/factory_dump.h"
#include <chrono>
#include <ctime>
#include <iostream>
#if JUCE_MAC
#include <mach/mach.h>
#endif

void check(bool, const char*);

namespace {
using Clock = std::chrono::steady_clock;
std::uint64_t residentBytes() {
   #if JUCE_MAC
    mach_task_basic_info_data_t info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    check(task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                    reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS, "resident memory");
    return info.resident_size;
   #else
    return 0; // No comparable resident-set measurement on this platform.
   #endif
}

void notes(juce::MidiBuffer& midi, int count, bool rhythm) {
    for (int n = 0; n < count; ++n)
        midi.addEvent(juce::MidiMessage::noteOn(rhythm && n % 2 ? 10 : 1, 36 + n, juce::uint8(95)), 0);
}
} // namespace

void runReleaseBenchmark(const char* folder, const char* bank) {
    const auto roms = u220::prepareRoms(folder, 2);
    auto engine = std::make_unique<u220::Engine>(roms);
    check(engine->initializeBlank(), "benchmark init");
    u220::receiveFactoryDump(*engine, bank);
    SavedSound saved;
    saved.folder = juce::String::fromUTF8(folder);
    saved.memory = std::make_shared<u220::BatteryImage>(engine->ram());
    const auto factory = encodeSound(saved);
    engine.reset();
    std::cout << "instances,rate,block,workload,editors,blocks,wall_us,cpu_us,rss_bytes,late,peak\n";
    for (int instances : {1, 4, 8, 16}) {
        std::vector<std::unique_ptr<Processor>> units;
        std::vector<std::unique_ptr<juce::AudioProcessorEditor>> editors;
        for (int i = 0; i < instances; ++i) {
            auto p = std::make_unique<Processor>();
            p->prepareToPlay(48000, 256);
            p->setStateInformation(factory.getData(), int(factory.getSize()));
            units.push_back(std::move(p));
        }
        juce::MidiBuffer midi;
        midi.ensureSize(2048);
        juce::AudioBuffer<float> audio(2, 256);
        for (auto& p : units) {
            const auto until = Clock::now() + std::chrono::seconds(60);
            while (p->session.busy && Clock::now() < until) juce::Thread::sleep(5);
            p->processBlock(audio, midi);
            check(p->session.loaded && !p->session.fault, "benchmark boot");
        }
        const auto advance = [&](const juce::MidiMessage& message, int blocks) {
            for (auto& p : units) {
                midi.addEvent(message, 0);
                for (int i = 0; i < blocks; ++i) p->processBlock(audio, midi);
            }
        };
        const auto run = [&](int rate, int size, const char* label, int keys, bool rhythm) {
            audio.setSize(2, size);
            for (auto& p : units) {
                p->prepareToPlay(rate, size);
                midi.addEvent(juce::MidiMessage::allSoundOff(1), 0);
                midi.addEvent(juce::MidiMessage::allSoundOff(10), 0);
                for (int i = 0; i < 4; ++i) p->processBlock(audio, midi);
                notes(midi, keys, rhythm);
                for (int i = 0; i < rate / (12 * size) + 1; ++i) p->processBlock(audio, midi);
            }
            const int blocks = std::max(24, rate / (6 * size));
            int late = 0;
            float peak = 0;
            const auto cpu = std::clock();
            const auto start = Clock::now();
            for (int i = 0; i < blocks; ++i) {
                const auto begin = Clock::now();
                for (auto& p : units) {
                    p->processBlock(audio, midi);
                    peak = std::max(peak, audio.getMagnitude(0, size));
                }
                if (std::chrono::duration<double>(Clock::now() - begin).count() > double(size) / rate)
                    ++late;
            }
            const auto elapsed = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
            const auto cpuTime = (std::clock() - cpu) * 1.e6 / CLOCKS_PER_SEC;
            for (auto& p : units) check(!p->session.fault, "benchmark firmware fault");
            check(!keys || peak > 0, "benchmark produced no sound");
            std::cout << instances << ',' << rate << ',' << size << ',' << label << ',' << editors.size()
                      << ',' << blocks << ',' << elapsed << ',' << cpuTime << ',' << residentBytes()
                      << ',' << late << ',' << peak << std::endl;
        };
        run(48000, 256, "idle", 0, false);
        for (int rate : {44100, 48000, 96000})
            for (int size : {64, 128, 256, 512}) run(rate, size, "piano", 4, false);
        run(48000, 256, "dense", 36, false);
        run(48000, 256, "rhythm", 32, true);
        for (auto& p : units) editors.emplace_back(p->createEditorAndMakeActive());
        run(48000, 256, "piano", 4, false);
        for (int i = 0; i < instances; ++i) units[i]->editorBeingDeleted(editors[i].get());
        editors.clear();
        advance(juce::MidiMessage::programChange(16, 37), 100);
        run(48000, 256, "P38", 4, false);
    }
}
