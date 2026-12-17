#include "pcm_cards.h"
#include "hash.h"
#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace u220 {
using u110::Bytes;
namespace {
struct CardIdentity {
    const char* name;
    std::uint32_t crc;
    const char* sha256 = nullptr;
};
// External raw card identities from MAME's hash/u110_card.xml.
constexpr CardIdentity catalogue[] = {
    {"Pipe Organs and Harpsichords", 0x8a99cfce},
    {"Latin and FX Percussion", 0x7f347263},
    {"Ethnic", 0x7f14c801},
    {"Electric Grand Pianos and Clavi", 0x39e0e70b},
    {"Orchestra Strings", 0x844b2456},
    {"Orchestra Winds", 0xc715c9aa},
    {"Electric Guitars", 0x6fb3a4f4},
    {"Synthesizer", 0x104f3974, "fe8eb62e08e70048a0a8b225eb765df3a8afef4f5bbf1fac3e1eaa997aa33a53"},
    {"Guitar & Keyboards", 0xaf1c2778, "c964b871570ea2792154c4e3aa52b390cf7a0d580aa8c7bc206e8a7ca21e1602"},
    {"Rock Drums", 0xc219c27e},
    {"Sound Effects", 0x0ee5274d},
    {"Sax & Trombone", 0x39c78747},
    {"Super Strings", 0x4cbf140a},
    {"Super Acoustic Guitar", 0xcf5e6371},
    {"Super Brass", 0x2df93109}};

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
    if (number < 1 || number > std::size(catalogue)) return {};
    return catalogue[number - 1].name;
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
    if (!validPcmCardPath(slot.path)) throw std::runtime_error("Choose an absolute .bin or .rom file path.");
    const auto path = pathFromUtf8(slot.path);
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec == std::errc::no_such_file_or_directory) throw std::runtime_error("File missing");
    if (ec == std::errc::permission_denied) throw std::runtime_error("Access denied");
    if (ec) throw std::runtime_error("Could not inspect card file");
    if (size != pcmCardSize) throw std::runtime_error("Expected a 512 KiB card image");
    auto bytes = u110::readBounded(path, pcmCardSize);
    if (bytes.size() != pcmCardSize)
        throw std::runtime_error("SN-U110 card images must contain exactly 512 KiB.");
    const auto crc = crc32(bytes);
    const auto* card = std::find_if(std::begin(catalogue), std::end(catalogue),
                                    [crc](const auto& identity) { return identity.crc == crc; });
    if (card == std::end(catalogue)) throw std::runtime_error("Unrecognized SN-U110 card image.");
    auto digest = u110::sha256(bytes);
    const unsigned number = unsigned(card - catalogue) + 1;
    if ((card->sha256 && digest != card->sha256) ||
        (!slot.sha256.empty() && (slot.number != number || slot.sha256 != digest)))
        throw std::runtime_error("PCM card image does not match the saved card.");
    slot.sha256 = std::move(digest);
    slot.number = number;
    slot.mounted = true;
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
        if (slots[*changed].sha256 == slots[other].sha256)
            throw std::runtime_error("This PCM card image is already assigned to slot " +
                                     std::to_string(other + 1) + ".");
    }
    if (!slots[0].sha256.empty() && slots[0].sha256 == slots[1].sha256) {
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
    }
    return result;
}

PcmCardSlots unpackCards(const CardAssignments& saved) {
    PcmCardSlots result;
    for (unsigned i = 0; i < saved.size(); ++i)
        result[i] = {saved[i].path.data(), saved[i].sha256.data(), saved[i].number, saved[i].mounted};
    return result;
}
} // namespace u220
