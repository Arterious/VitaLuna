#include "keyboard_bubble.h"
#include <cassert>
int main(){using namespace vl;
 assert(keyboardBubbleHit(1,1860,544)&&keyboardBubbleHit(2,60,544));
 assert(!keyboardBubbleHit(0,1860,544)&&!keyboardBubbleHit(2,1860,544)&&!keyboardBubbleHit(1,1860,100)&&!keyboardBubbleHit(1,1920,544));
 assert(!keyboardBubbleHit(1,1800,544)&&keyboardBubbleHit(1,1808,544));
 KeyboardBubbleGesture g;
 assert(g.update(true,true,true)&&g.consumesTouch());
 assert(!g.update(true,true,true)&&g.consumesTouch());
 assert(!g.update(false,false,true)&&!g.consumesTouch());
 assert(!g.update(true,false,true));assert(!g.update(true,true,true));
 g.update(false,false,true);assert(!g.update(true,true,false));assert(!g.update(true,true,true));
 g.update(false,false,true);assert(g.update(true,true,true));
}
