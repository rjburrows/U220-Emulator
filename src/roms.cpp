#include "roms.h"
#include "hash.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>

namespace u110 {
namespace {
constexpr std::size_t maxRomBytes = 0x80000;

bool supportedSize(std::uintmax_t size, const std::vector<RomSpec>& specs) {
    return std::any_of(specs.begin(), specs.end(), [size](const auto& spec) { return spec.size == size; });
}
} // namespace

Bytes readBounded(const std::filesystem::path& path, std::size_t limit) {
    if (limit > maxRomBytes) throw std::runtime_error("ROM read limit exceeds 512 KiB");
    if (!std::filesystem::is_regular_file(path))
        throw std::runtime_error("Not a regular file: " + u220::pathUtf8(path));
    if (std::filesystem::file_size(path) > limit)
        throw std::runtime_error("ROM exceeds size limit: " + u220::pathUtf8(path));
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot read ROM: " + u220::pathUtf8(path));
    Bytes bytes(limit + 1);
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (in.bad()) throw std::runtime_error("ROM read failed: " + u220::pathUtf8(path));
    bytes.resize(static_cast<std::size_t>(in.gcount()));
    if (bytes.size() > limit) throw std::runtime_error("ROM grew beyond size limit: " + u220::pathUtf8(path));
    return bytes;
}
void validateRom(const RomSpec& spec, const Bytes& bytes) {
    if (bytes.size() != spec.size)
        throw std::runtime_error("Wrong size for " + spec.id + ": expected " + std::to_string(spec.size) +
                                 ", got " + std::to_string(bytes.size()));
    if (sha256(bytes) != spec.sha256) throw std::runtime_error("SHA-256 mismatch for " + spec.id);
}
namespace {
std::vector<std::filesystem::path> romCandidates(const std::filesystem::path& dir) {
    if (!std::filesystem::is_directory(dir))
        throw std::runtime_error("ROM directory does not exist: " + u220::pathUtf8(dir));
    std::vector<std::filesystem::path> paths;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        auto ext = u220::pathUtf8(e.path().extension());
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        if (ext != ".bin" && ext != ".rom") continue;
        std::error_code error;
        // Let the inspection associate a failed stat with this one candidate.
        if (e.is_regular_file(error) || error) {
            if (paths.size() >= 128) throw std::runtime_error("Too many ROM candidates (maximum 128)");
            paths.push_back(e.path());
        }
    }
    std::sort(paths.begin(), paths.end());
    return paths;
}
} // namespace

RomInspection::RomInspection(const std::filesystem::path& dir, const std::vector<RomSpec>& specs,
                             std::size_t retainUpTo) {
    for (const auto& path : romCandidates(dir)) {
        auto& candidate = candidates.emplace_back();
        candidate.path = path;
        try {
            const auto size = std::filesystem::file_size(path);
            if (size > maxRomBytes) throw std::runtime_error("ROM exceeds size limit: " + u220::pathUtf8(path));
            candidate.size = static_cast<std::size_t>(size);
            if (!supportedSize(size, specs)) continue;

            auto bytes = readBounded(path, candidate.size);
            candidate.size = bytes.size();
            if (!supportedSize(candidate.size, specs)) continue;
            candidate.digest = sha256(bytes);
            if (candidate.size <= retainUpTo &&
                std::any_of(specs.begin(), specs.end(),
                            [&](const auto& spec) { return spec.sha256 == candidate.digest; }) &&
                std::none_of(candidates.begin(), candidates.end(), [&](const auto& previous) {
                    return !previous.bytes.empty() && previous.digest == candidate.digest;
                }))
                candidate.bytes = std::move(bytes);
        } catch (const std::runtime_error& error) {
            candidate.error = error.what();
        }
    }
}

std::string RomInspection::scanError(const std::vector<RomSpec>& specs) const {
    for (const auto& candidate : candidates) {
        for (const auto& spec : specs) {
            if (candidate.path.filename() != spec.filename) continue;
            if (!candidate.error.empty()) return candidate.error;
            if (candidate.size != spec.size)
                return "Wrong size for " + u220::pathUtf8(candidate.path.filename());
            if (candidate.digest != spec.sha256)
                return "SHA-256 mismatch for " + u220::pathUtf8(candidate.path.filename());
        }
    }
    // Config can explain skipped candidates without rejecting a valid ROM set.
    for (const auto& candidate : candidates)
        if (!candidate.error.empty())
            return "Skipped " + u220::pathUtf8(candidate.path.filename()) + " (unreadable or oversized)";
    return {};
}

std::vector<bool> RomInspection::available(const std::vector<RomSpec>& specs) const {
    std::vector<bool> matches(specs.size());
    for (std::size_t i = 0; i < specs.size(); ++i) {
        const auto& spec = specs[i];
        matches[i] = std::any_of(candidates.begin(), candidates.end(), [&](const auto& candidate) {
            return candidate.size == spec.size && candidate.digest == spec.sha256;
        });
    }
    return matches;
}

std::vector<RomImage> RomInspection::take(const std::vector<RomSpec>& specs, std::size_t retainUpTo) {
    std::vector<RomImage> images(specs.size());
    std::vector<bool> found(specs.size());
    for (auto& candidate : candidates) {
        if (!candidate.error.empty()) {
            for (const auto& spec : specs)
                if (candidate.path.filename() == spec.filename) throw std::runtime_error(candidate.error);
            continue;
        }
        for (std::size_t i = 0; i < specs.size(); ++i) {
            const auto& spec = specs[i];
            const bool matches = candidate.size == spec.size && candidate.digest == spec.sha256;
            if (candidate.path.filename() == spec.filename && !matches) {
                if (candidate.size != spec.size)
                    throw std::runtime_error("Wrong size for " + spec.id + ": expected " +
                                             std::to_string(spec.size) + ", got " +
                                             std::to_string(candidate.size));
                throw std::runtime_error("SHA-256 mismatch for " + spec.id);
            }
            if (!matches) continue;
            if (found[i]) throw std::runtime_error("Duplicate ROM for " + spec.id);
            found[i] = true;
            if (spec.size <= retainUpTo && candidate.bytes.empty())
                throw std::runtime_error("ROM bytes not retained for " + spec.id);
            images[i] = {spec, candidate.path, spec.size <= retainUpTo ? std::move(candidate.bytes) : Bytes{}};
            if (spec.size > retainUpTo) Bytes{}.swap(candidate.bytes);
            break;
        }
    }
    for (std::size_t i = 0; i < specs.size(); ++i)
        if (!found[i])
            throw std::runtime_error("Missing required ROM " + specs[i].id + " (expected " + specs[i].filename +
                                     "; renamed files must match its SHA-256)");
    return images;
}

std::vector<RomImage> loadRoms(const std::filesystem::path& dir, const std::vector<RomSpec>& specs) {
    return RomInspection(dir, specs).take(specs);
}
Bytes assembleWaves(const std::vector<Bytes>& internal) {
    if (internal.size() != 4) throw std::runtime_error("Four internal wave ROMs required");
    Bytes mapped(0x400000, 0xff); // card-slot bytes are placeholders, NOT card presence/read semantics
    for (unsigned i = 0; i < 4; ++i) {
        if (internal[i].size() != 0x80000) throw std::runtime_error("Internal wave ROM must be 512 KiB");
        std::copy(internal[i].begin(), internal[i].end(), mapped.begin() + i * 0x100000);
    }
    return mapped;
}
} // namespace u110
