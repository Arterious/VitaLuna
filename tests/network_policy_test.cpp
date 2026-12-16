#include "network_policy.h"
#include <cassert>
int main(){
 using namespace vl;
 RatePolicy p; const int min=1000000,max=4000000,rate=2000000;
 RateSample s{0,0,0,90,90,40,true};
 for(int i=0;i<3;++i)assert(p.update(rate,min,max,s)==rate);
 assert(p.update(rate,min,max,s)==2200000);
 s.losses=2;assert(p.update(rate,min,max,s)==1500000);
 s.losses=0;s.decoded=75;assert(p.update(rate,min,max,s)==1500000);
 s.decoded=90;s.rtt=160;assert(p.update(rate,min,max,s)==1500000);
 s.rttFresh=false;for(int i=0;i<10;++i)assert(p.update(rate,min,max,s)==rate);
 s.rttFresh=true;s.rtt=40;s.errors=1;assert(p.update(min,min,max,s)==min);
 s.errors=0;s.received=0;s.decoded=0;for(int i=0;i<10;++i)assert(p.update(rate,min,max,s)==rate);
 // Recovery drops are not congestion; real network evidence still matters.
 s={100,0,0,180,0,40,true,true};
 for(int i=0;i<10;++i)assert(p.update(rate,min,max,s)==rate);
 s.losses=2;assert(p.update(rate,min,max,s)==1500000);
 s.losses=0;s.rtt=200;assert(p.update(rate,min,max,s)==1500000);
 assert(canRelaunch(true,false,EndKind::Transport));
 assert(!canRelaunch(true,true,EndKind::Transport));
 assert(!canRelaunch(false,false,EndKind::Transport));
 assert(!canRelaunch(true,false,EndKind::Normal));
 assert(!canRelaunch(true,false,EndKind::Server));
 assert(!canRelaunch(true,false,EndKind::Unknown));
 PadDelivery d;assert(d.due(0,false));d.accepted(1000,true);
 assert(!d.due(10000,false));assert(d.due(10000,true));assert(d.due(17000,false));
 d.accepted(17000,false);assert(d.due(33000,false));d.accepted(33000,false);
 assert(!d.due(49000,false));assert(d.due(83000,false));
 // A rejected send does not advance the scheduler. A reconnect forces a fresh state.
 assert(d.due(83000,false));d.reset();assert(d.due(83001,false));
}
