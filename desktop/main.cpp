#include "session.hpp"
#include "resource.h"
#include "../third_party/qrcodegen/qrcodegen.hpp"
#include <mfapi.h>
#include <windowsx.h>
#include <commctrl.h>
#include <set>
#include <deque>

namespace {
using namespace lwm;
constexpr UINT UPDATE=WM_APP+1;
constexpr int PAIR=101,OPEN_PHONE=102,CONNECT=103,FULLSCREEN=104,CONTROL=105,CODE=106,DIRECT=107,DIAGNOSTICS=108;
struct App;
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
    HWND window=nullptr,videoWindow=nullptr;
    HFONT titleFont=nullptr,normalFont=nullptr,smallFont=nullptr;
    HWND buttons[8]{};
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
    bool fullscreen=false,dragging=false;uint16_t lastX=0,lastY=0;
    WINDOWPLACEMENT placement{sizeof(placement)};LONG_PTR savedStyle=0;
    int side=350,header=80,clientW=1100,clientH=750;
    ~App(){alive=false;stopCurrent();if(worker.joinable())worker.join();clearQr();renderer.reset();for(HFONT f:{titleFont,normalFont,smallFont})if(f)DeleteObject(f);}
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
        std::wstring text=L"LATCHI Wi-Fi Mirror 0.1.0-alpha2 / x64\r\nBundled official ADB: 37.0.1 / private loopback 15379\r\n";
        text+=helperReady?L"ADB startup: READY\r\n":L"ADB startup: NOT READY (see status below)\r\n";
        text+=mdnsAvailable?L"mDNS last query: OK\r\n":L"mDNS last query: unavailable or not queried; manual pairing remains available\r\n";
        text+=L"TLS discovery records: "+std::to_wstring(mdnsCount)+L"; online eligible transports: "+std::to_wstring(deviceCount)+L"\r\n";
        text+=L"Pairing/connection task: "+std::wstring(busy?L"BUSY (bounded timeout)":L"IDLE")+L"\r\n\r\n"+message+L"\r\n\r\n";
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
    void layout(){
        RECT r{};GetClientRect(window,&r);clientW=r.right;clientH=r.bottom;
        if(fullscreen){for(HWND b:buttons)ShowWindow(b,SW_HIDE);MoveWindow(videoWindow,0,0,clientW,clientH,TRUE);}
        else {for(HWND b:buttons)ShowWindow(b,SW_SHOW);int y=header+12;for(int i=0;i<8;i++){MoveWindow(buttons[i],22,y,side-44,36,TRUE);y+=42;}MoveWindow(videoWindow,side+12,header,std::max(1,clientW-side-32),std::max(1,clientH-header-24),TRUE);}
        if(renderer)try{renderer->resize();}catch(const std::exception& e){setStatus(L"عرض احتياطي: "+wide(e.what()));renderer->forceSoftware();}
        auto s=session();if(s)s->requestVideoRefresh();InvalidateRect(window,nullptr,TRUE);
    }
    void toggleFullscreen(){
        if(!fullscreen){savedStyle=GetWindowLongPtrW(window,GWL_STYLE);GetWindowPlacement(window,&placement);MONITORINFO monitor{sizeof(monitor)};GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);SetWindowLongPtrW(window,GWL_STYLE,savedStyle&~WS_OVERLAPPEDWINDOW);fullscreen=true;SetWindowPos(window,HWND_TOP,monitor.rcMonitor.left,monitor.rcMonitor.top,monitor.rcMonitor.right-monitor.rcMonitor.left,monitor.rcMonitor.bottom-monitor.rcMonitor.top,SWP_FRAMECHANGED|SWP_SHOWWINDOW);}
        else{fullscreen=false;SetWindowLongPtrW(window,GWL_STYLE,savedStyle);SetWindowPlacement(window,&placement);SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);}
        layout();SetFocus(videoWindow);
    }
    void loop(){
        HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        bool initialized=false;std::string last,saved,preferredHost;
        ULONGLONG nextDiscovery=0,nextReconnect=0,nextWaitingMessage=0;
        while(alive){
            if(!initialized){
                if(!retryRequested.exchange(false)){Sleep(100);continue;}
                Busy task(busy);
                try{adb->initialize();initialized=true;last=adb->remembered();saved=adb->savedEndpoint();{std::lock_guard<std::mutex> g(mutex);helperReady=true;endpointPrefill=saved;}setStatus(L"اختر QR أو كود الاقتران. إذا كان الهاتف مقترنًا، ابدأ التقاط الشاشة أو استخدم الاتصال اليدوي.");}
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
                auto devices=adb->wirelessDevices(records);{std::lock_guard<std::mutex> g(mutex);deviceCount=devices.size();}
                std::string chosen,chosenId,chosenEndpoint;std::set<std::string> physical;size_t queried=0;
                for(size_t i=0;i<devices.size()&&alive;i++){
                    const auto& serial=devices[i];auto endpoint=tls_endpoint_for_serial(serial,records);
                    if(!preferredHost.empty()&&!same_private_host(endpoint,preferredHost))continue;
                    if(queried++>=4)break;
                    auto id=adb->identity(serial);if(id.empty()||!physical.insert(id).second)continue;
                    if((!last.empty()&&id==last)||(last.empty()&&chosen.empty())){chosen=serial;chosenId=id;chosenEndpoint=endpoint;}
                }
                if(last.empty()&&preferredHost.empty()&&physical.size()>1){setStatus(L"وُجد أكثر من هاتف موثوق. استخدم «اتصال يدوي» بعنوان الهاتف المطلوب بدل الاختيار العشوائي.");continue;}
                if(chosen.empty()){
                    if(!saved.empty()&&GetTickCount64()>=nextReconnect){nextReconnect=GetTickCount64()+15000;try{auto result=adb->connectManual(saved);if(connected(result)){nextDiscovery=0;setStatus(L"أُعيد اتصال الهاتف المقترن. في انتظار تطبيق الالتقاط.");}else setStatus(failure(result,false));}catch(const std::exception& e){setStatus(L"إعادة الاتصال بالعنوان المحفوظ لم تكتمل: "+wide(e.what())+L" • إذا تغير المنفذ استخدم «اتصال يدوي».");}}
                    else if(GetTickCount64()>=nextWaitingMessage){nextWaitingMessage=GetTickCount64()+30000;setStatus(L"لا يوجد هاتف متصل بعد. QR والكود بديلان رسميان؛ بعد الإقران استخدم «اتصال يدوي» إذا تعطل الاكتشاف، بمنفذ الصفحة الرئيسية المختلف عن منفذ الكود.");}
                    continue;
                }
                bool pendingAction=false;{std::lock_guard<std::mutex> g(mutex);pendingAction=bool(pending)||bool(qr);}if(pendingAction)continue;
                if(openPhone.exchange(false)){
                    auto opened=adb->run({"-s",chosen,"shell","am","start","-n","dz.latchi.wifimirror/.MainActivity"},{},5000);
                    if(opened.code||opened.output.find("Error")!=std::string::npos){setStatus(L"الهاتف متصل لكن فتح التطبيق لم ينجح. تأكد من تثبيت APK المحدّث، ثم افتحه يدويًا.");nextWaitingMessage=GetTickCount64()+15000;}
                }
                auto s=std::make_shared<Session>(*adb,*renderer,chosen);s->status=[this](const std::wstring& text){setStatus(text);};s->pcControl=controlPreference.load();
                {std::lock_guard<std::mutex> g(mutex);if(pending||qr||!autoConnect)continue;current=s;}
                s->run();bool streamed=s->frames()>0;
                {std::lock_guard<std::mutex> g(mutex);if(current==s)current.reset();}
                renderer->clear();refresh();
                if(streamed){last=chosenId;preferredHost.clear();if(chosenEndpoint.empty())chosenEndpoint=adb->connectedEndpoint();adb->remember(last,chosenEndpoint);saved=chosenEndpoint;{std::lock_guard<std::mutex> g(mutex);endpointPrefill=saved;}}
                if(alive)Sleep(200);
            }catch(const std::exception& e){setStatus(L"لم تكتمل هذه الخطوة: "+wide(e.what())+L" • يمكنك إعادة المحاولة أو استخدام الكود/الاتصال اليدوي.");nextDiscovery=GetTickCount64()+1500;nextWaitingMessage=GetTickCount64()+15000;Sleep(100);}
        }
        if(SUCCEEDED(co))CoUninitialize();
    }
    void paint(){
        PAINTSTRUCT ps;HDC dc=BeginPaint(window,&ps);RECT area{};GetClientRect(window,&area);HDC mem=CreateCompatibleDC(dc);HBITMAP bitmap=CreateCompatibleBitmap(dc,std::max<LONG>(1,area.right),std::max<LONG>(1,area.bottom));auto old=SelectObject(mem,bitmap);HBRUSH bg=CreateSolidBrush(RGB(11,18,32));FillRect(mem,&area,bg);DeleteObject(bg);SetBkMode(mem,TRANSPARENT);
        if(!fullscreen){auto draw=[&](const std::wstring& text,RECT r,HFONT font,COLORREF color,UINT flags=DT_RIGHT|DT_RTLREADING|DT_WORDBREAK|DT_NOPREFIX){SelectObject(mem,font);SetTextColor(mem,color);DrawTextW(mem,text.c_str(),-1,&r,flags);};
            draw(L"LATCHI",{26,18,220,58},titleFont,RGB(69,223,193),DT_LEFT|DT_NOPREFIX);draw(L"Wi-Fi Mirror",{185,24,440,60},normalFont,RGB(245,248,255),DT_LEFT|DT_NOPREFIX);draw(L"نفس الشبكة · QR أو كود رسمي · بلا خادم",{450,25,clientW-30,65},normalFont,RGB(157,177,204));
            RECT separator{side,header,side+1,clientH-22};HBRUSH line=CreateSolidBrush(RGB(39,54,76));FillRect(mem,&separator,line);DeleteObject(line);
            std::wstring text;{std::lock_guard<std::mutex> g(mutex);text=message;}
            draw(text,{24,header+358,side-22,std::min(clientH-65,header+495)},normalFont,RGB(193,210,232));
            if(clientH>770)draw(L"الترتيب: إقران رسمي مرة واحدة ← اتصال ADB ← موافقة التقاط الشاشة لكل جلسة.\nإذا كان الهاتف يقول إن الالتقاط نشطًا، لا تكرر البدء؛ أكمل اتصال الحاسوب.",{24,header+505,side-24,clientH-72},smallFont,RGB(144,165,193));
            draw(L"0.1.0-alpha2 • Windows x64\nF11 ملء الشاشة • Esc عودة • الصورة دون قص",{24,clientH-55,side-22,clientH-10},smallFont,RGB(108,132,164));
        }
        BitBlt(dc,0,0,area.right,area.bottom,mem,0,0,SRCCOPY);SelectObject(mem,old);DeleteObject(bitmap);DeleteDC(mem);EndPaint(window,&ps);
    }
};
App* app=nullptr;

INT_PTR CALLBACK inputDialog(HWND dialog,UINT msg,WPARAM w,LPARAM l){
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
    if(msg==WM_INITDIALOG){auto* state=reinterpret_cast<App*>(l);SetDlgItemTextW(dialog,IDC_DIAGNOSTICS_TEXT,state->diagnostics().c_str());return TRUE;}
    if(msg==WM_COMMAND){if(LOWORD(w)==IDCANCEL){EndDialog(dialog,IDCANCEL);return TRUE;}if(LOWORD(w)==IDC_COPY_DIAGNOSTICS){HWND edit=GetDlgItem(dialog,IDC_DIAGNOSTICS_TEXT);int n=GetWindowTextLengthW(edit);if(n>0&&n<32768&&OpenClipboard(dialog)){HGLOBAL data=GlobalAlloc(GMEM_MOVEABLE,size_t(n+1)*sizeof(wchar_t));if(data){auto* text=static_cast<wchar_t*>(GlobalLock(data));if(text){GetWindowTextW(edit,text,n+1);GlobalUnlock(data);EmptyClipboard();if(!SetClipboardData(CF_UNICODETEXT,data))GlobalFree(data);}else GlobalFree(data);}CloseClipboard();}return TRUE;}}
    return FALSE;
}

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


LRESULT CALLBACK mainProc(HWND window,UINT msg,WPARAM w,LPARAM l){
    if(!app)return DefWindowProcW(window,msg,w,l);
    switch(msg){
    case WM_SIZE:if(app->videoWindow)app->layout();return 0;
    case WM_GETMINMAXINFO:{auto* i=reinterpret_cast<MINMAXINFO*>(l);if(!app->fullscreen)i->ptMinTrackSize={980,680};return 0;}
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:app->paint();return 0;
    case UPDATE:InvalidateRect(window,nullptr,FALSE);if(app->videoWindow)InvalidateRect(app->videoWindow,nullptr,FALSE);if(app->buttons[4])SetWindowTextW(app->buttons[4],app->autoConnect?L"إيقاف الاتصال":L"استئناف الاتصال التلقائي");return 0;
    case WM_COMMAND:switch(LOWORD(w)){
        case PAIR:app->showQr();break;
        case CODE:app->showInput(true);break;
        case DIRECT:app->showInput(false);break;
        case DIAGNOSTICS:DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_DIAGNOSTICS),window,diagnosticsDialog,reinterpret_cast<LPARAM>(app));break;
        case OPEN_PHONE:app->autoConnect=true;app->retryRequested=true;app->openPhone=true;app->stopCurrent();app->setStatus(L"سيُفتح تطبيق الهاتف المقترن بعد الاتصال. موافقة التقاط الشاشة تبقى على الهاتف.");break;
        case CONNECT:{bool connect=!app->autoConnect.load();app->autoConnect=connect;if(!connect){app->stopCurrent();app->setStatus(L"اتصال الحاسوب متوقف. الالتقاط على الهاتف قد يبقى نشطًا؛ أوقفه من الهاتف إن أردت.");}else{app->retryRequested=true;app->setStatus(L"استؤنف الاتصال التلقائي؛ إذا تغير منفذ الهاتف استخدم «اتصال يدوي».");}break;}
        case FULLSCREEN:app->toggleFullscreen();break;
        case CONTROL:{bool enabled=!app->controlPreference.load();app->controlPreference=enabled;auto s=app->session();if(s){s->resetInput();s->pcControl=enabled;}SetWindowTextW(app->buttons[6],enabled?L"تحكّم الحاسوب: مفعّل":L"تحكّم الحاسوب: متوقف");break;}
    }return 0;
    case WM_KEYDOWN:case WM_KEYUP:case WM_SYSKEYDOWN:case WM_SYSKEYUP:if(keyboard(msg,w,l))return 0;break;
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
        check(mf,"Media Foundation initialization (Windows N/KN requires Media Feature Pack)");SetProcessDPIAware();App state;app=&state;
        WNDCLASSEXW wc{sizeof(wc)};wc.hInstance=instance;wc.lpfnWndProc=mainProc;wc.lpszClassName=L"LATCHIWiFiMirrorWindow";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));RegisterClassExW(&wc);wc.lpfnWndProc=videoProc;wc.lpszClassName=L"LATCHIWiFiMirrorSurface";RegisterClassExW(&wc);
        state.titleFont=CreateFontW(-28,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");state.normalFont=CreateFontW(-17,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");state.smallFont=CreateFontW(-14,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        state.window=CreateWindowExW(0,L"LATCHIWiFiMirrorWindow",L"LATCHI Wi-Fi Mirror • x64 • alpha2",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1140,820,nullptr,nullptr,instance,nullptr);if(!state.window)throw std::runtime_error("Window creation failed");
        state.videoWindow=CreateWindowExW(0,L"LATCHIWiFiMirrorSurface",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,1,1,state.window,nullptr,instance,nullptr);
        const wchar_t* labels[]={L"إقران رسمي بـ QR",L"إقران بكود من 6 أرقام",L"اتصال يدوي بهاتف مقترن",L"فتح تطبيق الهاتف المقترن",L"إيقاف الاتصال",L"ملء الشاشة  F11",L"تحكّم الحاسوب: مفعّل",L"تشخيص الاتصال / نسخ الملخص"};int ids[]={PAIR,CODE,DIRECT,OPEN_PHONE,CONNECT,FULLSCREEN,CONTROL,DIAGNOSTICS};
        for(int i=0;i<8;i++){state.buttons[i]=CreateWindowExW(0,L"BUTTON",labels[i],WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,1,1,state.window,reinterpret_cast<HMENU>(INT_PTR(ids[i])),instance,nullptr);SendMessageW(state.buttons[i],WM_SETFONT,reinterpret_cast<WPARAM>(state.normalFont),TRUE);}
        state.renderer=std::make_unique<Renderer>(state.videoWindow);state.adb=std::make_unique<Adb>();state.layout();ShowWindow(state.window,show);UpdateWindow(state.window);state.worker=std::thread(&App::loop,&state);
        MSG message;while(GetMessageW(&message,nullptr,0,0)>0){TranslateMessage(&message);DispatchMessageW(&message);}result=0;app=nullptr;
    }catch(const std::exception& e){MessageBoxW(nullptr,wide(e.what()).c_str(),L"LATCHI Wi-Fi Mirror",MB_ICONERROR|MB_OK);app=nullptr;}
    if(SUCCEEDED(mf))MFShutdown();WSACleanup();if(SUCCEEDED(co))CoUninitialize();return result;
}
