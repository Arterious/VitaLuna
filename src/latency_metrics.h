#pragma once
#include <atomic>
#include <array>
#include <cstdint>
#include <cstddef>

namespace vl::latency {
inline constexpr std::array<uint32_t, 23> bounds{{0,25,50,100,200,350,500,750,1000,1500,2000,3000,4000,6000,8000,12000,16667,25000,33333,50000,100000,250000,1000000}};
enum class Metric : size_t { VideoCallback, VideoCallbackLock, VideoPush, VideoQueueLock, VideoQueue, VideoDecode, AvcCall, SurfaceAcquireLock, SurfaceAge, GpuWait, Swap, FrameInterval, AudioCallback, AudioLock, OpusDecode, AudioOutput, AudioBuffered, InputPoll, InputSend, InputSendLock, RtpHandler, RtpLock, RtpAssembly, InputLoopInterval, InputToAccept, InputSleepOvershoot, AudioOutputLock, SurfaceRelease, RenderSubmit, SurfaceReadyToAcquire, BeginScene, PhaseDelay, DecoderWake, Count };
inline constexpr std::array<const char*,static_cast<size_t>(Metric::Count)> names{{"video.callback","video.callback_lock","video.push","video.queue_lock","video.queue","video.decode","video.avc_call","video.surface_lock","video.ready_to_gpu_done","gpu.wait","display.swap_call","display.loop_interval","audio.callback","audio.lock","audio.opus_decode","audio.output_call","audio.buffered_estimate","input.poll","input.send_call","input.send_lock","rtp.handler","rtp.lock","rtp.assembly","input.loop_interval","input.poll_to_accept","input.sleep_overshoot","audio.output_lock","video.surface_release","render.submit","video.ready_to_acquire","render.begin_scene","display.phase_delay","video.decoder_wake"}};
constexpr size_t bins=bounds.size()+1;
struct Snapshot {
    std::array<uint32_t,bins> counts{};
    uint64_t total() const { uint64_t n=0; for(auto c:counts)n+=c; return n; }
    uint32_t percentile(unsigned p) const {
        const uint64_t n=total(); if(!n || p<1 || p>100)return UINT32_MAX;
        const uint64_t rank=(n*p+99)/100; uint64_t seen=0;
        for(size_t i=0;i<bins;++i){seen+=counts[i];if(seen>=rank)return i<bounds.size()?bounds[i]:UINT32_MAX;}
        return UINT32_MAX;
    }
};
struct alignas(64) Histogram {
    std::array<std::atomic<uint32_t>,bins> counts{};
    Histogram() noexcept { for(auto &c:counts)c.store(0,std::memory_order_relaxed); }
    void add(uint64_t us) noexcept {
        size_t lo=0,hi=bounds.size();while(lo<hi){const size_t mid=lo+(hi-lo)/2;if(us<=bounds[mid])hi=mid;else lo=mid+1;}
        counts[lo].fetch_add(1,std::memory_order_relaxed);
    }
    Snapshot drain() noexcept { Snapshot s;for(size_t i=0;i<bins;++i)s.counts[i]=counts[i].exchange(0,std::memory_order_relaxed);return s; }
};
inline std::array<Histogram,static_cast<size_t>(Metric::Count)> histograms{};
inline void record(Metric m,uint64_t us) noexcept { histograms[static_cast<size_t>(m)].add(us); }
inline uint64_t elapsed(uint64_t start,uint64_t end) noexcept { return end>=start?end-start:0; }
}
