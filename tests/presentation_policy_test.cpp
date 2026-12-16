#include "presentation_policy.h"
#include <cassert>
using namespace vl;
int main(){
 uint32_t s[3]={1,2,3};uint64_t t[3]={10000,20000,30000};
 assert(presentationSurface(2,-1,1,s,t,33000,60,false)==1);
 assert(presentationSurface(2,-1,1,s,t,46000,60,false)==2);
 assert(presentationSurface(2,-1,2,s,t,33000,60,false)==2);
 assert(presentationSurface(2,-1,1,s,t,33000,30,false)==2);
 assert(presentationSurface(2,-1,1,s,t,33000,60,true)==2);
 assert(presentationSurface(2,-1,0,s,t,33000,60,false)==2);
 assert(presentationSurface(-1,-1,0,s,t,33000,60,false)==-1);
 for(int front=-1;front<3;++front)for(int pin=-1;pin<3;++pin){int w=writableSurface(front,pin,s);assert(w>=0&&w<3&&w!=front&&w!=pin);}
 assert(writableSurface(2,-1,s)==0);
 assert(presentationSurface(2,-1,1,s,t,33000,60,false,1)==2);
 assert(presentationSurface(2,-1,1,s,t,33000,60,false,2)==2);
 assert(presentationSurface(2,-1,1,s,t,33000,60,false,3)==2);
 assert(presentationSurface(2,-1,1,s,t,33000,60,false,99)==1);
 t[1]=26000;assert(presentationSurface(2,-1,1,s,t,33000,60,false,1)==1);
 assert(presentationSurface(2,1,1,s,t,33000,60,false,1)==2);
 assert(presentationSurface(2,-1,1,s,t,39000,60,false,1)==2);
 assert(earlySubmit(3,true,false)&&!earlySubmit(3,true,true)&&!earlySubmit(3,false,false)&&!earlySubmit(2,true,false));
 t[1]=20000;
 assert(presentationSurface(2,-1,1,s,t,33000,60,false,4)==1);
 assert(presentationSurface(2,-1,1,s,t,33000,60,false,5)==1);
 assert(presentationSurface(2,-1,0,s,t,33000,60,false,5)==2);
 assert(presentationSurface(2,-1,1,s,t,46000,60,false,4)==2);
 assert(pacedMode(4)&&pacedMode(5)&&!pacedMode(0));
 DisplayPhase phase;phase.observe(100,100000);assert(!phase.delay(100,100500,true));
 for(int i=1;i<=4;++i)phase.observe(100+i,100000+16683*i);
 assert(phase.delay(104,100000+16683*4+500,true)==3500);
 assert(!phase.delay(105,100000+16683*4+500,true));
 assert(!phase.delay(104,100000+16683*4+2500,true));
 assert(!phase.delay(104,100000+16683*4+500,false));
 phase.observe(106,100000+16683*6);assert(phase.missed==1&&phase.cooldown==60&&!phase.delay(106,200500,true));
 for(int i=1;i<=60;++i)phase.observe(106+i,100000+16683*(6+i));
 assert(phase.cooldown==0&&phase.delay(166,100000+16683*66,true)==4000);
 phase.reset();assert(!phase.delay(166,100000+16683*66,true));
 // Producer reservation prevents renderer reading a surface being decoded.
 s[1]=0;t[1]=0;assert(presentationSurface(2,-1,1,s,t,33000,60,false)==2);
 // Burst then a quiet refresh: bounded predecessor keeps both pictures visible.
 s[0]=4;t[0]=40000;s[1]=5;t[1]=49000;s[2]=3;t[2]=30000;
 int f=presentationSurface(1,-1,3,s,t,50000,60,false);assert(f==0);
 f=presentationSurface(1,-1,4,s,t,66700,60,false);assert(f==1);
}
