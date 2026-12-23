#include "adb.hpp"
#include "tls_probe.hpp"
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
    SetEnvironmentVariableW(L"ANDROID_USER_HOME",(state_+L"\\android").c_str());SetEnvironmentVariableW(L"ADB_SERVER_SOCKET",L"tcp:localhost:15379");SetEnvironmentVariableW(L"ADB_MDNS",L"1");SetEnvironmentVariableW(L"ADB_MDNS_AUTO_CONNECT",L"adb-tls-connect");
    auto version=run({"version"});if(version.code){std::ostringstream message;message<<"ADB cannot run (exit 0x"<<std::hex<<version.code<<"). Check official UCRT on Windows8/8.1; pairing is unavailable until this is fixed.";throw std::runtime_error(message.str());}
    auto start=run({"start-server"},{},10000);if(start.code){std::ostringstream message;message<<"Private ADB start-server failed (exit 0x"<<std::hex<<start.code<<(start.timeout?", timed out":"")<<"). ";if(start.output.find("could not read ok")!=std::string::npos)message<<"ADB daemon did not return its startup acknowledgment. ";if(start.output.find("Permission denied")!=std::string::npos||start.output.find("Access is denied")!=std::string::npos)message<<"Windows denied an ADB startup operation. ";if(start.output.find("cannot bind")!=std::string::npos||start.output.find("cannot listen")!=std::string::npos)message<<"Private loopback socket could not be opened. ";throw std::runtime_error(message.str());}
}
CommandResult Adb::run(const std::vector<std::string>& args,const std::string& input,DWORD timeoutMs)const{return runCommand(binary_,args,input,timeoutMs);}
Handle Adb::spawn(const std::vector<std::string>& args)const{
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};Handle nullFile(CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr));if(!nullFile)throw std::runtime_error("Null device unavailable");
    ChildHandles child({nullFile.value},nullFile.value,nullFile.value);PROCESS_INFORMATION pi{};auto cmd=childCommand(binary_,args);
    if(!CreateProcessW(binary_.c_str(),&cmd[0],nullptr,nullptr,TRUE,CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,nullptr,&child.info.StartupInfo,&pi))throw std::runtime_error("Input helper launch failed");CloseHandle(pi.hThread);return Handle(pi.hProcess);
}
std::vector<AdbDevice> Adb::devices(const std::vector<MdnsService>& services)const{
    auto r=run({"devices","-l"});std::vector<AdbDevice> usb,wireless;if(r.code)return {};
    std::set<std::string> tls,seen;for(const auto&s:services)if(s.type=="_adb-tls-connect._tcp")tls.insert(s.address);
    std::istringstream lines(r.output);std::string line;
    while(std::getline(lines,line)){
        std::istringstream row(line);std::string serial,state;row>>serial>>state;
        if(state!="device"||serial.size()>200||!seen.insert(serial).second)continue;
        // Wireless stays TLS-only: an mDNS TLS service name, or an ip:port
        // that mDNS announced as TLS / the user connected to after the TLS
        // preflight in connectManual(). A bare ip:port (legacy tcpip, incl.
        // :5555) is never accepted.
        if(tls_service_serial(serial)||(ipv4_port(serial)&&(tls.count(serial)||serial==manualEndpoint_)))wireless.push_back({serial,false});
        // USB: bare hardware serial (usb_serial rejects any ip:port shape).
        // The forward protocol over the cable is identical to wireless.
        else if(usb_serial(serial))usb.push_back({serial,true});
    }
    // Cable first: lower latency and no Wi-Fi dependency when both exist.
    std::vector<AdbDevice> out;for(auto& d:usb){if(out.size()<16)out.push_back(std::move(d));}
    for(auto& d:wireless){if(out.size()<16)out.push_back(std::move(d));}
    return out;
}
std::vector<std::string> Adb::wirelessDevices(const std::vector<MdnsService>& services)const{
    std::vector<std::string> out;for(const auto& d:devices(services))if(!d.usb)out.push_back(d.serial);return out;
}
CommandResult Adb::connectManual(const std::string& endpoint){
    if(!debug_endpoint(endpoint))throw std::runtime_error("Use the private IPv4:port from official Wireless debugging, not legacy 5555");
    const size_t colon=endpoint.find(':');const auto probe=probeAdbTls(endpoint.substr(0,colon),std::stoi(endpoint.substr(colon+1)));
    if(probe==TlsProbe::Legacy)throw std::runtime_error("Rejected a plain/legacy ADB service. Use the main Wireless debugging TLS port, not a USB/tcpip port.");
    if(probe==TlsProbe::Timeout)throw std::runtime_error("Wireless TLS endpoint timed out. Recheck the current main debugging IP and port; pairing uses a different port.");
    if(probe!=TlsProbe::Required)throw std::runtime_error("No Android Wireless debugging TLS response at that address. Recheck the main IP:port and network reachability.");
    auto result=run({"connect",endpoint},{},6000);
    if(!result.timeout&&result.code==0&&(result.output.find("connected to ")!=std::string::npos||result.output.find("already connected to ")!=std::string::npos))manualEndpoint_=endpoint;
    return result;
}
std::string Adb::savedEndpoint()const{wchar_t b[64]{};GetPrivateProfileStringW(L"pairing",L"endpoint",L"",b,64,(state_+L"\\preferences.ini").c_str());auto s=utf8(b);return debug_endpoint(s)?s:std::string();}
std::string Adb::identity(const std::string& serial)const{auto r=run({"-s",serial,"shell","getprop","ro.serialno"},{},2000);auto s=trim(r.output);if(r.code||s.empty()||s.size()>128||!std::all_of(s.begin(),s.end(),[](char c){return std::isalnum(static_cast<unsigned char>(c))||c=='-'||c=='_';}))return {};return s;}
int Adb::forward(const std::string& serial,const std::string& endpoint)const{
    if(endpoint!="latchi_wifi_coordinator_v1"&&(endpoint.size()>64||endpoint.rfind("lwm_",0)!=0||!std::all_of(endpoint.begin(),endpoint.end(),[](char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_';})))throw std::runtime_error("Invalid local endpoint");
    auto r=run({"-s",serial,"forward","tcp:0","localabstract:"+endpoint});auto s=trim(r.output);if(r.code||s.empty()||s.size()>5||!std::all_of(s.begin(),s.end(),[](char c){return c>='0'&&c<='9';}))throw std::runtime_error("ADB forward could not be created");int port=std::stoi(s);if(port<=0||port>65535)throw std::runtime_error("Invalid forwarded port");return port;
}
void Adb::removeForward(const std::string& serial,int port)const{if(port>0)try{run({"-s",serial,"forward","--remove","tcp:"+std::to_string(port)},{},2000);}catch(const std::exception&){} }
std::string Adb::remembered()const{wchar_t b[256];GetPrivateProfileStringW(L"pairing",L"phone",L"",b,256,(state_+L"\\preferences.ini").c_str());return utf8(b);}
void Adb::remember(const std::string& stable,const std::string& endpoint)const{
    if(stable.empty()||stable.size()>=128)return;
    auto prefs=state_+L"\\preferences.ini";WritePrivateProfileStringW(L"pairing",L"phone",wide(stable).c_str(),prefs.c_str());
    WritePrivateProfileStringW(L"pairing",L"endpoint",debug_endpoint(endpoint)?wide(endpoint).c_str():L"",prefs.c_str());
}
}
