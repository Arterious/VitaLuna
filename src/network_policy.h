#pragma once
#include <algorithm>
#include <cstdint>
#include <cstddef>
namespace vl {
// Counts are deltas within a single measurement interval, not cumulative totals.
struct RateSample { uint32_t drops=0, errors=0, losses=0, received=0, decoded=0; int64_t rtt=-1; bool rttFresh=false; bool recovering=false; };
class RatePolicy {
 int healthy=0; int64_t baseline=-1;
public:
 int update(int rate,int minimum,int maximum,const RateSample &s) {
  if(s.rttFresh && s.rtt>=0 && s.rtt<=2000) baseline=baseline<0?s.rtt:std::min(baseline,s.rtt);
  const bool highRtt=s.rttFresh && baseline>=0 && s.rtt>=baseline+80 && s.rtt>=baseline*2;
  const bool behind=s.received>=30 && uint64_t(s.decoded)*100 < uint64_t(s.received)*90;
  if(s.recovering) { healthy=0; return (s.losses>=2 || highRtt)?std::max(minimum,rate*3/4):rate; }
  if(s.errors || s.drops>=3 || s.losses>=2 || behind || highRtt) { healthy=0; return std::max(minimum,rate*3/4); }
  if(s.drops || s.losses || s.received<30 || uint64_t(s.decoded)*100<uint64_t(s.received)*97 || !s.rttFresh) { healthy=0; return rate; }
  if(++healthy<4) return rate;
  healthy=0; return std::min(maximum,rate+std::max(100000,rate/10));
 }
 void reset(){healthy=0;baseline=-1;}
};
enum class EndKind { Unknown, Normal, Transport, Server };
inline bool canRelaunch(bool enabled, bool alreadyTried, EndKind kind) { return enabled && !alreadyTried && kind==EndKind::Transport; }
constexpr uint64_t kRecoveryWindowUs=15000000ULL;
constexpr uint64_t kRelaunchWaitUs=30000000ULL;
constexpr std::size_t kMaxInputBuffered=2048;
// Account for small loop overhead without catch-up bursts. Under heavy work,
// still yield at least 4 ms rather than competing with media workers.
inline uint64_t inputPollSleepUs(uint64_t start,uint64_t now){
 const auto spent=now>=start?now-start:0;
 return 5000-std::min<uint64_t>(1000,spent);
}
// Latest state wins under congestion; repeat digital transitions to reduce lost releases.
class PadDelivery {
 uint64_t last=0; unsigned repeats=0; bool initialized=false;
public:
 bool due(uint64_t now,bool changed) const {return !initialized || changed || now-last >= (repeats?16000ULL:50000ULL);}
 void accepted(uint64_t now,bool digitalChanged){last=now;initialized=true;if(digitalChanged)repeats=2;else if(repeats)--repeats;}
 void reset(){last=0;repeats=0;initialized=false;}
};
}
