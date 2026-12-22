#include "../plugin/StateCodec.h"
#include <iostream>
#include <limits>
static void check(bool b, const char* s) {
    if (!b) throw std::runtime_error(s);
}
int runStateCodecTests() {
    try {
        const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory);
        SavedSound source;
        source.folder = temp.getChildFile("u220-owned-roms").getFullPathName();
        source.revision = 1;
        source.gain = .4f;
        auto ram = std::make_shared<u220::BatteryImage>();
        for (unsigned i = 0; i < ram->size(); ++i)
            (*ram)[i] = std::uint8_t(i * 37u);
        source.memory = ram;
        auto raw = encodeSound(source);
        SavedSound decoded;
        juce::String error;
        check(decodeSound(raw.getData(), int(raw.getSize()), decoded, error), "valid state");
        check(decoded.folder == source.folder && decoded.revision == 1 && decoded.gain == source.gain &&
                  *decoded.memory == *ram,
              "exact sound payload roundtrip");
        auto original = juce::AudioProcessor::getXmlFromBinary(raw.getData(), int(raw.getSize()));
        auto rejects = [&](juce::XmlElement xml, const char* why) {
            juce::MemoryBlock bytes;
            juce::AudioProcessor::copyXmlToBinary(xml, bytes);
            auto before = decoded.memory;
            check(!decodeSound(bytes.getData(), int(bytes.getSize()), decoded, error), why);
            check(decoded.memory == before, "reject leaves destination unchanged");
        };
        for (auto name : {"gain", "savedAtMs"}) {
            auto xml = *original;
            xml.setAttribute(name, "1oops");
            rejects(xml, "reject malformed gain or timestamp");
        }
        check(!decodeSound(raw.getData(), int(raw.getSize()) - 1, decoded, error), "reject truncated frame");
        for (auto name : {"schema", "revision", "ramBytes"}) {
            auto xml = *original;
            xml.setAttribute(name, xml.getStringAttribute(name) + "x");
            rejects(xml, "reject numeric prefixes with trailing text");
        }
        {
            auto xml = *original;
            auto* node = &xml;
            for (int depth = 0; depth < 16; ++depth)
                node = node->createNewChildElement("unexpected");
            rejects(xml, "reject deep markup before decoding");
            check(error.contains("markup"), "bounded markup preflight");
        }
        {
            auto xml = *original;
            xml.setAttribute("schema", 4);
            rejects(xml, "future schema");
        }
        {
            auto xml = *original;
            xml.setAttribute("revision", 3);
            rejects(xml, "invalid firmware revision");
        }
        {
            auto xml = *original;
            xml.setAttribute("revision", 2);
            rejects(xml, "firmware hash/revision mismatch");
        }
        {
            auto xml = *original;
            xml.setAttribute("ramBytes", 32767);
            rejects(xml, "wrong SRAM size");
        }
        {
            auto xml = *original;
            xml.setAttribute("ramSha256", juce::String::repeatedString("0", 64));
            rejects(xml, "corrupt RAM hash");
        }
        {
            auto xml = *original;
            xml.setAttribute("ram", xml.getStringAttribute("ram").dropLastCharacters(1));
            rejects(xml, "truncated encoding");
        }
        {
            auto xml = *original;
            xml.removeAttribute("ram");
            rejects(xml, "incomplete RAM");
        }
        {
            auto xml = *original;
            xml.setAttribute("gain", 2.);
            rejects(xml, "invalid gain");
        }
        check(!decodeSound(nullptr, 1, decoded, error) &&
                  !decodeSound(raw.getData(), maxSavedStateBytes + 1, decoded, error),
              "bounded parser");
        juce::XmlElement legacy("U220Prototype");
        legacy.setAttribute("folder", temp.getChildFile("legacy").getFullPathName());
        juce::MemoryBlock bytes;
        juce::AudioProcessor::copyXmlToBinary(legacy, bytes);
        check(decodeSound(bytes.getData(), int(bytes.getSize()), decoded, error) && !decoded.memory &&
                  decoded.revision == 2,
              "legacy folder-only migration");
        source.cards[1] = {temp.getChildFile("Card & copy.ROM").getFullPathName().toStdString(),
                           std::string(64, 'a'), 9, true};
        raw = encodeSound(source);
        check(decodeSound(raw.getData(), int(raw.getSize()), decoded, error) && decoded.cards[0].path.empty() &&
                  !decoded.cards[1].mounted && decoded.cards[1].path == source.cards[1].path &&
                  decoded.cards[1].sha256 == source.cards[1].sha256 && decoded.cards[1].number == 9 &&
                  *decoded.memory == *ram,
              "slot and fingerprint roundtrip without ROM bytes");
        auto cards = juce::AudioProcessor::getXmlFromBinary(raw.getData(), int(raw.getSize()));
        auto repeated = std::make_unique<juce::XmlElement>(*cards->getFirstChildElement());
        cards->addChildElement(repeated.release());
        rejects(*cards, "reject two assignments for the same slot");
        cards->getChildElement(1)->setAttribute("slot", 1);
        rejects(*cards, "duplicate card digest cannot silently drop a slot");
        cards->removeChildElement(cards->getChildElement(1), true);
        cards->getFirstChildElement()->setAttribute("slot", 3);
        rejects(*cards, "reject third slot");
        std::cout << "PASS: exact SRAM/gain/source roundtrip, firmware/hash/size guards, malformed-state rejection and legacy migration\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
