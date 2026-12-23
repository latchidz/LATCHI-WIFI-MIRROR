#include "session.hpp"
#include <cctype>
#include <cstring>
namespace lwm {
int Session::addForward(const std::string& name){int p=adb_.forward(serial_,name);ports_.push_back(p);return p;}
void Session::run(){if(!running_)return;try{
    int port=addForward("latchi_wifi_coordinator_v1");coordinator_.connectLocal(port,6000,usb_?262144:0);coordinator_.integer(kMagic);coordinator_.integer(kVersion);wchar_t name[128];DWORD len=128;if(!GetComputerNameW(name,&len))wcscpy_s(name,L"LATCHI PC");coordinator_.text(utf8(name));
    if(coordinator_.integer()!=kMagic||coordinator_.integer()!=kVersion)throw std::runtime_error("Sender/receiver versions differ. Install BOTH alpha2 updates");token_=coordinator_.text();if(!hex_token(token_))throw std::runtime_error("Invalid session authorization");std::string v=coordinator_.text(),a=coordinator_.text();inputName_=coordinator_.text();guardName_=coordinator_.text();uint8_t allowed=0;coordinator_.read(&allowed,1);controlAllowed_=allowed!=0;
    // Pin every endpoint to one server-generated random prefix, not arbitrary local sockets.
    if(v.size()!=30||v.rfind("lwm_",0)!=0||!hex_token(v.substr(4,24),24)||v.substr(28)!="_v"||a!=v.substr(0,28)+"_a"||inputName_!=v.substr(0,28)+"_i"||guardName_!=v.substr(0,28)+"_g")throw std::runtime_error("Sender endpoint validation failed");
    video_.connectLocal(addForward(v),6000,usb_?4*1024*1024:0);video_.authenticate(token_);audio_.connectLocal(addForward(a),6000,usb_?512*1024:0);audio_.authenticate(token_);
    // An unchanged screen or disabled playback audio is not a dead connection.
    // The separate, finite-timeout coordinator heartbeat closes these sockets on loss.
    video_.receiveTimeout(0);audio_.receiveTimeout(0);
    if(!running_)throw std::runtime_error("Session cancelled");
    videoThread_=std::thread(&Session::videoLoop,this);audioThread_=std::thread(&Session::audioLoop,this);
    if(controlAllowed_)try{inputStart();}catch(const std::exception&){if(status)status(L"مسار التحكّم لم يتهيأ؛ انتظار الصورة مستقل عنه");}
    if(status)status(std::wstring(L"عبر ")+transportLabel()+L" • "+(frames_>0?(inputReady_?L"عُرضت الصورة • التحكّم متصل؛ الصوت حسب سماح المصدر":L"عُرضت الصورة • التحكّم غير جاهز أو متوقف") :L"الهاتف متصل • في انتظار فك وعرض أول إطار؛ الاتصال وحده ليس دليل عرض الصورة"));
    bool acknowledged=false;ULONGLONG nextInputRetry=GetTickCount64()+10000;
    while(running_){if(!acknowledged&&frames_>0){coordinator_.integer(4);acknowledged=true;}if(refreshVideo_.exchange(false))coordinator_.integer(3);coordinator_.integer(1);if(coordinator_.integer()!=1)break;coordinator_.read(&allowed,1);bool wasAllowed=controlAllowed_.exchange(allowed!=0);if(!wasAllowed&&controlAllowed_)nextInputRetry=0;if(!controlAllowed_){inputReady_=false;input_.close();queueChanged_.notify_all();}
        if(controlAllowed_&&!inputReady_&&GetTickCount64()>=nextInputRetry){nextInputRetry=GetTickCount64()+10000;try{inputStart();}catch(const std::exception&) {}}
        for(int i=0;i<20&&running_&&!refreshVideo_;i++)Sleep(100);}
}catch(const std::exception& e){if(running_&&status)status(L"الهاتف مرتبط بـ ADB لكن جلسة الصورة لم تبدأ: "+wide(e.what())+L" • افتح تطبيق الهاتف المحدّث ووافق على الالتقاط. إذا كان نشطًا بالفعل، راجع حالته بدل تكرار زر البدء.");}stop();join();}
void Session::stop(){running_=false;inputReady_=false;coordinator_.close();video_.close();audio_.close();input_.close();queueChanged_.notify_all();}
void Session::join(){for(auto* t:{&videoThread_,&audioThread_,&padThread_,&inputWriter_})if(t->joinable()&&t->get_id()!=std::this_thread::get_id())t->join();if(helper_){if(WaitForSingleObject(helper_.value,700)==WAIT_TIMEOUT)TerminateProcess(helper_.value,0);helper_.reset();}for(int p:ports_)adb_.removeForward(serial_,p);ports_.clear();}
void Session::videoLoop(){HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);try{Decoder decoder(renderer_);decoder.status=status;decoder.requestSync=[this]{requestVideoRefresh();};decoder.displayed=[this]{if(frames_.fetch_add(1)==0&&running_&&status)status(std::wstring(L"عبر ")+transportLabel()+L" • استقبل الحاسوب الصورة وفكّ أول إطار وعرضه • الالتقاط متصل");};std::array<uint8_t,32> header;while(running_){video_.read(header.data(),header.size());Header h=decode(header.data(),header.size());if(h.kind!=Kind::Video&&h.kind!=Kind::VideoConfig)throw std::runtime_error("Unexpected video packet");std::vector<uint8_t> data(h.size);video_.read(data.data(),data.size());screenW_=h.screenWidth;screenH_=h.screenHeight;if(h.kind==Kind::VideoConfig)decoder.configure(h,data);else{decoder.feed(h,data);}}}catch(const std::exception& e){if(running_&&status)status(L"انقطع مسار الصورة: "+wide(e.what()));stop();}if(SUCCEEDED(co))CoUninitialize();}
void Session::audioLoop(){try{std::array<uint8_t,32> header;audio_.read(header.data(),header.size());Header h=decode(header.data(),header.size());if(h.kind!=Kind::AudioConfig||h.size!=8)throw std::runtime_error("Unsupported audio config");uint8_t config[8];audio_.read(config,8);if(u32(config)!=48000||u16(config+4)!=2||u16(config+6)!=16)throw std::runtime_error("Unsupported audio format");AudioPlayer player(status);player.start();while(running_){audio_.read(header.data(),header.size());h=decode(header.data(),header.size());if(h.kind!=Kind::Audio)throw std::runtime_error("Unexpected audio packet");std::vector<uint8_t> block(h.size);audio_.read(block.data(),block.size());player.push(block);}}catch(const std::exception&){/* audio policy/disabled audio must never tear down the screen */}}
void Session::inputStart(){
    inputReady_=false;input_.close();queueChanged_.notify_all();
    if(padThread_.joinable())padThread_.join();if(inputWriter_.joinable())inputWriter_.join();
    {std::lock_guard<std::mutex>g(queueMutex_);inputQueue_.clear();}
    if(helper_){if(WaitForSingleObject(helper_.value,500)==WAIT_TIMEOUT)TerminateProcess(helper_.value,0);helper_.reset();}
    auto path=adb_.run({"-s",serial_,"shell","pm","path","dz.latchi.wifimirror"});if(path.code)throw std::runtime_error("Sender package unavailable");std::istringstream lines(path.output);std::string line,apk;while(std::getline(lines,line)){while(!line.empty()&&std::isspace(static_cast<unsigned char>(line.back())))line.pop_back();if(line.rfind("package:/data/app/",0)==0&&line.size()>9&&line.substr(line.size()-9)=="/base.apk"){apk=line.substr(8);break;}}
    if(apk.empty()||apk.size()>512||!std::all_of(apk.begin(),apk.end(),[](char c){return std::isalnum(static_cast<unsigned char>(c))||c=='/'||c=='-'||c=='_'||c=='='||c=='+'||c=='.'||c=='~';}))throw std::runtime_error("Package path rejected");
    std::string cmd="CLASSPATH='"+apk+"' app_process / dz.latchi.wifimirror.bridge.InputBridge "+inputName_+" "+guardName_+" "+token_+" 1";
    helper_=adb_.spawn({"-s",serial_,"shell",cmd});if(!inputPort_)inputPort_=addForward(inputName_);bool connected=false;ULONGLONG deadline=GetTickCount64()+2800;
    for(int i=0;i<10&&running_&&GetTickCount64()<deadline;i++){try{input_.connectLocal(inputPort_,400,usb_?262144:0);input_.authenticate(token_);if(input_.integer()!=kMagic||input_.integer()!=1)throw std::runtime_error("Input handshake failed");connected=true;break;}catch(const std::exception&){input_.close();Sleep(100);}}
    if(!connected)throw std::runtime_error("Input helper not ready");inputReady_=true;inputWriter_=std::thread(&Session::inputWriteLoop,this);padThread_=std::thread(&Session::padLoop,this);
}
void Session::packet(const std::vector<uint8_t>& bytes){
    if(!running_||!inputReady_||!controlAllowed_)return;
    {std::lock_guard<std::mutex> lock(queueMutex_);if(inputQueue_.size()>=128){inputQueue_.clear();stop();return;}inputQueue_.push_back(bytes);}queueChanged_.notify_one();
}
void Session::inputWriteLoop(){
    try{while(running_&&inputReady_){std::vector<uint8_t> b;{std::unique_lock<std::mutex>g(queueMutex_);queueChanged_.wait_for(g,std::chrono::milliseconds(100),[this]{return !inputQueue_.empty()||!running_||!inputReady_;});if(!running_||!inputReady_)break;if(inputQueue_.empty())continue;b=std::move(inputQueue_.front());inputQueue_.pop_front();}input_.integer(uint32_t(b.size()));input_.write(b.data(),b.size());}}
    catch(const std::exception&){inputReady_=false;input_.close();if(running_&&status)status(L"الصورة مستمرة • انقطع التحكّم أو رفضته سياسة الهاتف");}
}
void Session::key(int action,int code,int meta){if(!pcControl)return;std::vector<uint8_t>b(13);b[0]=0;put32(b.data()+1,uint32_t(action));put32(b.data()+5,uint32_t(code));put32(b.data()+9,uint32_t(meta));packet(b);}
void Session::touch(int action,uint16_t nx,uint16_t ny){if(!pcControl)return;int w=screenW_,h=screenH_;if(w<1||h<1)return;std::vector<uint8_t>b(10);b[0]=1;b[1]=uint8_t(action);put16(b.data()+2,nx);put16(b.data()+4,ny);put16(b.data()+6,uint16_t(w));put16(b.data()+8,uint16_t(h));packet(b);}
void Session::scroll(uint16_t nx,uint16_t ny,int dx,int dy){if(!pcControl)return;int w=screenW_,h=screenH_;if(w<1||h<1)return;std::vector<uint8_t>b(13);b[0]=2;put16(b.data()+1,nx);put16(b.data()+3,ny);put16(b.data()+5,uint16_t(w));put16(b.data()+7,uint16_t(h));put16(b.data()+9,uint16_t(int16_t(dx)));put16(b.data()+11,uint16_t(int16_t(dy)));packet(b);}
void Session::resetInput(){packet({7});inputReset_++;}
void Session::stopPhone(){/* coordinator has one owning thread; close here, phone Stop remains its explicit UI action. */stop();}
void Session::padLoop(){
    std::array<bool,4> present{};std::array<std::array<uint8_t,15>,4> last{};uint64_t reset=inputReset_.load();
    while(running_&&inputReady_){uint64_t nextReset=inputReset_.load();if(nextReset!=reset){present.fill(false);reset=nextReset;}for(DWORD id=0;id<4;id++){XINPUT_STATE s{};bool found=pcControl&&GetForegroundWindow()==GetAncestor(renderer_.window(),GA_ROOT)&&XInputGetState(id,&s)==ERROR_SUCCESS;
        if(!found){if(present[id]){packet({6,uint8_t(id)});present[id]=false;}continue;}
        if(!present[id]){packet({4,uint8_t(id)});present[id]=true;last[id].fill(0xff);}
        std::array<uint8_t,15> report{};WORD buttons=s.Gamepad.wButtons;uint16_t mapped=0;const WORD mask[]={XINPUT_GAMEPAD_A,XINPUT_GAMEPAD_B,XINPUT_GAMEPAD_X,XINPUT_GAMEPAD_Y,XINPUT_GAMEPAD_LEFT_SHOULDER,XINPUT_GAMEPAD_RIGHT_SHOULDER,XINPUT_GAMEPAD_BACK,XINPUT_GAMEPAD_START,XINPUT_GAMEPAD_LEFT_THUMB,XINPUT_GAMEPAD_RIGHT_THUMB};for(int bit=0;bit<10;bit++)if(buttons&mask[bit])mapped|=uint16_t(1<<bit);
        report[0]=uint8_t(mapped);report[1]=uint8_t(mapped>>8);bool u=buttons&XINPUT_GAMEPAD_DPAD_UP,d=buttons&XINPUT_GAMEPAD_DPAD_DOWN,l=buttons&XINPUT_GAMEPAD_DPAD_LEFT,r=buttons&XINPUT_GAMEPAD_DPAD_RIGHT;report[2]=u?(r?1:l?7:0):d?(r?3:l?5:4):r?2:l?6:8;
        int16_t axes[]={s.Gamepad.sThumbLX,int16_t(std::max(-32768,std::min(32767,-int(s.Gamepad.sThumbLY)))),s.Gamepad.sThumbRX,int16_t(std::max(-32768,std::min(32767,-int(s.Gamepad.sThumbRY)))),int16_t(s.Gamepad.bLeftTrigger*1023/255),int16_t(s.Gamepad.bRightTrigger*1023/255)};
        for(int i=0;i<6;i++){uint16_t a=uint16_t(axes[i]);report[size_t(3+i*2)]=uint8_t(a);report[size_t(4+i*2)]=uint8_t(a>>8);}
        if(report!=last[id]){std::vector<uint8_t> p{5,uint8_t(id)};p.insert(p.end(),report.begin(),report.end());packet(p);last[id]=report;}
    }Sleep(8);}for(int id=0;id<4;id++)if(present[size_t(id)])packet({6,uint8_t(id)});
}
}
