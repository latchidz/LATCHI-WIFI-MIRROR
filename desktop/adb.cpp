#include "adb.hpp"
#include <shlobj.h>
#include <sddl.h>
#include <bcrypt.h>
#include <fstream>
#include <cctype>
#include <set>

namespace lwm {
static std::string trim(std::string s){while(!s.empty()&&std::isspace(static_cast<unsigned char>(s.back())))s.pop_back();size_t p=s.find_first_not_of(" \r\n\t");return p==std::string::npos?std::string():s.substr(p);}
std::string randomHex(size_t bytes){if(bytes>128)throw std::runtime_error("Random request too large");std::vector<unsigned char> b(bytes);if(BCryptGenRandom(nullptr,b.data(),ULONG(b.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)throw std::runtime_error("Secure randomness unavailable");static const char* hex="0123456789abcdef";std::string s;for(auto x:b){s+=hex[x>>4];s+=hex[x&15];}return s;}
static void directory(const std::wstring& p){if(!CreateDirectoryW(p.c_str(),nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)throw std::runtime_error("App data directory unavailable");}
static void restrictDirectory(const std::wstring& path){
    HANDLE raw=nullptr;if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&raw))throw std::runtime_error("Cannot secure app data");Handle token(raw);DWORD n=0;GetTokenInformation(token.value,TokenUser,nullptr,0,&n);std::vector<uint8_t> data(n);if(!GetTokenInformation(token.value,TokenUser,data.data(),n,&n))throw std::runtime_error("Cannot identify current account");
    LPWSTR sid=nullptr;if(!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(data.data())->User.Sid,&sid))throw std::runtime_error("Cannot secure app data");std::wstring sddl=L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;"+std::wstring(sid)+L")";LocalFree(sid);
    PSECURITY_DESCRIPTOR sd=nullptr;if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(),SDDL_REVISION_1,&sd,nullptr))throw std::runtime_error("Cannot build app data ACL");BOOL ok=SetFileSecurityW(path.c_str(),DACL_SECURITY_INFORMATION|PROTECTED_DACL_SECURITY_INFORMATION,sd);LocalFree(sd);if(!ok)throw std::runtime_error("App data ACL could not be applied");
}
Adb::Adb(){binary_=exeDirectory()+L"\\tools\\adb.exe";wchar_t p[MAX_PATH];if(FAILED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,p)))throw std::runtime_error("Local app data unavailable");state_=std::wstring(p)+L"\\LATCHI";directory(state_);state_+=L"\\WiFiMirror";directory(state_);restrictDirectory(state_);directory(state_+L"\\android");}
void Adb::initialize(){
    if(GetFileAttributesW(binary_.c_str())==INVALID_FILE_ATTRIBUTES)throw std::runtime_error("Packaged tools/adb.exe is missing; extract the complete receiver package");
    SetEnvironmentVariableW(L"ANDROID_USER_HOME",(state_+L"\\android").c_str());SetEnvironmentVariableW(L"ADB_SERVER_SOCKET",L"tcp:127.0.0.1:15379");SetEnvironmentVariableW(L"ADB_MDNS",L"1");SetEnvironmentVariableW(L"ADB_MDNS_AUTO_CONNECT",L"adb-tls-connect");
    auto version=run({"version"});if(version.code)throw std::runtime_error("ADB cannot start; Windows 8/8.1 may need official UCRT KB2999226");
    auto start=run({"start-server"},{},10000);if(start.code)throw std::runtime_error("Private loopback ADB server failed to start");
}
static std::wstring commandLine(const std::wstring& binary,const std::vector<std::string>& args){std::wstring s=quote(binary);for(const auto&a:args){s+=L" ";s+=quote(wide(a));}return s;}
CommandResult Adb::run(const std::vector<std::string>& args,const std::string& input,DWORD timeoutMs)const{
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};HANDLE outR=nullptr,outW=nullptr,inR=nullptr,inW=nullptr;
    if(!CreatePipe(&outR,&outW,&sa,0))throw std::runtime_error("Cannot create child output pipe");Handle readOut(outR),writeOut(outW);
    if(!CreatePipe(&inR,&inW,&sa,0))throw std::runtime_error("Cannot create child input pipe");Handle readIn(inR),writeIn(inW);SetHandleInformation(readOut.value,HANDLE_FLAG_INHERIT,0);SetHandleInformation(writeIn.value,HANDLE_FLAG_INHERIT,0);
    STARTUPINFOW si{};si.cb=sizeof(si);si.dwFlags=STARTF_USESTDHANDLES;si.hStdInput=readIn.value;si.hStdOutput=writeOut.value;si.hStdError=writeOut.value;PROCESS_INFORMATION pi{};
    auto cmd=commandLine(binary_,args);if(!CreateProcessW(binary_.c_str(),&cmd[0],nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi))throw std::runtime_error("ADB process launch failed");Handle process(pi.hProcess),thread(pi.hThread);writeOut.reset();readIn.reset();
    if(!input.empty()){DWORD written=0;WriteFile(writeIn.value,input.data(),DWORD(input.size()),&written,nullptr);}writeIn.reset();
    CommandResult result;ULONGLONG begin=GetTickCount64();
    for(;;){DWORD available=0;if(PeekNamedPipe(readOut.value,nullptr,0,nullptr,&available,nullptr)&&available){char b[4096];DWORD n=0;if(ReadFile(readOut.value,b,std::min<DWORD>(available,sizeof(b)),&n,nullptr)&&n&&result.output.size()<256*1024)result.output.append(b,std::min<size_t>(n,256*1024-result.output.size()));if(GetTickCount64()-begin>timeoutMs){result.timeout=true;TerminateProcess(process.value,124);WaitForSingleObject(process.value,1500);break;}continue;}
        if(WaitForSingleObject(process.value,20)==WAIT_OBJECT_0)break;if(GetTickCount64()-begin>timeoutMs){result.timeout=true;TerminateProcess(process.value,124);WaitForSingleObject(process.value,1500);break;}}
    GetExitCodeProcess(process.value,&result.code);if(result.timeout)result.code=124;return result;
}
Handle Adb::spawn(const std::vector<std::string>& args)const{
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};Handle nullFile(CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr));if(!nullFile)throw std::runtime_error("Null device unavailable");
    STARTUPINFOW si{};si.cb=sizeof(si);si.dwFlags=STARTF_USESTDHANDLES;si.hStdInput=nullFile.value;si.hStdOutput=nullFile.value;si.hStdError=nullFile.value;PROCESS_INFORMATION pi{};auto cmd=commandLine(binary_,args);
    if(!CreateProcessW(binary_.c_str(),&cmd[0],nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi))throw std::runtime_error("Input helper launch failed");CloseHandle(pi.hThread);return Handle(pi.hProcess);
}
std::vector<std::string> Adb::wirelessDevices()const{auto r=run({"devices","-l"});std::vector<std::string> out;if(r.code)return out;auto discovery=run({"mdns","services"});auto services=parse_mdns(discovery.output);std::set<std::string> tls;for(const auto&s:services)if(s.type=="_adb-tls-connect._tcp")tls.insert(s.address);std::istringstream lines(r.output);std::string line;while(std::getline(lines,line)){std::istringstream row(line);std::string serial,state;row>>serial>>state;if(state!="device"||serial.size()>200)continue;if(serial.find("_adb-tls-connect._tcp")!=std::string::npos||(ipv4_port(serial)&&tls.count(serial)))out.push_back(serial);if(out.size()==16)break;}return out;}
std::string Adb::identity(const std::string& serial)const{auto r=run({"-s",serial,"shell","getprop","ro.serialno"});auto s=trim(r.output);if(r.code||s.empty()||s.size()>128||!std::all_of(s.begin(),s.end(),[](char c){return std::isalnum(static_cast<unsigned char>(c))||c=='-'||c=='_';}))return {};return s;}
int Adb::forward(const std::string& serial,const std::string& endpoint)const{
    if(endpoint!="latchi_wifi_coordinator_v1"&&(endpoint.size()>64||endpoint.rfind("lwm_",0)!=0||!std::all_of(endpoint.begin(),endpoint.end(),[](char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_';})))throw std::runtime_error("Invalid local endpoint");
    auto r=run({"-s",serial,"forward","tcp:0","localabstract:"+endpoint});auto s=trim(r.output);if(r.code||s.empty()||s.size()>5||!std::all_of(s.begin(),s.end(),[](char c){return c>='0'&&c<='9';}))throw std::runtime_error("ADB forward could not be created");int port=std::stoi(s);if(port<=0||port>65535)throw std::runtime_error("Invalid forwarded port");return port;
}
void Adb::removeForward(const std::string& serial,int port)const{if(port>0)try{run({"-s",serial,"forward","--remove","tcp:"+std::to_string(port)},{},2000);}catch(const std::exception&){} }
std::string Adb::remembered()const{wchar_t b[256];GetPrivateProfileStringW(L"pairing",L"phone",L"",b,256,(state_+L"\\preferences.ini").c_str());return utf8(b);}
void Adb::remember(const std::string& stable)const{if(!stable.empty()&&stable.size()<128)WritePrivateProfileStringW(L"pairing",L"phone",wide(stable).c_str(),(state_+L"\\preferences.ini").c_str());}
}
