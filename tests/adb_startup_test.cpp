#include "../desktop/process.hpp"
#include <iostream>
#include <regex>
#include <cassert>
using namespace lwm;
static void report(const char* stage,const CommandResult& result){
    std::cout<<stage<<": exit="<<result.code<<" timeout="<<result.timeout<<"\n";
    // CI startup only: no pairing, shell, device query or credential is supplied.
    std::string text=result.output.substr(0,6000);
    text=std::regex_replace(text,std::regex("[A-Za-z0-9+/=_-]{48,}"),"[redacted-long-token]");
    std::cout<<text<<"\n";
}
int wmain(int argc,wchar_t** argv){
    if(argc!=3)return 2;
    SetEnvironmentVariableW(L"ANDROID_USER_HOME",argv[2]);
    SetEnvironmentVariableW(L"ADB_SERVER_SOCKET",L"tcp:localhost:15379");
    SetEnvironmentVariableW(L"ADB_MDNS",L"1");
    SetEnvironmentVariableW(L"ADB_MDNS_AUTO_CONNECT",L"adb-tls-connect");
    SetEnvironmentVariableW(L"ADB_TRACE",nullptr);
    const std::wstring binary=argv[1];
    auto version=runCommand(binary,{"version"});report("Packaged adb version",version);if(version.code)return 3;
    // Reproduce the former cold-start defect in the EXACT packaged binary.
    // ADB treats numeric 127.0.0.1 as a remote-host socket for daemon auto-spawn.
    runCommand(binary,{"kill-server"},{},3000);Sleep(250);
    SetEnvironmentVariableW(L"ADB_SERVER_SOCKET",L"tcp:127.0.0.1:15379");
    auto numeric=runCommand(binary,{"start-server"},{},6000);report("Cold numeric-loopback negative control",numeric);
    if(numeric.code==0||numeric.output.find("cannot start server on remote host")==std::string::npos)return 6;
    SetEnvironmentVariableW(L"ADB_SERVER_SOCKET",L"tcp:localhost:15379");
    auto start=runCommand(binary,{"start-server"},{},10000);report("Packaged private adb startup via isolated child runner",start);
    if(start.code)return 4;
    auto features=runCommand(binary,{"host-features"});std::cout<<"Private adb host-features exit="<<features.code<<"\n";
    auto stop=runCommand(binary,{"kill-server"},{},5000);std::cout<<"Private-only cleanup exit="<<stop.code<<"\n";
    if(features.code||stop.code)return 5;
    std::cout<<"PASS: exact packaged ADB numeric-loopback cold-start defect reproduced; localhost startup/host-features/private shutdown verified\n";return 0;
}
