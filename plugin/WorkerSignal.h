#pragma once

#include <atomic>
#include <chrono>
#include <semaphore>

// One consumer. Producers coalesce notifications without taking a mutex.
class WorkerSignal {
public:
    void notify() noexcept {
        if (!queued.exchange(true, std::memory_order_acq_rel)) ready.release();
    }

    void wait() noexcept {
        ready.acquire();
        queued.exchange(false, std::memory_order_acq_rel);
    }

    void waitUntil(std::chrono::steady_clock::time_point deadline) noexcept {
        if (ready.try_acquire_until(deadline)) queued.exchange(false, std::memory_order_acq_rel);
    }

private:
    static_assert(std::atomic<bool>::is_always_lock_free);
    std::binary_semaphore ready{0};
    std::atomic<bool> queued{false};
};
