#include "region_probe_policy.h"
#include <cassert>
#include <array>
#include <chrono>
#include <stdexcept>
using namespace vl;
int main(){
 std::atomic<bool> cancel{false};std::atomic<int> active{0},peak{0};std::array<std::atomic<int>,11> attempts{};
 auto result=probeRegions(11,&cancel,[&](size_t i){int a=++attempts[i];int n=++active;int p=peak;while(p<n&&!peak.compare_exchange_weak(p,n)){}std::this_thread::sleep_for(std::chrono::milliseconds(8));--active;return i==4?-1:int(i*10+3-a);});
 assert(peak>=2&&peak<=int(kRegionProbeWorkers));for(size_t i=0;i<11;++i){assert(attempts[i]==2);assert(result[i]==(i==4?-1:int(i*10+1)));}
 cancel=true;auto none=probeRegions(11,&cancel,[](size_t){assert(false);return 0;});for(int ms:none)assert(ms==-1);
 cancel=false;auto partial=probeRegions(11,&cancel,[&](size_t){cancel=true;return 7;});assert(std::count(partial.begin(),partial.end(),7)<=int(kRegionProbeWorkers));
 auto retry=probeRegions(1,nullptr,[](size_t)->int{throw std::runtime_error("probe failure");});assert(retry[0]==-1);
 assert(probeRegions(0,nullptr,[](size_t){return 1;}).empty());assert(regionCacheFresh(500,100));assert(!regionCacheFresh(500,0));assert(!regionCacheFresh(50,100));assert(!regionCacheFresh(kRegionCacheUs+100,100));
}
