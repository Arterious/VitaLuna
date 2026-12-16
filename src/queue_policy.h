#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
namespace vl {
inline constexpr uint64_t kQueueTimeoutUs=30ULL*60*1000000;
inline bool queueExpired(uint64_t start,uint64_t now){return now>=start && now-start>=kQueueTimeoutUs;}
inline int queueRetryMs(int ms){return ms>0?std::clamp(ms,500,60000):1500;}
inline std::string queueMessage(int position,uint64_t start,uint64_t now){
 const auto sec=(now>=start?now-start:0)/1000000;
 char elapsed[32]; std::snprintf(elapsed,sizeof(elapsed),"%llu:%02llu",(unsigned long long)(sec/60),(unsigned long long)(sec%60));
 return (position>0?"Luna queue: position "+std::to_string(position):"Waiting for a Luna server")+" | "+elapsed;
}
}
