#include "../plugin/PanelMailbox.h"
#include <algorithm>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
void check(bool passed, const char* message) {
    if (!passed) throw std::runtime_error(message);
}

using Mailbox = SnapshotMailbox<SoundSnapshot>;

std::uint8_t payload(std::uint64_t generation) {
    return static_cast<std::uint8_t>(generation);
}

bool publish(Mailbox& mailbox, std::uint64_t generation) {
    return mailbox.publish([generation](SoundSnapshot& snapshot) {
        snapshot.source.generation = generation;
        snapshot.cardRevision = generation;
        snapshot.pageRevisions.fill(generation);
        snapshot.memory.fill(payload(generation));
    });
}

bool consistent(const SoundSnapshot& snapshot) {
    const auto generation = snapshot.source.generation;
    return generation && snapshot.cardRevision == generation &&
        std::all_of(snapshot.pageRevisions.begin(), snapshot.pageRevisions.end(),
                    [generation](auto rev) { return rev == generation; }) &&
        std::all_of(snapshot.memory.begin(), snapshot.memory.end(),
                    [generation](auto byte) { return byte == payload(generation); });
}

void checkExhaustedSlots() {
    Mailbox mailbox;
    bool readerCalled = false;
    check(!mailbox.hasValue() && !mailbox.read([&](const auto&) { readerCalled = true; }) && !readerCalled,
          "unpublished mailbox has no readable snapshot");

    struct Reader {
        std::promise<void> entered, release;
        std::future<bool> result;
    };
    std::array<Reader, 3> readers;
    bool publishedAll = true;
    for (std::size_t i = 0; i < readers.size(); ++i) {
        auto& reader = readers[i];
        const auto generation = i + 1;
        publishedAll &= publish(mailbox, generation);
        auto entered = reader.entered.get_future();
        reader.result = std::async(std::launch::async, [&mailbox, &reader, generation] {
            bool valid = false;
            const bool read = mailbox.read([&](const SoundSnapshot& snapshot) {
                reader.entered.set_value();
                reader.release.get_future().wait();
                valid = snapshot.source.generation == generation && consistent(snapshot);
            });
            if (!read) reader.entered.set_value();
            return valid;
        });
        entered.wait();
    }

    const bool refused = !publish(mailbox, 4);
    readers.front().release.set_value();
    const bool firstReaderValid = readers.front().result.get();
    const bool resumed = publish(mailbox, 4);
    bool newest = false;
    mailbox.read([&](const SoundSnapshot& snapshot) { newest = snapshot.source.generation == 4 && consistent(snapshot); });

    bool heldReadersValid = firstReaderValid;
    for (std::size_t i = 1; i < readers.size(); ++i) readers[i].release.set_value();
    for (std::size_t i = 1; i < readers.size(); ++i) heldReadersValid &= readers[i].result.get();
    check(publishedAll && refused && resumed && newest && heldReadersValid,
          "publication waits for a free slot and held readers retain coherent SRAM");
}

void checkConcurrentReads() {
    Mailbox mailbox;
    check(publish(mailbox, 1), "initialize concurrent snapshots");
    std::atomic<unsigned> ready{0};
    std::atomic<bool> finished{false};
    std::array<std::future<bool>, 3> readers;
    for (auto& reader : readers) {
        reader = std::async(std::launch::async, [&] {
            std::uint64_t last = 0;
            bool valid = true;
            ready.fetch_add(1);
            do {
                mailbox.read([&](const SoundSnapshot& snapshot) {
                    valid &= consistent(snapshot) && snapshot.source.generation >= last;
                    last = snapshot.source.generation;
                });
            } while (!finished.load());
            return valid && last != 0;
        });
    }
    while (ready.load() != readers.size()) std::this_thread::yield();
    for (std::uint64_t generation = 2; generation <= 2000; ++generation)
        publish(mailbox, generation);
    finished.store(true);
    for (auto& reader : readers)
        check(reader.get(), "concurrent read sees complete snapshots in generation order");
}
}

int main() {
    try {
        checkExhaustedSlots();
        checkConcurrentReads();
        std::cout << "PASS: snapshot generation consistency, slot exhaustion and publication recovery\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
