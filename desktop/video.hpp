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
    std::vector<uint8_t> pixels_;
    void configureProcessor(UINT w,UINT h);bool gdi(IMFSample* sample,int w,int h);
public:
    explicit Renderer(HWND window);~Renderer()=default;
    HWND window()const{return window_;}
    ID3D11Device* device()const{return software_?nullptr:device_.Get();}
    void forceSoftware(){software_=true;}
    bool software()const{return software_;}
    void resize();void clear();bool draw(IMFSample* sample,int width,int height);
    void stretch(bool enabled){stretch_=enabled;}
    bool stretched()const{return stretch_;}
    Rect viewport()const;
};
class Decoder {
    Renderer& renderer_;ComPtr<IMFTransform> transform_;ComPtr<IMFDXGIDeviceManager> manager_;UINT managerToken_=0;
    std::vector<uint8_t> config_;Header format_{};bool waitingKey_=true;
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
