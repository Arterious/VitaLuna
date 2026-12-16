#include "playback_policy.h"
#include <cassert>
int main() {
 using namespace vl;
 assert(!videoBacklogExpired(99999,0,60)); assert(videoBacklogExpired(100000,0,60));
 assert(!videoBacklogExpired(100000,0,30)); assert(videoBacklogExpired(150000,0,30));
 assert(!videoBacklogExpired(1,2,60));
 // A 500 ms reset must not immediately discard its queued reference chain.
 assert(videoQueueLimit(false)==24 && videoQueueLimit(true)==64);
 assert(videoQueueExpired(500000,0,60,false) && !videoQueueExpired(500000,0,60,true));
 assert(!videoQueueExpired(1000000,0,60,true) && videoQueueExpired(1200000,0,60,true));
 assert(videoQueuePressure(9,160000,60)&&!videoQueueExpired(160000,0,60,true));
 // Model the observed cycle: one picture followed 160ms later by a disruption.
 RecoveryTrial trial;
 for(unsigned i=0;i<50;++i){assert(!trial.output(1000000+i*750000,55,60));trial.interrupt();}
 for(unsigned i=0;i<30;++i)assert(!trial.output(40000000+i*16667,55,60));
 assert(trial.output(40500010,55,60));
 trial.interrupt();assert(!trial.output(41000000,200000,60));
 assert(!trial.output(41100000,55,60));assert(!trial.output(42000000,55,60));
 assert(mayResetVideo(1000000,0));
 for(uint64_t t=1500000;t<3500000;t+=500000)assert(!mayResetVideo(t,1000000));
 assert(mayResetVideo(3500000,1000000));
 assert(!videoWatchdog(4000000,1000000,0,false));
 assert(!videoWatchdog(2000000,1000000,1900000,true));
 assert(videoWatchdog(3400000,1000000,1900000,true));
 assert(keyframeRetryUs(0)==750000 && keyframeRetryUs(3)==1500000 && keyframeRetryUs(10)==2500000);
 AudioBufferPolicy p; assert(p.target()==3072);
 for(int i=0;i<20;++i) {p.underrun();} assert(p.target()==5120);
 for(int i=0;i<938*20;++i) {p.played();} assert(p.target()==2048);
 p.reset(); assert(p.target()==3072); assert(p.overflowDrop(3000,480)==0);
 assert(p.overflowDrop(10000,480)==7408); assert(p.overflowDrop(0,5760)==0);
 assert(p.driftDrop(4096)==0 && p.driftDrop(4097)==1);
 p.underrun(); for(int i=0;i<937;++i) {p.played();} p.disruption(); p.played(); assert(p.target()==3584);
}
