#include "engine.h"
#include "catalog.h"
#include <mutex>
#include <stdexcept>
#include <unordered_map>

namespace u220 {
namespace {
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
    roms->directory = pathUtf8(std::filesystem::absolute(path).lexically_normal());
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

// The worker only retains decoded banks. Source bytes live through validation and decoding.
std::shared_ptr<const u110::Bytes> decodeCard(const std::string& identity, const u110::Bytes& raw) {
    if (raw.size() != pcmCardSize) throw std::runtime_error("Invalid PCM card size");
    struct CardCache {
        std::mutex mutex;
        std::unordered_map<std::string, std::weak_ptr<const u110::Bytes>> banks;
    };
    static std::array<CardCache, 8> caches;
    auto& bucket = caches[std::hash<std::string>{}(identity) % caches.size()];
    const std::lock_guard<std::mutex> lock(bucket.mutex);
    auto& cache = bucket.banks;
    for (auto it = cache.begin(); it != cache.end();) {
        if (it->second.expired())
            it = cache.erase(it);
        else
            ++it;
    }
    if (auto shared = cache[identity].lock()) return shared;
    auto decoded = std::make_shared<u110::Bytes>(pcmCardSize);
    for (unsigned address = 0; address < pcmCardSize; ++address)
        (*decoded)[address] = dataByte(raw[dumpOffset(address)]);
    cache[identity] = decoded;
    return decoded;
}

std::unique_ptr<CardMedia> prepareCardMedia(const NativeRoms&, const PcmCardSlots& slots,
                                            const CardImages& banks, std::uint64_t revision) {
    auto media = std::make_unique<CardMedia>();
    media->assignments = packCards(slots);
    media->revision = revision;
    media->banks = banks;
    for (unsigned slot = 0; slot < banks.size(); ++slot)
        if (banks[slot]) media->present |= 1u << slot;
    return media;
}
} // namespace u220
