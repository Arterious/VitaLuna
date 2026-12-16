#pragma once
#include <cstddef>
#include <cstdint>
namespace vl {
constexpr uint8_t expandVideoChannel(unsigned v){return v<=16?0:v>=235?255:static_cast<uint8_t>(((v-16)*255+109)/219);}
inline bool expandVideoRgb(void *data,size_t stride,int w,int h){
 if(!data||(reinterpret_cast<uintptr_t>(data)&3)||(stride&3)||w<=0||w>1280||h<=0||h>720||stride<size_t(w)*4||stride>1280*4)return false;
 uint32_t lut[256];for(unsigned i=0;i<256;++i)lut[i]=expandVideoChannel(i);
 auto *base=static_cast<uint8_t*>(data);
 for(int y=0;y<h;++y){auto *row=reinterpret_cast<uint32_t*>(base+size_t(y)*stride);for(int x=0;x<w;++x){const uint32_t p=row[x];row[x]=(p&0xff000000u)|lut[p&255u]|(lut[(p>>8)&255u]<<8)|(lut[(p>>16)&255u]<<16);}}
 return true;
}
inline int nextQualityBitrate(int current){return current<6000000?6000000:current<8000000?8000000:4000000;}
class ImageQualityBudget {unsigned slow=0;public:bool observe(uint64_t elapsed,int fps){if(elapsed>(fps>=60?5000u:10000u))++slow;else slow=0;return slow>=3;}};
}
