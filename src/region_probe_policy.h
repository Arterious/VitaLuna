#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <thread>
#include <vector>
namespace vl {
constexpr size_t kRegionProbeWorkers=4;
constexpr unsigned kRegionProbeAttempts=2;
constexpr unsigned long long kRegionCacheUs=300000000ULL;
inline bool regionCacheFresh(unsigned long long now,unsigned long long measured){return measured&&now>=measured&&now-measured<kRegionCacheUs;}
// Bounded workers; independent result slots, no concurrent mutation of API state.
// Caller participates, so thread creation failure still leaves a working probe path.
template<class Probe> std::vector<int> probeRegions(size_t count,const std::atomic<bool>* cancel,Probe probe){
 std::vector<int> result(count,-1);
 std::atomic<size_t> next{0};
 auto run=[&]{
  while(!cancel||!cancel->load()){
   size_t i=next.fetch_add(1);if(i>=count)return;
   int best=-1;
   for(unsigned a=0;a<kRegionProbeAttempts && (!cancel||!cancel->load());++a){
    try {int ms=probe(i);if(ms>=0&&(best<0||ms<best))best=ms;}catch(...){}
   }
   result[i]=best;
  }
 };
 std::vector<std::thread> workers;
 size_t n=std::min(count,kRegionProbeWorkers);
 workers.reserve(n);
 for(size_t i=1;i<n;++i){try{workers.emplace_back(run);}catch(...){break;}}
 run();for(auto& t:workers)t.join();return result;
}
}
