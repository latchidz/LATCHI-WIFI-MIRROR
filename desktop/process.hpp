#pragma once
#include "platform.hpp"

namespace lwm {
struct CommandResult {DWORD code=1;std::string output;bool timeout=false;};
inline std::wstring childCommand(const std::wstring& binary,const std::vector<std::string>& args){std::wstring s=quote(binary);for(const auto& a:args){s+=L" ";s+=quote(wide(a));}return s;}
class ChildHandles {
    std::vector<uint8_t> storage_;std::vector<HANDLE> handles_;
public:
    STARTUPINFOEXW info{};
    ChildHandles(std::initializer_list<HANDLE> handles,HANDLE input,HANDLE output):handles_(handles){
        SIZE_T bytes=0;InitializeProcThreadAttributeList(nullptr,1,0,&bytes);storage_.resize(bytes);
        info.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage_.data());
        if(!InitializeProcThreadAttributeList(info.lpAttributeList,1,0,&bytes)){info.lpAttributeList=nullptr;throw std::runtime_error("Cannot initialize isolated child handles");}
        if(!UpdateProcThreadAttribute(info.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,handles_.data(),handles_.size()*sizeof(HANDLE),nullptr,nullptr)){DeleteProcThreadAttributeList(info.lpAttributeList);info.lpAttributeList=nullptr;throw std::runtime_error("Cannot restrict child handle inheritance");}
        info.StartupInfo.cb=DWORD(sizeof(info));info.StartupInfo.dwFlags=STARTF_USESTDHANDLES;info.StartupInfo.hStdInput=input;info.StartupInfo.hStdOutput=output;info.StartupInfo.hStdError=output;
    }
    ~ChildHandles(){if(info.lpAttributeList)DeleteProcThreadAttributeList(info.lpAttributeList);}
    ChildHandles(const ChildHandles&)=delete;ChildHandles& operator=(const ChildHandles&)=delete;
};
inline CommandResult runCommand(const std::wstring& binary,const std::vector<std::string>& args,const std::string& input={},DWORD timeoutMs=6000){
    if(input.size()>1024)throw std::runtime_error("Child input exceeds bound");
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};HANDLE outR=nullptr,outW=nullptr,inR=nullptr,inW=nullptr;
    if(!CreatePipe(&outR,&outW,&sa,0))throw std::runtime_error("Cannot create child output pipe");Handle readOut(outR),writeOut(outW);
    if(!CreatePipe(&inR,&inW,&sa,0))throw std::runtime_error("Cannot create child input pipe");Handle readIn(inR),writeIn(inW);
    if(!SetHandleInformation(readOut.value,HANDLE_FLAG_INHERIT,0)||!SetHandleInformation(writeIn.value,HANDLE_FLAG_INHERIT,0))throw std::runtime_error("Cannot protect pipe handles");
    ChildHandles child({readIn.value,writeOut.value},readIn.value,writeOut.value);PROCESS_INFORMATION pi{};auto cmd=childCommand(binary,args);
    if(!CreateProcessW(binary.c_str(),&cmd[0],nullptr,nullptr,TRUE,CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,nullptr,&child.info.StartupInfo,&pi)){
        DWORD error=GetLastError();throw std::runtime_error("ADB launch failed; Windows error "+std::to_string(error));}
    Handle process(pi.hProcess),thread(pi.hThread);writeOut.reset();readIn.reset();
    if(!input.empty()){DWORD n=0;WriteFile(writeIn.value,input.data(),DWORD(input.size()),&n,nullptr);}writeIn.reset();
    CommandResult result;ULONGLONG begin=GetTickCount64();
    auto drain=[&](){DWORD available=0;if(!PeekNamedPipe(readOut.value,nullptr,0,nullptr,&available,nullptr)||!available)return false;char b[4096];DWORD n=0;if(!ReadFile(readOut.value,b,std::min<DWORD>(available,DWORD(sizeof(b))),&n,nullptr)||!n)return false;constexpr size_t limit=256*1024;if(result.output.size()<limit)result.output.append(b,std::min<size_t>(n,limit-result.output.size()));return true;};
    for(;;){bool data=drain();DWORD wait=WaitForSingleObject(process.value,data?0:15);
        if(wait==WAIT_OBJECT_0){for(int i=0;i<64&&drain();i++){}break;}
        if(GetTickCount64()-begin>timeoutMs){result.timeout=true;TerminateProcess(process.value,124);WaitForSingleObject(process.value,1500);for(int i=0;i<64&&drain();i++){}break;}}
    GetExitCodeProcess(process.value,&result.code);if(result.timeout)result.code=124;return result;
}
}
