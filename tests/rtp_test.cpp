#include "strict_h264.h"
#include <cassert>
using vl::StrictH264;
static StrictH264::Events send(StrictH264& a,uint16_t s,uint32_t ts,bool m,std::initializer_list<uint8_t> pl,uint64_t now){
 std::vector<uint8_t> p{0x80,uint8_t(96|(m?128:0)),uint8_t(s>>8),uint8_t(s),uint8_t(ts>>24),uint8_t(ts>>16),uint8_t(ts>>8),uint8_t(ts),0,0,0,1};p.insert(p.end(),pl);return a.receive(p.data(),p.size(),now);
}
int main(){
 {StrictH264 a;send(a,1,9,false,{0x7c,0x85,1},100);auto r=send(a,2,9,true,{0x7c,0x45,2},350);assert(r.size()==1&&r[0].assemblyUs==250);auto q=send(a,3,10,true,{0x65,1},400);assert(q.size()==1&&q[0].assemblyUs==0);}
 {StrictH264 a;send(a,1,1,true,{0x65,1},100);send(a,3,2,true,{0x7c,0x45,2},150);auto r=send(a,2,2,false,{0x7c,0x85,1},350);assert(r.size()==1&&r[0].assemblyUs==200); }
 {StrictH264 a;send(a,1,1,true,{0x65,1},100);send(a,3,3,true,{0x65,3},200);send(a,3,3,true,{0x65,3},300);assert(a.duplicatePending==1);auto r=send(a,2,2,true,{0x65,2},400);assert(r.size()==2&&a.rescued==1);assert(send(a,2,2,true,{0x65,2},500).empty());assert(a.duplicateConsumed==1&&a.late==1&&a.gaps==0);}
 {StrictH264 a;send(a,10,1,true,{0x65,1},100);send(a,12,2,true,{0x65,2},200);auto r=send(a,12,2,true,{0x65,2},20000);assert(a.duplicatePending==1&&a.gaps==1&&!r.empty()&&r[0].loss);send(a,11,2,true,{0x65,1},21000);assert(a.late==1&&a.duplicateConsumed==0);}

 {StrictH264 a;send(a,1,1,true,{0x65,1},100);unsigned t=1000;for(unsigned i=0;i<60;++i){send(a,3+i*2,2+i,true,{0x65,1},t);send(a,2+i*2,2+i,true,{0x65,1},t+100);t+=1000;}assert(a.graceUs>=8000&&a.graceUs<=30000);}

 {StrictH264 a;assert(send(a,65535,1,false,{0x7c,0x85,1},100).empty());assert(send(a,1,1,true,{0x7c,0x45,3},200).empty());auto r=send(a,0,1,false,{0x7c,5,2},300);assert(r.size()==1&&!r[0].loss&&(r[0].data==std::vector<uint8_t>{0,0,0,1,0x65,1,2,3}));assert(a.rescued==1);assert(send(a,0,1,false,{0x7c,5,2},400).empty());}
 {StrictH264 a;send(a,10,2,false,{0x7c,0x85,1},100);send(a,12,2,true,{0x7c,0x45,3},200);auto r=send(a,13,3,true,{0x65,7},20000);assert(r.size()==2&&r[0].loss&&!r[1].loss);assert(a.gaps==1);}
 {StrictH264 a;auto r=send(a,1,1,true,{0x7c,0x45,3},100);assert(r.size()==1&&r[0].loss);}
 {StrictH264 a;auto r=send(a,1,1,true,{24,0,3,0x67,1},100);assert(r.size()==1&&r[0].loss);}
 {StrictH264 a;auto r=send(a,1,1,true,{24,0,2,0x67,1,0,2,0x68,2},100);assert(r.size()==1&&!r[0].loss&&r[0].data.size()==12);}
 {StrictH264 a;send(a,1,1,false,{0x7c,0x85,1},100);auto r=send(a,2,2,true,{0x65,2},200);assert(r.size()==2&&r[0].loss&&!r[1].loss);}
 {StrictH264 a;auto r=send(a,1,1,true,{0x7c,0x85,1},100);assert(r.size()==1&&r[0].loss);}
}
