#include "audio.hpp"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>

namespace lwm {
void AudioPlayer::start(){if(running_.exchange(true))return;thread_=std::thread(&AudioPlayer::loop,this);}
void AudioPlayer::push(const std::vector<uint8_t>& block){if(block.size()>kMaxAudio||block.size()%4)return;std::lock_guard<std::mutex> g(mutex_);constexpr size_t limit=48000*4/10; // at most 100 ms of complete stereo PCM frames
    if(pcm_.size()+block.size()>limit){size_t n=pcm_.size()+block.size()-limit;n=(n+3)&~size_t(3);while(n--&&!pcm_.empty())pcm_.pop_front();}pcm_.insert(pcm_.end(),block.begin(),block.end());}
void AudioPlayer::stop(){running_=false;if(thread_.joinable())thread_.join();std::lock_guard<std::mutex>g(mutex_);pcm_.clear();}
void AudioPlayer::loop(){HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);DWORD task=0;HANDLE priority=AvSetMmThreadCharacteristicsW(L"Audio",&task);
    try{ComPtr<IMMDeviceEnumerator> devices;check(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&devices)),"Audio devices");ComPtr<IMMDevice> endpoint;check(devices->GetDefaultAudioEndpoint(eRender,eMultimedia,&endpoint),"Default Windows output");ComPtr<IAudioClient> client;check(endpoint->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,reinterpret_cast<void**>(client.GetAddressOf())),"WASAPI output");
        WAVEFORMATEX format{};format.wFormatTag=WAVE_FORMAT_PCM;format.nChannels=2;format.nSamplesPerSec=48000;format.wBitsPerSample=16;format.nBlockAlign=4;format.nAvgBytesPerSec=192000;
        DWORD flags=AUDCLNT_STREAMFLAGS_EVENTCALLBACK|AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;check(client->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,400000,0,&format,nullptr),"Shared PCM audio");Handle event(CreateEventW(nullptr,FALSE,FALSE,nullptr));if(!event)throw std::runtime_error("Audio event unavailable");check(client->SetEventHandle(event.value),"Audio event");UINT32 frames=0;check(client->GetBufferSize(&frames),"Audio buffer size");ComPtr<IAudioRenderClient> render;check(client->GetService(IID_PPV_ARGS(&render)),"Audio render client");check(client->Start(),"Audio start");
        while(running_){DWORD wait=WaitForSingleObject(event.value,100);if(wait!=WAIT_OBJECT_0)continue;UINT32 padding=0;check(client->GetCurrentPadding(&padding),"Audio padding");if(padding>frames)throw std::runtime_error("Invalid audio padding");UINT32 ready=frames-padding;if(!ready)continue;BYTE* dest=nullptr;check(render->GetBuffer(ready,&dest),"Audio write buffer");size_t bytes=size_t(ready)*4;{std::lock_guard<std::mutex> g(mutex_);size_t n=std::min(bytes,pcm_.size());for(size_t i=0;i<n;i++){dest[i]=pcm_.front();pcm_.pop_front();}std::fill(dest+n,dest+bytes,BYTE(0));}check(render->ReleaseBuffer(ready,0),"Audio submit");}
        client->Stop();
    }catch(const std::exception&){if(running_&&status_)status_(L"الصورة مستمرة • تعذّر تشغيل الصوت على المخرج الافتراضي");}
    if(priority)AvRevertMmThreadCharacteristics(priority);if(SUCCEEDED(co))CoUninitialize();running_=false;
}
}
