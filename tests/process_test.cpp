#include "../desktop/process.hpp"
#include <cassert>
#include <iostream>
int wmain(int argc,wchar_t** argv){
    assert(argc==2);std::wstring binary=argv[1];
    for(int i=0;i<50;i++){auto r=lwm::runCommand(binary,{"tail"});assert(r.code==17&&!r.timeout&&r.output=="last response before immediate process exit");}
    auto pair=lwm::runCommand(binary,{"pair"},"123456\n");assert(pair.code==0&&pair.output=="Successfully paired\n");
    auto spam=lwm::runCommand(binary,{"spam"},{},120);assert(spam.timeout&&spam.code==124&&spam.output.size()<=256*1024);
    auto wait=lwm::runCommand(binary,{"wait"},{},120);assert(wait.timeout&&wait.code==124);
    std::cout<<"PASS: isolated child handles, 50 immediate-exit output tails, pairing stdin and bounded process timeouts\n";
}
