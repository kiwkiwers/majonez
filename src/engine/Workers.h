// majonez: helpers on other cores. The audio thread hands out a batch of independent jobs (one per voice); the
// workers and the audio thread itself take them one at a time until none are left, and the audio thread waits for the
// last to finish. Nothing here locks or allocates on the audio thread.
#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <memory>

namespace mz
{
class Workers
{
public:
    static constexpr int kMaxWorkers = 15;
    Workers();
    ~Workers();
    // how many helpers (besides the audio thread). Threads are made when first needed and kept; fewer only rest.
    // Message thread (safe while audio runs).
    void setHelpers (int n);
    int helpers() const noexcept { return allowed.load (std::memory_order_relaxed); }
    static int autoHelpers();                          // one fewer than the physical cores, at most 7

    using Job = void (*) (void* ctx, int index);
    // audio thread: job (ctx, i) for every i in [0, count), on every core allowed; returns when all are done
    void run (int count, Job job, void* ctx) noexcept;
private:
    struct Worker;
    std::array<std::unique_ptr<Worker>, kMaxWorkers> workers;
    std::atomic<int> created { 0 }, allowed { 0 };
    juce::CriticalSection createLock;
    // the batch: generation (20 bits), count (20 bits), next index (20 bits) in one word, so a claim is one CAS
    std::atomic<uint64_t> ticket { 0 };
    std::atomic<int> done { 0 };
    uint64_t generation = 0;
    Job job = nullptr;
    void* jobCtx = nullptr;
    bool claim (int& index) noexcept;
    void work() noexcept;
    friend struct Worker;
};
} // namespace mz
