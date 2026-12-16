#include "bitrate.h"
#include <cassert>
int main(){int h=0; int r=2000000; assert(vl::nextBitrate(r,1000000,4000000,3,0,h)==1500000); assert(vl::nextBitrate(1000000,1000000,4000000,0,1,h)==1000000); for(int i=0;i<2;++i) assert(vl::nextBitrate(r,1000000,4000000,0,0,h)==r); assert(vl::nextBitrate(r,1000000,4000000,0,0,h)==2200000); h=2; assert(vl::nextBitrate(3950000,1000000,4000000,0,0,h)==4000000);}
