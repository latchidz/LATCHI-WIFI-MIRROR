#include "session.hpp"
#include "resource.h"
#include "native_ui.hpp"
#include "../third_party/qrcodegen/qrcodegen.hpp"
#include <mfapi.h>
#include <windowsx.h>
#include <commctrl.h>
#include <set>
#include <deque>

namespace {
using namespace lwm;
constexpr UINT UPDATE=WM_APP+1;
constexpr int PAIR=101,OPEN_PHONE=102,CONNECT=103,FULLSCREEN=104,CONTROL=105,CODE=106,DIRECT=107,DIAGNOSTICS=108,STRETCH=109;
struct App;
LRESULT CALLBACK buttonProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
INT_PTR CALLBACK inputDialog(HWND,UINT,WPARAM,LPARAM);
INT_PTR CALLBACK qrDialog(HWND,UINT,WPARAM,LPARAM);
INT_PTR CALLBACK diagnosticsDialog(HWND,UINT,WPARAM,LPARAM);
void wipe(std::string& s){if(!s.empty())SecureZeroMemory(&s[0],s.size());s.clear();}
struct Secret {std::string value;~Secret(){wipe(value);}};
struct Request {
    bool pairing=false;
    std::string pairingAddress,connectionAddress,code;
    ~Request(){wipe(code);}
};
struct Busy {std::atomic<bool>& flag;explicit Busy(std::atomic<bool>& f):flag(f){flag=true;}~Busy(){flag=false;}};
std::wstring exitCode(DWORD code){std::wostringstream s;s<<L" (exit 0x"<<std::hex<<code<<L")";return s.str();}
bool paired(const CommandResult& r){return !r.timeout&&r.code==0&&r.output.find("Successfully paired")!=std::string::npos;}
bool connected(const CommandResult& r){return !r.timeout&&r.code==0&&(r.output.find("connected to ")!=std::string::npos||r.output.find("already connected to ")!=std::string::npos);}
std::wstring failure(const CommandResult& r,bool pairing){
    if(r.timeout)return pairing?L"انتهت مهلة الإقران؛ لا نفترض أنه نجح. افتح كودًا جديدًا أو QR جديدًا، وتحقق من عنوان الاقتران.":L"انتهت مهلة الاتصال؛ تحقق من عنوان ومنفذ الصفحة الرئيسية للتصحيح اللاسلكي.";
    std::string output=r.output;for(char& c:output)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
    if(output.find("wrong password")!=std::string::npos||output.find("wrong code")!=std::string::npos)return L"رفض الهاتف كود الاقتران؛ افتح نافذة كود جديدة وأعد المحاولة.";
    if(output.find("refused")!=std::string::npos||output.find("failed to connect")!=std::string::npos||output.find("no route")!=std::string::npos)return pairing?L"تعذر الوصول إلى منفذ الاقتران. أبقِ نافذة الكود مفتوحة، واستعمل منفذها لا منفذ الصفحة الرئيسية.":L"تعذر الوصول إلى الهاتف. أعد نسخ عنوان الاتصال الحالي من الصفحة الرئيسية للتصحيح اللاسلكي.";
    return (pairing?L"لم يؤكد ADB نجاح الإقران؛ افتح رمزًا جديدًا وأعد المحاولة.":L"لم يؤكد ADB اتصالًا موثوقًا؛ تحقق من الاقتران الرسمي وعنوان الاتصال.")+exitCode(r.code);
}
struct App {
    HWND window=nullptr,videoWindow=nullptr,tooltips=nullptr;
    HFONT titleFont=nullptr,normalFont=nullptr,smallFont=nullptr,headingFont=nullptr,monoFont=nullptr;
    HWND buttons[9]{},hoverButton=nullptr;
    ui::Buffer paintBuffer;ui::DialogBrushes dialogBrushes;RECT displayCard{},sideCard{};int dpi=96;
    std::unique_ptr<Adb> adb;std::unique_ptr<Renderer> renderer;std::thread worker;
    std::atomic<bool> alive{true},autoConnect{true},openPhone{false},controlPreference{true},busy{false},retryRequested{true};
    std::atomic<HWND> qrWindow{nullptr};
    std::mutex mutex;
    std::wstring message=L"جارٍ تهيئة الاتصال المحلي الآمن…",qrHint;
    std::deque<std::wstring> events;
    std::shared_ptr<Session> current;
    std::unique_ptr<Request> pending;
    std::string qrName,qrSecret,endpointPrefill;
    std::unique_ptr<qrcodegen::QrCode> qr;
    ULONGLONG qrEnd=0,started=GetTickCount64();
    uint64_t qrGeneration=0;
    bool qrSucceeded=false,helperReady=false,mdnsAvailable=false;
    size_t mdnsCount=0,deviceCount=0;
    bool fullscreen=false,stretchFullscreen=true,vivid=true,dragging=false;uint16_t lastX=0,lastY=0;
    std::wstring transportLabel; // L"USB" / L"Wi-Fi" of the live session, empty when none
    WINDOWPLACEMENT placement{sizeof(placement)};LONG_PTR savedStyle=0;
    int clientW=1100,clientH=750;
    ~App(){alive=false;stopCurrent();if(worker.joinable())worker.join();clearQr();renderer.reset();for(HFONT f:{titleFont,normalFont,smallFont,headingFont,monoFont})if(f)DeleteObject(f);}
    void refresh(){if(window)PostMessageW(window,UPDATE,0,0);HWND dialog=qrWindow.load();if(dialog)PostMessageW(dialog,UPDATE,0,0);}
    void setStatus(std::wstring text){
        {std::lock_guard<std::mutex> g(mutex);if(text!=message){message=std::move(text);events.push_back(L"+"+std::to_wstring((GetTickCount64()-started)/1000)+L"s  "+message);while(events.size()>18)events.pop_front();}}
        refresh();
    }
    std::shared_ptr<Session> session(){std::lock_guard<std::mutex> g(mutex);return current;}
    void stopCurrent(){auto s=session();if(s)s->stop();}
    void clearQr(const std::wstring& hint={},bool success=false){
        {std::lock_guard<std::mutex> g(mutex);qr.reset();qrName.clear();wipe(qrSecret);qrEnd=0;qrGeneration++;qrHint=hint;qrSucceeded=success;}
        refresh();
    }
    std::wstring diagnostics(){
        std::lock_guard<std::mutex> g(mutex);
        std::wstring text=L"LATCHI Wi-Fi Mirror 0.1.0-alpha3 / x64\r\nBundled official ADB: 37.0.1 / private loopback 15379\r\n";
        text+=helperReady?L"ADB startup: READY\r\n":L"ADB startup: NOT READY (see status below)\r\n";
        text+=mdnsAvailable?L"mDNS last query: OK\r\n":L"mDNS last query: unavailable or not queried; manual pairing remains available\r\n";
        text+=L"TLS discovery records: "+std::to_wstring(mdnsCount)+L"; online eligible transports: "+std::to_wstring(deviceCount)+L"\r\n";
        text+=L"Pairing/connection task: "+std::wstring(busy?L"BUSY (bounded timeout)":L"IDLE")+L"\r\n\r\n"+message+L"\r\n\r\n";
        text+=L"Display active: "+std::wstring(fullscreen_stretch(fullscreen,stretchFullscreen)?L"FULLSCREEN / STRETCH":fullscreen?L"FULLSCREEN / FIT":L"WINDOWED / FIT")+L"\r\nFullscreen preference: "+std::wstring(stretchFullscreen?L"STRETCH":L"FIT")+L"\r\n";
        text+=L"Transport: "+(transportLabel.empty()?std::wstring(L"not connected"):transportLabel)+L"\r\n";
        text+=L"Vivid presentation (Ctrl+Shift+V): "+std::wstring(vivid?L"ON (full-range BT.709 + saturation/contrast/edge)":L"OFF (limited-range BT.709)")+L"\r\n";
        if(renderer)text+=L"Measured stream rate bucket: "+std::to_wstring(renderer->frameRate())+L" fps\r\n";
        text+=L"\r\n";
        for(const auto& line:events)text+=line+L"\r\n";
        text+=L"\r\nLocal summary only. No pairing code, QR password, session token, phone serial or ADB key is included. Nothing is uploaded automatically.\r\nWindows8/8.1 and real phone/network performance are not certified by build tests.";
        return text;
    }
    bool submit(std::unique_ptr<Request> request){
        {std::lock_guard<std::mutex> g(mutex);if(busy||pending)return false;pending=std::move(request);}
        clearQr();retryRequested=true;autoConnect=true;stopCurrent();setStatus(L"جارٍ تنفيذ طلب الربط • لن نعيد طلب التقاط الشاشة إذا كان نشطًا");return true;
    }
    void showInput(bool pairing){
        if(busy){MessageBoxW(window,L"توجد محاولة قصيرة جارية. انتظر نتيجتها قبل إرسال كود جديد.",L"LATCHI",MB_OK);return;}
        Request data;data.pairing=pairing;
        if(!pairing){std::lock_guard<std::mutex> g(mutex);data.connectionAddress=endpointPrefill;}
        INT_PTR result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(pairing?IDD_PAIR_CODE:IDD_DIRECT_CONNECT),window,inputDialog,reinterpret_cast<LPARAM>(&data));
        if(result==IDOK){auto request=std::make_unique<Request>();request->pairing=data.pairing;request->pairingAddress=std::move(data.pairingAddress);request->connectionAddress=std::move(data.connectionAddress);request->code=std::move(data.code);
            if(!submit(std::move(request)))MessageBoxW(window,L"المحاولة السابقة لم تنتهِ بعد. أعد الطلب بعد ظهور نتيجتها.",L"LATCHI",MB_OK);}
    }
    void showQr(){
        if(busy){setStatus(L"انتظر انتهاء محاولة الربط الجارية أولًا");return;}
        try{
            Secret secret;secret.value=randomHex(16);std::string name="studio-LATCHI"+randomHex(8);
            Secret payload;payload.value=qr_payload(name,secret.value);
            auto image=qrcodegen::QrCode::encodeText(payload.value.c_str(),qrcodegen::QrCode::Ecc::QUARTILE);
            {std::lock_guard<std::mutex> g(mutex);if(pending)return;qrName=name;wipe(qrSecret);qrSecret=std::move(secret.value);qr=std::make_unique<qrcodegen::QrCode>(image);qrEnd=GetTickCount64()+120000;qrGeneration++;qrSucceeded=false;qrHint=L"في انتظار إعلان هاتف مطابق. إذا ظل ماسح الهاتف يدور، يمكنك الانتقال للكود دون انتظار انتهاء الرمز.";}
            retryRequested=true;stopCurrent();setStatus(L"افتح ماسح QR داخل «التصحيح اللاسلكي» على هاتفك؛ لا تستخدم الكاميرا العادية");
            INT_PTR result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_QR_PAIR),window,qrDialog,reinterpret_cast<LPARAM>(this));
            clearQr();if(result==IDOK)showInput(true);
        }catch(const std::exception& e){setStatus(L"تعذر إنشاء QR: "+wide(e.what()));}
    }
    int px(int value)const{return MulDiv(value,dpi,96);}
    int sy(int value)const{const int available=int(sideCard.bottom-sideCard.top);return int(sideCard.top)+MulDiv(px(value),std::min(available,px(470)),px(470));}
    int sh(int value)const{return std::max(px(24),sy(value)-int(sideCard.top));}
    void createFonts(){
        HDC screen=GetDC(nullptr);dpi=std::max(96,GetDeviceCaps(screen,LOGPIXELSY));ReleaseDC(nullptr,screen);
        auto font=[&](int size,int weight,const wchar_t* face){return CreateFontW(-px(size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,face);};
        titleFont=font(27,FW_BOLD,L"Segoe UI");headingFont=font(22,FW_SEMIBOLD,L"Segoe UI");normalFont=font(15,FW_SEMIBOLD,L"Segoe UI");smallFont=font(13,FW_NORMAL,L"Segoe UI");monoFont=font(11,FW_NORMAL,L"Consolas");
    }
    void updateButtonLabels(){
        const wchar_t* labels[]={autoConnect?L"إيقاف الاتصال":L"استئناف الاتصال",controlPreference?L"تحكّم الحاسوب: مفعّل":L"تحكّم الحاسوب: متوقف",stretchFullscreen?L"ملء الشاشة: تمديد كامل":L"ملء الشاشة: النسبة الأصلية"};int indices[]={4,6,8};
        for(int i=0;i<3;i++)if(buttons[indices[i]]){wchar_t old[128]{};GetWindowTextW(buttons[indices[i]],old,128);if(std::wstring(old)!=labels[i])SetWindowTextW(buttons[indices[i]],labels[i]);}
    }
    void loadDisplayPreference(){
        stretchFullscreen=GetPrivateProfileIntW(L"display",L"stretch_fullscreen",1,(adb->stateDir()+L"\\preferences.ini").c_str())!=0;
        vivid=GetPrivateProfileIntW(L"display",L"vivid",1,(adb->stateDir()+L"\\preferences.ini").c_str())!=0;
        if(renderer)renderer->setVivid(vivid);
        updateButtonLabels();
    }
    void toggleVivid(){
        vivid=!vivid;
        WritePrivateProfileStringW(L"display",L"vivid",vivid?L"1":L"0",(adb->stateDir()+L"\\preferences.ini").c_str());
        if(renderer)renderer->setVivid(vivid);
        setStatus(vivid?L"العرض الحيوي مفعّل: ألوان أغنى وحدة خفيفة (Ctrl+Shift+V للإيقاف)"
                       :L"العرض الحيوي متوقف: ألوان BT.709 القياسية (Ctrl+Shift+V للتفعيل)");
        InvalidateRect(window,nullptr,FALSE);
    }
    void toggleStretch(){
        stretchFullscreen=!stretchFullscreen;
        WritePrivateProfileStringW(L"display",L"stretch_fullscreen",stretchFullscreen?L"1":L"0",(adb->stateDir()+L"\\preferences.ini").c_str());
        if(renderer)renderer->stretch(fullscreen_stretch(fullscreen,stretchFullscreen));
        if(fullscreen){auto active=session();if(active){active->resetInput();active->requestVideoRefresh();}if(dragging){dragging=false;ReleaseCapture();}}
        updateButtonLabels();InvalidateRect(window,nullptr,FALSE);
    }
    void layout(){
        RECT r{};GetClientRect(window,&r);clientW=r.right;clientH=r.bottom;if(clientW<2||clientH<2)return;
        if(renderer)renderer->stretch(fullscreen_stretch(fullscreen,stretchFullscreen));
        if(tooltips){SendMessageW(tooltips,TTM_ACTIVATE,fullscreen?FALSE:TRUE,0);if(fullscreen)SendMessageW(tooltips,TTM_POP,0,0);}
        if(fullscreen){for(HWND b:buttons)ShowWindow(b,SW_HIDE);MoveWindow(videoWindow,0,0,clientW,clientH,TRUE);}
        else{
            const int margin=px(24),gap=px(18),sideWidth=px(300),top=px(108),height=std::max(px(280),clientH-top-px(72));
            sideCard=ui::rect(clientW-margin-sideWidth,top,sideWidth,height);displayCard=ui::rect(margin,top,int(sideCard.left)-gap-margin,height);
            const int x=int(sideCard.left)+px(18),w=sideWidth-px(36),half=(w-px(10))/2;
            auto place=[&](int index,int xx,int yy,int width,int h){MoveWindow(buttons[index],xx,sy(yy),width,sh(h),TRUE);};
            place(0,x,68,w,48);place(1,x,124,w,42);place(2,x+half+px(10),174,half,36);place(3,x,174,half,36);
            place(6,x,262,w,40);place(4,x,310,w,40);place(7,x,368,w,34);
            const int cardW=int(displayCard.right-displayCard.left),modeW=std::min(px(280),(cardW-px(48))*2/3);
            MoveWindow(buttons[5],int(displayCard.left)+px(16),int(displayCard.top)+px(17),px(148),px(36),TRUE);
            MoveWindow(buttons[8],int(displayCard.right)-px(16)-modeW,int(displayCard.bottom)-px(48),modeW,px(34),TRUE);
            for(HWND b:buttons)ShowWindow(b,SW_SHOW);
            MoveWindow(videoWindow,int(displayCard.left)+px(12),int(displayCard.top)+px(68),std::max(1,cardW-px(24)),std::max(1,height-px(130)),TRUE);
        }
        if(renderer)try{renderer->resize();}catch(const std::exception& e){setStatus(L"عرض احتياطي: "+wide(e.what()));renderer->forceSoftware();}
        auto active=session();if(active)active->requestVideoRefresh();InvalidateRect(window,nullptr,FALSE);
    }
    void toggleFullscreen(){
        auto active=session();if(active)active->resetInput();if(dragging){dragging=false;ReleaseCapture();}
        if(!fullscreen){savedStyle=GetWindowLongPtrW(window,GWL_STYLE);GetWindowPlacement(window,&placement);MONITORINFO monitor{sizeof(monitor)};GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);SetWindowLongPtrW(window,GWL_STYLE,savedStyle&~WS_OVERLAPPEDWINDOW);fullscreen=true;SetWindowPos(window,HWND_TOP,monitor.rcMonitor.left,monitor.rcMonitor.top,monitor.rcMonitor.right-monitor.rcMonitor.left,monitor.rcMonitor.bottom-monitor.rcMonitor.top,SWP_FRAMECHANGED|SWP_SHOWWINDOW);}
        else{fullscreen=false;SetWindowLongPtrW(window,GWL_STYLE,savedStyle);SetWindowPlacement(window,&placement);SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);}
        layout();SetFocus(videoWindow);
    }
    void drawButton(const DRAWITEMSTRUCT& item){
        HDC dc=item.hDC;RECT box=item.rcItem;ui::fill(dc,box,ui::Card);const int id=int(item.CtlID);const bool primary=id==PAIR,selected=(item.itemState&ODS_SELECTED)!=0,hover=hoverButton==item.hwndItem,disabled=(item.itemState&ODS_DISABLED)!=0;
        COLORREF fill=primary?ui::Accent:RGB(20,35,52),border=primary?RGB(94,241,204):ui::Border,ink=primary?ui::AccentInk:ui::Text;
        if(id==STRETCH){fill=ui::Inset;ink=ui::Muted;}
        if(hover&&!disabled){fill=primary?RGB(98,241,204):RGB(29,49,68);border=primary?ui::Accent:RGB(65,101,125);}
        if(selected&&!disabled)fill=primary?RGB(47,185,153):RGB(10,25,41);
        if(disabled){fill=RGB(19,29,41);ink=ui::Dim;border=RGB(29,42,57);}
        ui::rounded(dc,box,px(12),fill,(item.itemState&ODS_FOCUS)?ui::Accent:border);
        const bool compact=id==DIRECT||id==OPEN_PHONE;const int cx=int(box.right)-px(compact?17:24),cy=int((box.top+box.bottom)/2),size=px(compact?16:18);ui::icon(dc,id,cx,cy,size,ink,id!=CONNECT||autoConnect);
        wchar_t label[160]{};GetWindowTextW(item.hwndItem,label,160);RECT text=box;text.left+=px(compact?9:12);text.right-=px(compact?32:44);ui::text(dc,label,text,(compact||id==STRETCH)?smallFont:normalFont,ink);
        if(id==CONTROL)ui::dot(dc,int(box.left)+px(14),cy,px(3),controlPreference?ui::Accent:ui::Dim);
    }
    void paintEmpty(HDC dc,RECT area){
        ui::fill(dc,area,ui::Inset);const int w=int(area.right-area.left),h=int(area.bottom-area.top),cx=int(area.left)+w/2,cy=int(area.top)+h/2-px(28);
        for(int x=int(area.left)+px(32);x<area.right;x+=px(36))for(int y=int(area.top)+px(28);y<area.bottom;y+=px(36))ui::dot(dc,x,y,1,RGB(20,38,56));
        if(w<px(280)||h<px(210))return;
        ui::rounded(dc,ui::rect(cx-px(80),cy-px(63),px(160),px(96)),px(15),RGB(14,30,46),RGB(48,78,101));
        ui::outline(dc,ui::rect(cx-px(70),cy-px(53),px(140),px(74)),px(8),RGB(36,59,80));
        ui::line(dc,cx,cy+px(34),cx,cy+px(51),RGB(65,100,123),px(2));ui::line(dc,cx-px(29),cy+px(52),cx+px(29),cy+px(52),RGB(65,100,123),px(2));
        ui::rounded(dc,ui::rect(cx+px(43),cy-px(27),px(43),px(81)),px(12),RGB(13,39,45),RGB(54,175,151));ui::line(dc,cx+px(55),cy+px(43),cx+px(73),cy+px(43),ui::Accent,px(2));
        ui::line(dc,cx-px(37),cy-px(18),cx+px(14),cy-px(18),RGB(55,140,129),px(2));ui::line(dc,cx+px(7),cy-px(25),cx+px(15),cy-px(18),ui::Accent,px(2));ui::line(dc,cx+px(7),cy-px(11),cx+px(15),cy-px(18),ui::Accent,px(2));
        ui::text(dc,L"شاشتك، بمساحة أكبر.",ui::rect(int(area.left)+px(16),cy+px(76),w-px(32),px(32)),headingFont,ui::Text,DT_CENTER|DT_RTLREADING|DT_SINGLELINE|DT_NOPREFIX);
        ui::text(dc,L"ابدأ المشاركة من الهاتف، أو أكمل الربط من اللوحة.",ui::rect(int(area.left)+px(18),cy+px(113),w-px(36),px(34)),smallFont,ui::Muted,DT_CENTER|DT_RTLREADING|DT_WORDBREAK|DT_NOPREFIX);
    }
    void loop(){
        HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        bool initialized=false;std::string last,saved,preferredHost;
        ULONGLONG nextDiscovery=0,nextReconnect=0,nextWaitingMessage=0;
        while(alive){
            if(!initialized){
                if(!retryRequested.exchange(false)){Sleep(100);continue;}
                Busy task(busy);
                try{adb->initialize();initialized=true;last=adb->remembered();saved=adb->savedEndpoint();{std::lock_guard<std::mutex> g(mutex);helperReady=true;endpointPrefill=saved;}setStatus(L"وصّل الهاتف بكابل USB (فعّل تصحيح USB ووافق على طلب السماح على الهاتف) للاتصال الفوري، أو اختر QR أو كود الاقتران للواي فاي. إذا كان الهاتف مقترنًا، ابدأ التقاط الشاشة.");}
                catch(const std::exception& e){{std::lock_guard<std::mutex> g(mutex);helperReady=false;pending.reset();}clearQr(L"ADB لم يبدأ. افتح تشخيص الاتصال من النافذة الرئيسية.");setStatus(L"تعذر تشغيل ربط ADB على الحاسوب: "+wide(e.what())+L" • زر التشخيص ينسخ التفاصيل. بعد الإصلاح اضغط اتصالًا يدويًا أو إقرانًا لإعادة التهيئة.");}
                continue;
            }
            try{
                std::unique_ptr<Request> request;{std::lock_guard<std::mutex> g(mutex);request=std::move(pending);}
                if(request){
                    Busy task(busy);bool trustOk=true;
                    if(request->pairing){
                        setStatus(L"جارٍ الإقران الرسمي بالكود • مهلة المحاولة 10 ثوانٍ");
                        Secret input;input.value=std::move(request->code);input.value+='\n';
                        auto result=adb->run({"pair",request->pairingAddress},input.value,10000);wipe(input.value);trustOk=paired(result);
                        if(!trustOk)setStatus(failure(result,true));
                        else {last.clear();saved.clear();preferredHost=request->pairingAddress;setStatus(L"نجح الإقران بالكود. جارٍ البحث عن اتصال الهاتف؛ لا تحتاج إلى تكرار الإقران.");}
                    }
                    if(trustOk&&!request->connectionAddress.empty()){
                        setStatus(L"جارٍ التحقق من منفذ TLS ثم الاتصال • لا نعتمد على mDNS في هذه الخطوة");
                        auto result=adb->connectManual(request->connectionAddress);
                        if(connected(result)){preferredHost=request->connectionAddress;last.clear();saved=request->connectionAddress;{std::lock_guard<std::mutex> g(mutex);endpointPrefill=saved;}autoConnect=true;setStatus(L"اتصل ADB بالهاتف. إن كان الالتقاط نشطًا سيُستخدم كما هو؛ وإلا وافق على بدء الالتقاط من تطبيق الهاتف.");}
                        else setStatus(failure(result,false));
                    }else if(trustOk&&request->pairing)setStatus(L"نجح الإقران. إذا لم يتصل تلقائيًا، أدخل عنوان ومنفذ الصفحة الرئيسية من زر «اتصال يدوي».");
                    nextDiscovery=0;nextReconnect=GetTickCount64()+15000;nextWaitingMessage=GetTickCount64()+12000;
                }
                bool hasQr=false;{std::lock_guard<std::mutex> g(mutex);hasQr=bool(qr);}
                if(!hasQr&&!autoConnect){Sleep(100);continue;}
                if(GetTickCount64()<nextDiscovery){Sleep(80);continue;}
                nextDiscovery=GetTickCount64()+(hasQr?700:1500);
                auto discovery=adb->run({"mdns","services"},{},2000);
                auto records=parse_mdns(discovery.output);
                {std::lock_guard<std::mutex> g(mutex);mdnsAvailable=!discovery.timeout&&discovery.code==0;mdnsCount=records.size();}
                Secret secret;std::string name;ULONGLONG until=0;uint64_t generation=0;
                {std::lock_guard<std::mutex> g(mutex);name=qrName;secret.value=qrSecret;until=qrEnd;generation=qrGeneration;}
                if(!name.empty()&&GetTickCount64()>=until){clearQr(L"انتهت مهلة QR. أنشئ رمزًا جديدًا، أو استعمل كود الاقتران مع العنوانين لتجاوز الاكتشاف.");setStatus(L"لم يكتمل QR خلال دقيقتين. استخدم الكود مع عنوان الاقتران وعنوان الاتصال؛ لا تترك الهاتف ينتظر بلا نهاية.");}
                else if(!name.empty()){
                    auto endpoint=pairing_endpoint(records,name);
                    if(!endpoint.empty()){
                        Busy task(busy);bool stillCurrent=false;
                        {std::lock_guard<std::mutex> g(mutex);stillCurrent=qrGeneration==generation&&bool(qr);if(stillCurrent)qrHint=L"عُثر على الهاتف المطابق. جارٍ الإقران الرسمي، بمهلة 10 ثوانٍ.";}
                        if(stillCurrent){refresh();setStatus(L"عُثر على هاتف QR المطابق • جارٍ الإقران الرسمي…");secret.value+='\n';auto result=adb->run({"pair",endpoint},secret.value,10000);wipe(secret.value);
                            if(paired(result)){preferredHost=endpoint;last.clear();saved.clear();autoConnect=true;clearQr(L"نجح الإقران الرسمي بـ QR",true);setStatus(L"نجح إقران QR. جارٍ الاتصال؛ إذا غاب الاكتشاف استخدم عنوان الاتصال اليدوي من الصفحة الرئيسية للهاتف.");
                                for(const auto& r:records)if(r.type=="_adb-tls-connect._tcp"&&same_private_host(r.address,endpoint)){try{auto resultConnect=adb->connectManual(r.address);if(connected(resultConnect))saved=r.address;}catch(const std::exception& e){setStatus(L"نجح الإقران، لكن الاتصال لم يكتمل: "+wide(e.what()));}break;}
                            }else{auto why=failure(result,true);clearQr(why);setStatus(why);}
                            nextWaitingMessage=GetTickCount64()+12000;nextReconnect=GetTickCount64()+15000;
                        }
                    }else if(GetTickCount64()+105000>=until){std::lock_guard<std::mutex> g(mutex);qrHint=L"الاكتشاف ينتظر هاتفًا مطابقًا. إذا بقي الهاتف على Pairing، استعمل «بالكود بدل QR» واكتب العنوانين؛ سبب غياب الإعلان غير مؤكد.";}
                    // Existing trusted sessions must not block a new QR attempt.
                    {std::lock_guard<std::mutex> g(mutex);hasQr=bool(qr);}if(hasQr)continue;
                }
                if(!autoConnect)continue;
                // USB transports come first from devices(): the cable wins
                // over Wi-Fi for the same phone, and a plugged-in phone is
                // an explicit choice. Selection order:
                //   1. the remembered phone (USB copy of it preferred);
                //   2. the phone just paired / manually addressed, unless
                //      its USB transport is also present (then USB);
                //   3. a single USB phone;
                //   4. a single known phone overall.
                // Several USB phones, or several wireless phones with no
                // remembered one, still stop and ask instead of guessing.
                auto devices=adb->devices(records);{std::lock_guard<std::mutex> g(mutex);deviceCount=devices.size();}
                struct Candidate{std::string serial,id,endpoint;bool usb=false,preferred=false;};
                std::vector<Candidate> candidates;std::set<std::string> physical;size_t queried=0;
                for(size_t i=0;i<devices.size()&&alive;i++){
                    const auto& device=devices[i];
                    std::string endpoint=device.usb?std::string():tls_endpoint_for_serial(device.serial,records);
                    bool preferred=!device.usb&&!preferredHost.empty()&&same_private_host(endpoint,preferredHost);
                    if(queried++>=4)break;
                    auto id=adb->identity(device.serial);if(id.empty())continue;
                    physical.insert(id);
                    candidates.push_back({device.serial,id,endpoint,device.usb,preferred});
                }
                std::string chosen,chosenId,chosenEndpoint;bool chosenUsb=false;
                auto pick=[&](const Candidate& c){chosen=c.serial;chosenId=c.id;chosenEndpoint=c.endpoint;chosenUsb=c.usb;};
                for(const auto& c:candidates)if(!last.empty()&&c.id==last&&(chosen.empty()||c.usb)){pick(c);if(c.usb)break;}
                if(chosen.empty()){
                    const Candidate* addressed=nullptr;
                    for(const auto& c:candidates)if(c.preferred){addressed=&c;break;}
                    if(addressed){
                        pick(*addressed);
                        for(const auto& c:candidates)if(c.usb&&c.id==addressed->id){pick(c);break;}
                    }
                }
                if(chosen.empty()){
                    std::set<std::string> usbPhones;
                    for(const auto& c:candidates)if(c.usb)usbPhones.insert(c.id);
                    if(usbPhones.size()==1){for(const auto& c:candidates)if(c.usb){pick(c);break;}}
                    else if(usbPhones.size()>1){setStatus(L"وُجد أكثر من هاتف موصول بـ USB. افصل الهواتف الأخرى أو استخدم «اتصال يدوي» بعنوان الهاتف المطلوب.");continue;}
                    else if(last.empty()&&physical.size()==1&&!candidates.empty())pick(candidates.front());
                    else if(last.empty()&&physical.size()>1){setStatus(L"وُجد أكثر من هاتف موثوق. وصّل الهاتف المطلوب بـ USB أو استخدم «اتصال يدوي» بعنوانه بدل الاختيار العشوائي.");continue;}
                }
                if(chosen.empty()){
                    if(!saved.empty()&&GetTickCount64()>=nextReconnect){nextReconnect=GetTickCount64()+15000;try{auto result=adb->connectManual(saved);if(connected(result)){nextDiscovery=0;setStatus(L"أُعيد اتصال الهاتف المقترن. في انتظار تطبيق الالتقاط.");}else setStatus(failure(result,false));}catch(const std::exception& e){setStatus(L"إعادة الاتصال بالعنوان المحفوظ لم تكتمل: "+wide(e.what())+L" • إذا تغير المنفذ استخدم «اتصال يدوي».");}}
                    else if(GetTickCount64()>=nextWaitingMessage){nextWaitingMessage=GetTickCount64()+30000;setStatus(L"لا يوجد هاتف متصل بعد. وصّل كابل USB مع تفعيل تصحيح USB والموافقة على طلب السماح على الهاتف، أو استخدم QR/الكود للواي فاي؛ بعد الإقران استخدم «اتصال يدوي» إذا تعطل الاكتشاف، بمنفذ الصفحة الرئيسية المختلف عن منفذ الكود.");}
                    continue;
                }
                bool pendingAction=false;{std::lock_guard<std::mutex> g(mutex);pendingAction=bool(pending)||bool(qr);}if(pendingAction)continue;
                if(openPhone.exchange(false)){
                    auto opened=adb->run({"-s",chosen,"shell","am","start","-n","dz.latchi.wifimirror/.MainActivity"},{},5000);
                    if(opened.code||opened.output.find("Error")!=std::string::npos){setStatus(L"الهاتف متصل لكن فتح التطبيق لم ينجح. تأكد من تثبيت APK المحدّث، ثم افتحه يدويًا.");nextWaitingMessage=GetTickCount64()+15000;}
                }
                auto s=std::make_shared<Session>(*adb,*renderer,chosen,chosenUsb);s->status=[this](const std::wstring& text){setStatus(text);};s->pcControl=controlPreference.load();
                {std::lock_guard<std::mutex> g(mutex);if(pending||qr||!autoConnect)continue;current=s;transportLabel=s->transportLabel();}
                s->run();bool streamed=s->frames()>0;
                {std::lock_guard<std::mutex> g(mutex);if(current==s){current.reset();transportLabel.clear();}}
                renderer->clear();refresh();
                if(streamed){last=chosenId;preferredHost.clear();
                    if(chosenUsb){adb->remember(last,saved);} // keep the saved Wi-Fi endpoint for later cable-free use
                    else{if(chosenEndpoint.empty())chosenEndpoint=adb->connectedEndpoint();adb->remember(last,chosenEndpoint);saved=chosenEndpoint;{std::lock_guard<std::mutex> g(mutex);endpointPrefill=saved;}}}
                if(alive)Sleep(200);
            }catch(const std::exception& e){setStatus(L"لم تكتمل هذه الخطوة: "+wide(e.what())+L" • يمكنك إعادة المحاولة أو استخدام الكود/الاتصال اليدوي.");nextDiscovery=GetTickCount64()+1500;nextWaitingMessage=GetTickCount64()+15000;Sleep(100);}
        }
        if(SUCCEEDED(co))CoUninitialize();
    }
    void paintTo(HDC target){
        RECT area{};GetClientRect(window,&area);if(!target||area.right<1||area.bottom<1)return;if(fullscreen){ui::fill(target,area,ui::Background);return;}HDC dc=paintBuffer.get(target,area.right,area.bottom);ui::fill(dc,area,ui::Background);
        if(!fullscreen){
            std::wstring text,transport;bool ready=false;{std::lock_guard<std::mutex> g(mutex);text=message;ready=helperReady;transport=transportLabel;}
            auto active=session();const bool live=active&&active->connected();
            ui::rounded(dc,ui::rect(px(24),px(22),px(46),px(46)),px(14),RGB(15,49,47),RGB(31,91,80));ui::icon(dc,FULLSCREEN,px(47),px(45),px(24),ui::Accent);
            ui::text(dc,L"LATCHI",ui::rect(px(84),px(17),px(180),px(34)),titleFont,ui::Text,DT_LEFT|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            ui::text(dc,L"WI-FI MIRROR  /  DESKTOP",ui::rect(px(86),px(52),px(270),px(18)),monoFont,ui::Muted,DT_LEFT|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            const int pillW=px(176),pillX=clientW-px(24)-pillW;ui::rounded(dc,ui::rect(pillX,px(30),pillW,px(32)),px(28),live?RGB(13,48,43):RGB(18,32,47),live?RGB(30,104,83):ui::Border);
            ui::dot(dc,pillX+px(17),px(46),px(4),live?ui::Accent:!autoConnect?ui::Amber:ui::Dim);
            std::wstring pill=live?(transport.empty()?std::wstring(L"متصل بالهاتف"):L"متصل • "+transport)
                :!autoConnect?L"الاتصال متوقف":ready?L"جاهز لربط الهاتف":L"جارٍ التهيئة…";
            ui::text(dc,pill,ui::rect(pillX+px(30),px(30),pillW-px(43),px(32)),smallFont,live?ui::Accent:ui::Muted);
            if(clientW>px(1100))ui::text(dc,L"اتصال محلي. مساحة بلا حدود.",ui::rect(px(420),px(28),pillX-px(444),px(34)),normalFont,ui::Muted);
            ui::line(dc,px(24),px(87),clientW-px(24),px(87),RGB(25,41,59));
            ui::rounded(dc,displayCard,px(22),ui::Card,ui::Border);ui::rounded(dc,sideCard,px(22),ui::Card,ui::Border);
            ui::text(dc,L"مرآة الهاتف",ui::rect(int(displayCard.left)+px(184),int(displayCard.top)+px(10),int(displayCard.right-displayCard.left)-px(204),px(27)),headingFont,ui::Text);
            ui::text(dc,L"PHONE DISPLAY  /  USB + WI-FI",ui::rect(int(displayCard.left)+px(184),int(displayCard.top)+px(39),int(displayCard.right-displayCard.left)-px(204),px(17)),monoFont,ui::Dim);
            const int sideX=int(sideCard.left)+px(18),sideW=int(sideCard.right-sideCard.left)-px(36);
            ui::text(dc,L"01  /  ربط الهاتف",ui::rect(sideX,sy(14),sideW,sh(26)),normalFont,ui::Text);
            ui::text(dc,L"طريقتان رسميتان. اختر الأسهل لك.",ui::rect(sideX,sy(42),sideW,sh(18)),smallFont,ui::Muted);
            ui::line(dc,sideX,sy(229),int(sideCard.right)-px(18),sy(229),ui::Border);
            ui::text(dc,L"02  /  إدارة الجلسة",ui::rect(sideX,sy(233),sideW,sh(23)),normalFont,ui::Muted);
            if(sideCard.bottom-sy(416)>px(32))ui::text(dc,L"لا حساب • لا خادم وسيط\nلا حاجة لإعادة الإقران كل مرة",ui::rect(sideX,sy(416),sideW,px(39)),smallFont,ui::Dim,DT_RIGHT|DT_RTLREADING|DT_WORDBREAK|DT_NOPREFIX);
            ui::text(dc,L"F11  /  ESC",ui::rect(int(displayCard.left)+px(18),int(displayCard.bottom)-px(45),px(125),px(28)),monoFont,ui::Dim,DT_LEFT|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            ui::dot(dc,px(30),clientH-px(36),px(3),live?ui::Accent:ui::Amber);
            ui::text(dc,text,ui::rect(px(45),clientH-px(52),clientW-px(260),px(40)),smallFont,ui::Muted,DT_RIGHT|DT_RTLREADING|DT_WORDBREAK|DT_END_ELLIPSIS|DT_NOPREFIX);
            ui::text(dc,L"DESKTOP alpha3  ·  x64",ui::rect(clientW-px(198),clientH-px(50),px(174),px(28)),monoFont,ui::Dim,DT_RIGHT|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        }
        BitBlt(target,0,0,area.right,area.bottom,dc,0,0,SRCCOPY);
    }
    void paint(){PAINTSTRUCT ps;HDC dc=BeginPaint(window,&ps);paintTo(dc);EndPaint(window,&ps);}

};
App* app=nullptr;

INT_PTR CALLBACK inputDialog(HWND dialog,UINT msg,WPARAM w,LPARAM l){
    if(app){auto color=app->dialogBrushes.color(msg,w);if(color)return color;}if(msg==WM_INITDIALOG)ui::darkCaption(dialog);
    auto* data=reinterpret_cast<Request*>(GetWindowLongPtrW(dialog,GWLP_USERDATA));
    if(msg==WM_INITDIALOG){data=reinterpret_cast<Request*>(l);SetWindowLongPtrW(dialog,GWLP_USERDATA,l);SendDlgItemMessageW(dialog,IDC_PAIR_ADDRESS,EM_SETLIMITTEXT,21,0);SendDlgItemMessageW(dialog,IDC_CONNECT_ADDRESS,EM_SETLIMITTEXT,21,0);SendDlgItemMessageW(dialog,IDC_PAIR_CODE,EM_SETLIMITTEXT,6,0);SetDlgItemTextW(dialog,IDC_CONNECT_ADDRESS,wide(data->connectionAddress).c_str());return TRUE;}
    if(msg==WM_COMMAND&&data){
        if(LOWORD(w)==IDCANCEL){SetDlgItemTextW(dialog,IDC_PAIR_CODE,L"");EndDialog(dialog,IDCANCEL);return TRUE;}
        if(LOWORD(w)==IDOK){
            wchar_t pairAddress[64]{},connectAddress[64]{},code[16]{};GetDlgItemTextW(dialog,IDC_PAIR_ADDRESS,pairAddress,64);GetDlgItemTextW(dialog,IDC_CONNECT_ADDRESS,connectAddress,64);GetDlgItemTextW(dialog,IDC_PAIR_CODE,code,16);
            auto clean=[](const wchar_t* input){std::wstring value=input;auto first=value.find_first_not_of(L" \t\r\n");if(first==std::wstring::npos)return std::string();auto last=value.find_last_not_of(L" \t\r\n");return utf8(value.substr(first,last-first+1));};
            std::string pair=clean(pairAddress),connection=clean(connectAddress);Secret entered;entered.value=clean(code);SecureZeroMemory(code,sizeof(code));
            bool valid=data->pairing?ipv4_port(pair)&&pairing_code(entered.value)&&(connection.empty()||(debug_endpoint(connection)&&connection!=pair&&same_private_host(pair,connection))):debug_endpoint(connection);
            if(!valid){MessageBoxW(dialog,data->pairing?L"اكتب عنوانًا محليًا بصيغة 192.168.1.5:37123 وكودًا من 6 أرقام (0–9). إن كتبت عنوان الاتصال الاختياري، يجب أن يكون للهاتف نفسه وبمنفذ مختلف عن الاقتران. لا تستخدم 5555.":L"اكتب عنوان IP:المنفذ من الصفحة الرئيسية للتصحيح اللاسلكي، لا نافذة الكود. عنوان محلي فقط، وليس 5555.",L"تحقق من العنوانين والكود",MB_OK|MB_ICONWARNING);return TRUE;}
            data->pairingAddress=std::move(pair);data->connectionAddress=std::move(connection);data->code=std::move(entered.value);SetDlgItemTextW(dialog,IDC_PAIR_CODE,L"");EndDialog(dialog,IDOK);return TRUE;
        }
    }
    return FALSE;
}
INT_PTR CALLBACK qrDialog(HWND dialog,UINT msg,WPARAM w,LPARAM l){
    if(app){auto color=app->dialogBrushes.color(msg,w);if(color)return color;}if(msg==WM_INITDIALOG)ui::darkCaption(dialog);
    auto* state=reinterpret_cast<App*>(GetWindowLongPtrW(dialog,GWLP_USERDATA));
    if(msg==WM_INITDIALOG){state=reinterpret_cast<App*>(l);SetWindowLongPtrW(dialog,GWLP_USERDATA,l);state->qrWindow=dialog;SetTimer(dialog,1,500,nullptr);PostMessageW(dialog,UPDATE,0,0);return TRUE;}
    if(!state)return FALSE;
    if(msg==WM_COMMAND&&(LOWORD(w)==IDCANCEL||LOWORD(w)==IDOK)){EndDialog(dialog,LOWORD(w));return TRUE;}
    if(msg==WM_DESTROY){KillTimer(dialog,1);state->qrWindow=nullptr;return TRUE;}
    if(msg==UPDATE||msg==WM_TIMER){std::wstring hint;bool done=false;{std::lock_guard<std::mutex> g(state->mutex);hint=state->qrHint;done=state->qrSucceeded;if(state->qr){auto remaining=state->qrEnd>GetTickCount64()?(state->qrEnd-GetTickCount64()+999)/1000:0;hint+=L"\nالمتبقي: "+std::to_wstring(remaining)+L" ثانية";}}SetDlgItemTextW(dialog,IDC_PAIR_HINT,hint.c_str());InvalidateRect(GetDlgItem(dialog,IDC_QR_IMAGE),nullptr,FALSE);if(done)EndDialog(dialog,IDCANCEL);return TRUE;}
    if(msg==WM_DRAWITEM&&w==IDC_QR_IMAGE){auto* item=reinterpret_cast<DRAWITEMSTRUCT*>(l);FillRect(item->hDC,&item->rcItem,static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));std::lock_guard<std::mutex> g(state->mutex);if(state->qr){int modules=state->qr->getSize();int size=std::min(item->rcItem.right-item->rcItem.left,item->rcItem.bottom-item->rcItem.top);int scale=std::max(1,size/(modules+8)),pixels=(modules+8)*scale,x=item->rcItem.left+(item->rcItem.right-item->rcItem.left-pixels)/2,y=item->rcItem.top+(item->rcItem.bottom-item->rcItem.top-pixels)/2;for(int yy=0;yy<modules;yy++)for(int xx=0;xx<modules;xx++)if(state->qr->getModule(xx,yy)){RECT r{x+(xx+4)*scale,y+(yy+4)*scale,x+(xx+5)*scale,y+(yy+5)*scale};FillRect(item->hDC,&r,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));}}return TRUE;}
    return FALSE;
}
INT_PTR CALLBACK diagnosticsDialog(HWND dialog,UINT msg,WPARAM w,LPARAM l){
    if(app){auto color=app->dialogBrushes.color(msg,w);if(color)return color;}if(msg==WM_INITDIALOG)ui::darkCaption(dialog);
    if(msg==WM_INITDIALOG){auto* state=reinterpret_cast<App*>(l);SetDlgItemTextW(dialog,IDC_DIAGNOSTICS_TEXT,state->diagnostics().c_str());return TRUE;}
    if(msg==WM_COMMAND){if(LOWORD(w)==IDCANCEL){EndDialog(dialog,IDCANCEL);return TRUE;}if(LOWORD(w)==IDC_COPY_DIAGNOSTICS){HWND edit=GetDlgItem(dialog,IDC_DIAGNOSTICS_TEXT);int n=GetWindowTextLengthW(edit);if(n>0&&n<32768&&OpenClipboard(dialog)){HGLOBAL data=GlobalAlloc(GMEM_MOVEABLE,size_t(n+1)*sizeof(wchar_t));if(data){auto* text=static_cast<wchar_t*>(GlobalLock(data));if(text){GetWindowTextW(edit,text,n+1);GlobalUnlock(data);EmptyClipboard();if(!SetClipboardData(CF_UNICODETEXT,data))GlobalFree(data);}else GlobalFree(data);}CloseClipboard();}return TRUE;}}
    return FALSE;
}

int androidKey(WPARAM key,LPARAM bits){if(key>='A'&&key<='Z')return 29+int(key-'A');if(key>='0'&&key<='9')return 7+int(key-'0');if(key>=VK_F1&&key<=VK_F10)return 131+int(key-VK_F1);switch(key){case VK_RETURN:return 66;case VK_SPACE:return 62;case VK_TAB:return 61;case VK_BACK:return 67;case VK_ESCAPE:return 4;case VK_LEFT:return 21;case VK_UP:return 19;case VK_RIGHT:return 22;case VK_DOWN:return 20;case VK_DELETE:return 112;case VK_INSERT:return 124;case VK_HOME:return 122;case VK_END:return 123;case VK_PRIOR:return 92;case VK_NEXT:return 93;case VK_SHIFT:return ((bits>>16)&255)==0x36?60:59;case VK_CONTROL:return (bits&(1<<24))?114:113;case VK_MENU:return (bits&(1<<24))?58:57;case VK_OEM_COMMA:return 55;case VK_OEM_PERIOD:return 56;case VK_OEM_MINUS:return 69;case VK_OEM_PLUS:return 70;case VK_OEM_1:return 74;case VK_OEM_2:return 76;case VK_OEM_3:return 68;case VK_OEM_4:return 71;case VK_OEM_5:return 73;case VK_OEM_6:return 72;case VK_OEM_7:return 75;default:return 0;}}
int meta(){int m=0;if(GetKeyState(VK_SHIFT)&0x8000)m|=1;if(GetKeyState(VK_MENU)&0x8000)m|=2;if(GetKeyState(VK_CONTROL)&0x8000)m|=0x1000;return m;}
bool keyboard(UINT msg,WPARAM key,LPARAM bits){
    if((msg==WM_KEYDOWN||msg==WM_KEYUP)&&key=='V'&&(GetKeyState(VK_CONTROL)&0x8000)&&(GetKeyState(VK_SHIFT)&0x8000)){
        if(msg==WM_KEYDOWN&&!(bits&(LPARAM(1)<<30)))app->toggleVivid();
        return true;
    }
    if(msg==WM_KEYDOWN&&key==VK_F11){if(bits&(LPARAM(1)<<30))return true;if((GetKeyState(VK_CONTROL)&0x8000)&&(GetKeyState(VK_SHIFT)&0x8000))app->toggleStretch();else app->toggleFullscreen();return true;}if(msg==WM_KEYDOWN&&key==VK_ESCAPE&&app->fullscreen){app->toggleFullscreen();return true;}if((GetKeyState(VK_MENU)&0x8000)&&key==VK_F4)return false;int code=androidKey(key,bits);auto s=app->session();if(s&&code){s->key(msg==WM_KEYUP||msg==WM_SYSKEYUP?1:0,code,meta());return true;}return false;}
LRESULT CALLBACK videoProc(HWND window,UINT msg,WPARAM w,LPARAM l){if(!app)return DefWindowProcW(window,msg,w,l);switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(window,&ps);auto active=app->session();if(!active||!active->connected()){RECT area{};GetClientRect(window,&area);app->paintEmpty(dc,area);}EndPaint(window,&ps);return 0;}
    case WM_PRINTCLIENT:{auto active=app->session();if(!active||!active->connected()){RECT area{};GetClientRect(window,&area);app->paintEmpty(reinterpret_cast<HDC>(w),area);}return 0;}
    case WM_KEYDOWN:case WM_KEYUP:case WM_SYSKEYDOWN:case WM_SYSKEYUP:if(msg==WM_KEYDOWN&&w==VK_TAB){auto active=app->session();if(!active||!active->connected()){HWND next=GetNextDlgTabItem(app->window,GetFocus(),(GetKeyState(VK_SHIFT)&0x8000)!=0);if(next)SetFocus(next);return 0;}}if(keyboard(msg,w,l))return 0;break;
    case WM_LBUTTONDOWN:case WM_LBUTTONUP:case WM_MOUSEMOVE:{if(!app->renderer)return 0;auto s=app->session();if(!s)return 0;Rect r=app->renderer->viewport();int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);uint16_t nx=0,ny=0;if(msg==WM_LBUTTONDOWN){if(!normalize(r,x,y,nx,ny))return 0;SetFocus(window);SetCapture(window);app->dragging=true;app->lastX=nx;app->lastY=ny;s->touch(0,nx,ny);}else if(app->dragging){if(r.w>1&&r.h>1){x=std::max(r.x,std::min(x,r.x+r.w-1));y=std::max(r.y,std::min(y,r.y+r.h-1));normalize(r,x,y,nx,ny);app->lastX=nx;app->lastY=ny;}else{nx=app->lastX;ny=app->lastY;}s->touch(msg==WM_LBUTTONUP?1:2,nx,ny);if(msg==WM_LBUTTONUP){app->dragging=false;ReleaseCapture();}}return 0;}
    case WM_CAPTURECHANGED:case WM_KILLFOCUS:{if(app->dragging){app->dragging=false;auto s=app->session();if(s)s->resetInput();}if(msg==WM_KILLFOCUS){auto s=app->session();if(s)s->resetInput();}return 0;}
    case WM_RBUTTONDOWN:{auto s=app->session();if(s){s->key(0,4,0);s->key(1,4,0);}return 0;}
    case WM_MOUSEWHEEL:case WM_MOUSEHWHEEL:{auto s=app->session();if(!s||!app->renderer)return 0;POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(window,&p);uint16_t nx=0,ny=0;if(normalize(app->renderer->viewport(),p.x,p.y,nx,ny))s->scroll(nx,ny,msg==WM_MOUSEHWHEEL?GET_WHEEL_DELTA_WPARAM(w):0,msg==WM_MOUSEWHEEL?GET_WHEEL_DELTA_WPARAM(w):0);return 0;}
}return DefWindowProcW(window,msg,w,l);}


LRESULT CALLBACK buttonProc(HWND window,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR){
    if(msg==WM_ERASEBKGND)return 1;
    if(app){
        if(msg==WM_MOUSEMOVE&&app->hoverButton!=window){HWND before=app->hoverButton;app->hoverButton=window;if(before)InvalidateRect(before,nullptr,FALSE);TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,window,0};TrackMouseEvent(&track);InvalidateRect(window,nullptr,FALSE);}
        if(msg==WM_MOUSELEAVE&&app->hoverButton==window){app->hoverButton=nullptr;InvalidateRect(window,nullptr,FALSE);}
        if(msg==WM_KEYDOWN&&w==VK_TAB){HWND next=GetNextDlgTabItem(app->window,window,(GetKeyState(VK_SHIFT)&0x8000)!=0);if(next)SetFocus(next);return 0;}
        if(msg==WM_KEYDOWN&&w==VK_RETURN){SendMessageW(app->window,WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(window),BN_CLICKED),reinterpret_cast<LPARAM>(window));return 0;}
        if((msg==WM_KEYDOWN||msg==WM_KEYUP)&&(w==VK_F11||(w==VK_ESCAPE&&app->fullscreen)||(w=='V'&&(GetKeyState(VK_CONTROL)&0x8000)&&(GetKeyState(VK_SHIFT)&0x8000)))){keyboard(msg,w,l);return 0;}
    }
    return DefSubclassProc(window,msg,w,l);
}

LRESULT CALLBACK mainProc(HWND window,UINT msg,WPARAM w,LPARAM l){
    if(!app)return DefWindowProcW(window,msg,w,l);
    switch(msg){
    case WM_SIZE:if(app->videoWindow)app->layout();return 0;
    case WM_GETMINMAXINFO:{auto* i=reinterpret_cast<MINMAXINFO*>(l);if(!app->fullscreen){MONITORINFO monitor{sizeof(monitor)};GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);i->ptMinTrackSize={std::min<LONG>(app->px(960),monitor.rcWork.right-monitor.rcWork.left),std::min<LONG>(app->px(680),monitor.rcWork.bottom-monitor.rcWork.top)};}return 0;}
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:app->paint();return 0;
    case WM_PRINTCLIENT:app->paintTo(reinterpret_cast<HDC>(w));return 0;
    case WM_DRAWITEM:if(w>=101&&w<=109){app->drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(l));return TRUE;}break;
    case UPDATE:{InvalidateRect(window,nullptr,FALSE);auto active=app->session();if(app->videoWindow&&(!active||!active->connected()))InvalidateRect(app->videoWindow,nullptr,FALSE);app->updateButtonLabels();return 0;}
    case WM_COMMAND:switch(LOWORD(w)){
        case PAIR:app->showQr();break;
        case CODE:app->showInput(true);break;
        case DIRECT:app->showInput(false);break;
        case DIAGNOSTICS:DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_DIAGNOSTICS),window,diagnosticsDialog,reinterpret_cast<LPARAM>(app));break;
        case OPEN_PHONE:app->autoConnect=true;app->retryRequested=true;app->openPhone=true;app->stopCurrent();app->setStatus(L"سيُفتح تطبيق الهاتف المقترن بعد الاتصال. موافقة التقاط الشاشة تبقى على الهاتف.");break;
        case CONNECT:{bool connect=!app->autoConnect.load();app->autoConnect=connect;if(!connect){app->stopCurrent();app->setStatus(L"اتصال الحاسوب متوقف. الالتقاط على الهاتف قد يبقى نشطًا؛ أوقفه من الهاتف إن أردت.");}else{app->retryRequested=true;app->setStatus(L"استؤنف الاتصال التلقائي؛ إذا تغير منفذ الهاتف استخدم «اتصال يدوي».");}break;}
        case FULLSCREEN:app->toggleFullscreen();break;
        case STRETCH:app->toggleStretch();break;
        case CONTROL:{bool enabled=!app->controlPreference.load();app->controlPreference=enabled;auto s=app->session();if(s){s->resetInput();s->pcControl=enabled;}app->updateButtonLabels();break;}
    }return 0;
    case WM_KEYDOWN:case WM_KEYUP:case WM_SYSKEYDOWN:case WM_SYSKEYUP:if(msg==WM_KEYDOWN&&w==VK_TAB){auto active=app->session();if(!active||!active->connected()){HWND next=GetNextDlgTabItem(app->window,GetFocus(),(GetKeyState(VK_SHIFT)&0x8000)!=0);if(next)SetFocus(next);return 0;}}if(keyboard(msg,w,l))return 0;break;
    case WM_CLOSE:app->alive=false;app->stopCurrent();DestroyWindow(window);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(window,msg,w,l);
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show){
    Handle singleton(CreateMutexW(nullptr,TRUE,L"Local\\LATCHIWiFiMirror.v1"));if(GetLastError()==ERROR_ALREADY_EXISTS){MessageBoxW(nullptr,L"تطبيق LATCHI Wi-Fi Mirror مفتوح بالفعل.",L"LATCHI",MB_OK);return 0;}
    HRESULT co=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);WSADATA data{};if(WSAStartup(MAKEWORD(2,2),&data))return 1;HRESULT mf=MFStartup(MF_VERSION,MFSTARTUP_LITE);
    int result=1;
    try{
        check(mf,"Media Foundation initialization (Windows N/KN requires Media Feature Pack)");SetProcessDPIAware();INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES};InitCommonControlsEx(&controls);App state;app=&state;
        WNDCLASSEXW wc{sizeof(wc)};wc.hInstance=instance;wc.lpfnWndProc=mainProc;wc.lpszClassName=L"LATCHIWiFiMirrorWindow";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));RegisterClassExW(&wc);wc.lpfnWndProc=videoProc;wc.lpszClassName=L"LATCHIWiFiMirrorSurface";RegisterClassExW(&wc);
        state.createFonts();RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);int width=std::min<int>(state.px(1240),int(work.right-work.left)-state.px(32)),height=std::min<int>(state.px(820),int(work.bottom-work.top)-state.px(32));
        state.window=CreateWindowExW(WS_EX_CONTROLPARENT,L"LATCHIWiFiMirrorWindow",L"LATCHI Wi-Fi Mirror • Desktop alpha3",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,work.left+(work.right-work.left-width)/2,work.top+(work.bottom-work.top-height)/2,width,height,nullptr,nullptr,instance,nullptr);if(!state.window)throw std::runtime_error("Window creation failed");ui::darkCaption(state.window);
        state.videoWindow=CreateWindowExW(0,L"LATCHIWiFiMirrorSurface",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,1,1,state.window,nullptr,instance,nullptr);
        const wchar_t* labels[]={L"إقران باستخدام QR",L"إقران بكود من 6 أرقام",L"اتصال يدوي",L"فتح الهاتف",L"إيقاف الاتصال",L"ملء الشاشة",L"تحكّم الحاسوب: مفعّل",L"تشخيص الاتصال",L"ملء الشاشة: تمديد كامل"};int ids[]={PAIR,CODE,DIRECT,OPEN_PHONE,CONNECT,FULLSCREEN,CONTROL,DIAGNOSTICS,STRETCH};
        for(int i=0;i<9;i++){state.buttons[i]=CreateWindowExW(0,L"BUTTON",labels[i],WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,0,0,1,1,state.window,reinterpret_cast<HMENU>(INT_PTR(ids[i])),instance,nullptr);SendMessageW(state.buttons[i],WM_SETFONT,reinterpret_cast<WPARAM>((i==2||i==3||i==8)?state.smallFont:state.normalFont),TRUE);SetWindowSubclass(state.buttons[i],buttonProc,1,0);}
        state.tooltips=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,state.window,nullptr,instance,nullptr);
        HWND tips=state.tooltips;
        if(tips){
            SendMessageW(tips,TTM_SETMAXTIPWIDTH,0,state.px(360));
            const wchar_t* help[]={L"امسح الرمز بماسح التصحيح اللاسلكي في إعدادات Android.",L"استخدم الكود وعنوان الاقتران الظاهرين على الهاتف.",L"منفذ الصفحة الرئيسية للتصحيح اللاسلكي، لا منفذ الاقتران.",L"فتح التطبيق المقترن؛ تبقى موافقة التقاط الشاشة على الهاتف.",L"إيقاف أو استئناف اتصال الحاسوب فقط.",L"F11 للدخول؛ Esc للعودة. تُخفى الواجهة لعرض الصورة فقط.",L"تفعيل أو إيقاف إدخال الماوس ولوحة المفاتيح ويد XInput.",L"ملخص محلي قابل للنسخ، لا يتضمن أسرار الاقتران.",L"تمديد كامل الصورة دون قص، أو النسبة الأصلية. تبديل داخل ملء الشاشة: Ctrl + Shift + F11."};
            for(int i=0;i<9;i++){TTTOOLINFOW tool{sizeof(tool)};tool.uFlags=TTF_IDISHWND|TTF_SUBCLASS|TTF_RTLREADING;tool.hwnd=state.window;tool.uId=reinterpret_cast<UINT_PTR>(state.buttons[i]);tool.lpszText=const_cast<wchar_t*>(help[i]);SendMessageW(tips,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));}
        }
        state.renderer=std::make_unique<Renderer>(state.videoWindow);state.adb=std::make_unique<Adb>();state.loadDisplayPreference();state.layout();ShowWindow(state.window,show);UpdateWindow(state.window);state.worker=std::thread(&App::loop,&state);
        MSG message;while(GetMessageW(&message,nullptr,0,0)>0){TranslateMessage(&message);DispatchMessageW(&message);}result=0;app=nullptr;
    }catch(const std::exception& e){MessageBoxW(nullptr,wide(e.what()).c_str(),L"LATCHI Wi-Fi Mirror",MB_ICONERROR|MB_OK);app=nullptr;}
    if(SUCCEEDED(mf))MFShutdown();WSACleanup();if(SUCCEEDED(co))CoUninitialize();return result;
}
