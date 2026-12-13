#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
namespace lwm {
// The preflight exchanges no key, pairing code or shell request. Official ADB
// still performs TLS and verifies the previously approved pairing afterwards.
inline uint32_t adbLittle(const uint8_t* p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
inline void adbLittle(uint8_t* p,uint32_t v){for(int i=0;i<4;i++)p[i]=uint8_t(v>>(i*8));}
inline std::array<uint8_t,31> adbProbeHello(){
    std::array<uint8_t,31> out{};constexpr uint32_t cnxn=0x4e584e43;
    const uint8_t banner[]={'h','o','s','t',':',':',0};uint32_t sum=0;
    for(size_t i=0;i<sizeof(banner);i++){out[24+i]=banner[i];sum+=banner[i];}
    adbLittle(out.data(),cnxn);adbLittle(out.data()+4,0x01000001);adbLittle(out.data()+8,4096);
    adbLittle(out.data()+12,uint32_t(sizeof(banner)));adbLittle(out.data()+16,sum);adbLittle(out.data()+20,cnxn^0xffffffffu);return out;
}
enum class AdbTlsReply {Required,Legacy,Invalid};
inline AdbTlsReply adbTlsReply(const uint8_t* header,size_t n){
    if(n!=24)return AdbTlsReply::Invalid;
    const uint32_t cmd=adbLittle(header);
    if(adbLittle(header+20)!=(cmd^0xffffffffu))return AdbTlsReply::Invalid;
    if(cmd==0x534c5453&&adbLittle(header+4)==0x01000000&&adbLittle(header+12)==0)return AdbTlsReply::Required;
    if(cmd==0x4e584e43||cmd==0x48545541)return AdbTlsReply::Legacy;
    return AdbTlsReply::Invalid;
}
}
