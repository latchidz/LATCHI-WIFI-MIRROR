#include "../common/display.hpp"
#include <cassert>
#include <random>
#include <iostream>
using namespace lwm;
int main(){
    assert(!fullscreen_stretch(false,true)&&fullscreen_stretch(true,true)&&!fullscreen_stretch(true,false));
    for(const auto& dims:std::vector<std::array<int,4>>{{1920,1080,1080,2400},{2560,1440,2400,1080},{1366,768,1240,2772},{3840,2160,1920,1080},{1080,1920,2560,1440}}){
        const auto full=presentation_rect(dims[0],dims[1],dims[2],dims[3],true);
        assert(full.x==0&&full.y==0&&full.w==dims[0]&&full.h==dims[1]);
        uint16_t x=1,y=1;assert(normalize(full,0,0,x,y)&&x==0&&y==0);assert(normalize(full,full.w-1,full.h-1,x,y)&&x==65535&&y==65535);
        assert(!normalize(full,-1,0,x,y)&&!normalize(full,full.w,full.h-1,x,y));
        const auto keep=presentation_rect(dims[0],dims[1],dims[2],dims[3],false);const auto old=fit(dims[0],dims[1],dims[2],dims[3]);assert(keep.x==old.x&&keep.y==old.y&&keep.w==old.w&&keep.h==old.h);
    }
    assert(presentation_rect(0,1080,100,100,true).w==0&&presentation_rect(100,100,0,100,true).h==0);
    std::mt19937 rng(0x51e7c4);for(int i=0;i<10000;i++){
        int cw=320+int(rng()%7680),ch=240+int(rng()%4320),sw=2+int(rng()%4096),sh=2+int(rng()%4096);
        auto r=presentation_rect(cw,ch,sw,sh,true);assert(r.x==0&&r.y==0&&r.w==cw&&r.h==ch);uint16_t x=0,y=0;assert(normalize(r,cw-1,ch-1,x,y)&&x==65535&&y==65535);
        auto a=presentation_rect(cw,ch,sw,sh,fullscreen_stretch(false,true));auto b=fit(cw,ch,sw,sh);assert(a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h);
    }
    std::cout<<"PASS: fullscreen stretch covers every output pixel without crop; fit unchanged, edge input mapping and 10000 presentation cases\n";
}
