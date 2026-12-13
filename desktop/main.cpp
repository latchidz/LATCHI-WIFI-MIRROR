#include "session.hpp"
#include "../third_party/qrcodegen/qrcodegen.hpp"
#include <mfapi.h>
#include <windowsx.h>
#include <commctrl.h>
#include <set>

namespace {
using namespace lwm;
constexpr UINT UPDATE=WM_APP+1;
constexpr int PAIR=101,OPEN_PHONE=102,CONNECT=103,FULLSCREEN=104,CONTROL=105;
struct App {
    HWND window=nullptr,videoWindow=nullptr;HFONT titleFont=nullptr,normalFont=nullptr,smallFont=nullptr;HWND buttons[5]{};
    std::unique_ptr<Adb> adb;std::unique_ptr<Renderer> renderer;std::thread worker;
    std::atomic<bool> alive{true},autoConnect{true},openPhone{false},controlPreference{true};
    std::mutex mutex;std::wstring message=L"جارٍ تهيئة الاتصال المحلي الآمن…";std::shared_ptr<Session> current;
    std::string qrName,qrSecret;std::unique_ptr<qrcodegen::QrCode> qr;ULONGLONG qrEnd=0;
    bool fullscreen=false,dragging=false;uint16_t lastX=0,lastY=0;WINDOWPLACEMENT placement{sizeof(placement)};LONG_PTR savedStyle=0;
    int side=326,header=92,clientW=1100,clientH=750;
    ~App(){alive=false;stopCurrent();if(worker.joinable())worker.join();renderer.reset();for(HFONT f:{titleFont,normalFont,smallFont})if(f)DeleteObject(f);}
    void setStatus(std::wstring s){std::lock_guard<std::mutex> g(mutex);message=std::move(s);PostMessageW(window,UPDATE,0,0);}
    std::shared_ptr<Session> session(){std::lock_guard<std::mutex> g(mutex);return current;}
    void stopCurrent(){auto s=session();if(s)s->stop();}
    void clearQr(){std::lock_guard<std::mutex> g(mutex);qr.reset();qrName.clear();if(!qrSecret.empty())SecureZeroMemory(&qrSecret[0],qrSecret.size());qrSecret.clear();qrEnd=0;}
    void pair(){try{auto n="studio-LATCHI"+randomHex(8),secret=randomHex(16);auto code=qrcodegen::QrCode::encodeText(qr_payload(n,secret).c_str(),qrcodegen::QrCode::Ecc::QUARTILE);
        {std::lock_guard<std::mutex>g(mutex);qrName=n;qrSecret=secret;qr=std::make_unique<qrcodegen::QrCode>(code);qrEnd=GetTickCount64()+120000;}setStatus(L"افتح ماسح QR داخل «التصحيح اللاسلكي» على هاتفك");InvalidateRect(window,nullptr,FALSE);
    }catch(const std::exception&e){setStatus(L"تعذّر إنشاء QR: "+wide(e.what()));}}
    void layout(){RECT r{};GetClientRect(window,&r);clientW=r.right;clientH=r.bottom;
        if(fullscreen){for(HWND b:buttons)ShowWindow(b,SW_HIDE);MoveWindow(videoWindow,0,0,clientW,clientH,TRUE);}else{for(HWND b:buttons)ShowWindow(b,SW_SHOW);int y=header+18;for(int i=0;i<5;i++){MoveWindow(buttons[i],22,y,side-44,40,TRUE);y+=49;}MoveWindow(videoWindow,side+12,header,std::max(1,clientW-side-32),std::max(1,clientH-header-24),TRUE);}
        if(renderer)try{renderer->resize();}catch(const std::exception&e){setStatus(L"عرض احتياطي: "+wide(e.what()));renderer->forceSoftware();}auto s=session();if(s)s->requestVideoRefresh();InvalidateRect(window,nullptr,TRUE);
    }
    void toggleFullscreen(){if(!fullscreen){savedStyle=GetWindowLongPtrW(window,GWL_STYLE);GetWindowPlacement(window,&placement);MONITORINFO monitor{sizeof(monitor)};GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);SetWindowLongPtrW(window,GWL_STYLE,savedStyle&~WS_OVERLAPPEDWINDOW);fullscreen=true;SetWindowPos(window,HWND_TOP,monitor.rcMonitor.left,monitor.rcMonitor.top,monitor.rcMonitor.right-monitor.rcMonitor.left,monitor.rcMonitor.bottom-monitor.rcMonitor.top,SWP_FRAMECHANGED|SWP_SHOWWINDOW);}else{fullscreen=false;SetWindowLongPtrW(window,GWL_STYLE,savedStyle);SetWindowPlacement(window,&placement);SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);}layout();SetFocus(videoWindow);}
    void loop(){HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);try{adb->initialize();setStatus(L"فعّل التصحيح اللاسلكي واقرن QR، ثم ابدأ المشاركة من تطبيق الهاتف");std::string last=adb->remembered();ULONGLONG nextDiscovery=0;
        while(alive){
            std::string name,secret;ULONGLONG until=0;{std::lock_guard<std::mutex>g(mutex);name=qrName;secret=qrSecret;until=qrEnd;}
            if(!name.empty()&&GetTickCount64()>=until){clearQr();setStatus(L"انتهت صلاحية QR • اضغط «إقران QR» لإنشاء رمز جديد");}
            else if(!name.empty()){
                auto mdns=adb->run({"mdns","services"},{},5000);auto records=parse_mdns(mdns.output);auto endpoint=pairing_endpoint(records,name);
                if(!endpoint.empty()){setStatus(L"عُثر على الهاتف الذي مسح الرمز • جارٍ الإقران الرسمي…");auto paired=adb->run({"pair",endpoint},secret+"\n",12000);
                    if(!secret.empty())SecureZeroMemory(&secret[0],secret.size());
                    if(paired.code==0&&paired.output.find("Successfully paired")!=std::string::npos){std::string ip=endpoint.substr(0,endpoint.find(':'));for(const auto&r:records)if(r.type=="_adb-tls-connect._tcp"&&r.address.substr(0,r.address.find(':'))==ip){adb->run({"connect",r.address},{},6000);break;}clearQr();last.clear();autoConnect=true;setStatus(L"تم الإقران • افتح تطبيق الهاتف واضغط «بدء مشاركة الشاشة»");}
                    else{clearQr();setStatus(L"لم يكتمل الإقران • تأكد من ماسح النظام والشبكة ثم أنشئ QR جديدًا");}
                }
            }
            if(!autoConnect){Sleep(200);continue;}
            if(GetTickCount64()<nextDiscovery){Sleep(100);continue;}nextDiscovery=GetTickCount64()+2000;
            auto devices=adb->wirelessDevices();std::string chosen,chosenId;std::set<std::string> physical;for(const auto& serial:devices){auto id=adb->identity(serial);if(id.empty()||!physical.insert(id).second)continue;if((!last.empty()&&id==last)||(last.empty()&&chosen.empty())){chosen=serial;chosenId=id;}}
            if(last.empty()&&physical.size()>1){setStatus(L"وُجد أكثر من هاتف موثوق • افصل الهواتف الأخرى أو أعد إقران الهاتف المطلوب");continue;}
            if(chosen.empty())continue;
            if(openPhone.exchange(false)){adb->run({"-s",chosen,"shell","am","start","-n","dz.latchi.wifimirror/.MainActivity"},{},6000);setStatus(L"وافق على مشاركة الشاشة من الهاتف؛ لا يمكن بدء الالتقاط خفية");}
            auto s=std::make_shared<Session>(*adb,*renderer,chosen);s->status=[this](const std::wstring&m){setStatus(m);};s->pcControl=controlPreference.load();
            {std::lock_guard<std::mutex>g(mutex);current=s;}
            s->run();bool streamed=s->frames()>0;
            {std::lock_guard<std::mutex>g(mutex);if(current==s)current.reset();}
            if(streamed){last=chosenId;adb->remember(last);}if(!alive)break;Sleep(500);
        }
    }catch(const std::exception&e){setStatus(L"توقف الاتصال: "+wide(e.what()));}if(SUCCEEDED(co))CoUninitialize();}
    void paint(){PAINTSTRUCT ps;HDC dc=BeginPaint(window,&ps);RECT area{};GetClientRect(window,&area);HDC mem=CreateCompatibleDC(dc);HBITMAP bitmap=CreateCompatibleBitmap(dc,std::max<LONG>(1,area.right),std::max<LONG>(1,area.bottom));auto old=SelectObject(mem,bitmap);HBRUSH bg=CreateSolidBrush(RGB(11,18,32));FillRect(mem,&area,bg);DeleteObject(bg);SetBkMode(mem,TRANSPARENT);
        if(!fullscreen){auto draw=[&](const std::wstring&s,RECT r,HFONT font,COLORREF color,UINT flags=DT_LEFT|DT_WORDBREAK|DT_NOPREFIX){SelectObject(mem,font);SetTextColor(mem,color);DrawTextW(mem,s.c_str(),-1,&r,flags);};
            draw(L"LATCHI",{26,18,220,50},titleFont,RGB(69,223,193));draw(L"Wi-Fi Mirror",{185,24,435,60},normalFont,RGB(245,248,255));draw(L"نفس الشبكة  ·  إقران رسمي  ·  بلا خادم",{450,25,clientW-30,65},normalFont,RGB(157,177,204),DT_RIGHT|DT_RTLREADING|DT_WORDBREAK);
            RECT separator{side,header,side+1,clientH-22};HBRUSH line=CreateSolidBrush(RGB(39,54,76));FillRect(mem,&separator,line);DeleteObject(line);
            std::wstring text;{std::lock_guard<std::mutex>g(mutex);text=message;}
            draw(text,{24,header+267,side-22,header+345},normalFont,RGB(193,210,232),DT_RIGHT|DT_RTLREADING|DT_WORDBREAK|DT_NOPREFIX);
            bool shown=false;{std::lock_guard<std::mutex>g(mutex);if(qr){shown=true;int modules=qr->getSize(),y=header+350,scale=std::max(1,std::min({4,(side-56)/(modules+8),std::max(1,clientH-y-44)/(modules+8)})),size=(modules+8)*scale,x=(side-size)/2;RECT panel{x,y,x+size,y+size};FillRect(mem,&panel,static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));for(int yy=0;yy<modules;yy++)for(int xx=0;xx<modules;xx++)if(qr->getModule(xx,yy)){RECT p{x+(xx+4)*scale,y+(yy+4)*scale,x+(xx+5)*scale,y+(yy+5)*scale};FillRect(mem,&p,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));}
                auto seconds=qrEnd>GetTickCount64()?(qrEnd-GetTickCount64()+999)/1000:0;draw(L"QR رسمي • "+std::to_wstring(seconds)+L" ثانية",{24,y+size+7,side-22,y+size+40},smallFont,RGB(157,177,204),DT_RIGHT|DT_RTLREADING);}}
            if(!shown){draw(L"الإعداد الأول\n1. نفس Wi-Fi على الجهازين.\n2. فعّل التصحيح اللاسلكي من الهاتف.\n3. إقران QR ← امسح رمز الحاسوب بماسح النظام.\n4. ابدأ المشاركة من تطبيق الهاتف.",{24,header+355,side-24,clientH-100},normalFont,RGB(144,165,193),DT_RIGHT|DT_RTLREADING|DT_WORDBREAK|DT_NOPREFIX);}
            if(!shown)draw(L"Windows x64 • نسخة تجريبية 0.1.0\nF11 ملء الشاشة • Esc عودة\nالصورة كاملة دون قص أو تمديد",{24,clientH-82,side-22,clientH-12},smallFont,RGB(108,132,164),DT_RIGHT|DT_RTLREADING|DT_WORDBREAK);
        }BitBlt(dc,0,0,area.right,area.bottom,mem,0,0,SRCCOPY);SelectObject(mem,old);DeleteObject(bitmap);DeleteDC(mem);EndPaint(window,&ps);}
};
App* app=nullptr;
int androidKey(WPARAM key,LPARAM bits){if(key>='A'&&key<='Z')return 29+int(key-'A');if(key>='0'&&key<='9')return 7+int(key-'0');if(key>=VK_F1&&key<=VK_F10)return 131+int(key-VK_F1);switch(key){case VK_RETURN:return 66;case VK_SPACE:return 62;case VK_TAB:return 61;case VK_BACK:return 67;case VK_ESCAPE:return 4;case VK_LEFT:return 21;case VK_UP:return 19;case VK_RIGHT:return 22;case VK_DOWN:return 20;case VK_DELETE:return 112;case VK_INSERT:return 124;case VK_HOME:return 122;case VK_END:return 123;case VK_PRIOR:return 92;case VK_NEXT:return 93;case VK_SHIFT:return ((bits>>16)&255)==0x36?60:59;case VK_CONTROL:return (bits&(1<<24))?114:113;case VK_MENU:return (bits&(1<<24))?58:57;case VK_OEM_COMMA:return 55;case VK_OEM_PERIOD:return 56;case VK_OEM_MINUS:return 69;case VK_OEM_PLUS:return 70;case VK_OEM_1:return 74;case VK_OEM_2:return 76;case VK_OEM_3:return 68;case VK_OEM_4:return 71;case VK_OEM_5:return 73;case VK_OEM_6:return 72;case VK_OEM_7:return 75;default:return 0;}}
int meta(){int m=0;if(GetKeyState(VK_SHIFT)&0x8000)m|=1;if(GetKeyState(VK_MENU)&0x8000)m|=2;if(GetKeyState(VK_CONTROL)&0x8000)m|=0x1000;return m;}
bool keyboard(UINT msg,WPARAM key,LPARAM bits){if(msg==WM_KEYDOWN&&key==VK_F11){app->toggleFullscreen();return true;}if(msg==WM_KEYDOWN&&key==VK_ESCAPE&&app->fullscreen){app->toggleFullscreen();return true;}if((GetKeyState(VK_MENU)&0x8000)&&key==VK_F4)return false;int code=androidKey(key,bits);auto s=app->session();if(s&&code){s->key(msg==WM_KEYUP||msg==WM_SYSKEYUP?1:0,code,meta());return true;}return false;}
LRESULT CALLBACK videoProc(HWND window,UINT msg,WPARAM w,LPARAM l){if(!app)return DefWindowProcW(window,msg,w,l);switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(window,&ps);auto s=app->session();if(!s||!s->connected()){RECT r{};GetClientRect(window,&r);HBRUSH b=CreateSolidBrush(RGB(6,11,21));FillRect(dc,&r,b);DeleteObject(b);SelectObject(dc,app->normalFont);SetTextColor(dc,RGB(134,157,188));SetBkMode(dc,TRANSPARENT);r.top=std::max<LONG>(0,r.bottom/2-45);DrawTextW(dc,L"شاشة هاتفك ستظهر هنا\nابدأ مشاركة الشاشة من تطبيق Android",-1,&r,DT_CENTER|DT_WORDBREAK|DT_RTLREADING);}EndPaint(window,&ps);return 0;}
    case WM_KEYDOWN:case WM_KEYUP:case WM_SYSKEYDOWN:case WM_SYSKEYUP:if(keyboard(msg,w,l))return 0;break;
    case WM_LBUTTONDOWN:case WM_LBUTTONUP:case WM_MOUSEMOVE:{if(!app->renderer)return 0;auto s=app->session();if(!s)return 0;Rect r=app->renderer->viewport();int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);uint16_t nx=0,ny=0;if(msg==WM_LBUTTONDOWN){if(!normalize(r,x,y,nx,ny))return 0;SetFocus(window);SetCapture(window);app->dragging=true;app->lastX=nx;app->lastY=ny;s->touch(0,nx,ny);}else if(app->dragging){if(r.w>1&&r.h>1){x=std::max(r.x,std::min(x,r.x+r.w-1));y=std::max(r.y,std::min(y,r.y+r.h-1));normalize(r,x,y,nx,ny);app->lastX=nx;app->lastY=ny;}else{nx=app->lastX;ny=app->lastY;}s->touch(msg==WM_LBUTTONUP?1:2,nx,ny);if(msg==WM_LBUTTONUP){app->dragging=false;ReleaseCapture();}}return 0;}
    case WM_CAPTURECHANGED:case WM_KILLFOCUS:{if(app->dragging){app->dragging=false;auto s=app->session();if(s)s->resetInput();}if(msg==WM_KILLFOCUS){auto s=app->session();if(s)s->resetInput();}return 0;}
    case WM_RBUTTONDOWN:{auto s=app->session();if(s){s->key(0,4,0);s->key(1,4,0);}return 0;}
    case WM_MOUSEWHEEL:case WM_MOUSEHWHEEL:{auto s=app->session();if(!s||!app->renderer)return 0;POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(window,&p);uint16_t nx=0,ny=0;if(normalize(app->renderer->viewport(),p.x,p.y,nx,ny))s->scroll(nx,ny,msg==WM_MOUSEHWHEEL?GET_WHEEL_DELTA_WPARAM(w):0,msg==WM_MOUSEWHEEL?GET_WHEEL_DELTA_WPARAM(w):0);return 0;}
}return DefWindowProcW(window,msg,w,l);}
LRESULT CALLBACK mainProc(HWND window,UINT msg,WPARAM w,LPARAM l){if(!app)return DefWindowProcW(window,msg,w,l);switch(msg){
    case WM_SIZE:if(app->videoWindow)app->layout();return 0;
    case WM_GETMINMAXINFO:{auto* i=reinterpret_cast<MINMAXINFO*>(l);if(!app->fullscreen)i->ptMinTrackSize={980,680};return 0;}
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:app->paint();return 0;
    case UPDATE:InvalidateRect(window,nullptr,FALSE);InvalidateRect(app->videoWindow,nullptr,FALSE);return 0;
    case WM_TIMER:InvalidateRect(window,nullptr,FALSE);return 0;
    case WM_COMMAND:switch(LOWORD(w)){
        case PAIR:app->pair();break;
        case OPEN_PHONE:app->autoConnect=true;app->openPhone=true;app->setStatus(L"سيُفتح تطبيق الهاتف المقترن عند اكتشافه");break;
        case CONNECT:{bool connect=!app->autoConnect.load();app->autoConnect=connect;if(!connect){app->stopCurrent();app->setStatus(L"الاتصال متوقف • المشاركة قد تبقى مفعّلة حتى توقفها من الهاتف");}SetWindowTextW(app->buttons[2],connect?L"إيقاف الاتصال":L"استئناف الاتصال التلقائي");break;}
        case FULLSCREEN:app->toggleFullscreen();break;
        case CONTROL:{bool enabled=!app->controlPreference.load();app->controlPreference=enabled;auto s=app->session();if(s){s->resetInput();s->pcControl=enabled;}SetWindowTextW(app->buttons[4],enabled?L"تحكّم الحاسوب: مفعّل":L"تحكّم الحاسوب: متوقف");break;}
    }return 0;
    case WM_KEYDOWN:case WM_KEYUP:case WM_SYSKEYDOWN:case WM_SYSKEYUP:if(keyboard(msg,w,l))return 0;break;
    case WM_CLOSE:app->alive=false;app->stopCurrent();DestroyWindow(window);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
}return DefWindowProcW(window,msg,w,l);}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show){
    Handle singleton(CreateMutexW(nullptr,TRUE,L"Local\\LATCHIWiFiMirror.v1"));if(GetLastError()==ERROR_ALREADY_EXISTS){MessageBoxW(nullptr,L"تطبيق LATCHI Wi-Fi Mirror مفتوح بالفعل.",L"LATCHI",MB_OK);return 0;}
    HRESULT co=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);WSADATA data{};if(WSAStartup(MAKEWORD(2,2),&data))return 1;HRESULT mf=MFStartup(MF_VERSION,MFSTARTUP_LITE);
    int result=1;try{check(mf,"Media Foundation initialization (Windows N/KN requires Media Feature Pack)");SetProcessDPIAware();App state;app=&state;
        WNDCLASSEXW wc{sizeof(wc)};wc.hInstance=instance;wc.lpfnWndProc=mainProc;wc.lpszClassName=L"LATCHIWiFiMirrorWindow";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));RegisterClassExW(&wc);wc.lpfnWndProc=videoProc;wc.lpszClassName=L"LATCHIWiFiMirrorSurface";RegisterClassExW(&wc);
        state.titleFont=CreateFontW(-28,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");state.normalFont=CreateFontW(-17,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");state.smallFont=CreateFontW(-14,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        state.window=CreateWindowExW(0,L"LATCHIWiFiMirrorWindow",L"LATCHI Wi-Fi Mirror • Windows x64 • Alpha",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1140,820,nullptr,nullptr,instance,nullptr);if(!state.window)throw std::runtime_error("Window creation failed");
        state.videoWindow=CreateWindowExW(0,L"LATCHIWiFiMirrorSurface",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,1,1,state.window,nullptr,instance,nullptr);
        const wchar_t* labels[]={L"إقران QR — بدون كتابة كود",L"فتح تطبيق الهاتف المقترن",L"إيقاف الاتصال",L"ملء الشاشة  F11",L"تحكّم الحاسوب: مفعّل"};int ids[]={PAIR,OPEN_PHONE,CONNECT,FULLSCREEN,CONTROL};for(int i=0;i<5;i++){state.buttons[i]=CreateWindowExW(0,L"BUTTON",labels[i],WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,0,0,1,1,state.window,reinterpret_cast<HMENU>(INT_PTR(ids[i])),instance,nullptr);SendMessageW(state.buttons[i],WM_SETFONT,reinterpret_cast<WPARAM>(state.normalFont),TRUE);}
        state.renderer=std::make_unique<Renderer>(state.videoWindow);state.adb=std::make_unique<Adb>();state.layout();ShowWindow(state.window,show);UpdateWindow(state.window);SetTimer(state.window,1,1000,nullptr);state.worker=std::thread(&App::loop,&state);
        MSG message;while(GetMessageW(&message,nullptr,0,0)>0){TranslateMessage(&message);DispatchMessageW(&message);}result=0;app=nullptr;
    }catch(const std::exception&e){MessageBoxW(nullptr,wide(e.what()).c_str(),L"LATCHI Wi-Fi Mirror",MB_ICONERROR|MB_OK);app=nullptr;}
    if(SUCCEEDED(mf))MFShutdown();WSACleanup();if(SUCCEEDED(co))CoUninitialize();return result;
}
