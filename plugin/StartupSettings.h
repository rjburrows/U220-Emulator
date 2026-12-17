#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <optional>
#include "catalog.h"

namespace u220::startup {
struct RomLocation {
    juce::String folder;
    unsigned revision;
};

inline juce::File romSettingsFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Application Support")
        .getChildFile("U-220 Emulator")
        .getChildFile("rom-location.xml");
}

enum class PreferenceResult { missing, unreadable, invalid, loaded };

inline std::optional<RomLocation> readRoms(const juce::File& file, PreferenceResult& result) {
    constexpr int limit = 8192;
    result = PreferenceResult::missing;
    if (file == juce::File{} || !file.exists()) return std::nullopt;
    result = PreferenceResult::unreadable;
    if (!file.existsAsFile()) return std::nullopt;
    juce::FileInputStream stream(file);
    if (!stream.openedOk()) return std::nullopt;
    const auto length = stream.getTotalLength();
    if (length <= 0 || length > limit) {
        result = PreferenceResult::invalid;
        return std::nullopt;
    }
    juce::MemoryBlock bytes;
    if (stream.readIntoMemoryBlock(bytes, limit + 1) != length || stream.getStatus().failed())
        return std::nullopt;
    result = PreferenceResult::invalid;
    const auto* data = static_cast<const char*>(bytes.getData());
    if (!juce::CharPointer_UTF8::isValidString(data, int(length))) return std::nullopt;
    const auto text = juce::String::fromUTF8(data, int(length));
    // The preference contains one element, optionally preceded by the XML header.
    if (text.getNumBytesAsUTF8() != size_t(length) || text.contains("<!") ||
        text.retainCharacters("<").length() > 3)
        return std::nullopt;
    const auto xml = juce::parseXML(text);
    if (!xml || !xml->hasTagName("U220RomLocation")) return std::nullopt;
    auto folder = xml->getStringAttribute("folder");
    const auto revision = xml->getStringAttribute("revision");
    if (!juce::File::isAbsolutePath(folder) || folder.getNumBytesAsUTF8() >= u220::romPathCapacity ||
        (revision.length() != 1 || !revision.containsOnly("0123456789") ||
         unsigned(revision.getIntValue()) >= u220::firmwareCatalog().size()))
        return std::nullopt;
    result = PreferenceResult::loaded;
    return RomLocation{std::move(folder), unsigned(revision.getIntValue())};
}

inline std::optional<RomLocation> readRoms(const juce::File& file) {
    PreferenceResult result;
    return readRoms(file, result);
}

inline bool writeRoms(const juce::File& file, const juce::String& folder, unsigned revision) {
    if (!file.getParentDirectory().createDirectory().wasOk()) return false;
    juce::XmlElement xml("U220RomLocation");
    xml.setAttribute("folder", folder);
    xml.setAttribute("revision", int(revision));
    // XmlElement::writeTo(File) writes through a temporary file and replaces the target.
    return xml.writeTo(file);
}

inline juce::File standaloneSettingsFile() {
    juce::PropertiesFile::Options options;
    options.applicationName = JucePlugin_Name;
    options.filenameSuffix = ".settings";
    options.osxLibrarySubFolder = "Application Support";
#if JUCE_LINUX || JUCE_BSD
    options.folderName = "~/.config";
#endif
    return options.getDefaultFile();
}
} // namespace u220::startup
