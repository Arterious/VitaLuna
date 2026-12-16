#include "latency_metrics.h"
#include <cassert>
#include <thread>
#include <vector>
using namespace vl::latency;
int main(){
    Histogram h;assert(h.drain().total()==0);
    h.add(0);h.add(25);h.add(26);h.add(16667);h.add(1000001);
    auto s=h.drain();assert(s.total()==5);assert(s.percentile(50)==50);assert(s.percentile(80)==16667);assert(s.percentile(95)==UINT32_MAX);assert(h.drain().total()==0);
    assert(elapsed(10,8)==0);assert(elapsed(8,10)==2);
    std::atomic<unsigned> done{0};std::vector<std::thread> ts;
    for(unsigned j=0;j<4;j++)ts.emplace_back([&]{for(int i=0;i<25000;i++)h.add(100);done.fetch_add(1);});
    uint64_t total=0;while(done.load()!=4){total+=h.drain().total();std::this_thread::yield();}for(auto &t:ts)t.join();total+=h.drain().total();assert(total==100000);
    record(Metric::VideoQueue,1);assert(histograms[static_cast<size_t>(Metric::VideoQueue)].drain().total()==1);
}
