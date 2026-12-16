#pragma once
#include "proto.h"
#include <cstdint>
#include <string>
#include <vector>
#include <utility>
namespace vl {
// At native resolution, 60 fps exceeds the Level 3.1 macroblock rate.
inline int requiredH264Level(int width, int height, int fps, int requested) {
 const int mb = ((width+15)/16)*((height+15)/16), rate=mb*fps;
 const int minimum = mb<=3600 && rate<=108000 ? 31 : mb<=5120 && rate<=216000 ? 32 : mb<=8192 && rate<=245760 ? 40 : 42;
 return requested<minimum?minimum:requested;
}
// Luna server termination reason 129 observed on normal in-game exit in v0.35.
inline bool normalServerEnd(uint64_t reason) { return reason==0 || reason==129; }
inline std::vector<uint8_t> encodeKeyEvent(const std::string &key, bool down, uint64_t timestamp) {
 ProtoWriter clock; clock.varint(1,timestamp); clock.varint(3,2); clock.varint(4,down?0:1); clock.varint(8,timestamp);
 ProtoWriter event; event.string(1,key); event.message(8,clock);
 ProtoWriter envelope; envelope.message(down?100:101,event); return envelope.data();
}
// Decode UTF-16 one code point at a time; no raw text is logged.
inline std::vector<std::string> keyboardKeys(const uint16_t *p, size_t n) {
 std::vector<std::string> out;
 for(size_t i=0;i<n && p[i];++i) {
  uint32_t c=p[i]; if(c>=0xD800&&c<=0xDBFF) { if(i+1>=n||p[i+1]<0xDC00||p[i+1]>0xDFFF) continue; c=0x10000+((c-0xD800)<<10)+(p[++i]-0xDC00); } else if(c>=0xDC00&&c<=0xDFFF) continue;
  if(c<32||c==127) continue;
  std::string s; if(c<0x80)s+=char(c);else if(c<0x800){s+=char(0xC0|(c>>6));s+=char(0x80|(c&63));}else if(c<0x10000){s+=char(0xE0|(c>>12));s+=char(0x80|((c>>6)&63));s+=char(0x80|(c&63));}else{s+=char(0xF0|(c>>18));s+=char(0x80|((c>>12)&63));s+=char(0x80|((c>>6)&63));s+=char(0x80|(c&63));} out.push_back(std::move(s));
 }
 return out;
}
}
