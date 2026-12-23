#include "audio.hpp"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <propsys.h>
#include <propidl.h>

namespace lwm {
namespace {

// PKEY_Device_FriendlyName, spelled out so no propsys.lib link is needed:
// {a45c254e-df1c-4efd-8020-67d146a850e0}, 14.
const PROPERTYKEY kFriendlyName{{0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0x8a,0x50,0xe0}},14};

// IMMNotificationClient callbacks arrive on a Windows audio-service thread,
// never on our render thread. The callback therefore does the minimum that
// is safe from any thread -- SetEvent -- and the render thread (which owns
// all COM objects) performs the actual endpoint switch. No COM call, no
// allocation, no lock is taken inside a callback.
class DefaultDeviceNotifier final : public IMMNotificationClient {
    volatile long refs_=1;
    HANDLE changed_;
public:
    explicit DefaultDeviceNotifier(HANDLE changed):changed_(changed){}
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&refs_)); }
    ULONG STDMETHODCALLTYPE Release() override {
        long left=InterlockedDecrement(&refs_);
        if(!left)delete this;
        return ULONG(left<0?0:left);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** out) override {
        if(!out)return E_POINTER;
        if(iid==__uuidof(IUnknown)||iid==__uuidof(IMMNotificationClient)){
            *out=static_cast<IMMNotificationClient*>(this);AddRef();return S_OK;
        }
        *out=nullptr;return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow,ERole role,LPCWSTR) override {
        if(flow==eRender&&role==eMultimedia)SetEvent(changed_);
        return S_OK;
    }
    // A removed/disabled endpoint (HDMI unplugged) can precede or replace the
    // default-device notification; wake up and let the render thread compare
    // endpoint IDs -- a wake-up with an unchanged default is a no-op there.
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR,DWORD) override { SetEvent(changed_);return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { SetEvent(changed_);return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR,const PROPERTYKEY) override { return S_OK; }
};

struct Output {
    ComPtr<IMMDevice> endpoint;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    UINT32 frames=0;
    std::wstring id,name;
    bool open()const{return client!=nullptr;}
    void reset(){
        if(client)client->Stop();
        render.Reset();client.Reset();endpoint.Reset();
        frames=0;id.clear();name.clear();
    }
};

std::wstring endpointId(IMMDevice* device){
    LPWSTR raw=nullptr;
    if(!device||FAILED(device->GetId(&raw))||!raw)return {};
    std::wstring id(raw);CoTaskMemFree(raw);return id;
}

std::wstring friendlyName(IMMDevice* device){
    ComPtr<IPropertyStore> store;
    if(!device||FAILED(device->OpenPropertyStore(STGM_READ,&store)))return {};
    PROPVARIANT value{};PropVariantInit(&value);
    std::wstring name;
    if(SUCCEEDED(store->GetValue(kFriendlyName,&value))&&value.vt==VT_LPWSTR&&value.pwszVal)
        name=value.pwszVal;
    PropVariantClear(&value);
    if(name.size()>128)name.resize(128);
    return name;
}

// ID of the current eRender/eMultimedia default, or empty when there is none.
std::wstring defaultEndpointId(IMMDeviceEnumerator* devices){
    ComPtr<IMMDevice> endpoint;
    if(FAILED(devices->GetDefaultAudioEndpoint(eRender,eMultimedia,&endpoint)))return {};
    return endpointId(endpoint.Get());
}

void openOutput(IMMDeviceEnumerator* devices,HANDLE event,Output& out){
    out.reset();
    check(devices->GetDefaultAudioEndpoint(eRender,eMultimedia,&out.endpoint),"Default Windows output");
    out.id=endpointId(out.endpoint.Get());
    out.name=friendlyName(out.endpoint.Get());
    check(out.endpoint->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,
        reinterpret_cast<void**>(out.client.GetAddressOf())),"WASAPI output");
    WAVEFORMATEX format{};format.wFormatTag=WAVE_FORMAT_PCM;format.nChannels=2;
    format.nSamplesPerSec=48000;format.wBitsPerSample=16;format.nBlockAlign=4;
    format.nAvgBytesPerSec=192000;
    DWORD flags=AUDCLNT_STREAMFLAGS_EVENTCALLBACK|AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
        |AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    check(out.client->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,400000,0,&format,nullptr),"Shared PCM audio");
    check(out.client->SetEventHandle(event),"Audio event");
    check(out.client->GetBufferSize(&out.frames),"Audio buffer size");
    check(out.client->GetService(IID_PPV_ARGS(&out.render)),"Audio render client");
    check(out.client->Start(),"Audio start");
}

} // namespace

void AudioPlayer::start(){if(running_.exchange(true))return;thread_=std::thread(&AudioPlayer::loop,this);}
void AudioPlayer::push(const std::vector<uint8_t>& block){if(block.size()>kMaxAudio||block.size()%4)return;std::lock_guard<std::mutex> g(mutex_);constexpr size_t limit=48000*4/10; // at most 100 ms of complete stereo PCM frames
    if(pcm_.size()+block.size()>limit){size_t n=pcm_.size()+block.size()-limit;n=(n+3)&~size_t(3);while(n--&&!pcm_.empty())pcm_.pop_front();}pcm_.insert(pcm_.end(),block.begin(),block.end());}
void AudioPlayer::stop(){running_=false;if(thread_.joinable())thread_.join();std::lock_guard<std::mutex>g(mutex_);pcm_.clear();}

void AudioPlayer::loop(){
    // This thread owns every COM object below and runs in the MTA, matching
    // the apartment the notification registration is made from. Callbacks
    // only SetEvent (see DefaultDeviceNotifier), so no cross-apartment
    // marshaling of our own objects ever happens.
    HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    DWORD task=0;HANDLE priority=AvSetMmThreadCharacteristicsW(L"Audio",&task);
    Handle audioEvent(CreateEventW(nullptr,FALSE,FALSE,nullptr));
    Handle deviceChanged(CreateEventW(nullptr,FALSE,FALSE,nullptr));
    ComPtr<IMMDeviceEnumerator> devices;
    DefaultDeviceNotifier* notifier=nullptr;
    bool registered=false;
    try{
        if(!audioEvent||!deviceChanged)throw std::runtime_error("Audio event unavailable");
        check(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&devices)),"Audio devices");
        notifier=new DefaultDeviceNotifier(deviceChanged.value);
        // If registration fails the 2 s default-ID poll below still follows
        // output switches, just less promptly.
        registered=SUCCEEDED(devices->RegisterEndpointNotificationCallback(notifier));

        Output out;
        bool everOpened=false;      // distinguishes first open from a switch
        bool outageReported=false;  // one status line per outage, not per retry
        ULONGLONG nextOpenAttempt=0,nextPoll=GetTickCount64()+2000;
        HANDLE waits[2]={audioEvent.value,deviceChanged.value};

        while(running_){
            DWORD wait=WaitForMultipleObjects(2,waits,FALSE,out.open()?100:250);
            ULONGLONG now=GetTickCount64();

            // Default-device switch (notification, or the safety poll in
            // case a notification was missed): reopen on the new default.
            // The PCM queue is kept, so at most the in-flight WASAPI buffer
            // is lost -- the session and the picture never notice.
            if(wait==WAIT_OBJECT_0+1||now>=nextPoll){
                nextPoll=now+2000;
                std::wstring current=defaultEndpointId(devices.Get());
                if(out.open()&&current!=out.id)out.reset();
            }

            if(!out.open()&&now>=nextOpenAttempt){
                try{
                    openOutput(devices.Get(),audioEvent.value,out);
                    setOutputName(out.name);
                    if(everOpened&&status_)
                        status_(out.name.empty()?L"الصورة مستمرة • انتقل الصوت إلى مخرج Windows الافتراضي الجديد"
                                               :L"الصورة مستمرة • الصوت الآن على: "+out.name);
                    everOpened=true;outageReported=false;
                }catch(const std::exception&){
                    out.reset();setOutputName({});
                    nextOpenAttempt=now+500; // device may still be settling (HDMI)
                    if(!outageReported&&running_&&status_){
                        status_(L"الصورة مستمرة • تعذّر تشغيل الصوت على المخرج الافتراضي");
                        outageReported=true;
                    }
                    continue;
                }
            }
            if(!out.open())continue;

            // Pump whatever space WASAPI offers. A device invalidated under
            // us (unplugged mid-buffer) is a switch, not a fatal error:
            // drop the output and let the reopen path above take over.
            UINT32 padding=0;
            HRESULT hr=out.client->GetCurrentPadding(&padding);
            if(SUCCEEDED(hr)&&padding<=out.frames){
                UINT32 ready=out.frames-padding;
                if(ready){
                    BYTE* dest=nullptr;
                    hr=out.render->GetBuffer(ready,&dest);
                    if(SUCCEEDED(hr)){
                        size_t bytes=size_t(ready)*4;
                        {std::lock_guard<std::mutex> g(mutex_);size_t n=std::min(bytes,pcm_.size());
                         for(size_t i=0;i<n;i++){dest[i]=pcm_.front();pcm_.pop_front();}
                         std::fill(dest+n,dest+bytes,BYTE(0));}
                        hr=out.render->ReleaseBuffer(ready,0);
                    }
                }
            }else if(SUCCEEDED(hr)){
                hr=AUDCLNT_E_DEVICE_INVALIDATED; // impossible padding: treat as lost device
            }
            if(FAILED(hr)){
                out.reset();setOutputName({});
                nextOpenAttempt=now; // reopen immediately on the new default
                SetEvent(deviceChanged.value);
            }
        }
        out.reset();
    }catch(const std::exception&){
        if(running_&&status_)status_(L"الصورة مستمرة • تعذّر تشغيل الصوت على المخرج الافتراضي");
    }
    if(registered&&devices)devices->UnregisterEndpointNotificationCallback(notifier);
    if(notifier)notifier->Release();
    devices.Reset();
    setOutputName({});
    if(priority)AvRevertMmThreadCharacteristics(priority);
    if(SUCCEEDED(co))CoUninitialize();
    running_=false;
}
}
