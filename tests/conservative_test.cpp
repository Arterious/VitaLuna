#include "input.h"
#include "network_policy.h"
#include <cassert>
#include <limits>
using namespace vl;
static std::vector<uint8_t> reference(const PadState& s,uint64_t ts,uint32_t packet){
 ProtoWriter til;til.varint(1,ts);til.varint(3,4);til.varint(8,ts);
 ProtoWriter ev;ev.varint(2,packet);ev.varint(3,s.buttons);ev.varint(4,uint32_t(s.leftTrigger)*65534u/255u);ev.varint(5,uint32_t(s.rightTrigger)*65534u/255u);ev.varint(6,s.lx);ev.varint(7,s.ly);ev.varint(8,s.rx);ev.varint(9,s.ry);ev.message(12,til);ProtoWriter msg;msg.message(104,ev);return msg.data();
}
int main(){
 AxisTable axes;for(unsigned i=0;i<256;++i){assert(axes.get(i,false)==mapAxisReference(i,false));assert(axes.get(i,true)==mapAxisReference(i,true));}
 PadEncoder enc;const uint8_t* storage=nullptr;
 for(uint32_t i=1;i<=10000;++i){PadState s;s.buttons=i%2?0:~i;s.leftTrigger=i%256;s.rightTrigger=255-s.leftTrigger;s.lx=i*63;s.ly=~i;s.rx=i;s.ry=i%2?0:65534;uint64_t ts=i%2?i:std::numeric_limits<uint64_t>::max()-i;const auto& b=enc.encode(s,ts);assert(b==reference(s,ts,i));if(storage)assert(storage==b.data());else storage=b.data();}
 assert(inputPollSleepUs(100,100)==5000);assert(inputPollSleepUs(100,300)==4800);assert(inputPollSleepUs(100,1500)==4000);assert(inputPollSleepUs(100,99)==5000);
}
