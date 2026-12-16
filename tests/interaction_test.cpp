#include "interaction.h"
#include <cassert>
int main() {
 using namespace vl;
 assert(requiredH264Level(960,544,30,31)==31);
 assert(requiredH264Level(960,544,60,31)==32);
 assert(requiredH264Level(1280,720,60,31)==32);
 assert(requiredH264Level(960,544,60,42)==42);
 assert(normalServerEnd(129)&&normalServerEnd(0)&&!normalServerEnd(2));
 uint16_t text[]={'A',' ',0x00E9,0xD83D,0xDE00,0xD800,'B',0};
 auto keys=keyboardKeys(text,8);assert(keys.size()==5&&keys[0]=="A"&&keys[1]==" "&&keys[2]=="\xC3\xA9"&&keys[3]=="\xF0\x9F\x98\x80"&&keys[4]=="B");
 for(bool down:{true,false}) {
  auto msg=encodeKeyEvent("A",down,1234); ProtoReader outer(msg.data(),msg.size()); ProtoField f; assert(outer.next(f)&&f.number==(down?100:101)&&f.wireType==2);
  ProtoReader event(f.data,f.len); assert(event.next(f)&&f.number==1&&f.len==1&&*f.data=='A');assert(event.next(f)&&f.number==8);
  ProtoReader timing(f.data,f.len); assert(timing.next(f)&&f.number==1&&f.value==1234);assert(timing.next(f)&&f.number==3&&f.value==2);if(!down)assert(timing.next(f)&&f.number==4&&f.value==1);assert(timing.next(f)&&f.number==8&&f.value==1234);
 }
}
