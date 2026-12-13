#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <optional>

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

inline std::optional<RomLocation> readRoms(const juce::File& file) {
    if (file == juce::File{} || file.getSize() > 8192) return std::nullopt;
    const auto xml = juce::parseXML(file);
    if (!xml || !xml->hasTagName("U220RomLocation")) return std::nullopt;
    auto folder = xml->getStringAttribute("folder");
    const auto revision = xml->getStringAttribute("revision");
    if (!juce::File::isAbsolutePath(folder) || folder.getNumBytesAsUTF8() >= 1024 ||
        (revision != "0" && revision != "1" && revision != "2"))
        return std::nullopt;
    return RomLocation{std::move(folder), unsigned(revision.getIntValue())};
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
