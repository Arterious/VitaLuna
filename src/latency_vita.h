#pragma once
#include "latency_metrics.h"
#include "log.h"
#if defined(VL_VITA_TARGET)
#include <psp2/kernel/processmgr.h>
#else
#include <chrono>
#endif

namespace vl::latency {
inline uint64_t now() noexcept {
#if defined(VL_VITA_TARGET)
    return sceKernelGetProcessTimeWide();
#else
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
#endif
}
struct Scope {
    Metric metric; uint64_t start;
    explicit Scope(Metric m) noexcept : metric(m),start(now()) {}
    ~Scope(){record(metric,elapsed(start,now()));}
    Scope(const Scope&)=delete; Scope& operator=(const Scope&)=delete;
};
inline void report() {
    for(size_t i=0;i<histograms.size();++i){
        auto s=histograms[i].drain();if(!s.total())continue;
        LOG("Latency %s n=%llu p50-upper-us=%u p95-upper-us=%u p99-upper-us=%u max-upper-us=%u",names[i],(unsigned long long)s.total(),s.percentile(50),s.percentile(95),s.percentile(99),s.percentile(100));
    }
}
}
#define VL_LAT_CAT2(a,b) a##b
#define VL_LAT_CAT(a,b) VL_LAT_CAT2(a,b)
#define VL_LAT_SCOPE(m) ::vl::latency::Scope VL_LAT_CAT(vlLatencyScope_,__LINE__)(::vl::latency::Metric::m)
#define VL_LAT_RECORD(m,v) ::vl::latency::record(::vl::latency::Metric::m,(v))
#define VL_LAT_NOW() ::vl::latency::now()
#define VL_LAT_ELAPSED(a,b) ::vl::latency::elapsed((a),(b))
