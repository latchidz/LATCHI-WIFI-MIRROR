#pragma once
#include "platform.hpp"
#include <utility>

namespace lwm::ui {
constexpr COLORREF Background=RGB(8,14,24),Card=RGB(15,26,41),Inset=RGB(9,19,32);
constexpr COLORREF Border=RGB(35,53,73),Text=RGB(237,245,255),Muted=RGB(139,160,185),Dim=RGB(88,113,141);
constexpr COLORREF Accent=RGB(66,225,185),AccentInk=RGB(7,38,32),Amber=RGB(244,190,101);
inline RECT rect(int x,int y,int w,int h){return {LONG(x),LONG(y),LONG(x+w),LONG(y+h)};}
inline void fill(HDC dc,const RECT& r,COLORREF color){SetDCBrushColor(dc,color);FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));}
inline void rounded(HDC dc,const RECT& r,int radius,COLORREF color,COLORREF border){
    auto oldBrush=SelectObject(dc,GetStockObject(DC_BRUSH));auto oldPen=SelectObject(dc,GetStockObject(DC_PEN));SetDCBrushColor(dc,color);SetDCPenColor(dc,border);RoundRect(dc,r.left,r.top,r.right,r.bottom,radius,radius);SelectObject(dc,oldBrush);SelectObject(dc,oldPen);
}
inline void line(HDC dc,int x1,int y1,int x2,int y2,COLORREF color,int weight=1){
    HPEN pen=CreatePen(PS_SOLID,weight,color);auto old=SelectObject(dc,pen);MoveToEx(dc,x1,y1,nullptr);LineTo(dc,x2,y2);SelectObject(dc,old);DeleteObject(pen);
}
inline void dot(HDC dc,int x,int y,int radius,COLORREF color){
    auto b=SelectObject(dc,GetStockObject(DC_BRUSH));auto p=SelectObject(dc,GetStockObject(NULL_PEN));SetDCBrushColor(dc,color);Ellipse(dc,x-radius,y-radius,x+radius,y+radius);SelectObject(dc,b);SelectObject(dc,p);
}
inline void text(HDC dc,const std::wstring& value,RECT r,HFONT font,COLORREF color,UINT flags=DT_RIGHT|DT_RTLREADING|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX){
    auto previous=SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,color);DrawTextW(dc,value.c_str(),-1,&r,flags);SelectObject(dc,previous);
}
inline void outline(HDC dc,const RECT& r,int radius,COLORREF color){
    auto b=SelectObject(dc,GetStockObject(NULL_BRUSH));auto p=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,color);RoundRect(dc,r.left,r.top,r.right,r.bottom,radius,radius);SelectObject(dc,b);SelectObject(dc,p);
}
class DialogBrushes {
    HBRUSH surface_=CreateSolidBrush(Card),input_=CreateSolidBrush(Inset);
public:
    ~DialogBrushes(){DeleteObject(surface_);DeleteObject(input_);}
    INT_PTR color(UINT message,WPARAM w)const{
        if(message==WM_CTLCOLORDLG)return reinterpret_cast<INT_PTR>(surface_);
        if(message==WM_CTLCOLORSTATIC||message==WM_CTLCOLOREDIT){
            HDC dc=reinterpret_cast<HDC>(w);SetTextColor(dc,Text);SetBkColor(dc,message==WM_CTLCOLOREDIT?Inset:Card);
            return reinterpret_cast<INT_PTR>(message==WM_CTLCOLOREDIT?input_:surface_);
        }
        return 0;
    }
};
class Buffer {
    HDC dc_=nullptr;HBITMAP bitmap_=nullptr;HGDIOBJ original_=nullptr;int w_=0,h_=0;
    void reset(){if(dc_){if(original_)SelectObject(dc_,original_);if(bitmap_)DeleteObject(bitmap_);DeleteDC(dc_);}dc_=nullptr;bitmap_=nullptr;original_=nullptr;w_=h_=0;}
public:
    ~Buffer(){reset();}
    HDC get(HDC target,int w,int h){
        if(!target||w<=0||h<=0)return target;
        if(!dc_||w!=w_||h!=h_){reset();dc_=CreateCompatibleDC(target);if(!dc_)return target;bitmap_=CreateCompatibleBitmap(target,w,h);if(!bitmap_){reset();return target;}original_=SelectObject(dc_,bitmap_);w_=w;h_=h;}
        return dc_;
    }
};
inline void darkCaption(HWND window){
    // Optional cosmetic API, dynamically loaded. No new OS/import requirement.
    HMODULE lib=LoadLibraryExW(L"dwmapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);if(!lib)return;
    using Attribute=HRESULT(WINAPI*)(HWND,DWORD,LPCVOID,DWORD);
    auto set=reinterpret_cast<Attribute>(GetProcAddress(lib,"DwmSetWindowAttribute"));
    if(set){BOOL yes=TRUE;if(FAILED(set(window,20,&yes,sizeof(yes))))set(window,19,&yes,sizeof(yes));}
    FreeLibrary(lib);
}
inline void icon(HDC dc,int id,int cx,int cy,int size,COLORREF color,bool enabled=true){
    const int x=cx-size/2,y=cy-size/2;const int q=std::max(2,size/4),weight=std::max(1,size/12);
    auto L=[&](int ax,int ay,int bx,int by){line(dc,x+ax,y+ay,x+bx,y+by,color,weight);};
    if(id==101){
        for(auto p:std::array<std::pair<int,int>,3>{{{0,0},{size-q-1,0},{0,size-q-1}}}){outline(dc,rect(x+p.first,y+p.second,q+1,q+1),2,color);}
        fill(dc,rect(x+size-q,y+size-q,q,q),color);fill(dc,rect(x+q+2,y+q+2,q,q),color);
    }else if(id==106){
        for(int row=0;row<2;row++)for(int col=0;col<3;col++)dot(dc,x+q/2+col*(size-q)/2,y+q+row*(size-2*q),std::max(1,size/10),color);
    }else if(id==107){
        outline(dc,rect(x,y+q,size-q,size-2*q),q,color);outline(dc,rect(x+q,y+q,size-q,size-2*q),q,color);L(q,2*q,size-q,2*q);
    }else if(id==102){
        outline(dc,rect(x+q/2,y,size-q,size),q,color);L(q,size-q,size-q,size-q);L(size-q,q,size,q);L(size-q/2,q/2,size,q);L(size-q/2,q+q/2,size,q);
    }else if(id==103){
        if(enabled){L(q,1,q,size-1);L(size-q,1,size-q,size-1);}else{L(q,1,size-q,size/2);L(size-q,size/2,q,size-1);L(q,size-1,q,1);}
    }else if(id==104||id==109){
        L(0,q,0,0);L(0,0,q,0);L(size-q,0,size,0);L(size,0,size,q);L(0,size-q,0,size);L(0,size,q,size);L(size-q,size,size,size);L(size,size,size,size-q);
        if(id==109){L(q,size/2,size-q,size/2);L(q,size/2,q+2,size/2-2);L(size-q,size/2,size-q-2,size/2+2);}
    }else if(id==105){
        L(q/2,0,q/2,size);L(q/2,size,size/2,size-q);L(size/2,size-q,size,size-q);L(size,size-q,q/2,0);
    }else if(id==108){
        for(int i=0;i<3;i++){int a=2+i*(size-4)/2;L(a,0,a,size);dot(dc,x+a,y+(i==1?size*2/3:size/3),std::max(2,size/7),color);}
    }
}
}
