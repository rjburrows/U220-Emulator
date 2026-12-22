#include "pcm_cards.h"
#include "hash.h"
#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace u220 {
using u110::Bytes;
namespace {
struct CardIdentity {
    unsigned id;
    const char* name;
    std::uint32_t crc;
    const char* sha256 = nullptr;
};
// External raw card identities from MAME's hash/u110_card.xml.
constexpr CardIdentity catalogue[] = {
    {1, "Pipe Organs and Harpsichords", 0x8a99cfce},
    {2, "Latin and FX Percussion", 0x7f347263},
    {3, "Ethnic", 0x7f14c801},
    {4, "Electric Grand Pianos and Clavi", 0x39e0e70b},
    {5, "Orchestra Strings", 0x844b2456},
    {6, "Orchestra Winds", 0xc715c9aa},
    {7, "Electric Guitars", 0x6fb3a4f4},
    {8, "Synthesizer", 0x104f3974, "fe8eb62e08e70048a0a8b225eb765df3a8afef4f5bbf1fac3e1eaa997aa33a53"},
    {9, "Guitar & Keyboards", 0xaf1c2778, "c964b871570ea2792154c4e3aa52b390cf7a0d580aa8c7bc206e8a7ca21e1602"},
    {10, "Rock Drums", 0xc219c27e},
    {11, "Sound Effects", 0x0ee5274d},
    {12, "Sax & Trombone", 0x39c78747},
    {13, "Super Strings", 0x4cbf140a},
    {14, "Super Acoustic Guitar", 0xcf5e6371},
    {15, "Super Brass", 0x2df93109},
    {spla01, "Sound Elements Vol. 1", 0xe51284a1, "dbaa4cdaabf9d96a263a8e0893ff01ba5da64af9a0b9b642e391112aebfcd2fd"},
    {25, "Akkordeon", 0x12a18917, "32b55136e9f89c1a9d16ee34ef97d289f5f8de8d58def1320c8039da7df52dbc"},
    {30, "Orchestral", 0x57c740c9, "5dc681376e1e3054e142e233234e81fdd38b87aca8e88b4d2c879add490d6688"},
    {31, "Rhythm Section", 0x90ea2ea8, "43cbbad92355b6e4f790ad8bbcf56f5f28ed8b9d0bc875cd82a943887455ea8a"}
};

constexpr std::size_t accordionSize = 128 * 1024;

std::uint32_t crc32(const Bytes& bytes) {
    std::uint32_t crc = 0xffffffff;
    for (const auto byte : bytes) {
        crc ^= byte;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((0u - (crc & 1)) & 0xedb88320);
    }
    return ~crc;
}
} // namespace

std::string_view pcmCardLibrary(unsigned number) {
    for (const auto& card : catalogue)
        if (card.id == number) return card.name;
    return {};
}

// A8..A15 select 256-byte pages inside each 64 KiB bank. Reversal is its own inverse.
static void reversePageAddress(Bytes& bytes) {
    if (bytes.size() != pcmCardSize && bytes.size() != accordionSize) throw std::runtime_error("Expected a 512 KiB card image or 128 KiB Musitronics Akkordeon.");
    for (unsigned page = 0; page < 256; ++page) {
        unsigned other = 0;
        for (unsigned bit = 0; bit < 8; ++bit) other = (other << 1) | ((page >> bit) & 1);
        if (page >= other) continue;
        for (std::size_t bank = 0; bank < bytes.size(); bank += 65536) {
            auto* base = bytes.data() + bank;
            std::swap_ranges(base + page * 256, base + (page + 1) * 256, base + other * 256);
        }
    }
}

// Preserve foreign absolute paths as references only. File I/O still requires
// a native absolute path, even if a similarly named relative file exists.
bool validSavedCardPath(const std::string& path) {
    if (path.size() < 5 || path.size() > maxCardPathBytes || path.find('\0') != std::string::npos)
        return false;
    auto suffix = path.substr(path.size() - 4);
    for (auto& c : suffix) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (suffix != ".bin" && suffix != ".rom") return false;
    return path.front() == '/' ||
           (std::isalpha(static_cast<unsigned char>(path[0])) && path[1] == ':' &&
            (path[2] == '/' || path[2] == '\\')) || validPcmCardPath(path);
}

bool validPcmCardPath(const std::string& path) {
    if (path.empty() || path.size() > maxCardPathBytes || path.find('\0') != std::string::npos) return false;
    const auto file = pathFromUtf8(path);
    auto extension = pathUtf8(file.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return file.is_absolute() && (extension == ".bin" || extension == ".rom");
}

Bytes readPcmCard(PcmCardSlot& slot) {
    if (!validPcmCardPath(slot.path)) throw std::runtime_error("Choose a .bin or .rom card file.");
    const auto path = pathFromUtf8(slot.path);
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec == std::errc::no_such_file_or_directory) throw std::runtime_error("File missing");
    if (ec == std::errc::permission_denied) throw std::runtime_error("Access denied");
    if (ec) throw std::runtime_error("Could not inspect card file");
    if (size != pcmCardSize && size != accordionSize) throw std::runtime_error("Expected a 512 KiB card image or 128 KiB Musitronics Akkordeon.");
    auto bytes = u110::readBounded(path, pcmCardSize);
    if (bytes.size() != pcmCardSize && bytes.size() != accordionSize)
        throw std::runtime_error("Expected a 512 KiB card image or 128 KiB Musitronics Akkordeon.");

    // Always validate, fingerprint and decode the same canonical representation.
    const auto identify = [&]() {
        const auto crc = crc32(bytes);
        return std::find_if(std::begin(catalogue), std::end(catalogue),
                            [crc](const auto& identity) { return identity.crc == crc; });
    };
    auto card = identify();
    const bool reversed = card == std::end(catalogue);
    if (reversed) {
        reversePageAddress(bytes);
        card = identify();
    }
    if (card == std::end(catalogue)) throw std::runtime_error("Unrecognized PCM card image.");
    auto digest = u110::sha256(bytes);
    const unsigned number = card->id;
    if ((number == 25) != (bytes.size() == accordionSize))
        throw std::runtime_error("Wrong size for this PCM card.");
    if ((card->sha256 && digest != card->sha256) ||
        (!slot.sha256.empty() && (slot.number != number || slot.sha256 != digest)))
        throw std::runtime_error("PCM card image does not match the saved card.");
    // Mirror the validated 128 KiB dump across the socket's 512 KiB address space.
    if (number == 25) {
        bytes.resize(pcmCardSize);
        for (std::size_t i = accordionSize; i < bytes.size(); i += accordionSize)
            std::copy_n(bytes.begin(), accordionSize, bytes.begin() + i);
    }
    slot.sha256 = std::move(digest);
    slot.number = number;
    slot.mounted = true;
    slot.reversedPages = reversed;
    return bytes;
}

CardImages prepareCards(PcmCardSlots& slots, CardImages images, std::optional<unsigned> changed) {
    for (unsigned i = 0; i < slots.size(); ++i) {
        if (changed == i) images[i].reset();
        auto& slot = slots[i];
        slot.loadError.clear();
        slot.mounted = bool(images[i]);
        if (slot.path.empty() || slot.mounted) continue;
        try {
            if (!validPcmCardPath(slot.path) && validSavedCardPath(slot.path))
                throw std::runtime_error("Locate card on this computer");
            auto bytes = readPcmCard(slot);
            images[i] = decodeCard(slot.sha256, bytes);
        } catch (const std::runtime_error& error) {
            slot.mounted = false;
            slot.loadError = error.what();
            if (changed == i) throw std::runtime_error("Slot " + std::to_string(i + 1) + ": " + error.what());
        }
    }
    if (changed && images[*changed]) {
        const auto other = 1 - *changed;
        if (mediaConflict(slots[*changed], slots[other]))
            throw std::runtime_error("SN-U110-01 and SN-SPLA-01 both use Tone Media 01. Remove the card in slot " +
                                     std::to_string(other + 1) + " first.");
        if (slots[*changed].sha256 == slots[other].sha256)
            throw std::runtime_error("This PCM card image is already assigned to slot " +
                                     std::to_string(other + 1) + ".");
    }
    if (mediaConflict(slots[0], slots[1]) || (!slots[0].sha256.empty() && slots[0].sha256 == slots[1].sha256)) {
        slots[1] = {};
        images[1].reset();
    }
    return images;
}

CardAssignments packCards(const PcmCardSlots& slots) noexcept {
    CardAssignments result{};
    for (unsigned i = 0; i < slots.size(); ++i) {
        const auto& slot = slots[i];
        auto& saved = result[i];
        slot.path.copy(saved.path.data(), saved.path.size() - 1);
        slot.sha256.copy(saved.sha256.data(), saved.sha256.size() - 1);
        saved.number = slot.number;
        saved.mounted = slot.mounted;
        saved.reversedPages = slot.reversedPages;
    }
    return result;
}

PcmCardSlots unpackCards(const CardAssignments& saved) {
    PcmCardSlots result;
    for (unsigned i = 0; i < saved.size(); ++i)
        result[i] = {saved[i].path.data(), saved[i].sha256.data(), saved[i].number, saved[i].mounted,
                     {}, saved[i].reversedPages};
    return result;
}
} // namespace u220
