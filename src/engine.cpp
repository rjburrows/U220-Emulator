#include "engine.h"
#include <limits>
#include <type_traits>
#include "catalog.h"
#include "cpu_opcodes.h"
#include "mcs96_cpu.h"
#include "lp/lp.h"
#include <initializer_list>
#include "rcc.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <mutex>
#include <unordered_map>
namespace u220 {
namespace {
struct Stop {};
constexpr unsigned cpuClockHz = 12000000;
constexpr unsigned nativeSampleRateHz = 32000;
constexpr unsigned cyclesPerNativeSample = cpuClockHz / nativeSampleRateHz;
constexpr unsigned instructionsPerHostSample = 512;
constexpr unsigned midiByteCycles = 3840;
constexpr unsigned minimumPanelHoldCycles = 1920000;
constexpr std::array<unsigned, 6> dacSerialSlots{6, 7, 0, 1, 2, 3};
constexpr float dacSampleScale = 1.f / 32768.f;
constexpr unsigned waveAddressSpace = 8 * pcmCardSize;
constexpr unsigned placement[]{0, 0x100000, 0x200000, 0x300000, 0x80000, 0x180000};
unsigned dumpOffset(unsigned logical) {
    constexpr unsigned lines[]{0, 4, 5, 6, 2, 1, 3, 11, 7, 10, 8, 12, 13, 9, 15, 16, 14, 17, 18};
    unsigned d = 0;
    for (unsigned b = 0; b < 19; ++b)
        d |= ((logical >> lines[b]) & 1u) << b;
    return d;
}
std::uint8_t dataByte(std::uint8_t raw) {
    constexpr unsigned lines[]{6, 4, 0, 5, 3, 7, 2, 1};
    unsigned v = 0;
    for (unsigned b = 0; b < 8; ++b)
        v |= ((raw >> lines[b]) & 1u) << b;
    return std::uint8_t(v);
}
constexpr unsigned bankWindowStart = 0x0800, bankSelectAddress = 0x1000;
constexpr unsigned controlAddress = 0x1001, programRomStart = 0x2000;
constexpr unsigned windowMask = 0x07ff, fixedRamMask = 0x0fff, fixedRamBase = 0x7000;
constexpr unsigned lcdBank = 0x10, panelBank = 0x30, effectsBank = 0x40;
constexpr unsigned pcmBank = 0x60, openBusBank = 0x70;
constexpr unsigned programBankStart = 0x80, programBankEnd = 0xa0;
constexpr unsigned lcdControl = 0, lcdData = 1, panelLow = 0x0e, panelHigh = 0x0d;
constexpr unsigned pcmBankWord = 0x02, pcmSelector = 0x1f;

unsigned cardSlotForBank(unsigned address) {
    if (address < cardWavePlacement[0] || !(address & pcmCardSize)) return pcmCardSlotCount;
    return (address - cardWavePlacement[0]) >> 20;
}
} // namespace
std::shared_ptr<const NativeRoms> prepareRoms(const std::filesystem::path& path, unsigned revision,
                                              u110::RomInspection* inspection) {
    // Every folder must pass the catalog checks, even when the decoded bytes are shared.
    const auto specs = catalog(revision);
    // All supported revisions use the same six pinned wave ROMs.
    // Serialize only the first wave preparation. Following sessions still
    // verify every file, but need only retain their firmware image.
    static std::mutex prepareMutex;
    static std::weak_ptr<const u110::Bytes> cachedWaves;
    std::unique_lock<std::mutex> firstLoad(prepareMutex);
    auto waves = cachedWaves.lock();
    if (waves) firstLoad.unlock();
    const auto retainUpTo = waves ? specs.front().size : pcmCardSize;
    auto images = inspection ? inspection->take(specs, retainUpTo)
                             : u110::RomInspection(path, specs, retainUpTo).take(specs, retainUpTo);
    auto roms = std::make_shared<NativeRoms>();
    roms->directory = std::filesystem::absolute(path).lexically_normal().string();
    roms->revision = revision;
    roms->firmware = std::move(images.front().bytes);

    if (waves) {
        roms->decodedWaves = std::move(waves);
        return roms;
    }

    auto decoded = std::make_shared<u110::Bytes>(waveAddressSpace, 0xff);
    for (unsigned chip = 0; chip < std::size(placement); ++chip)
        for (unsigned address = 0; address < pcmCardSize; ++address)
            (*decoded)[placement[chip] + address] = dataByte(images[chip + 1].bytes[dumpOffset(address)]);
    cachedWaves = decoded;
    roms->decodedWaves = std::move(decoded);
    return roms;
}
std::unique_ptr<CardMedia> prepareCardMedia(const NativeRoms&, const PcmCardSlots& slots,
                                            const CardImages& images, std::uint64_t revision) {
    auto media = std::make_unique<CardMedia>();
    media->assignments = packCards(slots);
    media->revision = revision;

    // Independent cards can decode in parallel. Identical fingerprints share
    // a lock and a weak entry so the last instance releases the decoded bank.
    struct CardCache {
        std::mutex mutex;
        std::unordered_map<std::string, std::weak_ptr<const u110::Bytes>> banks;
    };
    static std::array<CardCache, 8> caches;
    for (unsigned slot = 0; slot < images.size(); ++slot) {
        if (!images[slot]) continue;
        media->present |= 1u << slot;
        const auto& identity = slots[slot].sha256;
        auto& bucket = caches[std::hash<std::string>{}(identity) % caches.size()];
        const std::lock_guard<std::mutex> lock(bucket.mutex);
        auto& cache = bucket.banks;
        for (auto it = cache.begin(); it != cache.end();) {
            if (it->second.expired()) it = cache.erase(it);
            else ++it;
        }
        if (!identity.empty()) media->banks[slot] = cache[identity].lock();
        if (media->banks[slot]) continue;
        auto decoded = std::make_shared<u110::Bytes>(pcmCardSize);
        for (unsigned address = 0; address < pcmCardSize; ++address)
            (*decoded)[address] = dataByte((*images[slot])[dumpOffset(address)]);
        media->banks[slot] = std::move(decoded);
        if (!identity.empty()) cache[identity] = media->banks[slot];
    }
    return media;
}

struct Engine::Impl {
    std::shared_ptr<const NativeRoms> roms;
    Mcs96Cpu cpu;
    lpLib::LP lp;
    rccLib::RCC effects;
    BatteryImage ram{};
    std::uint64_t ramRevision = 0;
    BatteryPageRevisions ramPageRevisions{};
    void writeRam(unsigned address, std::uint8_t value) noexcept {
        if (ram[address] == value) return;
        ram[address] = value;
        ramPageRevisions[address / batteryPageSize] = ++ramRevision;
    }
    std::array<std::uint8_t, 0x800> low{};
    std::array<std::uint8_t, 32> registers{};
    std::array<std::uint8_t, 2048> midiQueue{};
    std::size_t read = 0, write = 0;
    std::uint64_t midiDue = 0, frames = 0, instructions = 0, romReads = 0, starts = 0, openBusReads = 0,
                  received = 0;
    std::array<std::uint8_t, 4096> txQueue{};
    std::size_t txRead = 0, txWrite = 0;
    bool txOverflow = false;
    std::unique_ptr<CardMedia> cards;
    unsigned replacingCards = 0;
    std::uint64_t reconnectAt = 0;
    std::uint32_t interruptedVoices = 0, mutedCardVoices = 0;
    bool pcmBanksChanged = false;

    std::array<const std::uint8_t*, 8> waveBanks{};
    void refreshWaveBanks() noexcept {
        for (unsigned bank = 0; bank < waveBanks.size(); ++bank)
            waveBanks[bank] = roms->decodedWaves->data() + bank * pcmCardSize;
        if (cards)
            for (unsigned slot = 0; slot < cards->banks.size(); ++slot)
                if (cards->banks[slot])
                    waveBanks[cardWavePlacement[slot] / pcmCardSize] = cards->banks[slot]->data();
        lp.setWaveBanks(waveBanks);
    }
    unsigned presentCards() const noexcept { return cards ? cards->present : 0; }
    unsigned sensedCards() const noexcept {
        return presentCards() & ~(cpu.totalCycles() < reconnectAt ? replacingCards : 0u);
    }
    void swapCards(std::unique_ptr<CardMedia>& next) noexcept {
        const auto wasPresent = presentCards();
        const auto nowPresent = next->present;
        unsigned changed = wasPresent ^ nowPresent;
        for (unsigned slot = 0; slot < pcmCardSlotCount; ++slot)
            if ((wasPresent & nowPresent & (1u << slot)) &&
                cards->assignments[slot].sha256 != next->assignments[slot].sha256)
                changed |= 1u << slot;
        if (cpu.totalCycles() >= reconnectAt) replacingCards = 0;
        const auto replaced = changed & wasPresent & nowPresent;
        replacingCards = (replacingCards & nowPresent) | replaced;
        // Leave time for the key-matrix scanner to see the old card disconnect.
        if (replaced) reconnectAt = cpu.totalCycles() + cpuClockHz / 5;
        for (unsigned voice = 0; voice < lpLib::LP::VoiceCount; ++voice) {
            if (!lp.voiceEnabled(voice)) continue;
            const auto slot = cardSlotForBank(unsigned(lp.voiceState(voice).bankMode & 0x3c) << 16);
            if (changed & (1u << slot)) interruptedVoices |= std::uint32_t{1} << voice;
        }
        cards.swap(next);
        refreshWaveBanks();
        pcmBanksChanged = true;
    }
    std::uint8_t bank = 0, reg1001 = 0;
    std::uint16_t pressed = 0, physicalDown = 0;
    std::array<std::uint64_t, 14> panelUntil{};
    Lcd lcd;
    const char* fault = "";
    unsigned pc = 0x2080;
    std::array<float, 6> previous{}, current{};
    double renderTicks = 0;
    bool failed = false;
    std::uint64_t generation = 0;
    float gainOnAdoption = -1.f;
    static constexpr auto noPanelExpiry = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t nextPanelExpiry = noPanelExpiry;
    void refreshPanel(std::uint64_t now) noexcept {
        pressed = physicalDown;
        nextPanelExpiry = noPanelExpiry;
        for (unsigned key = 0; key < panelUntil.size(); ++key) {
            const auto deadline = panelUntil[key];
            if (deadline <= now) continue;
            pressed |= std::uint16_t(1u << key);
            nextPanelExpiry = std::min(nextPanelExpiry, deadline);
        }
    }
    [[noreturn]] void stop(const char* why) {
        failed = true;
        fault = why;
        throw Stop{};
    }
    std::uint8_t readMemory(std::uint16_t address) {
        if (address < bankWindowStart) return low[address];
        if (address < bankSelectAddress) {
            const auto offset = address & windowMask;
            if (bank < lcdBank) return ram[unsigned(bank) * bankWindowStart + offset];
            if (bank >= programBankStart && bank < programBankEnd)
                return roms->firmware[0x10000 + (bank - programBankStart) * bankWindowStart + offset];
            stop("Instruction/data window has no established device");
        }
        if (address == bankSelectAddress) return bank;
        if (address == controlAddress) return reg1001;
        if (address < programRomStart) return ram[fixedRamBase + (address & fixedRamMask)];
        return roms->firmware[address];
    }

    std::uint8_t readPcm(unsigned offset) {
        if (offset > 3) stop("Unknown PCM read");
        if (offset != 1) return lp.read(std::uint8_t(offset));

        const unsigned phase = registers[8] | (unsigned(registers[9]) << 8) | (unsigned(registers[10]) << 16) |
                               (unsigned(registers[11]) << 24);
        const unsigned bankWord = registers[2] | (unsigned(registers[3]) << 8);
        const unsigned address = (((phase >> 14) + 2) & 0x3ffff) | ((bankWord & 0x3c00) << 8);
        ++romReads;
        return waveBanks[address / pcmCardSize]
                        [address % pcmCardSize]; // Empty windows retain pulled-up 0xff bytes.
    }

    std::uint8_t readBus(std::uint16_t address) {
        if (address < bankWindowStart || address >= bankSelectAddress) return readMemory(address);
        const auto offset = address & windowMask;
        switch (bank) {
        case lcdBank:
            if (offset == lcdControl) return lcd.address;
            if (offset != lcdData) stop("Unknown LCD read");
            if (lcd.characterRam) return lcd.cgram[lcd.address & 63];
            if (!lcd.validAddress(lcd.address)) stop("LCD address out of bounds");
            return lcd.ddram[lcd.index(lcd.address)];
        case panelBank:
            if (offset == panelLow) return std::uint8_t(~(pressed | (sensedCards() << 6)));
            if (offset == panelHigh) return std::uint8_t((~pressed >> 8) | 0xc0);
            stop("Unknown key-matrix read");
        case effectsBank:
            if (offset > 2) stop("Unknown effects read");
            return effects.read(offset);
        case pcmBank:
            return readPcm(offset);
        case openBusBank:
            // No device is decoded here. RA1/2 pull AD0..7 high.
            ++openBusReads;
            return 0xff;
        default:
            return readMemory(address);
        }
    }

    void writePcm(unsigned offset, std::uint8_t value) {
        if (offset > pcmSelector) stop("Unknown PCM write");
        registers[offset] = value;
        if (offset == pcmSelector && value >= 34) stop("Unknown PCM selector");

        const bool writesVoiceEnables = offset >= 0x11 && offset <= 0x17 && (offset & 1);
        if (writesVoiceEnables) {
            if (value) ++starts;
            interruptedVoices &= ~(std::uint32_t(std::uint8_t(~value)) << (((offset >> 1) & 3) * 8));
        }
        if ((offset < 16 || offset == pcmSelector) && registers[pcmSelector] >= 32) return;
        lp.write(std::uint8_t(offset), value);
        // Validate voice banks at the sample boundary after intermediate writes complete.
        if (offset == pcmBankWord || writesVoiceEnables) pcmBanksChanged = true;
    }

    void writeBus(std::uint16_t address, std::uint8_t value) {
        if (address < bankWindowStart) {
            low[address] = value;
            return;
        }
        if (address == bankSelectAddress) {
            bank = value;
            return;
        }
        if (address == controlAddress) {
            reg1001 = value;
            return;
        }
        if (address >= programRomStart) stop("Write to program ROM");
        if (address > controlAddress) {
            writeRam(fixedRamBase + (address & fixedRamMask), value);
            return;
        }

        const auto offset = address & windowMask;
        if (bank < lcdBank) {
            writeRam(unsigned(bank) * bankWindowStart + offset, value);
            return;
        }
        switch (bank) {
        case lcdBank: {
            const auto accepted = offset == lcdControl ? lcd.command(value, cpu.totalCycles())
                                  : offset == lcdData  ? lcd.data(value, cpu.totalCycles())
                                                       : Lcd::Write::Unsupported;
            if (accepted != Lcd::Write::Accepted) stop("LCD transaction rejected");
            return;
        }
        case effectsBank:
            if (offset > 0xd || offset == 3 || offset == 5 || offset == 7 || offset == 8 || offset == 9 ||
                offset == 11)
                stop("Unknown effects write");
            effects.write(offset, value);
            return;
        case pcmBank:
            writePcm(offset, value);
            return;
        case openBusBank:
            return;
        default:
            stop("Unknown window write");
        }
    }

    Impl(std::shared_ptr<const NativeRoms> r, const BatteryImage* initialMemory, std::uint64_t ticket,
         float gain, std::unique_ptr<CardMedia> media)
        : roms(std::move(r)), lp(*roms->decodedWaves), cards(std::move(media)) {
        refreshWaveBanks();
        generation = ticket;
        gainOnAdoption = gain;
        if (initialMemory) ram = *initialMemory;
        effects.reset();
        cpu.reset();
        cpu.unalignedExternalWords = true;
        lp.setInterruptCallback([this](bool level) { cpu.setExtIntLine(level); });
        cpu.busRead8 = [this](std::uint16_t address) { return readBus(address); };
        cpu.busWrite8 = [this](std::uint16_t address, std::uint8_t value) { writeBus(address, value); };
        cpu.analogInputCb = [this](unsigned ch) -> std::uint16_t {
            if (ch < 4) stop("Unknown ADC input");
            return ch == 7 ? 614 : 0;
        };
        cpu.inP0Cb = [this]() -> std::uint8_t { stop("Unknown P0 input"); };
        cpu.inP1Cb = [this]() -> std::uint8_t { stop("P8098 has no P1"); };
        cpu.inP2Cb = [this]() -> std::uint8_t { stop("Unknown P2 input"); };
        cpu.outP2Cb = [](std::uint8_t) {};
        cpu.serialTxCb = [this](std::uint8_t byte) {
            if (txWrite - txRead == txQueue.size()) {
                txOverflow = true;
                return;
            }
            txQueue[txWrite++ % txQueue.size()] = byte;
        };
        cpu.onFetch = [this](std::uint16_t address) {
            pc = address;
            ++instructions;
            if (!u110::supportedOpcodes[cpu.decodedOpcode()]) stop("Unsupported CPU opcode");
        };
    }
    void stepSample() {
        if (pcmBanksChanged) {
            mutedCardVoices = interruptedVoices;
            for (unsigned voice = 0; voice < lpLib::LP::VoiceCount; ++voice) {
                if (!lp.voiceEnabled(voice)) continue;
                const auto slot = cardSlotForBank(unsigned(lp.voiceState(voice).bankMode & 0x3c) << 16);
                if (slot < pcmCardSlotCount && !(presentCards() & (1u << slot)))
                    mutedCardVoices |= std::uint32_t{1} << voice;
            }
            pcmBanksChanged = false;
        }

        auto voices = lp.renderSample();
        if (mutedCardVoices)
            for (unsigned voice = 0; voice < voices.size(); ++voice)
                if (mutedCardVoices & (std::uint32_t{1} << voice)) voices[voice] = 0;
        const auto audio = effects.processFrame(voices);
        previous = current;
        if (audio) {
            // The service output test identifies the six DAC words in serializer order.
            for (unsigned channel = 0; channel < current.size(); ++channel)
                current[channel] = audio->serialLoadWords[dacSerialSlots[channel]] * dacSampleScale;
        } else {
            current.fill(0.f);
        }
        ++frames;
    }

    bool advanceHostSample(double clocks) {
        renderTicks += clocks;
        return advance(std::uint64_t(renderTicks), instructionsPerHostSample);
    }

    bool advance(std::uint64_t targetCycles, unsigned instructionBudget) {
        if (failed) return false;
        const auto startInstructions = instructions;
        try {
            while (cpu.totalCycles() < targetCycles) {
                if (instructions - startInstructions >= instructionBudget)
                    stop("Native instruction budget exhausted");

                const auto now = cpu.totalCycles();
                while ((frames + 1) * cyclesPerNativeSample <= now)
                    stepSample();
                if (now >= nextPanelExpiry) refreshPanel(now);
                if (lcd.takeReadyEdge(now)) cpu.keyboardInterrupt();

                if (read != write && cpu.totalCycles() >= midiDue) {
                    if ((cpu.sp_con & 0xb) != 9 || cpu.baud_reg != 0x8005) stop("Unsupported UART mode");
                    // During loopback the diagnostic can briefly leave its RX latch occupied.
                    if (cpu.serialRxReady()) {
                        cpu.serialWrite(midiQueue[read++ % midiQueue.size()]);
                        ++received;
                        midiDue = cpu.totalCycles() + midiByteCycles;
                    }
                }

                // A newly issued LCD transaction takes at least 444 clocks, longer
                // than one PCM frame. Existing LCD work can mature sooner.
                auto deadline = std::min({targetCycles, (frames + 1) * cyclesPerNativeSample, nextPanelExpiry,
                                          now + instructionBudget - (instructions - startInstructions)});
                if (lcd.operationPending) deadline = std::min(deadline, lcd.busyUntil);
                if (lcd.pendingEdges) deadline = now + 1;
                if (read != write) deadline = std::min(deadline, std::max(now + 1, midiDue));
                cpu.run(int(deadline - now));
                if (cpu.totalCycles() < deadline) stop("CPU made no progress");
            }
        } catch (const Stop&) {
            return false;
        }
        return true;
    }
};
Engine::Engine(std::shared_ptr<const NativeRoms> r, const BatteryImage* memory, std::uint64_t ticket,
               float gain, std::unique_ptr<CardMedia> cards) {
    if (!r || r->firmware.size() != firmwareBytes || !r->decodedWaves ||
        r->decodedWaves->size() != waveAddressSpace)
        throw std::invalid_argument("Complete prepared U220 ROMs required");
    impl = std::make_unique<Impl>(std::move(r), memory, ticket, gain, std::move(cards));
}
Engine::~Engine() = default;
bool Engine::render(float* left, float* right, std::size_t count, double rate,
                    const DirectOutputs& direct) noexcept {
    if (!left || !right || !supportedSampleRate(rate)) return false;

    auto& machine = *impl;
    const auto cyclesPerHostSample = cpuClockHz / rate;
    // Select the common stereo-pair layouts once. Preserve partial-channel callers too.
    const auto renderLayout = [&](auto routing) {
        constexpr unsigned mask = decltype(routing)::value;
        for (std::size_t i = 0; i < count; ++i) {
            if (!machine.advanceHostSample(cyclesPerHostSample)) {
                std::fill(left + i, left + count, 0.f);
                std::fill(right + i, right + count, 0.f);
                for (auto* channel : direct)
                    if (channel) std::fill(channel + i, channel + count, 0.f);
                return false;
            }

            const auto elapsed = machine.renderTicks - double(machine.frames) * cyclesPerNativeSample;
            const auto alpha = float(std::clamp(elapsed / cyclesPerNativeSample, 0.0, 1.0));
            const auto sample = [&](unsigned channel) {
                return machine.previous[channel] +
                       alpha * (machine.current[channel] - machine.previous[channel]);
            };
            float mix[]{sample(0), sample(1)};
            for (unsigned channel = 0; channel < direct.size(); ++channel) {
                const auto value = sample(channel + 2);
                if (mask == 16 ? direct[channel] != nullptr : (mask & (1u << channel)) != 0)
                    direct[channel][i] = value;
                else
                    mix[channel & 1] += value;
            }
            left[i] = mix[0];
            right[i] = mix[1];
        }
        return true;
    };
    unsigned mask = 0;
    for (unsigned i = 0; i < direct.size(); ++i)
        if (direct[i]) mask |= 1u << i;
    switch (mask) {
    case 0:
        return renderLayout(std::integral_constant<unsigned, 0>{});
    case 3:
        return renderLayout(std::integral_constant<unsigned, 3>{});
    case 12:
        return renderLayout(std::integral_constant<unsigned, 12>{});
    case 15:
        return renderLayout(std::integral_constant<unsigned, 15>{});
    default:
        return renderLayout(std::integral_constant<unsigned, 16>{});
    }
}

bool Engine::advanceWithoutOutput(std::size_t count, double rate) noexcept {
    if (!supportedSampleRate(rate)) return false;
    const auto clocks = cpuClockHz / rate;
    for (std::size_t i = 0; i < count; ++i)
        if (!impl->advanceHostSample(clocks)) return false;
    return true;
}

bool Engine::runMilliseconds(unsigned ms) {
    if (ms > 10000) return false;
    return advanceWithoutOutput(ms * (nativeSampleRateHz / 1000), nativeSampleRateHz);
}
bool Engine::runBootMilliseconds(unsigned ms, const BootCancelled& cancelled) {
    while (ms) {
        if (cancelled && cancelled()) return false;
        const auto slice = std::min(ms, 16u);
        if (!runMilliseconds(slice)) return false;
        ms -= slice;
    }
    return true;
}

bool Engine::bootRetained(const BootCancelled& cancelled) {
    if (!runBootMilliseconds(3000, cancelled)) return false;
    for (unsigned attempt = 0; attempt < 90; ++attempt) {
        if (impl->lcd.row(0).rfind("P-", 0) == 0) return runBootMilliseconds(600, cancelled);
        if (!runBootMilliseconds(100, cancelled)) return false;
    }
    return false;
}

bool Engine::initializeBlank(const BootCancelled& cancelled) {
    const auto run = [&](unsigned ms) { return runBootMilliseconds(ms, cancelled); };
    if (!run(3000)) return false;
    for (unsigned wait = 0; wait < 90 && impl->lcd.row(1).find("[ENTER]") == std::string::npos; ++wait)
        if (!run(100)) return false;
    for (unsigned tries = 0; tries < 3; ++tries) {
        if (impl->lcd.row(1).find("[ENTER]") == std::string::npos) break;
        panel(1u << 3);
        const bool completed = run(200);
        panel(0);
        if (!completed || !run(2800)) return false;
    }
    const auto starter = impl->lcd.row(0);
    if (starter.rfind("P-01: Acoust Piano", 0) != 0) return false;

    // Memory Initialize loads the starter patch and timbre into temporary memory.
    // Store both through the firmware so recalling P-01 also restores its sound.
    const auto press = [&](unsigned bit) {
        panel(1u << bit);
        const bool pressed = run(5);
        panel(0);
        return pressed && run(1200);
    };
    constexpr unsigned data = 1, exit = 2, enter = 3;
    constexpr unsigned cursorLeft = 10, cursorRight = 11, valueUp = 13;
    const auto confirmWrite = [&](const char* title, const char* destination) {
        if (impl->lcd.row(0).rfind(title, 0) != 0 || impl->lcd.row(1).find(destination) == std::string::npos)
            return false;
        if (!press(enter) || impl->lcd.row(1).rfind("Sure?  [VALUE", 0) != 0) return false;
        return press(valueUp) && press(exit);
    };
    if (!press(data) || !press(enter) || !press(enter) || !confirmWrite("Data/Write/Patch", "Temp:P-01 ~01"))
        return false;
    return press(cursorRight) && press(enter) && confirmWrite("Data/Write/Timbre[1]", "Tmp:T-001 ~001") &&
           press(cursorLeft) && press(exit) && press(exit) && impl->lcd.row(0) == starter;
}
bool Engine::midi(const std::uint8_t* bytes, std::size_t n) noexcept {
    auto& m = *impl;
    if (!bytes || n > m.midiQueue.size() - (m.write - m.read)) return false;
    // Incoming host events are already available at their scheduled sample.
    // Honor the spacing from the last delivered byte without adding another
    // byte period to the start of a fresh event (or to a looped-back TX byte).
    if (m.read == m.write) m.midiDue = std::max(m.midiDue, m.cpu.totalCycles());
    for (std::size_t i = 0; i < n; ++i)
        m.midiQueue[m.write++ % m.midiQueue.size()] = bytes[i];
    return true;
}
bool Engine::midiInputEmpty() const noexcept {
    return impl->read == impl->write;
}
bool Engine::takeMidiOut(std::uint8_t& byte) noexcept {
    auto& m = *impl;
    if (m.txRead == m.txWrite) return false;
    byte = m.txQueue[m.txRead++ % m.txQueue.size()];
    return true;
}
bool Engine::takeMidiOutOverflow() noexcept {
    const auto overflow = impl->txOverflow;
    impl->txOverflow = false;
    return overflow;
}
void Engine::swapCards(std::unique_ptr<CardMedia>& cards) noexcept {
    impl->swapCards(cards);
}
const CardMedia* Engine::cardMedia() const noexcept {
    return impl->cards.get();
}
void Engine::panel(std::uint16_t mask, std::uint16_t cancelled) noexcept {
    mask &= 0x3f3f;
    auto& m = *impl;
    if (mask == m.physicalDown && !cancelled) return;
    const auto now = m.cpu.totalCycles();
    const auto rising = std::uint16_t(mask & ~m.physicalDown);
    m.physicalDown = mask;
    for (unsigned b = 0; b < m.panelUntil.size(); ++b) {
        const auto bit = 1u << b;
        if (rising & bit)
            m.panelUntil[b] = now + minimumPanelHoldCycles;
        else if ((cancelled & bit) && !(mask & bit))
            m.panelUntil[b] = 0;
    }
    m.refreshPanel(now);
}
std::shared_ptr<const NativeRoms> Engine::sharedSource() const noexcept {
    return impl->roms;
}
const NativeRoms& Engine::source() const noexcept {
    return *impl->roms;
}
std::uint64_t Engine::generation() const noexcept {
    return impl->generation;
}
float Engine::restoredGain() const noexcept {
    return impl->gainOnAdoption;
}
bool Engine::healthy() const noexcept {
    return !impl->failed;
}
const Lcd& Engine::lcd() const noexcept {
    return impl->lcd;
}
bool Engine::midiLed() const noexcept {
    // IC6 HSO2 (pin 9) drives the MIDI MESSAGE lamp through Q9.
    return (impl->cpu.ios0 & 0x04) != 0;
}
EngineFault Engine::faultDetails() const noexcept {
    const auto& machine = *impl;
    const std::string_view reason = machine.fault;
    return {reason.empty() ? "Unsupported host render parameters" : reason, machine.pc, machine.roms->revision,
            machine.cpu.totalCycles()};
}
NativeView Engine::view() const {
    auto& m = *impl;
    return {m.lcd,
            m.cpu.totalCycles(),
            m.instructions,
            m.frames,
            m.romReads,
            m.received,
            m.starts,
            m.openBusReads,
            m.pc,
            m.bank,
            m.lp.activeVoiceCount(),
            m.fault};
}
const BatteryImage& Engine::ram() const {
    return impl->ram;
}
std::uint64_t Engine::ramRevision() const noexcept {
    return impl->ramRevision;
}
const BatteryPageRevisions& Engine::ramPageRevisions() const noexcept {
    return impl->ramPageRevisions;
}
} // namespace u220
