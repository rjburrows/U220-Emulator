#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
namespace u110 {
std::string sha256(const std::uint8_t* bytes, std::size_t size);
inline std::string sha256(const std::vector<std::uint8_t>& bytes) {
    return sha256(bytes.data(), bytes.size());
}
}
