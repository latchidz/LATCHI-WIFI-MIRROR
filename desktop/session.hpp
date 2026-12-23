#pragma once
#include "adb.hpp"
#include "video.hpp"
#include "audio.hpp"
#include <xinput.h>
#include <deque>
#include <condition_variable>
namespace lwm {
class Session {
    Adb& adb_;Renderer& renderer_;std::string serial_,token_,inputName_,guardName_;bool usb_=false;
    Socket coordinator_,video_,audio_,input_;
    std::atomic<bool> running_{true},inputReady_{false},controlAllowed_{false};
    std::atomic<int> screenW_{0},screenH_{0};std::atomic<bool> refreshVideo_{false};std::atomic<uint64_t> inputReset_{0};Handle helper_;
    std::mutex queueMutex_;std::condition_variable queueChanged_;std::deque<std::vector<uint8_t>> inputQueue_;
    int inputPort_=0;std::vector<int> ports_;std::thread videoThread_,audioThread_,padThread_,inputWriter_;std::atomic<uint64_t> frames_{0};
    int addForward(const std::string& name);
    void videoLoop();void audioLoop();void inputStart();void inputWriteLoop();void padLoop();void packet(const std::vector<uint8_t>& bytes);
public:
    std::function<void(const std::wstring&)> status;
    std::atomic<bool> pcControl{true};
    Session(Adb& adb,Renderer& renderer,std::string serial,bool usb=false)
        :adb_(adb),renderer_(renderer),serial_(std::move(serial)),usb_(usb){}
    bool usb()const{return usb_;}
    const wchar_t* transportLabel()const{return usb_?L"USB":L"Wi-Fi";}
    ~Session(){stop();join();}
    void run();void stop();void join();
    void requestVideoRefresh(){refreshVideo_=true;}
    void key(int action,int code,int meta);void touch(int action,uint16_t nx,uint16_t ny);void scroll(uint16_t nx,uint16_t ny,int dx,int dy);void resetInput();void stopPhone();
    bool connected()const{return running_&&frames_>0;}
    uint64_t frames()const{return frames_;}
};
}
