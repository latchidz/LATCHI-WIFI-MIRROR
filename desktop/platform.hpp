#pragma once
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#include <stdexcept>
#include <sstream>
#include <iomanip>
#include <atomic>
#include <mutex>
#include <thread>
#include <functional>
#include <chrono>
#include <algorithm>
#include <memory>
#include "../common/protocol.hpp"

namespace lwm {
using Microsoft::WRL::ComPtr;
inline std::wstring wide(const std::string& s){if(s.empty())return {};int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0);if(!n)throw std::runtime_error("Invalid UTF-8");std::wstring o(size_t(n),L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),&o[0],n);return o;}
inline std::string utf8(const std::wstring& s){if(s.empty())return {};int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);if(!n)throw std::runtime_error("Invalid Unicode");std::string o(size_t(n),'\0');WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),&o[0],n,nullptr,nullptr);return o;}
inline void check(HRESULT hr,const char* what){if(FAILED(hr)){std::ostringstream s;s<<what<<" (0x"<<std::hex<<uint32_t(hr)<<")";throw std::runtime_error(s.str());}}
struct Handle {
    HANDLE value=nullptr;Handle()=default;explicit Handle(HANDLE h):value(h){}~Handle(){reset();}
    Handle(const Handle&)=delete;Handle& operator=(const Handle&)=delete;
    Handle(Handle&& h)noexcept:value(h.value){h.value=nullptr;}Handle&operator=(Handle&& h)noexcept{if(this!=&h){reset();value=h.value;h.value=nullptr;}return *this;}
    void reset(HANDLE h=nullptr){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);value=h;}
    explicit operator bool()const{return value&&value!=INVALID_HANDLE_VALUE;}
};
class Socket {
    std::atomic<SOCKET> value{INVALID_SOCKET};
public:
    Socket()=default;~Socket(){close();}Socket(const Socket&)=delete;Socket&operator=(const Socket&)=delete;
    SOCKET get()const{return value.load();}void close(){SOCKET s=value.exchange(INVALID_SOCKET);if(s!=INVALID_SOCKET){shutdown(s,SD_BOTH);closesocket(s);}}
    // bufferBytes>0 enlarges SO_RCVBUF/SO_SNDBUF before connect (used on the
    // USB transport, where the cable can sustain far more than the default
    // loopback window). Best effort: a refused size never fails the session.
    void connectLocal(int port,int timeout=6000,int bufferBytes=0){close();SOCKET s=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);if(s==INVALID_SOCKET)throw std::runtime_error("Socket creation failed");value=s;
        DWORD t=DWORD(timeout);setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&t),sizeof(t));setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<const char*>(&t),sizeof(t));BOOL yes=TRUE;setsockopt(s,IPPROTO_TCP,TCP_NODELAY,reinterpret_cast<const char*>(&yes),sizeof(yes));
        if(bufferBytes>0){setsockopt(s,SOL_SOCKET,SO_RCVBUF,reinterpret_cast<const char*>(&bufferBytes),sizeof(bufferBytes));setsockopt(s,SOL_SOCKET,SO_SNDBUF,reinterpret_cast<const char*>(&bufferBytes),sizeof(bufferBytes));}
        sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);a.sin_port=htons(uint16_t(port));if(connect(s,reinterpret_cast<sockaddr*>(&a),sizeof(a))){close();throw std::runtime_error("Local ADB forward unavailable");}}
    void receiveTimeout(DWORD milliseconds){if(setsockopt(get(),SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&milliseconds),sizeof(milliseconds)))throw std::runtime_error("Cannot configure stream receive timeout");}
    void read(void* dest,size_t n){auto* p=static_cast<char*>(dest);while(n){int r=recv(get(),p,int(std::min<size_t>(n,262144)),0);if(r<=0)throw std::runtime_error("Stream disconnected or timed out");p+=r;n-=size_t(r);}}
    void write(const void* src,size_t n){auto* p=static_cast<const char*>(src);while(n){int r=send(get(),p,int(std::min<size_t>(n,262144)),0);if(r<=0)throw std::runtime_error("Stream write failed");p+=r;n-=size_t(r);}}
    uint32_t integer(){uint8_t b[4];read(b,4);return u32(b);}void integer(uint32_t x){uint8_t b[4];put32(b,x);write(b,4);}
    std::string text(){uint8_t b[2];read(b,2);size_t n=u16(b);if(n>512)throw std::runtime_error("Peer string exceeds bound");std::string s(n,'\0');if(n)read(&s[0],n);wide(s);return s;}
    void text(const std::string& s){if(s.size()>512)throw std::runtime_error("String exceeds bound");uint8_t b[2];put16(b,uint16_t(s.size()));write(b,2);write(s.data(),s.size());}
    void authenticate(const std::string& token){if(!hex_token(token))throw std::runtime_error("Invalid session token");integer(kMagic);text(token);}
};
inline std::wstring exeDirectory(){wchar_t p[32768];DWORD n=GetModuleFileNameW(nullptr,p,32768);if(!n||n>=32768)throw std::runtime_error("Executable path unavailable");std::wstring s(p,n);return s.substr(0,s.find_last_of(L"\\/"));}
inline std::wstring quote(const std::wstring& arg){std::wstring out=L"\"";size_t slash=0;for(wchar_t c:arg){if(c==L'\\'){slash++;continue;}if(c==L'\"')out.append(slash*2+1,L'\\');else out.append(slash,L'\\');slash=0;out+=c;}out.append(slash*2,L'\\');return out+L"\"";}
}
