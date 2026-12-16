#include "image_quality.h"
#include <cassert>
int main(){using namespace vl;
 assert(expandVideoChannel(0)==0&&expandVideoChannel(16)==0&&expandVideoChannel(235)==255&&expandVideoChannel(255)==255);
 for(unsigned i=1;i<256;++i)assert(expandVideoChannel(i)>=expandVideoChannel(i-1));
 uint32_t data[6]={0x881080eb,0xff101010,0xdeadbeef,0x00101010,0xffebebeb,0x12345678};
 assert(expandVideoRgb(data,12,2,2));assert(data[0]==(0x880000ffu|(uint32_t(expandVideoChannel(128))<<8)));assert(data[1]==0xff000000&&data[2]==0xdeadbeef&&data[3]==0&&data[4]==0xffffffff&&data[5]==0x12345678);
 assert(!expandVideoRgb(data,4,2,2));assert(!expandVideoRgb(data,12,1281,2));assert(!expandVideoRgb(data,12,2,721));assert(!expandVideoRgb(nullptr,12,2,2));
 assert(nextQualityBitrate(4000000)==6000000&&nextQualityBitrate(6000000)==8000000&&nextQualityBitrate(8000000)==4000000);
 ImageQualityBudget b;assert(!b.observe(5100,60));assert(!b.observe(5100,60));assert(!b.observe(5000,60));assert(!b.observe(5100,60));assert(!b.observe(5100,60));assert(b.observe(5100,60));
 ImageQualityBudget c;assert(!c.observe(6000,30));assert(!c.observe(6000,30));assert(!c.observe(6000,30));
}
