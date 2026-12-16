#include "log.h"
#include <atomic>
#include <cassert>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>
#include <cstdint>
#include <string>
uint64_t sceKernelGetProcessTimeWide(){static std::atomic<uint64_t> t{1};return t.fetch_add(1);}
int main(int argc,char **argv){assert(argc==2);vl::logInit(argv[1]);
 std::vector<std::thread> writers;for(int i=0;i<4;++i)writers.emplace_back([i]{for(int j=0;j<20;++j)vl::logf("writer-%d-record-%d",i,j);});
 for(auto &t:writers)t.join();
 vl::logShutdown();
 {std::ifstream f(argv[1]);std::string s{std::istreambuf_iterator<char>(f),{}};for(int i=0;i<4;++i)for(int j=0;j<20;++j)assert(s.find("writer-"+std::to_string(i)+"-record-"+std::to_string(j)+"\n")!=std::string::npos);}
 vl::logInit(argv[1]);for(int i=0;i<20000;++i)vl::logf("bounded stress %d",i);vl::logShutdown();
 vl::logInit(argv[1]);vl::logBlock("redacted", "SECRET_SENTINEL");vl::logShutdown();
 {std::ifstream f(argv[1]);std::string s{std::istreambuf_iterator<char>(f),{}};assert(s.find("SECRET_SENTINEL")==std::string::npos);assert(s.find("payload omitted")!=std::string::npos);assert(s.find("bounded stress")==std::string::npos);}
}
