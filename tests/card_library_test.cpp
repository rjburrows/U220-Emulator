#include "engine.h"
#include "pcm_cards.h"
#include <iostream>
#include <cmath>

using namespace u220;

static void check(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}

static std::string digits(unsigned n) { return std::to_string(100 + n).substr(1); }

static std::string stem(unsigned id) {
    if (id == spla01) return "sn-spla-01";
    if (id == 25) return "musitronics_akkordeon";
    if (id == 30) return "sn-mv30-02";
    if (id == 31) return "sn-mv30-01";
    return "sn-u110-" + digits(id);
}

static u110::Bytes load(const std::filesystem::path& dir, unsigned n, PcmCardSlot& slot) {
    slot.path = (dir / (stem(n) + ".bin")).u8string();
    auto bytes = readPcmCard(slot);
    check(slot.mounted && slot.number == n, "Card identification");
    PcmCardSlot saved;
    saved.path = slot.path;
    saved.number = n;
    saved.sha256 = slot.sha256;
    check(readPcmCard(saved) == bytes && saved.reversedPages == slot.reversedPages, "Restore card");
    saved.path = (dir / (stem(n) + ".rom")).u8string();
    check(readPcmCard(saved) == bytes && saved.reversedPages != slot.reversedPages,
          "Both layouts must yield identical card data and fingerprint");
    check(!validPcmCardPath(saved.path + ".zip"), "Archives must be extracted first");
    saved.sha256.assign(64, '0');
    try { readPcmCard(saved); } catch (const std::runtime_error&) { return bytes; }
    throw std::runtime_error("Accepted changed card");
}

int main(int argc, char** argv) try {
    check(argc == 3, "Expected ROM and card directories");
    for (unsigned first : {1u, spla01}) {
        PcmCardSlots pair{};
        load(argv[2], first, pair[0]);
        load(argv[2], first == 1 ? spla01 : 1, pair[1]);
        bool rejected = false;
        try { prepareCards(pair, {}, 1); }
        catch (const std::runtime_error& e) {
            rejected = std::string(e.what()).find("Tone Media 01") != std::string::npos;
        }
        check(rejected, "Conflicting card insertion must fail");
        auto restored = prepareCards(pair);
        check(restored[0] && !restored[1] && pair[0].number == first && pair[1].path.empty(),
              "Restore keeps first assignment for Tone Media 01");
    }
    auto roms = prepareRoms(argv[1], 2);
    Engine initial(roms);
    check(initial.initializeBlank(), "Initialize");
    auto memory = initial.ram();
    for (unsigned n : {101u, 25u, 30u, 31u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u}) {
        Engine engine(roms, &memory);
        check(engine.bootRetained(), "Boot");
        PcmCardSlots slots{};
        load(argv[2], n, slots[n % 2]);
        load(argv[2], n > 15 ? 2 : n % 15 + 1, slots[1 - n % 2]);
        slots = unpackCards(packCards(slots));
        auto images = prepareCards(slots);
        check(images[0] && images[1], "Load pair");
        auto duplicate = slots;
        duplicate[1].path = (std::filesystem::path(argv[2]) /
                             (stem(slots[0].number) + ".rom")).u8string();
        duplicate[1].sha256.clear();
        auto filtered = prepareCards(duplicate);
        check(filtered[0] && !filtered[1] && duplicate[1].path.empty(), "Cross-layout duplicate");
        auto media = prepareCardMedia(*roms, slots, images);
        engine.swapCards(media);
        check(engine.runMilliseconds(2000), "Insert pair");
        auto tap = [&](unsigned bit) {
            engine.panel(1u << bit);
            check(engine.runMilliseconds(5), "Press");
            engine.panel(0);
            check(engine.runMilliseconds(500), "Release");
        };
        for (unsigned bit : {0u, 11u, 11u, 3u, 11u, 3u}) tap(bit);
        for (unsigned i = 0; i < toneMedia(n); ++i) tap(13);
        auto title = engine.view().lcd.row(1);
        std::cout << digits(n) << " " << title << std::flush;
        check(title.find(digits(toneMedia(n)) + "-002") != std::string::npos, "Tone selection");
        const std::uint8_t key = n == 31 || n == 10 ? 36 : 60;
        const std::uint8_t on[]{0x90, key, 100}, off[]{0x80, key, 0};
        check(engine.midi(on, 3), "Note on");
        float peak = 0;
        for (unsigned block = 0; block < 100; ++block) {
            float left[128]{}, right[128]{};
            check(engine.render(left, right, 128, 32000), "Render");
            for (auto sample : left) peak = std::max(peak, std::abs(sample));
        }
        std::cout << " peak " << peak << std::endl;
        check(peak > .001f, "Silent card");
        auto empty = prepareCardMedia(*roms, {}, {});
        engine.swapCards(empty);
        check(engine.midi(off, 3) && engine.runMilliseconds(3500) && engine.healthy(), "Removal");
    }
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
