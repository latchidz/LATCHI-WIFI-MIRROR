#include "../desktop/video.hpp"
#include <iostream>
#include <cassert>
#include <cstdlib>

using namespace lwm;
namespace {
LRESULT CALLBACK testWindow(HWND window,UINT message,WPARAM w,LPARAM l){
    if(message==WM_ERASEBKGND)return 1;
    if(message==WM_PAINT){PAINTSTRUCT ps{};BeginPaint(window,&ps);EndPaint(window,&ps);return 0;}
    return DefWindowProcW(window,message,w,l);
}
void pump(){MSG message{};while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}}
void same(const Rect& a,const Rect& b){assert(a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h);}
ComPtr<IMFSample> synthetic(int w,int h){
    // Four grayscale quadrants, generated in memory. No phone, video fixture or secrets.
    ComPtr<IMFMediaBuffer> buffer;check(MFCreateMemoryBuffer(DWORD(w*h*3/2),&buffer),"Synthetic buffer");
    BYTE* bytes=nullptr;check(buffer->Lock(&bytes,nullptr,nullptr),"Synthetic lock");
    for(int y=0;y<h;y++)for(int x=0;x<w;x++)bytes[y*w+x]=uint8_t(y<h/2?(x<w/2?40:90):(x<w/2?150:220));
    std::fill_n(bytes+w*h,w*h/2,uint8_t(128));buffer->Unlock();buffer->SetCurrentLength(DWORD(w*h*3/2));
    ComPtr<IMFSample> sample;check(MFCreateSample(&sample),"Synthetic sample");check(sample->AddBuffer(buffer.Get()),"Synthetic sample buffer");return sample;
}
void gray(HWND window,int x,int y,int expected){
    HDC dc=GetDC(window);assert(dc);COLORREF color=GetPixel(dc,x,y);ReleaseDC(window,dc);assert(color!=CLR_INVALID);
    const int r=GetRValue(color),g=GetGValue(color),b=GetBValue(color);
    if(std::abs(r-expected)>3||std::abs(g-expected)>3||std::abs(b-expected)>3){
        std::cerr<<"Unexpected GDI pixel at "<<x<<","<<y<<": "<<r<<","<<g<<","<<b<<" expected "<<expected<<"\n";
        throw std::runtime_error("Synthetic fullscreen/fit pixel verification failed");
    }
}
}
int main(){
    HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED),mf=MFStartup(MF_VERSION,MFSTARTUP_LITE);int result=1;HWND window=nullptr;
    try{
        check(co,"Test COM");check(mf,"Test Media Foundation");SetProcessDPIAware();
        WNDCLASSEXW type{sizeof(type)};type.hInstance=GetModuleHandleW(nullptr);type.lpfnWndProc=testWindow;type.lpszClassName=L"LwmPresentationRegression";RegisterClassExW(&type);
        window=CreateWindowExW(0,type.lpszClassName,L"Synthetic renderer regression",WS_POPUP|WS_VISIBLE,24,24,320,200,nullptr,nullptr,type.hInstance,nullptr);assert(window);UpdateWindow(window);pump();
        {
            Renderer renderer(window);auto sample=synthetic(80,160);
            if(!renderer.software()){
                try{renderer.stretch(true);renderer.draw(sample.Get(),80,160);same(renderer.viewport(),Rect{0,0,320,200});renderer.stretch(false);renderer.draw(sample.Get(),80,160);same(renderer.viewport(),fit(320,200,80,160));std::cout<<"D3D11 presentation calls exercised (not a physical GPU/display certification)\n";}
                catch(const std::exception& e){std::cout<<"Optional D3D11 path unavailable on this runner: "<<e.what()<<"\n";}
            }else std::cout<<"D3D11 hardware unavailable on this runner; no hardware-rendering claim\n";
            renderer.forceSoftware();
            for(const auto& dims:std::array<std::array<int,4>,3>{{{{320,200,80,160}},{{300,210,160,80}},{{512,288,90,200}}}}){
                const int cw=dims[0],ch=dims[1],sw=dims[2],sh=dims[3];SetWindowPos(window,HWND_TOP,24,24,cw,ch,SWP_SHOWWINDOW);pump();renderer.resize();sample=synthetic(sw,sh);
                renderer.stretch(true);assert(renderer.draw(sample.Get(),sw,sh));same(renderer.viewport(),Rect{0,0,cw,ch});GdiFlush();
                gray(window,1,1,28);gray(window,cw-2,1,86);gray(window,1,ch-2,156);gray(window,cw-2,ch-2,237);
                uint16_t x=0,y=0;assert(normalize(renderer.viewport(),cw-1,ch-1,x,y)&&x==65535&&y==65535);
                renderer.stretch(false);assert(renderer.draw(sample.Get(),sw,sh));Rect keep=fit(cw,ch,sw,sh);same(renderer.viewport(),keep);GdiFlush();
                gray(window,keep.x+1,keep.y+1,28);gray(window,keep.x+keep.w-2,keep.y+keep.h-2,237);
                if(keep.x>1)gray(window,0,ch/2,0);else if(keep.y>1)gray(window,cw/2,0,0);
            }
            renderer.clear();assert(renderer.viewport().w==0&&renderer.viewport().h==0);
        }
        std::cout<<"PASS actual synthetic NV12 -> GDI pixels, portrait/landscape resize, full-image stretch, unchanged aspect-fit letterbox, viewport/input and clear\n";result=0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";}
    if(window)DestroyWindow(window);if(SUCCEEDED(mf))MFShutdown();if(SUCCEEDED(co))CoUninitialize();return result;
}
