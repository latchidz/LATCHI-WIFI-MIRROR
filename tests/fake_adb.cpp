#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
int main(int argc,char** argv){
    if(argc<2)return 2;std::string mode=argv[1];HANDLE out=GetStdHandle(STD_OUTPUT_HANDLE);DWORD n=0;
    if(mode=="tail"){const char text[]="last response before immediate process exit";WriteFile(out,text,DWORD(sizeof(text)-1),&n,nullptr);return 17;}
    if(mode=="pair"){char code[64]{};DWORD got=0;ReadFile(GetStdHandle(STD_INPUT_HANDLE),code,63,&got,nullptr);if(std::string(code,got)!="123456\n")return 3;const char text[]="Successfully paired\n";WriteFile(out,text,DWORD(sizeof(text)-1),&n,nullptr);return 0;}
    if(mode=="spam"){char block[4096]{};for(;;)WriteFile(out,block,DWORD(sizeof(block)),&n,nullptr);}
    if(mode=="wait"){Sleep(10000);return 0;}
    return 4;
}
