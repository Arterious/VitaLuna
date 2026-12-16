#pragma once
#include <cstdint>
namespace vl {
// 0=off, 1=right, 2=left. Screen and raw front touch coordinates differ by 2x.
inline bool validKeyboardBubble(int p){return p>=0&&p<=2;}
inline int keyboardBubbleX(int p){return p==2?30:930;}
constexpr int kKeyboardBubbleY=272;
inline bool keyboardBubbleHit(int p,int x,int y){
 if(p==0||!validKeyboardBubble(p)||x<0||x>=1920||y<0||y>=1088)return false;
 int dx=x-2*keyboardBubbleX(p),dy=y-2*kKeyboardBubbleY;
 return dx*dx+dy*dy<=54*54;
}
// Only a new single-finger contact inside the target can open the keyboard.
// Contacts starting during another modal or elsewhere cannot trigger by dragging.
class KeyboardBubbleGesture {
 bool down=false,captured=false;
public:
 bool update(bool anyTouch,bool singleHit,bool enabled){
  if(!anyTouch){down=false;captured=false;return false;}
  if(down)return false;
  down=true;captured=singleHit&&enabled;return captured;
 }
 bool consumesTouch()const{return captured;}
};
}
