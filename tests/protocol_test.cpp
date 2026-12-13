#include "../common/protocol.hpp"
#include "../common/adb_tls.hpp"
#include <iostream>
#include <random>
#include <cassert>
using namespace lwm;
template<class F> void rejects(F f){ bool did=false;try{f();}catch(const std::exception&){did=true;}assert(did); }
int main(){
 Header h{Kind::Video,3,12345,123456789,1080,1920,1240,2772,7};auto b=encode(h);auto d=decode(b.data(),b.size());
 assert(d.size==h.size&&d.ptsUs==h.ptsUs&&d.screenHeight==2772&&d.generation==7);
 const std::array<uint8_t,32> golden{{0x4c,0x57,0x4d,0x31,2,3,0,32,0,0,0x30,0x39,0,0,0,0,7,0x5b,0xcd,0x15,4,0x38,7,0x80,4,0xd8,0x0a,0xd4,0,0,0,7}};
 assert(b==golden);
 for(int pos:{0,4,5,6,7}){auto bad=b;bad[size_t(pos)]=255;rejects([&]{decode(bad.data(),bad.size());});}
 rejects([&]{decode(b.data(),31);});h.size=kMaxVideo+1;rejects([&]{encode(h);});h.size=1;h.width=1081;rejects([&]{encode(h);});
 h={Kind::Audio,0,7,1,0,0,0,0,0};rejects([&]{encode(h);});
 std::mt19937 rng(0x1a7c41);for(int i=0;i<10000;i++){Header x{Kind::Video,uint8_t(rng()%4),uint32_t(1+rng()%kMaxVideo),uint64_t(rng()),uint16_t(2*(1+rng()%1024)),uint16_t(2*(1+rng()%1024)),uint16_t(1+rng()%4096),uint16_t(1+rng()%4096),uint32_t(rng())};auto raw=encode(x);auto y=decode(raw.data(),32);assert(y.width==x.width&&y.generation==x.generation&&y.size==x.size);}
 Rect r=fit(1920,1080,1080,1920);assert(r.w==607&&r.h==1080);uint16_t nx,ny;assert(!normalize(r,0,10,nx,ny));assert(normalize(r,r.x,r.y,nx,ny)&&!nx&&!ny);assert(normalize(r,r.x+r.w-1,r.h-1,nx,ny)&&nx==65535&&ny==65535);
 assert(fit(1280,720,1920,1080).w==1280);assert(fit(0,0,100,100).w==0);
 assert(qr_payload("studio-LATCHIabc123",std::string(32,'a'))=="WIFI:T:ADB;S:studio-LATCHIabc123;P:"+std::string(32,'a')+";;");
 rejects([]{qr_payload("studio-a;P:hijack",std::string(32,'a'));});rejects([]{qr_payload("studio-test", "123456");});
 const std::string mdns="List of discovered mdns services\nwrong _adb-tls-pairing._tcp 192.168.1.10:31234\nstudio-LATCHIabc123 _adb-tls-pairing._tcp. 192.168.1.12:43210\nother _adb-tls-connect._tcp 192.168.1.12:40000\nunsafe _adb-tls-pairing._tcp 192.168.1.12:1;calc\nlegacy _adb._tcp 192.168.1.12:5555\n";
 auto records=parse_mdns(mdns);assert(records.size()==3);assert(pairing_endpoint(records,"studio-LATCHIabc123")=="192.168.1.12:43210");assert(pairing_endpoint(records,"studio-not-mine").empty());
 assert(!ipv4_port("127.0.0.1:1234")&&!ipv4_port("192.168.1.5:70000")&&!ipv4_port("999.1.1.1:1234")&&!ipv4_port("8.8.8.8:33333"));
 auto fq=parse_mdns("studio-LATCHIabc123._adb-tls-pairing._tcp. _adb-tls-pairing._tcp. 192.168.1.5:33333\n");assert(pairing_endpoint(fq,"studio-LATCHIabc123")=="192.168.1.5:33333");
 assert(pairing_code("012345")&&!pairing_code("12345")&&!pairing_code("1234567")&&!pairing_code("12;456"));
 assert(debug_endpoint("192.168.1.5:37123")&&!debug_endpoint("192.168.1.5:5555")&&!debug_endpoint("8.8.8.8:37123"));
 assert(same_private_host("192.168.1.5:37123","192.168.1.5:39100")&&!same_private_host("192.168.1.5:37123","192.168.1.6:39100"));
 auto domain=parse_mdns("studio-LATCHIabc123._adb-tls-pairing._tcp.local. _adb-tls-pairing._tcp.local. 192.168.1.5:37123\n");assert(pairing_endpoint(domain,"studio-LATCHIabc123")=="192.168.1.5:37123");
 auto folded=parse_mdns("STUDIO-LATCHIABC123._adb-tls-pairing._tcp.local. _ADB-TLS-PAIRING._TCP. 192.168.1.5:37123\n");
 assert(pairing_endpoint(folded,"studio-LATCHIabc123")=="192.168.1.5:37123");assert(pairing_endpoint(folded,"studio-LATCHIabc124").empty());
 assert(!ipv4_port("192.168.001.5:1234")&&!ipv4_port("192.168.1.5:01234")&&!debug_endpoint("192.168.1.5:05555"));
 assert(tls_service_serial("adb-phone._adb-tls-connect._tcp.local.")&&!tls_service_serial("adb-phone._adb-tls-connect._tcp.evil"));
 assert(tls_endpoint_for_serial("other._adb-tls-connect._tcp.local.",records)=="192.168.1.12:40000");
 auto probe=adbProbeHello();assert(adbLittle(probe.data())==0x4e584e43&&adbLittle(probe.data()+12)==7);
 std::array<uint8_t,24> reply{};adbLittle(reply.data(),0x534c5453);adbLittle(reply.data()+4,0x01000000);adbLittle(reply.data()+20,0x534c5453^0xffffffffu);
 assert(adbTlsReply(reply.data(),24)==AdbTlsReply::Required);reply[20]^=1;assert(adbTlsReply(reply.data(),24)==AdbTlsReply::Invalid);assert(adbTlsReply(reply.data(),23)==AdbTlsReply::Invalid);
 std::cout<<"PASS: wire golden vector, 10000 round trips, malformed bounds, geometry and exact QR-service matching\n";
}
