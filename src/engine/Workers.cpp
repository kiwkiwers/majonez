#include "Workers.h"
#include <juce_audio_basics/juce_audio_basics.h>
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
 #include <immintrin.h>
 #define MZ_PAUSE() _mm_pause()
#else
 #define MZ_PAUSE() std::this_thread::yield()
#endif
#include <thread>

namespace mz
{
namespace
{
constexpr uint64_t kField = (1u << 20) - 1;
inline uint64_t pack (uint64_t gen, uint64_t count, uint64_t index) noexcept { return ((gen & kField) << 40) | ((count & kField) << 20) | (index & kField); }
}

struct Workers::Worker : public juce::Thread
{
    Workers& pool;
    int index;
    juce::WaitableEvent wake;
    Worker (Workers& p, int i) : juce::Thread ("majonez voices " + juce::String (i + 1)), pool (p), index (i) {}
    void run() override
    {
        juce::FloatVectorOperations::disableDenormalisedNumberSupport();
        uint64_t seenGen = (pool.ticket.load (std::memory_order_acquire) >> 40) & kField;
        while (! threadShouldExit())
        {
            if (index >= pool.allowed.load (std::memory_order_relaxed)) { wake.wait (50); continue; }   // resting
            // a new batch? spin a moment (the next one often comes right away), then sleep until woken
            int spins = 0;
            uint64_t gen;
            while ((gen = (pool.ticket.load (std::memory_order_acquire) >> 40) & kField) == seenGen)
            {
                if (threadShouldExit()) return;
                if (++spins < 4000) MZ_PAUSE();
                else { wake.wait (20); spins = 0; if (index >= pool.allowed.load (std::memory_order_relaxed)) break; }
            }
            if (gen == seenGen) continue;
            seenGen = gen;
            pool.work();
        }
    }
};

Workers::Workers() = default;

Workers::~Workers()
{
    for (auto& w : workers) if (w != nullptr) w->signalThreadShouldExit();
    for (auto& w : workers) if (w != nullptr) { w->wake.signal(); w->stopThread (2000); }
}

int Workers::autoHelpers()
{
    const int phys = juce::SystemStats::getNumPhysicalCpus();
    return juce::jlimit (0, 7, phys - 1);
}

void Workers::setHelpers (int n)
{
    n = juce::jlimit (0, kMaxWorkers, n);
    {
        const juce::ScopedLock sl (createLock);
        for (int i = created.load(); i < n; ++i)
        {
            workers[(size_t) i] = std::make_unique<Worker> (*this, i);
            workers[(size_t) i]->startRealtimeThread (juce::Thread::RealtimeOptions().withPriority (9));
            created.store (i + 1, std::memory_order_release);
        }
    }
    allowed.store (n, std::memory_order_release);
    for (int i = 0; i < created.load(); ++i) workers[(size_t) i]->wake.signal();
}

bool Workers::claim (int& index) noexcept
{
    uint64_t t = ticket.load (std::memory_order_acquire);
    for (;;)
    {
        const uint64_t count = (t >> 20) & kField, i = t & kField;
        if (i >= count) return false;
        if (ticket.compare_exchange_weak (t, t + 1, std::memory_order_acq_rel, std::memory_order_acquire)) { index = (int) i; return true; }
    }
}

void Workers::work() noexcept
{
    int i;
    while (claim (i))
    {
        job (jobCtx, i);
        done.fetch_add (1, std::memory_order_acq_rel);
    }
}

void Workers::run (int count, Job j, void* ctx) noexcept
{
    if (count <= 0) return;
    const int helpersNow = std::min (allowed.load (std::memory_order_acquire), created.load (std::memory_order_acquire));
    if (helpersNow == 0 || count == 1)
    {
        for (int i = 0; i < count; ++i) j (ctx, i);
        return;
    }
    job = j; jobCtx = ctx;
    done.store (0, std::memory_order_relaxed);
    generation = (generation + 1) & kField;
    ticket.store (pack (generation, (uint64_t) count, 0), std::memory_order_release);
    for (int i = 0; i < std::min (helpersNow, count - 1); ++i) workers[(size_t) i]->wake.signal();
    work();
    // the jobs others took: wait for them to finish
    int spins = 0;
    while (done.load (std::memory_order_acquire) < count)
    {
        if (++spins < 100000) MZ_PAUSE();
        else { std::this_thread::yield(); spins = 0; }
    }
}
} // namespace mz
