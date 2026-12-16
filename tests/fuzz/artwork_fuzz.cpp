#include "artwork_decode.h"
#include <cassert>
#include <cstdint>
#include <cstdlib>
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data,size_t size){unsigned w=0,h=0;auto p=vl_decode_artwork(data,size,&w,&h);if(p){assert(w&&h&&w<=1024&&h<=1024);free(p);}return 0;}
