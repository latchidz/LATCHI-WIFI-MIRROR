#pragma once
#include "platform.hpp"
#include <deque>
namespace lwm {
// Shared-mode WASAPI render of the phone's 48 kHz stereo PCM. The output
// follows the Windows default render device (eRender/eMultimedia): when the
// user switches output (e.g. PC speakers -> HDMI/TV), the stream is reopened
// on the new default without touching the mirroring session.
class AudioPlayer {
    std::mutex mutex_;std::deque<uint8_t> pcm_;std::atomic<bool> running_{false};std::thread thread_;
    std::function<void(const std::wstring&)> status_;
    mutable std::mutex nameMutex_;std::wstring outputName_;
    void setOutputName(const std::wstring& name){std::lock_guard<std::mutex> g(nameMutex_);outputName_=name;}
    void loop();
public:
    explicit AudioPlayer(std::function<void(const std::wstring&)> status):status_(std::move(status)){}
    ~AudioPlayer(){stop();}
    void start();void push(const std::vector<uint8_t>& block);void stop();
    std::wstring outputName()const{std::lock_guard<std::mutex> g(nameMutex_);return outputName_;}
};
}
