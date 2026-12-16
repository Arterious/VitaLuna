#include "strict_h264.h"
#include "proto.h"
#include "catalogue.h"
#include "http.h"
#include <cassert>
#include <cstdint>
#include <string>
int sceKernelGetRandomNumber(void*,size_t){return -1;}
uint64_t sceKernelGetProcessTimeWide(){return 1000;}
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data,size_t size){
 if(!size || size>65536)return 0;
 vl::ProtoReader reader(data,size);vl::ProtoField field;size_t count=0;
 while(reader.next(field)){assert(++count<=size);assert(field.number&&field.number<=0x1fffffff);if(field.wireType==2)assert(field.len<=size);}
 vl::StrictH264 r;uint64_t now=1000;size_t offset=0;
 while(offset<size){size_t n=std::min(size-offset,size_t(1+data[offset])*4);for(auto &e:r.receive(data+offset,n,now)){assert(e.data.size()<=2*1024*1024);}offset+=n;now+=5000;}
 std::string s(reinterpret_cast<const char*>(data),size);vl::artworkUrlAllowed(s);vl::isTrustedAmazonUrl(s);
 vl::httpPolicyAllows("POST","https://api.amazon.co.uk/auth/token",{{s,"x"}},true);
 return 0;
}
