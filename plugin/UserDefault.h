#pragma once
#include "StateCodec.h"
#include "catalog.h"
#include "hash.h"

namespace u220::startup {
struct DefaultInfo {
    bool exists = false, valid = false, enabled = false;
    juce::int64 savedAt = 0;
    juce::String error, identity;
    juce::int64 modified = 0, size = 0;
};

// V1: magic, mode, project state and 64 ASCII SHA-256 digits covering all
// preceding bytes. Legacy 0.0.41 snapshots begin directly with the mode.
class UserDefault {
public:
    explicit UserDefault(juce::File file) : file(std::move(file)) {}
    static juce::File path(const juce::File& settings, unsigned revision) {
        if (settings == juce::File{}) return {};
        return settings.getSiblingFile("Defaults")
            .getChildFile("U220-" + juce::String(firmwareVersion(revision)) + ".defaultstate");
    }

    bool changed(const DefaultInfo& info) const {
        return file != juce::File{} &&
               (file.exists() != info.exists || file.getSize() != info.size ||
                file.getLastModificationTime().toMilliseconds() != info.modified);
    }

    DefaultInfo read(unsigned revision, SavedSound& sound) const {
        DefaultInfo info;
        if (file == juce::File{} || !file.exists()) return info;
        info.exists = true;
        info.modified = file.getLastModificationTime().toMilliseconds();
        const auto reject = [&](juce::String reason) {
            info.error = std::move(reason);
            return info;
        };
        juce::FileInputStream stream(file);
        if (!stream.openedOk()) return reject(stream.getStatus().getErrorMessage());
        info.size = stream.getTotalLength();
        constexpr int limit = maxSavedStateBytes + sizeof(header) + digestSize;
        if (info.size < 2 || info.size > limit) return reject("Invalid default file length");
        juce::MemoryBlock bytes;
        if (stream.readIntoMemoryBlock(bytes, limit + 1) != info.size || stream.getStatus().failed())
            return reject("Default changed or could not be read");
        auto* data = static_cast<const std::uint8_t*>(bytes.getData());
        auto size = bytes.getSize();
        info.identity = u110::sha256(data, size);
        if (*data > 1) {
            if (size <= sizeof(header) + digestSize || std::memcmp(data, header, sizeof(header)))
                return reject("Unsupported or truncated default");
            size -= digestSize;
            if (std::memcmp(data + size, u110::sha256(data, size).data(), digestSize))
                return reject("Default checksum mismatch");
            data += sizeof(header);
            size -= sizeof(header);
        }
        if (*data > 1) return reject("Invalid startup selection");
        juce::String error;
        SavedSound candidate;
        if (!decodeSound(data + 1, int(size - 1), candidate, error)) return reject(error);
        if (!candidate.memory || candidate.savedAtMs <= 0) return reject("Missing sound memory or timestamp");
        if (candidate.revision != revision) return reject("Default firmware mismatch");
        sound = std::move(candidate);
        info.valid = true;
        info.enabled = *data == 1;
        info.savedAt = sound.savedAtMs;
        return info;
    }

    juce::String write(const SavedSound& sound, bool enabled) const {
        if (file == juce::File{} || !file.getParentDirectory().createDirectory().wasOk())
            return "Cannot create the user default folder.";
        auto bytes = encodeSound(sound);
        const char mode = enabled ? 1 : 0;
        bytes.insert(&mode, 1, 0);
        bytes.insert(header, sizeof(header), 0);
        const auto checksum = u110::sha256(static_cast<const std::uint8_t*>(bytes.getData()), bytes.getSize());
        bytes.append(checksum.data(), checksum.size());
        juce::TemporaryFile temp(file);
        SavedSound verified;
        if (!temp.getFile().replaceWithData(bytes.getData(), bytes.getSize()) ||
            !UserDefault(temp.getFile()).read(sound.revision, verified).valid ||
            !temp.overwriteTargetFileWithTemporary())
            return "Could not verify or replace the user default.";
        return {};
    }

private:
    static constexpr char header[]{'U','2','2','D',1};
    static constexpr int digestSize = 64;
    juce::File file;
};
} // namespace u220::startup
