#include "../desktop/tls_probe.hpp"
#include <cassert>
#include <iostream>
using namespace lwm;
static void test(uint32_t command,TlsProbe expected,bool stall=false){
    SOCKET listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);assert(listener!=INVALID_SOCKET);
    sockaddr_in local{};local.sin_family=AF_INET;local.sin_addr.s_addr=htonl(INADDR_LOOPBACK);local.sin_port=0;
    assert(bind(listener,reinterpret_cast<sockaddr*>(&local),sizeof(local))==0);assert(listen(listener,1)==0);int length=sizeof(local);assert(getsockname(listener,reinterpret_cast<sockaddr*>(&local),&length)==0);
    std::thread server([&]{SOCKET peer=accept(listener,nullptr,nullptr);assert(peer!=INVALID_SOCKET);DWORD timeout=2000;setsockopt(peer,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<char*>(&timeout),sizeof(timeout));std::array<uint8_t,31> hello{};size_t got=0;while(got<hello.size()){int n=recv(peer,reinterpret_cast<char*>(hello.data()+got),int(hello.size()-got),0);assert(n>0);got+=size_t(n);}assert(hello==adbProbeHello());
        if(stall)Sleep(350);else{std::array<uint8_t,24> response{};adbLittle(response.data(),command);adbLittle(response.data()+4,0x01000000);adbLittle(response.data()+20,command^0xffffffffu);for(size_t i=0;i<response.size();i++)assert(send(peer,reinterpret_cast<const char*>(response.data()+i),1,0)==1);}closesocket(peer);});
    ULONGLONG begin=GetTickCount64();auto actual=probeAdbTls("127.0.0.1",ntohs(local.sin_port),stall?120:2000);assert(actual==expected);assert(GetTickCount64()-begin<2500);server.join();closesocket(listener);
}
int main(){WSADATA data{};assert(WSAStartup(MAKEWORD(2,2),&data)==0);test(0x534c5453,TlsProbe::Required);test(0x4e584e43,TlsProbe::Legacy);test(0x48545541,TlsProbe::Legacy);test(0,TlsProbe::Invalid);test(0,TlsProbe::Timeout,true);WSACleanup();std::cout<<"PASS: TLS preflight, fragmented STLS, plain/legacy ADB rejection, malformed reply and total timeout\n";}
