#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>
#include <algorithm>
#include <sstream>
#include <limits>

namespace lwm {
constexpr uint32_t kMagic = 0x4c574d31; // LWM1, network byte order
constexpr uint32_t kVersion = 2; // Coordinator v2 adds first-presented-frame acknowledgment.
constexpr size_t kHeaderSize = 32;
constexpr uint32_t kMaxVideo = 4 * 1024 * 1024;
constexpr uint32_t kMaxAudio = 19200;
enum class Kind : uint8_t { VideoConfig = 1, Video = 2, AudioConfig = 3, Audio = 4 };
enum Flag : uint8_t { Key = 1, Discontinuity = 2 };
inline uint16_t u16(const uint8_t* p) { return uint16_t((uint16_t(p[0]) << 8) | p[1]); }
inline uint32_t u32(const uint8_t* p) { return (uint32_t(u16(p)) << 16) | u16(p+2); }
inline uint64_t u64(const uint8_t* p) { return (uint64_t(u32(p)) << 32) | u32(p+4); }
inline void put16(uint8_t* p, uint16_t x) { p[0] = uint8_t(x >> 8); p[1] = uint8_t(x); }
inline void put32(uint8_t* p, uint32_t x) { put16(p, uint16_t(x >> 16)); put16(p+2, uint16_t(x)); }
inline void put64(uint8_t* p, uint64_t x) { put32(p, uint32_t(x >> 32)); put32(p+4, uint32_t(x)); }
struct Header {
    Kind kind = Kind::Video;
    uint8_t flags = 0;
    uint32_t size = 0;
    uint64_t ptsUs = 0;
    uint16_t width = 0, height = 0, screenWidth = 0, screenHeight = 0;
    uint32_t generation = 0;
};
inline bool valid_kind(Kind k) { return k == Kind::VideoConfig || k == Kind::Video || k == Kind::AudioConfig || k == Kind::Audio; }
inline void validate(const Header& h) {
    if (!valid_kind(h.kind) || (h.flags & ~uint8_t(3))) throw std::runtime_error("Invalid packet kind/flags");
    bool video = h.kind == Kind::Video || h.kind == Kind::VideoConfig;
    if (!h.size || h.size > (video ? kMaxVideo : kMaxAudio)) throw std::runtime_error("Packet exceeds bound");
    if (h.ptsUs > uint64_t(std::numeric_limits<int64_t>::max() / 10)) throw std::runtime_error("Timestamp overflow");
    if (video && (!h.width || !h.height || h.width > 4096 || h.height > 4096 || !h.screenWidth || !h.screenHeight || h.screenWidth > 16384 || h.screenHeight > 16384 || (h.width & 1) || (h.height & 1))) throw std::runtime_error("Invalid video geometry");
    if (h.kind == Kind::Audio && h.size % 4) throw std::runtime_error("Unaligned stereo PCM");
    if (h.kind == Kind::AudioConfig && h.size != 8) throw std::runtime_error("Invalid audio configuration");
}
inline std::array<uint8_t,kHeaderSize> encode(const Header& h) {
    validate(h); std::array<uint8_t,kHeaderSize> b{};
    put32(b.data(),kMagic); b[4] = uint8_t(h.kind); b[5] = h.flags;
    put16(b.data()+6,uint16_t(kHeaderSize)); put32(b.data()+8,h.size); put64(b.data()+12,h.ptsUs);
    put16(b.data()+20,h.width); put16(b.data()+22,h.height); put16(b.data()+24,h.screenWidth); put16(b.data()+26,h.screenHeight); put32(b.data()+28,h.generation); return b;
}
inline Header decode(const uint8_t* b, size_t size) {
    if (size != kHeaderSize || u32(b) != kMagic || u16(b+6) != kHeaderSize) throw std::runtime_error("Unsupported protocol");
    Header h{Kind(b[4]),b[5],u32(b+8),u64(b+12),u16(b+20),u16(b+22),u16(b+24),u16(b+26),u32(b+28)}; validate(h); return h;
}
struct Rect { int x=0,y=0,w=0,h=0; };
inline Rect fit(int cw,int ch,int w,int h) {
    if (cw<=0 || ch<=0 || w<=0 || h<=0) return {};
    int fw=cw,fh=int(int64_t(cw)*h/w);
    if (fh>ch) { fh=ch; fw=int(int64_t(ch)*w/h); }
    return {(cw-fw)/2,(ch-fh)/2,fw,fh};
}
inline bool normalize(const Rect& r,int x,int y,uint16_t& nx,uint16_t& ny) {
    if (r.w<=1 || r.h<=1 || x<r.x || y<r.y || x>=r.x+r.w || y>=r.y+r.h) return false;
    nx=uint16_t(uint64_t(x-r.x)*65535/uint32_t(r.w-1)); ny=uint16_t(uint64_t(y-r.y)*65535/uint32_t(r.h-1)); return true;
}
inline bool hex_token(const std::string& s, size_t size=64) {
    return s.size()==size && std::all_of(s.begin(),s.end(),[](char c){ return (c>='0'&&c<='9')||(c>='a'&&c<='f'); });
}
inline bool service_name(const std::string& s) {
    return s.size()>7 && s.size()<64 && s.rfind("studio-",0)==0 && std::all_of(s.begin(),s.end(),[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-';});
}
inline std::string qr_payload(const std::string& name,const std::string& secret) {
    if (!service_name(name) || !hex_token(secret,32)) throw std::runtime_error("Invalid QR session");
    return "WIFI:T:ADB;S:"+name+";P:"+secret+";;";
}
struct MdnsService { std::string name,type,address; };
inline bool ipv4_port(const std::string& address) {
    if (address.size()>21) return false;
    auto c=address.find(':'); if(c==std::string::npos || address.find(':',c+1)!=std::string::npos) return false;
    auto ip=address.substr(0,c),port=address.substr(c+1); int dots=0,value=0,digits=0,first=-1;
    for(char ch:ip) {
        if(ch=='.') {if(!digits||value>255)return false;if(first<0)first=value;++dots;digits=0;value=0;}
        else if(ch>='0'&&ch<='9') {if(++digits>3||(digits>1&&value==0))return false;value=value*10+ch-'0';} else return false;
    }
    if(dots!=3||!digits||value>255||port.empty()||port.size()>5||first<=0||first==127||first>=224)return false;
    int octets[4]{}; char dot; std::istringstream parts(ip); parts>>octets[0]>>dot>>octets[1]>>dot>>octets[2]>>dot>>octets[3];
    bool local=octets[0]==10||(octets[0]==172&&octets[1]>=16&&octets[1]<=31)||(octets[0]==192&&octets[1]==168)||(octets[0]==169&&octets[1]==254);
    if(port.size()>1&&port[0]=='0')return false;
    int p=0;for(char ch:port){if(ch<'0'||ch>'9')return false;p=p*10+ch-'0';}return local&&p>0&&p<=65535;
}
inline std::string dns_label(std::string name) {
    for(char& c:name)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
    while(!name.empty()&&name.back()=='.')name.pop_back();
    const std::string local=".local";if(name.size()>local.size()&&name.compare(name.size()-local.size(),local.size(),local)==0)name.resize(name.size()-local.size());
    return name;
}
inline std::vector<MdnsService> parse_mdns(const std::string& text) {
    if (text.size()>1024*1024) throw std::runtime_error("mDNS response exceeds bound");
    std::istringstream in(text); std::string line; std::vector<MdnsService> out;
    while(std::getline(in,line)) {
        if(line.size()>2048)continue;
        std::istringstream row(line);MdnsService s;row>>s.name>>s.type>>s.address;
        s.type=dns_label(s.type);
        if((s.type=="_adb-tls-pairing._tcp"||s.type=="_adb-tls-connect._tcp")&&ipv4_port(s.address)&&s.name.size()<128)out.push_back(s);
        if(out.size()>256)throw std::runtime_error("Too many discovery records");
    } return out;
}
inline bool pairing_code(const std::string& code){return code.size()==6&&std::all_of(code.begin(),code.end(),[](char c){return c>='0'&&c<='9';});}
inline bool debug_endpoint(const std::string& address){return ipv4_port(address)&&address.substr(address.find(':')+1)!="5555";}
inline bool same_private_host(const std::string& a,const std::string& b){return ipv4_port(a)&&ipv4_port(b)&&a.substr(0,a.find(':'))==b.substr(0,b.find(':'));}
inline bool tls_service_serial(const std::string& serial){
    const std::string name=dns_label(serial),suffix="._adb-tls-connect._tcp";
    return name.size()>suffix.size()&&name.size()<200&&name.compare(name.size()-suffix.size(),suffix.size(),suffix)==0;
}
// A USB ADB transport is identified by a bare hardware serial: no ip:port
// (so legacy unencrypted tcpip, including :5555, can never match), no mDNS
// TLS service name, and no emulator pseudo-serial. Anything else appearing
// in `adb devices` with state "device" and this shape arrived over the cable.
inline bool usb_serial(const std::string& serial){
    if(serial.size()<3||serial.size()>64||tls_service_serial(serial))return false;
    if(serial=="unknown"||serial.rfind("emulator-",0)==0)return false;
    bool alnum=false;int dots=0;bool numeric=true;
    for(char c:serial){
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')){alnum=true;numeric=false;}
        else if(c>='0'&&c<='9'){alnum=true;}
        else if(c=='-'||c=='_'){numeric=false;}
        else if(c=='.'){dots++;}
        else return false;
    }
    if(!alnum)return false;
    if(numeric&&dots==3)return false; // bare IPv4 without a port is not a USB serial
    return true;
}
inline std::string tls_endpoint_for_serial(const std::string& serial,const std::vector<MdnsService>& records){
    if(debug_endpoint(serial))return serial;
    if(!tls_service_serial(serial))return {};
    const std::string key=dns_label(serial);
    for(const auto& r:records)if(r.type=="_adb-tls-connect._tcp"){
        const std::string name=dns_label(r.name);
        if(key==name||key==name+"._adb-tls-connect._tcp")return r.address;
    }return {};
}
inline std::string pairing_endpoint(const std::vector<MdnsService>& v,const std::string& exact) {
    if(!service_name(exact))return {};
    for(const auto& s:v){std::string name=dns_label(s.name);const std::string suffix="._adb-tls-pairing._tcp";
        if(name.size()>suffix.size()&&name.compare(name.size()-suffix.size(),suffix.size(),suffix)==0)name.resize(name.size()-suffix.size());
        if(dns_label(s.type)=="_adb-tls-pairing._tcp"&&name==dns_label(exact))return s.address;}
    return {};
}
} // namespace lwm
