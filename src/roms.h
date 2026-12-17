#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
namespace u220 {
inline constexpr std::size_t romPathCapacity = 1024;
inline std::filesystem::path pathFromUtf8(const std::string& text) {
#ifdef _WIN32
    return std::filesystem::u8path(text);
#else
    return std::filesystem::path(text);
#endif
}
inline std::string pathUtf8(const std::filesystem::path& path) {
    const auto bytes = path.u8string();
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}
} // namespace u220

namespace u110 {
using Bytes = std::vector<std::uint8_t>;
struct RomSpec {
    std::string id, filename;
    std::size_t size;
    std::string sha256;
};
struct RomImage {
    RomSpec spec;
    std::filesystem::path path;
    Bytes bytes;
};
Bytes readBounded(const std::filesystem::path&, std::size_t limit);
void validateRom(const RomSpec&, const Bytes&);
std::vector<RomImage> loadRoms(const std::filesystem::path&, const std::vector<RomSpec>&);
// A single folder inspection can supply discovery and loading. Only catalog
// matches retain bytes. File errors are reported when loading is requested.
class RomInspection {
public:
    RomInspection(const std::filesystem::path&, const std::vector<RomSpec>&, std::size_t retainUpTo = 0x80000);
    std::string scanError(const std::vector<RomSpec>&) const;
    std::vector<bool> available(const std::vector<RomSpec>&) const;
    std::vector<RomImage> take(const std::vector<RomSpec>&, std::size_t retainUpTo = 0x80000);

private:
    struct Candidate {
        std::filesystem::path path;
        std::size_t size = 0;
        std::string digest, error;
        Bytes bytes;
    };
    std::vector<Candidate> candidates;
};
Bytes assembleWaves(const std::vector<Bytes>& internal);
} // namespace u110
