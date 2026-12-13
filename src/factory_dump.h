#pragma once
#include <filesystem>

namespace u220 {
class Engine;
void receiveFactoryDump(Engine& engine, const std::filesystem::path& file);
}
