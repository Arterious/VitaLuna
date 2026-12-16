#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
namespace vl {
constexpr uint64_t videoBacklogLimitUs(int fps) { return fps >= 60 ? 100000 : 150000; }
inline bool videoBacklogExpired(uint64_t now, uint64_t arrival, int fps) {
 return now >= arrival && now-arrival >= videoBacklogLimitUs(fps);
}
// A brief decoder / scheduler stall must not destroy a valid reference chain.
// Soft bounds widen the queue temporarily; absolute time, count and byte caps remain.
constexpr uint64_t kVideoWarmupUs=2000000, kVideoWatchdogUs=1500000, kResetCooldownUs=2500000;
constexpr size_t kVideoQueueBytes=16*1024*1024;
inline bool videoWarmup(uint64_t now,uint64_t until) { return now<until; }
inline size_t videoQueueLimit(bool warm) { return warm?64:24; }
inline uint64_t videoQueueAgeLimit(int fps,bool warm) { return warm?1200000:(fps>=60?400000:600000); }
inline bool videoQueueExpired(uint64_t now,uint64_t arrival,int fps,bool warm) {
 return now>=arrival && now-arrival>=videoQueueAgeLimit(fps,warm);
}
inline bool videoQueuePressure(size_t count,uint64_t age,int fps) {
 return count>=8 || age>=videoBacklogLimitUs(fps);
}
class RecoveryTrial {
 uint64_t first=0,last=0; unsigned frames=0;
public:
 void interrupt(){first=last=0;frames=0;}
 bool output(uint64_t now,uint32_t queueUs,int fps){
  // A stale or isolated picture does not establish sustained playback.
  if(queueUs>videoBacklogLimitUs(fps)){interrupt();return false;}
  if(!frames || now<last || now-last>250000){first=now;frames=0;}
  last=now;++frames;
  return frames>=8 && now-first>=500000;
 }
};
inline bool mayResetVideo(uint64_t now,uint64_t last) { return !last || (now>=last&&now-last>=kResetCooldownUs); }
inline bool videoWatchdog(uint64_t now,uint64_t lastOutput,uint64_t trialStart,bool receiving) {
 const auto last=std::max(lastOutput,trialStart);
 return receiving && last && now>=last && now-last>=kVideoWatchdogUs;
}
inline uint64_t keyframeRetryUs(unsigned attempts) {return attempts<2?750000:attempts<5?1500000:2500000;}
class AudioBufferPolicy {
public:
 static constexpr size_t grain=512, initial=6*grain, minimum=4*grain, maximum=10*grain;
 size_t target() const { return mTarget; }
 void reset() { mTarget=initial; mHealthy=0; }
 void disruption() { mHealthy=0; }
 void underrun() { mTarget=std::min(maximum,mTarget+grain); disruption(); }
 void played() { if (++mHealthy >= 938) { mHealthy=0; mTarget=std::max(minimum,mTarget-grain); } }
 size_t overflowDrop(size_t fill,size_t incoming) const {
  return fill+incoming > 20*grain ? std::min(fill,fill+incoming-target()) : 0;
 }
 // Only trim accumulated excess, not ordinary packet jitter.
 size_t driftDrop(size_t fill) const { return fill > mTarget+2*grain ? 1 : 0; }
private:
 size_t mTarget=initial; unsigned mHealthy=0;
};
}
