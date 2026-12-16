#pragma once
#include <algorithm>
#include <array>
#include <limits>
#include <cstdint>
#include <cstddef>
#include <map>
#include <vector>

namespace vl {
// RTP/H264 access-unit assembly. All methods are called on the receiving handler's lock.
// Hold gaps briefly, then discard the damaged AU, never submit a partial FU-A.
class StrictH264 {
public:
 struct Event { bool loss=false; uint32_t timestamp=0; std::vector<uint8_t> data; uint64_t assemblyUs=0; };
 using Events=std::vector<Event>;
 uint32_t gaps=0, malformed=0, late=0, rescued=0, duplicatePending=0, duplicateConsumed=0;
 unsigned graceUs=12000;
 Events receive(const uint8_t* p, size_t n, uint64_t now) {
  Events out;
  if (!p || n<12 || (p[0]>>6)!=2 || (p[1]&127)!=96) { ++malformed; return out; }
  size_t h=12+4*(p[0]&15), end=n;
  if(h>n) { ++malformed; return out; }
  if(p[0]&16) { if(n-h<4) { ++malformed; return out; } size_t e=4+4*size_t((p[h+2]<<8)|p[h+3]); if(e>n-h) { ++malformed; return out; } h+=e; }
  if(p[0]&32) { size_t pad=p[n-1]; if(!pad || pad>n-h) { ++malformed; return out; } end-=pad; }
  if(h>=end || end-h>65535) { ++malformed; return out; }
  uint16_t seq=uint16_t((p[2]<<8)|p[3]);
  uint32_t ts=(uint32_t(p[4])<<24)|(uint32_t(p[5])<<16)|(uint32_t(p[6])<<8)|p[7];
  if(!started) { started=true; highest=next=seq; }
  int64_t ext=highest+int16_t(uint16_t(seq-uint16_t(highest)));
  if(ext<next) { ++late; if(consumed[static_cast<uint64_t>(ext)%consumed.size()]==ext)++duplicateConsumed; return out; }
  
  if(ext>highest) highest=ext;
  if(ext-next>4096) { pending.clear(); next=ext; gapSince=0; lose(out); discard=true; }
  // Common in-order case: consume directly while the caller owns the packet.
  // Gap and reorder cases retain the original owning map and grace policy.
  if(ext==next && pending.empty() && !gapSince){
   consume(ts,bool(p[1]&128),p+h,end-h,now,out,now);
   consumed[static_cast<uint64_t>(next)%consumed.size()]=next;++next;
   return out;
  }
  if(pending.find(ext)!=pending.end())++duplicatePending;
  else pending.emplace(ext,Packet{ts,bool(p[1]&128),{p+h,p+end},now});
  while(!pending.empty()) {
   auto it=pending.begin();
   if(it->first!=next) {
    if(!gapSince) gapSince=now?now:1;
    if(now<gapSince || (now-gapSince<graceUs && pending.size()<128)) break;
    ++gaps; graceUs=std::min(30000u,graceUs+4000); lose(out); discard=true;
    next=it->first; gapSince=0;
   } else if(gapSince) {
    ++rescued; unsigned delay=unsigned(std::min<uint64_t>(30000,now>=gapSince?now-gapSince:0));
    graceUs=std::clamp((graceUs*7+std::min(30000u,std::max(8000u,delay+4000u)))/8,8000u,30000u); gapSince=0;
   }
   consume(it->second.ts,it->second.marker,it->second.bytes.data(),it->second.bytes.size(),it->second.arrival,out,now); consumed[static_cast<uint64_t>(next)%consumed.size()]=next; pending.erase(it); ++next;
  }
  return out;
 }
private:
 struct Packet { uint32_t ts; bool marker; std::vector<uint8_t> bytes; uint64_t arrival; };
 static constexpr size_t MaxAu=2*1024*1024;
 std::map<int64_t,Packet> pending;
 std::array<int64_t,128> consumed=[](){std::array<int64_t,128> a{};a.fill(std::numeric_limits<int64_t>::min());return a;}();
 bool started=false, active=false, discard=false, fu=false;
 int64_t next=0,highest=0; uint64_t gapSince=0;
 uint32_t timestamp=0; uint8_t fuHeader=0; uint64_t firstArrival=0;
 std::vector<uint8_t> au;
 void lose(Events& out) { au.clear(); active=false; fu=false; if(out.empty()||!out.back().loss) out.push_back(Event{true,0,{}}); }
 bool append(const uint8_t* p,size_t n,bool start) {
  if(n+(start?4:0)>MaxAu-au.size()) return false;
  if(start) au.insert(au.end(),{0,0,0,1});
  au.insert(au.end(),p,p+n); return true;
 }
 void consume(uint32_t ts,bool marker,const uint8_t* d,size_t n,uint64_t arrival,Events& out,uint64_t now) {
  if(discard) { if(marker) discard=false; return; }
  if(active && timestamp!=ts) { ++malformed; lose(out); }
  if(!active) { active=true; timestamp=ts; firstArrival=arrival; }
  else firstArrival=std::min(firstArrival,arrival);
  unsigned t=d[0]&31;
  bool ok=!(d[0]&128);
  if(ok && t>=1 && t<=23) ok=!fu && append(d,n,true);
  else if(ok && t==24) {
   ok=!fu && n>=4; size_t i=1;
   while(ok && i<n) { if(n-i<2) {ok=false;break;} size_t k=(d[i]<<8)|d[i+1]; i+=2;
    if(!k || k>n-i || (d[i]&128) || !(d[i]&31) || (d[i]&31)>=24) {ok=false;break;}
    ok=append(d+i,k,true); i+=k;
   }
  } else if(ok && t==28 && n>=3) {
   bool s=d[1]&128,e=d[1]&64; unsigned nt=d[1]&31; uint8_t hdr=(d[0]&0xe0)|nt;
   ok=nt>0 && nt<24 && !(d[1]&32) && !(s&&e);
   if(ok && s) { ok=!fu && append(&hdr,1,true); fu=true; fuHeader=hdr; }
   else if(ok) ok=fu && hdr==fuHeader;
   if(ok) ok=append(d+2,n-2,false);
   if(e) fu=false;
  } else ok=false;
  if(!ok || (marker && fu)) { ++malformed; lose(out); discard=!marker; return; }
  if(marker) { if(!au.empty()) out.push_back(Event{false,timestamp,std::move(au),now>=firstArrival?now-firstArrival:0}); au.clear(); active=false; }
 }
};
}
