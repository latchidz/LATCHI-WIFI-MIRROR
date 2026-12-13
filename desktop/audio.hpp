#pragma once
#include "platform.hpp"
#include <deque>
namespace lwm {
class AudioPlayer {
    std::mutex mutex_;std::deque<uint8_t> pcm_;std::atomic<bool> running_{false};std::thread thread_;
    std::function<void(const std::wstring&)> status_;
    void loop();
public:
    explicit AudioPlayer(std::function<void(const std::wstring&)> status):status_(std::move(status)){}
    ~AudioPlayer(){stop();}
    void start();void push(const std::vector<uint8_t>& block);void stop();
};
}
