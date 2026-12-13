#include "video.hpp"
#include <d3d10.h>
#include <wmcodecdsp.h>
#include <mferror.h>
#include <cstring>

namespace lwm {
Renderer::Renderer(HWND window):window_(window){
    D3D_FEATURE_LEVEL level;UINT flags=D3D11_CREATE_DEVICE_BGRA_SUPPORT|D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,flags,nullptr,0,D3D11_SDK_VERSION,&device_,&level,&context_);
    if(FAILED(hr)){flags=D3D11_CREATE_DEVICE_BGRA_SUPPORT;hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,flags,nullptr,0,D3D11_SDK_VERSION,&device_,&level,&context_);}
    if(FAILED(hr)){software_=true;return;}
    ComPtr<ID3D10Multithread> multi;if(SUCCEEDED(context_.As(&multi)))multi->SetMultithreadProtected(TRUE);
    if(FAILED(device_.As(&videoDevice_))||FAILED(context_.As(&videoContext_))){software_=true;return;}
    ComPtr<IDXGIDevice1> dxgi;check(device_.As(&dxgi),"DXGI device");dxgi->SetMaximumFrameLatency(1);ComPtr<IDXGIAdapter> adapter;check(dxgi->GetAdapter(&adapter),"DXGI adapter");ComPtr<IDXGIFactory1> factory;check(adapter->GetParent(IID_PPV_ARGS(&factory)),"DXGI factory");
    DXGI_SWAP_CHAIN_DESC desc{};desc.BufferDesc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.BufferCount=2;desc.OutputWindow=window_;desc.Windowed=TRUE;desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    hr=factory->CreateSwapChain(device_.Get(),&desc,&swap_);if(FAILED(hr)){desc.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;hr=factory->CreateSwapChain(device_.Get(),&desc,&swap_);}if(FAILED(hr)){software_=true;return;}factory->MakeWindowAssociation(window_,DXGI_MWA_NO_ALT_ENTER);resize();
}
void Renderer::resize(){std::lock_guard<std::mutex> guard(lock_);if(!swap_)return;RECT r{};GetClientRect(window_,&r);UINT w=UINT(std::max<LONG>(r.right,1)),h=UINT(std::max<LONG>(r.bottom,1));if(w==outW_&&h==outH_&&back_)return;
    context_->OMSetRenderTargets(0,nullptr,nullptr);rtv_.Reset();back_.Reset();processor_.Reset();enumerator_.Reset();inW_=inH_=0;HRESULT hr=swap_->ResizeBuffers(0,w,h,DXGI_FORMAT_UNKNOWN,0);if(FAILED(hr)){software_=true;return;}
    outW_=w;outH_=h;check(swap_->GetBuffer(0,IID_PPV_ARGS(&back_)),"Swap buffer");check(device_->CreateRenderTargetView(back_.Get(),nullptr,&rtv_),"Render target");float black[4]{0.015f,0.023f,0.04f,1};context_->ClearRenderTargetView(rtv_.Get(),black);swap_->Present(0,0);
}
void Renderer::configureProcessor(UINT w,UINT h){if(enumerator_&&inW_==w&&inH_==h)return;processor_.Reset();enumerator_.Reset();D3D11_VIDEO_PROCESSOR_CONTENT_DESC d{};d.InputFrameFormat=D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;d.InputFrameRate={60,1};d.InputWidth=w;d.InputHeight=h;d.OutputFrameRate={60,1};d.OutputWidth=outW_;d.OutputHeight=outH_;d.Usage=D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
    check(videoDevice_->CreateVideoProcessorEnumerator(&d,&enumerator_),"Video processor enumerator");check(videoDevice_->CreateVideoProcessor(enumerator_.Get(),0,&processor_),"Video processor");inW_=w;inH_=h;
}
Rect Renderer::viewport()const{RECT r{};GetClientRect(window_,&r);return presentation_rect(r.right,r.bottom,frameW_,frameH_,stretch_);}
void Renderer::clear(){frameW_=0;frameH_=0;std::lock_guard<std::mutex> guard(lock_);if(rtv_&&swap_&&!software_){float black[4]{0.015f,0.023f,0.04f,1};context_->ClearRenderTargetView(rtv_.Get(),black);swap_->Present(0,0);}InvalidateRect(window_,nullptr,TRUE);}
static std::vector<uint8_t> nv12(IMFSample* sample,int width,int height){
    ComPtr<IMFMediaBuffer> buffer;check(sample->ConvertToContiguousBuffer(&buffer),"Decoded buffer");size_t needed=size_t(width)*size_t(height)*3/2;std::vector<uint8_t> data(needed);ComPtr<IMF2DBuffer> two;
    if(SUCCEEDED(buffer.As(&two))){DWORD n=0;check(two->GetContiguousLength(&n),"NV12 contiguous length");if(n<needed||n>64*1024*1024)throw std::runtime_error("Invalid decoded buffer length");std::vector<uint8_t> contiguous(n);check(two->ContiguousCopyTo(contiguous.data(),n),"NV12 contiguous copy");std::copy_n(contiguous.begin(),needed,data.begin());}
    else{BYTE* p=nullptr;DWORD n=0;check(buffer->Lock(&p,nullptr,&n),"NV12 lock");if(n<needed){buffer->Unlock();throw std::runtime_error("Short decoded NV12");}std::memcpy(data.data(),p,needed);buffer->Unlock();}return data;
}
bool Renderer::gdi(IMFSample* sample,int w,int h){auto source=nv12(sample,w,h);pixels_.resize(size_t(w)*size_t(h)*4);
    for(int y=0;y<h;y++){const uint8_t* yy=source.data()+size_t(y)*w;const uint8_t* uv=source.data()+size_t(w)*h+size_t(y/2)*w;uint8_t* out=pixels_.data()+size_t(y)*w*4;
        for(int x=0;x<w;x++){int Y=std::max(0,int(yy[x])-16),U=int(uv[x&~1])-128,V=int(uv[(x&~1)+1])-128;auto clamp=[](int a){return uint8_t(std::max(0,std::min(255,a)));};out[x*4]=clamp((298*Y+541*U+128)>>8);out[x*4+1]=clamp((298*Y-55*U-136*V+128)>>8);out[x*4+2]=clamp((298*Y+459*V+128)>>8);out[x*4+3]=255;}}
    HDC dc=GetDC(window_);if(!dc)return false;RECT client{};GetClientRect(window_,&client);FillRect(dc,&client,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));Rect r=presentation_rect(client.right,client.bottom,w,h,stretch_);BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;SetStretchBltMode(dc,COLORONCOLOR);int drawn=StretchDIBits(dc,r.x,r.y,r.w,r.h,0,0,w,h,pixels_.data(),&info,DIB_RGB_COLORS,SRCCOPY);ReleaseDC(window_,dc);return drawn!=0&&drawn!=GDI_ERROR;
}
bool Renderer::draw(IMFSample* sample,int width,int height){std::lock_guard<std::mutex> guard(lock_);frameW_=width;frameH_=height;RECT visible{};GetClientRect(window_,&visible);if(visible.right<2||visible.bottom<2||IsIconic(GetAncestor(window_,GA_ROOT)))return false;if(software_||!swap_)return gdi(sample,width,height);
    ComPtr<IMFMediaBuffer> buffer;check(sample->GetBufferByIndex(0,&buffer),"Video sample buffer");ComPtr<IMFDXGIBuffer> dxgi;ComPtr<ID3D11Texture2D> inputTexture;UINT sub=0;
    if(SUCCEEDED(buffer.As(&dxgi))){check(dxgi->GetResource(IID_PPV_ARGS(&inputTexture)),"DXVA texture");check(dxgi->GetSubresourceIndex(&sub),"DXVA slice");}
    else{auto data=nv12(sample,width,height);D3D11_TEXTURE2D_DESC d{};d.Width=UINT(width);d.Height=UINT(height);d.MipLevels=1;d.ArraySize=1;d.Format=DXGI_FORMAT_NV12;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_DEFAULT;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;D3D11_SUBRESOURCE_DATA initial{data.data(),UINT(width),UINT(data.size())};check(device_->CreateTexture2D(&d,&initial,&inputTexture),"Software NV12 upload");}
    configureProcessor(UINT(width),UINT(height));D3D11_TEXTURE2D_DESC textureInfo{};inputTexture->GetDesc(&textureInfo);
    D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC in{};in.ViewDimension=D3D11_VPIV_DIMENSION_TEXTURE2D;in.Texture2D.ArraySlice=sub/std::max<UINT>(textureInfo.MipLevels,1);in.Texture2D.MipSlice=sub%std::max<UINT>(textureInfo.MipLevels,1);ComPtr<ID3D11VideoProcessorInputView> iv;check(videoDevice_->CreateVideoProcessorInputView(inputTexture.Get(),enumerator_.Get(),&in,&iv),"Video input view");
    D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC out{};out.ViewDimension=D3D11_VPOV_DIMENSION_TEXTURE2D;ComPtr<ID3D11VideoProcessorOutputView> ov;check(videoDevice_->CreateVideoProcessorOutputView(back_.Get(),enumerator_.Get(),&out,&ov),"Video output view");
    Rect target=presentation_rect(int(outW_),int(outH_),width,height,stretch_);RECT src{0,0,width,height},dest{target.x,target.y,target.x+target.w,target.y+target.h};float black[4]{0.015f,0.023f,0.04f,1};context_->ClearRenderTargetView(rtv_.Get(),black);
    videoContext_->VideoProcessorSetStreamFrameFormat(processor_.Get(),0,D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);videoContext_->VideoProcessorSetStreamSourceRect(processor_.Get(),0,TRUE,&src);videoContext_->VideoProcessorSetStreamDestRect(processor_.Get(),0,TRUE,&dest);
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE cs{};cs.YCbCr_Matrix=height>=720?1:0;cs.Nominal_Range=1;videoContext_->VideoProcessorSetStreamColorSpace(processor_.Get(),0,&cs);D3D11_VIDEO_PROCESSOR_COLOR_SPACE rgb{};rgb.RGB_Range=0;videoContext_->VideoProcessorSetOutputColorSpace(processor_.Get(),&rgb);
    D3D11_VIDEO_PROCESSOR_STREAM stream{};stream.Enable=TRUE;stream.pInputSurface=iv.Get();check(videoContext_->VideoProcessorBlt(processor_.Get(),ov.Get(),0,1,&stream),"Video processor blit");HRESULT hr=swap_->Present(0,DXGI_PRESENT_DO_NOT_WAIT);if(hr==DXGI_ERROR_WAS_STILL_DRAWING||hr==DXGI_STATUS_OCCLUDED)return false;check(hr,"Video present");return true;
}
void Decoder::outputType(){for(DWORD i=0;;i++){ComPtr<IMFMediaType> type;HRESULT hr=transform_->GetOutputAvailableType(0,i,&type);if(hr==MF_E_NO_MORE_TYPES)break;check(hr,"Decoder output enumeration");GUID sub{};if(SUCCEEDED(type->GetGUID(MF_MT_SUBTYPE,&sub))&&sub==MFVideoFormat_NV12){check(transform_->SetOutputType(0,type.Get(),0),"Decoder output type");return;}}throw std::runtime_error("NV12 output unavailable");}
void Decoder::open(){
    transform_.Reset();manager_.Reset();check(CoCreateInstance(CLSID_CMSH264DecoderMFT,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&transform_)),"Windows H.264 decoder");
    ComPtr<IMFAttributes> attrs;if(SUCCEEDED(transform_->GetAttributes(&attrs))){attrs->SetUINT32(MF_LOW_LATENCY,TRUE);UINT32 aware=0;if(renderer_.device()&&SUCCEEDED(attrs->GetUINT32(MF_SA_D3D11_AWARE,&aware))&&aware){check(MFCreateDXGIDeviceManager(&managerToken_,&manager_),"DXGI manager");check(manager_->ResetDevice(renderer_.device(),managerToken_),"Decoder device");HRESULT h=transform_->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER,reinterpret_cast<ULONG_PTR>(manager_.Get()));if(FAILED(h))manager_.Reset();}}
    ComPtr<ICodecAPI> codec;if(SUCCEEDED(transform_.As(&codec))){VARIANT v;VariantInit(&v);v.vt=VT_UI4;v.ulVal=1;codec->SetValue(&CODECAPI_AVLowLatencyMode,&v);VariantClear(&v);}
    ComPtr<IMFMediaType> type;check(MFCreateMediaType(&type),"Input media type");type->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video);type->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_H264);type->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive);MFSetAttributeSize(type.Get(),MF_MT_FRAME_SIZE,format_.width,format_.height);MFSetAttributeRatio(type.Get(),MF_MT_FRAME_RATE,60,1);MFSetAttributeRatio(type.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1);type->SetBlob(MF_MT_MPEG_SEQUENCE_HEADER,config_.data(),UINT32(config_.size()));check(transform_->SetInputType(0,type.Get(),0),"AVC input type");outputType();transform_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING,0);transform_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM,0);waitingKey_=true;
}
void Decoder::configure(const Header& h,const std::vector<uint8_t>& config){if(h.kind!=Kind::VideoConfig||config.empty())throw std::runtime_error("Missing codec configuration");format_=h;config_=config;open();}
void Decoder::drain(){for(int iteration=0;iteration<32;iteration++){
    MFT_OUTPUT_STREAM_INFO info{};check(transform_->GetOutputStreamInfo(0,&info),"Decoder stream info");ComPtr<IMFSample> allocated;MFT_OUTPUT_DATA_BUFFER out{};
    if(!(info.dwFlags&MFT_OUTPUT_STREAM_PROVIDES_SAMPLES)){check(MFCreateSample(&allocated),"Decoded sample");ComPtr<IMFMediaBuffer> buffer;DWORD size=std::max<DWORD>(info.cbSize,DWORD(format_.width)*format_.height*3/2);check(MFCreateAlignedMemoryBuffer(size,info.cbAlignment?info.cbAlignment-1:0,&buffer),"Decoded storage");allocated->AddBuffer(buffer.Get());out.pSample=allocated.Get();}
    DWORD state=0;HRESULT hr=transform_->ProcessOutput(0,1,&out,&state);if(out.pEvents)out.pEvents->Release();ComPtr<IMFSample> sample;if(out.pSample&&out.pSample!=allocated.Get())sample.Attach(out.pSample);else sample=allocated;
    if(hr==MF_E_TRANSFORM_NEED_MORE_INPUT)return;if(hr==MF_E_TRANSFORM_STREAM_CHANGE){outputType();continue;}check(hr,"AVC decode");if(!sample)throw std::runtime_error("Decoder returned no sample");
    try{if(renderer_.draw(sample.Get(),format_.width,format_.height)&&displayed)displayed();}catch(const std::exception&){if(!renderer_.software()){renderer_.forceSoftware();open();if(requestSync)requestSync();if(status)status(L"انتقال إلى فك/عرض برمجي احتياطي • يحتاج قياس الأداء");return;}throw;}
}}
void Decoder::feed(const Header& h,const std::vector<uint8_t>& data){if(!transform_||h.generation!=format_.generation)return;if(waitingKey_&&!(h.flags&Flag::Key))return;
    bool key=(h.flags&Flag::Key)!=0;if(h.flags&Flag::Discontinuity){transform_->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH,0);transform_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM,0);waitingKey_=true;if(!key)return;}
    std::vector<uint8_t> merged;if(waitingKey_){merged=config_;merged.insert(merged.end(),data.begin(),data.end());}const auto& bytes=merged.empty()?data:merged;
    ComPtr<IMFMediaBuffer> buffer;check(MFCreateMemoryBuffer(DWORD(bytes.size()),&buffer),"Compressed video buffer");BYTE* ptr=nullptr;check(buffer->Lock(&ptr,nullptr,nullptr),"Compressed buffer lock");std::memcpy(ptr,bytes.data(),bytes.size());buffer->Unlock();buffer->SetCurrentLength(DWORD(bytes.size()));ComPtr<IMFSample> sample;check(MFCreateSample(&sample),"Compressed sample");sample->AddBuffer(buffer.Get());sample->SetSampleTime(LONGLONG(h.ptsUs*10));sample->SetSampleDuration(10000000/60);sample->SetUINT32(MFSampleExtension_CleanPoint,key?TRUE:FALSE);sample->SetUINT32(MFSampleExtension_Discontinuity,waitingKey_?TRUE:FALSE);
    HRESULT hr=transform_->ProcessInput(0,sample.Get(),0);if(hr==MF_E_NOTACCEPTING){drain();hr=transform_->ProcessInput(0,sample.Get(),0);}check(hr,"Video input");waitingKey_=false;drain();
}
}
