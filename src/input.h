#pragma once

#include <cstdint>
#include <vector>

#include "config.h"
#include "proto.h"
#include <array>
#include <algorithm>
#include <cmath>

namespace vl {

struct PadState {
	uint32_t buttons = 0;
	uint8_t leftTrigger = 0;
	uint8_t rightTrigger = 0;
	uint32_t lx = 32767, ly = 32767, rx = 32767, ry = 32767;
	bool operator==(const PadState &o) const {
		return buttons == o.buttons && leftTrigger == o.leftTrigger && rightTrigger == o.rightTrigger && lx == o.lx &&
		       ly == o.ly && rx == o.rx && ry == o.ry;
	}
	bool operator!=(const PadState &o) const { return !(*this == o); }
};

// Local mapping only; existing Luna wire bits and controller metadata.
inline constexpr uint32_t kL1 = 0x0100, kR1 = 0x0200;
inline PadState applyShoulderMapping(PadState s, bool shooter) {
 if (!shooter) return s;
 const bool physicalL = (s.buttons & kL1) != 0;
 const bool physicalR = (s.buttons & kR1) != 0;
 s.buttons &= ~(kL1 | kR1);
 if (s.leftTrigger) s.buttons |= kL1;
 if (s.rightTrigger) s.buttons |= kR1;
 s.leftTrigger = physicalL ? 255 : 0;
 s.rightTrigger = physicalR ? 255 : 0;
 return s;
}

// Original axis transform, cached once for each possible hardware sample.
inline uint32_t mapAxisReference(uint8_t raw,bool invert){
 float v=(int(raw)-128)/127.0f;
 if(v>1.0f)v=1.0f;
 if(v< -1.0f)v=-1.0f;
 const float dead=0.12f;
 if(std::fabs(v)<dead)v=0.0f;
 else v=(v>0?v-dead:v+dead)/(1.0f-dead);
 if(invert)v=-v;
 int value=int(std::lround(32767.0f*v))+32767;
 return uint32_t(std::min(std::max(value,0),65534));
}
class AxisTable {
 std::array<uint32_t,256> normal{},inverted{};
public:
 AxisTable(){for(unsigned i=0;i<256;++i){normal[i]=mapAxisReference(uint8_t(i),false);inverted[i]=mapAxisReference(uint8_t(i),true);}}
 uint32_t get(uint8_t raw,bool invert)const noexcept{return invert?inverted[raw]:normal[raw];}
};
// Single input-worker owner. Returned bytes remain valid until next encode.
class PadEncoder {
 ProtoWriter til,ev,msg;
 uint32_t packet=0;
public:
 PadEncoder(){til.reserve(32);ev.reserve(96);msg.reserve(104);}
 const std::vector<uint8_t>& encode(const PadState& s,uint64_t timestampMs){
  til.reset();ev.reset();msg.reset();
  til.varint(1,timestampMs);til.varint(3,4);til.varint(8,timestampMs);
  ev.varint(2,++packet);ev.varint(3,s.buttons);
  ev.varint(4,uint32_t(s.leftTrigger)*65534u/255u);ev.varint(5,uint32_t(s.rightTrigger)*65534u/255u);
  ev.varint(6,s.lx);ev.varint(7,s.ly);ev.varint(8,s.rx);ev.varint(9,s.ry);ev.message(12,til);
  msg.message(104,ev);return msg.data();
 }
};
class GamepadInput {
public:
	explicit GamepadInput(const Config &cfg) : mCfg(cfg) {}
	void init();
	PadState read(uint32_t &rawButtons, bool shooter);
	const std::vector<uint8_t>& encode(const PadState &s, uint64_t timestampMs){return mEncoder.encode(s,timestampMs);}

private:
	const Config &mCfg;
	AxisTable mAxes;
 PadEncoder mEncoder;
};

}
