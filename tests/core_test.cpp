#include "catalog.h"
#include "prototype.h"
#include "hash.h"
#include "engine.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>
void check(bool b, const char* why) {
    if (!b) throw std::runtime_error(why);
}
template <class F> void refuses(F f) {
    bool bad = false;
    try {
        f();
    } catch (const std::exception&) {
        bad = true;
    }
    check(bad, "expected refusal");
}
// Synthetic bus writes exercise both ways a voice can start reading a card.
void checkEmptyPcmSlot(bool enableFirst, bool restoreBank) {
    auto roms = std::make_shared<u220::NativeRoms>();
    roms->firmware.resize(131072, 0xfd);
    roms->decodedWaves = std::make_shared<u110::Bytes>(0x400000, 0xff);
    u110::Bytes program;
    const auto write = [&](std::uint16_t address, std::uint8_t value) {
        const std::uint8_t instructions[]{
            0xa1,
            value,
            0,
            0x30, // LD R30,#value
            0xc7,
            1,
            std::uint8_t(address),
            std::uint8_t(address >> 8),
            0x30 // STB [0+address],R30
        };
        program.insert(program.end(), std::begin(instructions), std::end(instructions));
    };
    write(0x1000, 0x60);
    if (enableFirst) write(0x811, 1);
    write(0x803, 0x28); // Card bank begins at 0x280000.
    write(0x802, 0);    // Commit the bank word.
    if (!enableFirst) write(0x811, 1);
    if (restoreBank) {
        write(0x803, 0);
        write(0x802, 0); // Restore the internal bank before the first sample.
    }
    std::copy(program.begin(), program.end(), roms->firmware.begin() + 0x2080);

    u220::Engine engine(std::move(roms));
    check(engine.runMilliseconds(1) && engine.healthy(), "an empty PCM slot cannot stop the engine");
}
int main() {
    try {
        check(u110::sha256({}) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA256");
        const u110::Bytes paddingFixture(128, 0x61);
        check(u110::sha256(paddingFixture.data(), 55) ==
                  "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318",
              "SHA256 padding at 55 bytes");
        check(u110::sha256(paddingFixture.data(), 56) ==
                  "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a",
              "SHA256 padding at 56 bytes");
        check(u110::sha256(paddingFixture.data(), 63) ==
                  "7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34",
              "SHA256 padding at 63 bytes");
        check(u110::sha256(paddingFixture.data(), 64) ==
                  "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb",
              "SHA256 padding at 64 bytes");
        check(u110::sha256(paddingFixture.data(), 65) ==
                  "635361c48bb9eab14198e76ea8ab7f1a41685d6ad62aa9146d301d4f17eb0ae0",
              "SHA256 padding at 65 bytes");
        check(u110::sha256(paddingFixture.data(), 128) ==
                  "6836cf13bac400e9105071cd6af47084dfacad4e5e302c94bfed24e013afb73e",
              "SHA256 padding at 128 bytes");
        checkEmptyPcmSlot(false, false);
        checkEmptyPcmSlot(true, false);
        checkEmptyPcmSlot(true, true);
        for (unsigned rev = 0; rev < 3; ++rev) {
            auto c = u220::catalog(rev);
            check(c.size() == 7 && c[0].size == 131072, "U220 firmware catalog");
            check(c[6].id == "wave5", "extra bank included");
        }
        refuses([] { u220::catalog(3); });
        refuses([] { u220::resetProbe({}); });
        u110::Bytes f(131072, 0xfd); // NOP, no Roland data
        auto r = u220::resetProbe(f, 120000, 10);
        check(r.reason == "instruction budget" && r.instructions == 10, "bounded reset");
        // Synthetic STB 0x1000, zero register: exact strict bus refusal.
        f[0x2080] = 0xc7;
        f[0x2081] = 1;
        f[0x2082] = 0;
        f[0x2083] = 0x10;
        f[0x2084] = 0;
        auto a = u220::resetProbe(f);
        check(a.reason == "unmodeled external write" && a.address == 0x1000 && a.pc == 0x2080 &&
                  a.instructions == 1,
              "strict write checkpoint");
        refuses([&] { u220::resetProbe(f, 0, 10); });
        std::vector<u110::Bytes> banks;
        for (unsigned i = 0; i < 6; ++i)
            banks.emplace_back(0x80000, std::uint8_t(i));
        auto w = u220::concatenateWaves(banks);
        check(w.size() == 0x300000, "3MiB storage");
        for (unsigned i = 0; i < 6; ++i)
            check(w[i * 0x80000] == i, "bank order");
        banks.pop_back();
        refuses([&] { u220::concatenateWaves(banks); });
        auto c = u220::catalog();
        refuses([&] { u110::validateRom(c[0], f); });
        std::cout << "PASS: catalog, hashes, budgets, strict checkpoint and six-bank storage\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
