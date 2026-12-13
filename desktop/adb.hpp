#pragma once
#include "platform.hpp"
namespace lwm {
struct CommandResult{DWORD code=1;std::string output;bool timeout=false;};
class Adb {
    std::wstring binary_,state_;
public:
    Adb();void initialize();
    const std::wstring& stateDir()const{return state_;}
    CommandResult run(const std::vector<std::string>& args,const std::string& input={},DWORD timeoutMs=6000)const;
    Handle spawn(const std::vector<std::string>& args)const;
    std::vector<std::string> wirelessDevices()const;
    std::string identity(const std::string& serial)const;
    int forward(const std::string& serial,const std::string& endpoint)const;
    void removeForward(const std::string& serial,int port)const;
    std::string remembered()const;void remember(const std::string& stable)const;
};
std::string randomHex(size_t bytes);
}
