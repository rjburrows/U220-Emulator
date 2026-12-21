#pragma once
#include "roms.h"
#include "lcd.h"
#include "pcm_cards.h"
#include <array>
#include <functional>
#include <memory>
namespace u220 {
using BatteryImage = std::array<std::uint8_t, 32768>;
inline constexpr std::size_t batteryPageSize = 256;
using BatteryPageRevisions = std::array<std::uint64_t, BatteryImage{}.size() / batteryPageSize>;
inline constexpr unsigned waveAddressSpace = 8 * pcmCardSize;
struct NativeRoms {
    u110::Bytes firmware;
    std::shared_ptr<const u110::Bytes> decodedWaves;
    std::string directory;
    unsigned revision = 2;
};
std::shared_ptr<const NativeRoms> prepareRoms(const std::filesystem::path&, unsigned revision = 2,
                                              u110::RomInspection* inspection = nullptr);
std::unique_ptr<CardMedia> prepareCardMedia(const NativeRoms&, const PcmCardSlots&, const CardImages&,
                                            std::uint64_t revision = 0);
struct NativeView {
    Lcd lcd;
    std::uint64_t ticks = 0, instructions = 0, frames = 0, romReads = 0, midiBytes = 0, starts = 0,
                  openBusReads = 0;
    unsigned pc = 0, bank = 0, activeVoices = 0;
    std::string fault;
};
struct EngineFault {
    std::string_view reason; // points to a static diagnostic literal
    unsigned pc = 0, firmware = 0;
    std::uint64_t ticks = 0;
    bool idle = false;
    bool operator==(const EngineFault& other) const noexcept {
        return reason == other.reason && pc == other.pc && firmware == other.firmware && ticks == other.ticks &&
               idle == other.idle;
    }
};
inline constexpr bool supportedSampleRate(double rate) noexcept {
    return rate >= 8000 && rate <= 192000;
}
using DirectOutputs = std::array<float*, 4>; // Direct 1 L/R, then Direct 2 L/R.

class Engine {
public:
    explicit Engine(std::shared_ptr<const NativeRoms>, const BatteryImage* initialMemory = nullptr,
                    std::uint64_t generation = 0, float restoredGain = -1.f,
                    std::unique_ptr<CardMedia> cards = {});
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    bool render(float* left, float* right, std::size_t count, double sampleRate,
                const DirectOutputs& direct = {}) noexcept;
    bool advanceWithoutOutput(std::size_t count, double sampleRate) noexcept;
    bool runMilliseconds(unsigned); // worker/offline only
    using BootCancelled = std::function<bool()>;
    bool bootRetained(const BootCancelled& cancelled = {});    // run normal firmware startup from supplied SRAM
    bool initializeBlank(const BootCancelled& cancelled = {}); // firmware Memory Initialize and Write Patch
    bool midi(const std::uint8_t*, std::size_t) noexcept;
    std::size_t midiInputSpace() const noexcept;
    bool midiInputEmpty() const noexcept;
    bool takeMidiOut(std::uint8_t&) noexcept;
    bool takeMidiOutOverflow() noexcept;
    void swapCards(std::unique_ptr<CardMedia>&) noexcept; // caller reclaims replaced media
    const CardMedia* cardMedia() const noexcept;
    void panel(std::uint16_t pressed, std::uint16_t cancelled = 0) noexcept;
    std::shared_ptr<const NativeRoms> sharedSource() const noexcept;
    const NativeRoms& source() const noexcept;
    std::uint64_t generation() const noexcept;
    float restoredGain() const noexcept; // immutable worker handoff metadata
    bool healthy() const noexcept;
    EngineFault faultDetails() const noexcept;
    const Lcd& lcd() const noexcept;
    std::uint64_t panelRevision() const noexcept;
    Lcd panelLcd() const noexcept;
    bool midiLed() const noexcept;
    NativeView view() const; // owner only, not callback/UI concurrently
    const BatteryImage& ram() const;
    std::uint64_t ramRevision() const noexcept;
    const BatteryPageRevisions& ramPageRevisions() const noexcept;

private:
    bool runBootMilliseconds(unsigned, const BootCancelled&);
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace u220
