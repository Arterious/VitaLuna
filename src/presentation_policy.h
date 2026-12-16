#pragma once
#include <cstdint>
namespace vl {
inline const char* presentationName(int mode){switch(mode){case 1:return "Adaptive";case 2:return "Latest frame";case 3:return "Early submit (experimental)";case 4:return "Paced";case 5:return "Paced + native wake";default:return "Balanced";}}
inline bool earlySubmit(int mode,bool streaming,bool dialog){return mode==3&&streaming&&!dialog;}

inline bool pacedMode(int mode){return mode==4||mode==5;}
// A post-swap timestamp is an observation, not the actual vblank edge. Trust
// it only after consecutive single-refresh, roughly 60 Hz observations.
struct DisplayPhase {
 int previous=-1; uint64_t observed=0; unsigned stable=0,cooldown=0;
 unsigned missed=0,repeated=0,observations=0;
 void reset(){*this=DisplayPhase{};}
 void observe(int count,uint64_t now){
  if(count<0){previous=-1;stable=0;return;}
  if(previous>=0 && now>=observed){
   const uint32_t delta=uint32_t(count)-uint32_t(previous);const auto dt=now-observed;
   ++observations;
   if(delta==1 && dt>=14000 && dt<=20000){if(stable<8)++stable;if(cooldown)--cooldown;}
   else {stable=0;if(delta>1 && delta<120){missed+=delta-1;cooldown=60;}else if(delta==0){++repeated;cooldown=60;}else cooldown=60;}
  }
  previous=count;observed=now;
 }
 unsigned delay(int count,uint64_t now,bool enabled) const {
  if(!enabled||stable<3||cooldown||count<0||count!=previous||now<observed||now-observed>2000)return 0;
  return unsigned(4000-(now-observed));
 }
};
// Select a fresh predecessor when two decoded frames arrive in one refresh.
// Never wait for a frame or hold a picture more than ~one refresh beyond latest.
inline int presentationSurface(int latest,int rendering,uint32_t shown,const uint32_t (&seq)[3],const uint64_t (&ready)[3],uint64_t now,int fps,bool recovering,int mode=0) {
 if(mode==2||mode==3)return latest;
 if(latest<0 || fps<60 || recovering || !shown) return latest;
 int chosen=latest;
 for(int i=0;i<3;++i){
  if(i==latest||i==rendering||seq[i]<=shown||seq[i]>=seq[chosen])continue;
  if(seq[latest]-seq[i]!=1 || now<ready[i] || now-ready[i]>25000)continue;
  // Paced modes preserve the next contiguous frame across arrival bursts.
  // If a discontinuity already forces a skip, prefer freshness over extra age.
  if(pacedMode(mode) && seq[i]!=shown+1 && now-ready[i]>16667)continue;
  if(mode==1 && (now-ready[i]>12000 || ready[latest]<ready[i] || ready[latest]-ready[i]>8000))continue;
  chosen=i;
 }
 return chosen;
}
// The producer must invalidate a reserved surface under the same lock as acquisition.
inline int writableSurface(int latest,int rendering,const uint32_t (&seq)[3]){
 int best=-1;for(int i=0;i<3;++i)if(i!=latest&&i!=rendering&&(best<0||seq[i]<seq[best]))best=i;
 return best;
}
}
