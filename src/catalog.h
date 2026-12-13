#pragma once
#include <stdexcept>
#include "roms.h"
namespace u220 {
inline constexpr std::size_t firmwareBytes = 128 * 1024;
inline std::string firmwareVersion(unsigned revision) {
    return "1.0" + std::to_string(revision);
}
inline const std::vector<u110::RomSpec>& firmwareCatalog() {
    static const std::vector<u110::RomSpec> firmware{
        {"firmware0", "roland_u220_pgm_v1-00.bin", firmwareBytes,
         "d77803b2f0b6a2dc644d6b29ef0fde0ec0fd158da931c8163239cf3834a5e10c"},
        {"firmware1", "roland_u220_pgm_v1-01.bin", firmwareBytes,
         "476aff5a6d52fc5a6c2474405430c5d417cf5e4bac132f0fa33927a2f8291c10"},
        {"firmware2", "roland_u220_pgm_v1-02_(15209245_LH530847).bin", firmwareBytes,
         "e46221934f1cb7d194f9f496af71c94ce75971810a51c1b12f2ba8030eb35bac"},
    };
    return firmware;
}
inline std::vector<u110::RomSpec> catalog(unsigned revision = 2) {
    const auto& firmware = firmwareCatalog();
    if (revision >= firmware.size()) throw std::runtime_error("Firmware revision must be 0, 1 or 2");
    std::vector<u110::RomSpec> result{firmware[revision]};
    result.push_back({"wave0", "roland_t110_u110_u220_waverom0.bin", 524288,
                      "45b9985957fb2109759c2358dac41c9f451f2da48f0a0ccbe2f39c597d748617"});
    result.push_back({"wave1", "roland_t110_u110_u220_waverom1.bin", 524288,
                      "c9511904c41823ce024629892be56bd9b2ffaf1c774a13521642add0e92b9762"});
    result.push_back({"wave2", "roland_t110_u110_u220_waverom2.bin", 524288,
                      "b5fe5ab6844f9f5d2131bae77f4741aafc62386174a6aec8d1cf22433f4d5036"});
    result.push_back({"wave3", "roland_t110_u110_u220_waverom3.bin", 524288,
                      "38863ca237af77ede27f26b6f8bb53c10477939d796c7306fd900ae124f60aa9"});
    result.push_back({"wave4", "roland_u220_waverom4_(sn-u110-08).bin", 524288,
                      "fe8eb62e08e70048a0a8b225eb765df3a8afef4f5bbf1fac3e1eaa997aa33a53"});
    result.push_back({"wave5", "roland_u220_waverom5_(sn-u110-09).bin", 524288,
                      "c964b871570ea2792154c4e3aa52b390cf7a0d580aa8c7bc206e8a7ca21e1602"});
    return result;
}
} // namespace u220
