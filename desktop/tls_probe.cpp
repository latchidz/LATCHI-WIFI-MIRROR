#include "tls_probe.hpp"
namespace lwm {
TlsProbe probeAdbTls(const std::string& host,int port,DWORD budgetMs){
    SOCKET fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);if(fd==INVALID_SOCKET)return TlsProbe::Unavailable;
    struct Closer{SOCKET fd;~Closer(){closesocket(fd);}} closer{fd};
    u_long nonblock=1;if(ioctlsocket(fd,FIONBIO,&nonblock))return TlsProbe::Unavailable;
    sockaddr_in address{};address.sin_family=AF_INET;address.sin_port=htons(uint16_t(port));
    if(port<=0||port>65535||InetPtonA(AF_INET,host.c_str(),&address.sin_addr)!=1)return TlsProbe::Invalid;
    const ULONGLONG end=GetTickCount64()+std::min<DWORD>(budgetMs,10000);bool timedOut=false;
    auto wait=[&](bool write){ULONGLONG now=GetTickCount64();if(now>=end){timedOut=true;return false;}DWORD left=DWORD(end-now);timeval tv{long(left/1000),long((left%1000)*1000)};fd_set set,error;FD_ZERO(&set);FD_SET(fd,&set);FD_ZERO(&error);FD_SET(fd,&error);int n=select(0,write?nullptr:&set,write?&set:nullptr,&error,&tv);if(n==0)timedOut=true;return n>0&&!FD_ISSET(fd,&error);};
    if(connect(fd,reinterpret_cast<sockaddr*>(&address),sizeof(address))){int error=WSAGetLastError();if(error!=WSAEWOULDBLOCK&&error!=WSAEINPROGRESS)return TlsProbe::Unavailable;
        if(!wait(true))return timedOut?TlsProbe::Timeout:TlsProbe::Unavailable;int status=0,n=sizeof(status);if(getsockopt(fd,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&status),&n)||status)return TlsProbe::Unavailable;}
    auto hello=adbProbeHello();size_t sent=0;
    while(sent<hello.size()){if(!wait(true))return timedOut?TlsProbe::Timeout:TlsProbe::Unavailable;int n=send(fd,reinterpret_cast<const char*>(hello.data()+sent),int(hello.size()-sent),0);if(n<=0){if(n<0&&WSAGetLastError()==WSAEWOULDBLOCK)continue;return TlsProbe::Unavailable;}sent+=size_t(n);}
    std::array<uint8_t,24> reply{};size_t received=0;
    while(received<reply.size()){if(!wait(false))return timedOut?TlsProbe::Timeout:TlsProbe::Unavailable;int n=recv(fd,reinterpret_cast<char*>(reply.data()+received),int(reply.size()-received),0);if(n<=0){if(n<0&&WSAGetLastError()==WSAEWOULDBLOCK)continue;return TlsProbe::Unavailable;}received+=size_t(n);}
    switch(adbTlsReply(reply.data(),reply.size())){case AdbTlsReply::Required:return TlsProbe::Required;case AdbTlsReply::Legacy:return TlsProbe::Legacy;default:return TlsProbe::Invalid;}
}
}
