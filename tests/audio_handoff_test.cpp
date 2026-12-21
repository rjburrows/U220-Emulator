#include "../plugin/Processor.h"
#include <future>
#include <iostream>
#include <chrono>
#include <ctime>
#include <thread>
void check(bool, const char*);

static void checkConcurrentResume(const char* romFolder) {
    using namespace std::chrono_literals;
    std::array<std::unique_ptr<Processor>, 8> instances;
    for (auto& p : instances) {
        p = std::make_unique<Processor>();
        p->prepareToPlay(48000, 64);
        p->enableIdleService();
        p->selectFirmware(juce::String::fromUTF8(romFolder), 2);
    }
    const auto deadline = std::chrono::steady_clock::now() + 45s;
    for (auto& p : instances) {
        while (!p->session.loaded && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(5ms);
        check(p->session.loaded, "eight firmware engines loaded");
    }
    for (int trial = 0; trial < 3; ++trial) {
        for (auto& p : instances) p->requestAudition();
        std::this_thread::sleep_for(300ms);
        std::promise<void> start;
        auto signal = start.get_future().share();
        std::vector<std::future<bool>> results;
        for (auto& p : instances) {
            results.push_back(std::async(std::launch::async, [signal, processor = p.get()] {
                juce::AudioBuffer<float> audio(2, 64);
                juce::MidiBuffer midi;
                signal.wait();
                for (int i = 0; i < 32; ++i) {
                    processor->processBlock(audio, midi);
                    if (processor->session.fault || !std::isfinite(audio.getMagnitude(0, 64))) return false;
                }
                return processor->session.loaded.load();
            }));
        }
        start.set_value();
        for (auto& result : results) check(result.get(), "concurrent host restart without a firmware fault");
    }
}

void checkIdleService(const char* romFolder) {
    checkConcurrentResume(romFolder);
    Processor processor;
    processor.prepareToPlay(48000, 256);
    processor.enableIdleService();
    processor.selectFirmware(juce::String::fromUTF8(romFolder), 2);
    const auto wait = [](auto ready, const char* description) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!ready()) {
            check(std::chrono::steady_clock::now() < deadline, description);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    };
    const auto patch = [&] {
        PanelDisplay frame;
        return processor.session.display(frame) ? frame.lcd.row(0).substr(0, 4) : std::string{};
    };
    wait([&]{ return patch() == "P-01"; }, "idle worker adopts the firmware without host callbacks");
    constexpr auto valueUp = std::uint16_t(1 << 13);
    processor.session.setPanelButtons(valueUp, false, 0, valueUp);
    processor.session.setPanelButtons(0);
    wait([&]{ return patch() == "P-02"; }, "idle worker delivers Value Up without host callbacks");

    juce::TemporaryFile file(".syx");
    const std::uint8_t request[]{0xf0, 0x41, 0x10, 0x2b, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x70, 0xf7};
    check(file.getFile().replaceWithData(request, sizeof request), "write an idle replay fixture");
    processor.sysexPorts.importFile(file.getFile());
    wait([&]{ const auto view = processor.sysexPorts.view(); return view.fileDelivered == 1 && !view.fileActive; },
         "idle worker completes file delivery without host callbacks");

    wait([&]{ return !processor.transferBusy(); }, "idle service publishes settled SysEx state");
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::programChange(16, 0), 0);
    for (int block = 0; block < 250; ++block) processor.processBlock(audio, midi);
    check(patch() == "P-01" && !processor.session.fault, "host resumes the same firmware engine");
    std::cout << "PASS: idle firmware boot, panel and SysEx delivery, and host resumption\n";
}

void measureIdleHandoff(const char* romFolder, bool extended) {
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;
    const auto micros = [](auto duration) {
        return std::chrono::duration<double, std::micro>(duration).count();
    };
    const auto p99 = [](std::vector<double> times) {
        std::sort(times.begin(), times.end());
        return times[(times.size() - 1) * 99 / 100];
    };

    const std::vector<int> instances = extended ? std::vector<int>{1,4,8,16} : std::vector<int>{1,8};
    const std::vector<int> buffers = extended ? std::vector<int>{32,64,128,256} : std::vector<int>{32,64};
    for (const auto instanceCount : instances) {
        std::vector<std::unique_ptr<Processor>> processors;
        for (int i = 0; i < instanceCount; ++i) {
            auto processor = std::make_unique<Processor>();
            processor->enableIdleService();
            processor->selectFirmware(romFolder, 2);
            processors.push_back(std::move(processor));
        }
        const auto deadline = Clock::now() + 25s;
        for (auto& processor : processors) {
            while (!processor->session.loaded && Clock::now() < deadline)
                std::this_thread::sleep_for(5ms);
            check(processor->session.loaded, "timing run boots firmware");
        }

       #if !JUCE_WINDOWS
        // POSIX clock() sums CPU time across all threads. MSVC measures wall time.
        if (extended) {
            const auto profile = [&](const char* phase) {
                const auto start = Clock::now();
                const auto cpu = std::clock();
                std::this_thread::sleep_for(1500ms);
                const auto end = std::clock();
                const auto wall = std::chrono::duration<double>(Clock::now() - start).count();
                if (cpu != std::clock_t(-1) && end >= cpu)
                    std::cout << instanceCount << " suspended instance(s), " << phase << ": "
                              << 100. * double(end - cpu) / CLOCKS_PER_SEC / wall
                              << "% of one CPU core (process total)" << std::endl;
            };
            for (auto& processor : processors) processor->prepareToPlay(48000, 64);
            std::this_thread::sleep_for(1500ms);
            profile("quiet");
            for (auto& processor : processors) {
                constexpr std::uint16_t up = 1u << 13;
                processor->session.setPanelButtons(up, false, 0, up);
                processor->session.setPanelButtons(0);
            }
            profile("panel");
            for (auto& processor : processors) {
                constexpr std::uint16_t down = 1u << 12;
                processor->session.setPanelButtons(down, false, 0, down);
                processor->session.setPanelButtons(0);
            }
            std::this_thread::sleep_for(1500ms);
            for (auto& processor : processors) processor->requestAudition();
            profile("audition MIDI");
            profile("after tail");
            for (auto& processor : processors)
                check(!processor->session.fault, "suspended profiling preserves firmware health");
        }
       #endif

        for (const auto blockSize : buffers) {
            juce::AudioBuffer<float> audio(2, blockSize);
            juce::MidiBuffer midi;
            std::vector<double> wait, restart, playing;
            for (auto& processor : processors) processor->prepareToPlay(48000, blockSize);
            for (int trial = 0; trial < 40; ++trial) {
                for (auto& processor : processors) processor->requestAudition();
                // One full idle timeout, then sample different phases of the worker cadence.
                std::this_thread::sleep_for(270ms + std::chrono::microseconds((trial * 733) % 10000));
                const auto started = Clock::now();
                for (auto& processor : processors) {
                    std::int64_t lockWait = 0;
                    processor->processTimedBlock(audio, midi, lockWait);
                    wait.push_back(double(lockWait) / 1000);
                }
                restart.push_back(micros(Clock::now() - started));
            }
            for (int block = 0; block < 1000; ++block) {
                const auto started = Clock::now();
                for (auto& processor : processors) {
                    if (block == 0 || block == 600)
                        for (int note = 52; note < 60; ++note)
                            midi.addEvent(block == 0 ? juce::MidiMessage::noteOn(1, note, juce::uint8(100))
                                                     : juce::MidiMessage::noteOff(1, note), 0);
                    processor->processBlock(audio, midi);
                }
                playing.push_back(micros(Clock::now() - started));
            }
            std::cout << instanceCount << " instance(s), " << blockSize << " samples, budget "
                      << blockSize * 1000000. / 48000 << " us: mutex p99 " << p99(wait)
                      << ", max " << *std::max_element(wait.begin(), wait.end()) << " us; restart p99 "
                      << p99(restart) << ", max " << *std::max_element(restart.begin(), restart.end())
                      << " us; playing p99 " << p99(playing) << ", max "
                      << *std::max_element(playing.begin(), playing.end()) << " us" << std::endl;
        }
    }
}
