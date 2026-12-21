#pragma once
// What the audio thread publishes for the window: analyzer sample rings, meters and a
// short history of levels. Standard library only. Everything the audio thread writes is
// lock-free; the registry itself is only touched from non-audio threads.
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace liberty { namespace lim {

class SampleRing
{
public:
    SampleRing() : buf_ (kSize, 0.0f) {}
    void push (float v) // audio thread
    {
        const uint64_t w = write_.load (std::memory_order_relaxed);
        buf_[(size_t) (w & (kSize - 1))] = v;
        write_.store (w + 1, std::memory_order_release);
    }
    // GUI thread: copies the newest n samples (oldest first). False if fewer than n exist yet.
    bool latest (float* dst, int n) const
    {
        const uint64_t w = write_.load (std::memory_order_acquire);
        if (w < (uint64_t) n) return false;
        for (int i = 0; i < n; ++i) dst[i] = buf_[(size_t) ((w - (uint64_t) n + (uint64_t) i) & (kSize - 1))];
        return true;
    }
    uint64_t written() const { return write_.load (std::memory_order_acquire); }
    static constexpr uint64_t kSize = 1 << 16;
private:
    std::vector<float> buf_;
    std::atomic<uint64_t> write_ { 0 };
};

struct Meters
{
    static constexpr int kHist = 512;        // history points, one every ~16 ms (about 8 seconds)
    SampleRing inRing, outRing;              // mono sums before the limiter and after it
    std::atomic<float> inPeakDb { -120 }, outPeakDb { -120 }, outTruePeakDb { -120 }; // outTruePeakDb is held until reset
    std::atomic<float> grDb { 0 };           // gain reduction now (all stages), positive dB
    std::atomic<float> bandGrDb[4];          // per-band reduction (multiband), positive dB
    std::atomic<float> duckDb[4];            // sidechain duck amount per band (all four the same when full band), positive dB
    std::atomic<float> keyDb { -120 };       // level of the filtered sidechain key
    std::atomic<int> lookIndex { 0 };
    std::atomic<float> momentary { -120 }, shortTerm { -120 }, integrated { -120 }; // LUFS
    std::atomic<float> autoGainDb { 0 };
    std::atomic<double> sampleRate { 48000.0 };
    std::atomic<int> latencySamples { 0 };
    std::atomic<int> oversampleIndex { 1 };
    std::atomic<bool> resetPeak { false }, resetIntegrated { false };
    // scrolling history (newest at hHead - 1)
    std::atomic<float> hIn[kHist], hOut[kHist], hGr[kHist];
    std::atomic<uint32_t> hHead { 0 };
    uint32_t id = 0;
    Meters()
    {
        for (auto& v : bandGrDb) v.store (0);
        for (auto& v : duckDb) v.store (0);
        for (int i = 0; i < kHist; ++i) { hIn[i].store (-120); hOut[i].store (-120); hGr[i].store (0); }
    }
    void pushHistory (float inDb, float outDb, float gr)
    {
        const uint32_t h = hHead.load (std::memory_order_relaxed);
        hIn[h % kHist].store (inDb, std::memory_order_relaxed);
        hOut[h % kHist].store (outDb, std::memory_order_relaxed);
        hGr[h % kHist].store (gr, std::memory_order_relaxed);
        hHead.store (h + 1, std::memory_order_release);
    }
};

class SharedRegistry
{
public:
    static SharedRegistry& instance() { static SharedRegistry r; return r; }
    std::shared_ptr<Meters> create()
    {
        std::lock_guard<std::mutex> lock (m_);
        auto s = std::make_shared<Meters>();
        s->id = ++counter_;
        map_[s->id] = s;
        return s;
    }
    std::shared_ptr<Meters> find (uint32_t id)
    {
        std::lock_guard<std::mutex> lock (m_);
        auto it = map_.find (id);
        return it == map_.end() ? nullptr : it->second.lock();
    }
    void purge()
    {
        std::lock_guard<std::mutex> lock (m_);
        for (auto it = map_.begin(); it != map_.end();) it = it->second.expired() ? map_.erase (it) : std::next (it);
    }
private:
    std::mutex m_;
    std::map<uint32_t, std::weak_ptr<Meters>> map_;
    uint32_t counter_ = 0;
};

}} // namespace liberty::lim
