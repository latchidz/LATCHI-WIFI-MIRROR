#pragma once
#include "platform.hpp"
#include "../common/display.hpp"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <codecapi.h>
namespace lwm {
class Renderer {
    HWND window_;mutable std::mutex lock_;
    ComPtr<ID3D11Device> device_;ComPtr<ID3D11DeviceContext> context_;ComPtr<ID3D11VideoDevice> videoDevice_;ComPtr<ID3D11VideoContext> videoContext_;
    ComPtr<IDXGISwapChain> swap_;ComPtr<ID3D11Texture2D> back_;ComPtr<ID3D11RenderTargetView> rtv_;ComPtr<ID3D11VideoProcessorEnumerator> enumerator_;ComPtr<ID3D11VideoProcessor> processor_;
    UINT inW_=0,inH_=0,outW_=0,outH_=0;std::atomic<bool> software_{false},stretch_{false};std::atomic<int> frameW_{0},frameH_{0};
    // Stream rate bucket (30/60/90/120) measured by the Decoder from packet
    // timestamps; drives the video-processor content description.
    std::atomic<int> frameRate_{60};UINT processorRate_=0;
    // Vivid presentation (default ON): full-range BT.709 conversion plus
    // modest saturation/contrast/edge enhancement via D3D11 video-processor
    // filters. OFF restores limited-range BT.709 with no filters.
    std::atomic<bool> vivid_{true},filtersDirty_{false};
    D3D11_VIDEO_PROCESSOR_CAPS caps_{};
    std::vector<uint8_t> pixels_;
    void configureProcessor(UINT w,UINT h);bool gdi(IMFSample* sample,int w,int h);
    void applyFilters();
public:
    explicit Renderer(HWND window);~Renderer()=default;
    HWND window()const{return window_;}
    ID3D11Device* device()const{return software_?nullptr:device_.Get();}
    void forceSoftware(){software_=true;}
    bool software()const{return software_;}
    void resize();void clear();bool draw(IMFSample* sample,int width,int height);
    void stretch(bool enabled){stretch_=enabled;}
    bool stretched()const{return stretch_;}
    void setFrameRate(int fps){if(fps>=10&&fps<=120)frameRate_=fps;}
    int frameRate()const{return frameRate_;}
    void setVivid(bool enabled){vivid_=enabled;filtersDirty_=true;}
    bool vivid()const{return vivid_;}
    Rect viewport()const;
};
class Decoder {
    Renderer& renderer_;ComPtr<IMFTransform> transform_;ComPtr<IMFDXGIDeviceManager> manager_;UINT managerToken_=0;
    std::vector<uint8_t> config_;Header format_{};bool waitingKey_=true;
    // Measured stream rate: PTS deltas smoothed into a 30/60/90/120 bucket.
    // inputRate_ is the ceiling declared to the H.264 MFT (120, with a
    // one-time fallback to 60 if a decoder refuses it).
    uint64_t lastPtsUs_=0;double fpsEstimate_=0;int fpsBucket_=60;int inputRate_=120;
    void open();void outputType();void drain();
public:
    std::function<void(const std::wstring&)> status;
    std::function<void()> requestSync;
    std::function<void()> displayed;
    explicit Decoder(Renderer& renderer):renderer_(renderer){}
    void configure(const Header& header,const std::vector<uint8_t>& config);
    void feed(const Header& header,const std::vector<uint8_t>& data);
};
}
