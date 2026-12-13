#include "../desktop/platform.hpp"
#include <cassert>
#include <iostream>

// Windows loopback only: validates socket policy, not a phone or Wi-Fi stream.
int main(){
    WSADATA data{};assert(WSAStartup(MAKEWORD(2,2),&data)==0);
    {
        SOCKET listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);assert(listener!=INVALID_SOCKET);
        sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);address.sin_port=0;
        assert(bind(listener,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0);
        assert(listen(listener,1)==0);int length=sizeof(address);
        assert(getsockname(listener,reinterpret_cast<sockaddr*>(&address),&length)==0);
        lwm::Socket client;client.connectLocal(ntohs(address.sin_port),80);
        SOCKET peer=accept(listener,nullptr,nullptr);assert(peer!=INVALID_SOCKET);
        DWORD timeout=0;int optionLength=sizeof(timeout);
        assert(getsockopt(client.get(),SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<char*>(&timeout),&optionLength)==0);
        assert(timeout>0); // Coordinator/control retain a finite initial timeout.
        client.receiveTimeout(0);timeout=1;optionLength=sizeof(timeout);
        assert(getsockopt(client.get(),SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<char*>(&timeout),&optionLength)==0);
        assert(timeout==0); // Idle media is deliberately allowed; coordinator owns liveness.
        std::atomic<bool> finished{false},received{false};
        std::thread reader([&]{try{char byte=0;client.read(&byte,1);received=byte=='Z';}catch(const std::exception&){}finished=true;});
        Sleep(250);assert(!finished.load()); // Exceeds the original 80 ms without a false disconnect.
        char byte='Z';assert(send(peer,&byte,1,0)==1);reader.join();assert(received.load());
        std::atomic<bool> interrupted{false};
        std::thread waiting([&]{try{char next=0;client.read(&next,1);}catch(const std::exception&){interrupted=true;}});
        Sleep(30);ULONGLONG before=GetTickCount64();client.close();waiting.join();
        assert(interrupted.load()&&GetTickCount64()-before<2000);
        closesocket(peer);closesocket(listener);
    }
    WSACleanup();
    std::cout<<"PASS: finite coordinator timeout, idle media read and shutdown-interruptible wait\n";
}
