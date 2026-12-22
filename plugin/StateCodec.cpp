#include "StateCodec.h"
#include "hash.h"
#include "catalog.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <tuple>
#include <string_view>

namespace {
constexpr auto stateTag = "U220Prototype";
// Independent of the product version. Omitted fields keep the original
// folder-only defaults, even if the new-instance defaults change.
struct StateFormat { bool ram, cards; };
constexpr StateFormat formats[]{{false, false}, {true, false}, {true, true}};
constexpr unsigned legacyRevision = 2;
constexpr double legacyGain = .75;

// JUCE numeric accessors accept a valid prefix followed by garbage.
bool validNumber(const juce::String& value) {
    if (value.isEmpty() || value.length() > 64) return false;
    auto ptr = value.toRawUTF8();
    const auto digits = [&] {
        const auto start = ptr;
        while (*ptr >= '0' && *ptr <= '9') ++ptr;
        return ptr != start;
    };
    if (*ptr == '-' || *ptr == '+') ++ptr;
    bool any = digits();
    if (*ptr == '.') { ++ptr; any = digits() || any; }
    if (!any) return false;
    if (*ptr == 'e' || *ptr == 'E') {
        ++ptr;
        if (*ptr == '-' || *ptr == '+') ++ptr;
        if (!digits()) return false;
    }
    return *ptr == 0;
}
constexpr int maxFolderBytes = 1023;
constexpr auto ramBytes = std::tuple_size<u220::BatteryImage>::value;
constexpr auto encodedRamChars = 4 * ((ramBytes + 2) / 3);

class RamOutput final : public juce::OutputStream {
public:
    explicit RamOutput(u220::BatteryImage& image) : bytes(image) {}

    bool write(const void* data, std::size_t size) override {
        if (size > bytes.size() - position) return false;
        std::memcpy(bytes.data() + position, data, size);
        position += size;
        return true;
    }

    juce::int64 getPosition() override { return juce::int64(position); }
    bool setPosition(juce::int64 next) override {
        if (next < 0 || std::uint64_t(next) > bytes.size()) return false;
        position = std::size_t(next);
        return true;
    }
    void flush() override {}

private:
    u220::BatteryImage& bytes;
    std::size_t position = 0;
};

bool readCards(const juce::XmlElement& xml, u220::PcmCardSlots& cards) {
    if (xml.getNumChildElements() > int(cards.size())) return false;
    for (const auto* child : xml.getChildIterator()) {
        const auto slot = child->getStringAttribute("slot");
        const auto index = slot.getIntValue();
        if (!child->hasTagName("PcmCard") || child->getNumAttributes() != 4 || child->getNumChildElements() ||
            index < 1 || index > int(cards.size()) || slot != juce::String(index))
            return false;
        auto& card = cards[std::size_t(index - 1)];
        if (!card.path.empty()) return false;
        card.path = child->getStringAttribute("path").toStdString();
        card.sha256 = child->getStringAttribute("sha256").toStdString();
        const auto number = child->getStringAttribute("number");
        card.number = unsigned(number.getIntValue());
        if (!u220::validSavedCardPath(card.path) || u220::pcmCardLibrary(card.number).empty() ||
            number != juce::String(card.number) || card.sha256.size() != 64 ||
            card.sha256.find_first_not_of("0123456789abcdef") != std::string::npos)
            return false;
    }
    // prepareCards cannot mount conflicting assignments. Never let its
    // fallback silently erase a saved slot when a project is reopened.
    return !u220::mediaConflict(cards[0], cards[1]) &&
           (cards[0].sha256.empty() || cards[0].sha256 != cards[1].sha256);
}

juce::String digest(const u220::BatteryImage& memory) {
    return u110::sha256(memory.data(), memory.size());
}
} // namespace

juce::MemoryBlock encodeSound(const SavedSound& sound) {
    juce::XmlElement xml(stateTag);
    const bool hasCards = std::any_of(sound.cards.begin(), sound.cards.end(),
                                      [](const auto& slot) { return !slot.path.empty(); });
    xml.setAttribute("schema", hasCards ? 3 : 2);
    xml.setAttribute("folder", sound.folder);
    xml.setAttribute("revision", int(sound.revision));
    xml.setAttribute("gain", double(sound.gain));
    if (sound.savedAtMs > 0) xml.setAttribute("savedAtMs", juce::String(sound.savedAtMs));

    if (sound.memory) {
        xml.setAttribute("ramBytes", int(ramBytes));
        xml.setAttribute("ramSha256", digest(*sound.memory));
        xml.setAttribute("firmwareSha256", u220::firmwareCatalog().at(sound.revision).sha256);
        xml.setAttribute("ram", juce::Base64::toBase64(sound.memory->data(), sound.memory->size()));
    }

    for (unsigned slot = 0; slot < sound.cards.size(); ++slot) {
        const auto& card = sound.cards[slot];
        if (card.path.empty()) continue;
        auto* element = xml.createNewChildElement("PcmCard");
        element->setAttribute("slot", int(slot + 1));
        element->setAttribute("path", juce::String(card.path));
        element->setAttribute("sha256", juce::String(card.sha256));
        element->setAttribute("number", int(card.number));
    }

    juce::MemoryBlock result;
    juce::AudioProcessor::copyXmlToBinary(xml, result);
    return result;
}

bool decodeSound(const void* data, int count, SavedSound& result, juce::String& error) {
    const auto reject = [&](const char* reason) {
        error = reason;
        return false;
    };
    if (!data || count <= 0 || count > maxSavedStateBytes) return reject("State size is invalid");

    // JUCE uses an eight-byte binary header. Valid snapshots have a root,
    // at most two card elements and no DTD. Limit nesting before XML parsing.
    if (count <= 8) return reject("State header is incomplete");
    const auto* bytes = static_cast<const char*>(data);
    const auto length = juce::ByteOrder::littleEndianInt(bytes + 4);
    if (std::memcmp(bytes, "VC2!", 4) != 0 || length == 0 || length != unsigned(count - 9) ||
        bytes[count - 1] != 0 || std::memchr(bytes + 8, 0, length) ||
        !juce::CharPointer_UTF8::isValidString(bytes + 8, int(length)))
        return reject("Invalid state length or encoding");
    const std::string_view body(bytes + 8, length);
    if (body.find("<!") != std::string_view::npos || std::count(body.begin(), body.end(), '<') > 7)
        return reject("Unexpected state markup");
    const auto xml = juce::AudioProcessor::getXmlFromBinary(data, count);
    if (!xml || !xml->hasTagName(stateTag)) return reject("State format is invalid");

    for (const auto* name : {"schema", "revision", "ramBytes"}) {
        if (!xml->hasAttribute(name)) continue;
        const auto value = xml->getStringAttribute(name);
        if (value.isEmpty() || value.length() > 5 || !value.containsOnly("0123456789"))
            return reject("Invalid numeric state field");
    }
    const int schema = xml->getIntAttribute("schema", 1);
    if (schema < 1 || std::size_t(schema) > std::size(formats))
        return reject("Unsupported state schema. Check the emulator version.");
    const auto format = formats[schema - 1];
    const int revision = xml->getIntAttribute("revision", legacyRevision);
    if (xml->hasAttribute("gain") && !validNumber(xml->getStringAttribute("gain")))
        return reject("Invalid volume");
    const double gain = xml->getDoubleAttribute("gain", legacyGain);
    if (revision < 0 || std::size_t(revision) >= u220::firmwareCatalog().size() ||
        !std::isfinite(gain) || gain < 0 || gain > 1)
        return reject("Unsupported state version or settings");

    SavedSound candidate;
    candidate.folder = xml->getStringAttribute("folder");
    candidate.revision = unsigned(revision);
    candidate.gain = float(gain);
    const auto stamp = xml->getStringAttribute("savedAtMs");
    if (xml->hasAttribute("savedAtMs")) {
        if (stamp.isEmpty() || stamp.length() > 15 || !stamp.containsOnly("0123456789"))
            return reject("Invalid save timestamp");
        candidate.savedAtMs = stamp.getLargeIntValue();
    }
    if (candidate.folder.getNumBytesAsUTF8() > maxFolderBytes) return reject("ROM location is too long");

    if (!format.cards ? xml->getNumChildElements() != 0 : !readCards(*xml, candidate.cards))
        return reject("PCM card assignments are invalid");

    const bool hasRam = xml->hasAttribute("ram");
    const bool hasHash = xml->hasAttribute("ramSha256");
    if (!format.ram && (hasRam || hasHash)) return reject("Legacy state cannot contain sound RAM");
    if (hasRam) {
        const auto encoded = xml->getStringAttribute("ram");
        if (xml->getIntAttribute("ramBytes", 0) != int(ramBytes) || encoded.length() != encodedRamChars)
            return reject("Sound RAM size is invalid");
        if (xml->getStringAttribute("firmwareSha256") !=
            juce::String(u220::firmwareCatalog()[candidate.revision].sha256))
            return reject("Sound RAM firmware identity is invalid");

        const auto hash = xml->getStringAttribute("ramSha256");
        if (hash.length() != 64) return reject("Sound RAM hash is missing");

        auto memory = std::make_shared<u220::BatteryImage>();
        RamOutput decoded(*memory);
        if (!juce::Base64::convertFromBase64(decoded, encoded) || decoded.getPosition() != ramBytes)
            return reject("Sound RAM encoding is invalid");

        if (juce::Base64::toBase64(memory->data(), memory->size()) != encoded)
            return reject("Noncanonical RAM encoding");
        if (hash != digest(*memory)) return reject("Sound RAM hash mismatch");
        candidate.memory = std::move(memory);
    } else if (xml->hasAttribute("ramBytes") || hasHash || xml->hasAttribute("firmwareSha256")) {
        return reject("Sound RAM is incomplete");
    }

    result = std::move(candidate);
    error.clear();
    return true;
}
