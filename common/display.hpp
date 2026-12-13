#pragma once
#include "protocol.hpp"
namespace lwm {
// Presentation only. No codec, transport, queue, pacing or phone-side changes.
inline Rect presentation_rect(int cw,int ch,int sourceW,int sourceH,bool stretch){
    if(cw<=0||ch<=0||sourceW<=0||sourceH<=0)return {};
    return stretch?Rect{0,0,cw,ch}:fit(cw,ch,sourceW,sourceH);
}
inline bool fullscreen_stretch(bool fullscreen,bool preference){return fullscreen&&preference;}
}
