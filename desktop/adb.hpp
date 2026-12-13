#pragma once
#include "process.hpp"
namespace lwm {
class Adb {
    std::wstring binary_,state_;std::string manualEndpoint_;
public:
    Adb();void initialize();
    const std::wstring& stateDir()const{return state_;}
    CommandResult run(const std::vector<std::string>& args,const std::string& input={},DWORD timeoutMs=6000)const;
    Handle spawn(const std::vector<std::string>& args)const;
    std::vector<std::string> wirelessDevices(const std::vector<MdnsService>& services)const;
    CommandResult connectManual(const std::string& endpoint);
    const std::string& connectedEndpoint()const{return manualEndpoint_;}
    std::string savedEndpoint()const;
    std::string identity(const std::string& serial)const;
    int forward(const std::string& serial,const std::string& endpoint)const;
    void removeForward(const std::string& serial,int port)const;
    std::string remembered()const;void remember(const std::string& stable,const std::string& endpoint)const;
};
std::string randomHex(size_t bytes);
}
