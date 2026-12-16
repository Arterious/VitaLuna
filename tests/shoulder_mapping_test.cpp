#include "input.h"
#include <cassert>
using namespace vl;
int main() {
 // Exhaust all combinations, including simultaneous shoulder + rear input.
 for (unsigned n=0;n<16;n++) {
  PadState s; s.buttons=0x1000|0x40|0x80;
  if(n&1)s.buttons|=kL1;
  if(n&2)s.buttons|=kR1;
  s.leftTrigger=(n&4)?255:0; s.rightTrigger=(n&8)?255:0;
  s.lx=10;s.ly=200;s.rx=32000;s.ry=65534;
  assert(applyShoulderMapping(s,false)==s);
  auto t=applyShoulderMapping(s,true);
  assert(bool(t.buttons&kL1)==bool(n&4));
  assert(bool(t.buttons&kR1)==bool(n&8));
  assert(t.leftTrigger==((n&1)?255:0));
  assert(t.rightTrigger==((n&2)?255:0));
  assert((t.buttons&~(kL1|kR1))==(s.buttons&~(kL1|kR1)));
  assert(t.lx==s.lx&&t.ly==s.ly&&t.rx==s.rx&&t.ry==s.ry);
  assert(applyShoulderMapping(t,true)==s);
 }
 assert(applyShoulderMapping(PadState{},true)==PadState{});
}
