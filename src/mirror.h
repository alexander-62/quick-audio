// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <winrt/base.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace qa {

// Store whole frames in a bounded queue. After a stall, keep the newest audio.
class MirrorQueue {
    std::vector<BYTE> bytes_;
    UINT32 frameBytes_, capacity_, head_=0, size_=0;

public:
    MirrorQueue(UINT32 capacity,UINT32 frameBytes)
        :bytes_(static_cast<size_t>(capacity)*frameBytes),frameBytes_(frameBytes),capacity_(capacity){}

    UINT32 Size() const { return size_; }

    void Discard(UINT32 frames) {
        frames=std::min(frames,size_);
        head_=(head_+frames)%capacity_;
        size_-=frames;
    }

    void Write(BYTE const* data,UINT32 frames) {
        if(frames>=capacity_){
            if(data)data+=static_cast<size_t>(frames-capacity_)*frameBytes_;
            frames=capacity_;
            Discard(size_);
        }
        if(frames>capacity_-size_)Discard(frames-(capacity_-size_));
        auto tail=(head_+size_)%capacity_;
        auto first=std::min(frames,capacity_-tail);
        auto firstBytes=static_cast<size_t>(first)*frameBytes_;
        auto restBytes=static_cast<size_t>(frames-first)*frameBytes_;
        auto dst=bytes_.data()+static_cast<size_t>(tail)*frameBytes_;
        if(data){
            memcpy(dst,data,firstBytes);
            memcpy(bytes_.data(),data+firstBytes,restBytes);
        }else{
            memset(dst,0,firstBytes);
            memset(bytes_.data(),0,restBytes);
        }
        size_+=frames;
    }

    UINT32 Read(BYTE* data,UINT32 frames) {
        auto copied=std::min(frames,size_);
        auto first=std::min(copied,capacity_-head_);
        auto firstBytes=static_cast<size_t>(first)*frameBytes_;
        memcpy(data,bytes_.data()+static_cast<size_t>(head_)*frameBytes_,firstBytes);
        memcpy(data+firstBytes,bytes_.data(),static_cast<size_t>(copied-first)*frameBytes_);
        memset(data+static_cast<size_t>(copied)*frameBytes_,0,static_cast<size_t>(frames-copied)*frameBytes_);
        Discard(copied);
        return copied;
    }
};

class AudioMirror {
    winrt::handle stop_{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    winrt::handle changed_{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
    std::atomic<HRESULT> result_{S_FALSE};
    std::thread worker_;

    static winrt::com_ptr<IAudioClient> Open(IMMDeviceEnumerator& devices,std::wstring const& id) {
        winrt::com_ptr<IMMDevice> device;
        winrt::check_hresult(devices.GetDevice(id.c_str(),device.put()));
        DWORD state=0;
        winrt::check_hresult(device->GetState(&state));
        if(state!=DEVICE_STATE_ACTIVE)winrt::throw_hresult(AUDCLNT_E_DEVICE_INVALIDATED);
        auto endpoint=device.as<IMMEndpoint>();
        EDataFlow flow=eAll;
        winrt::check_hresult(endpoint->GetDataFlow(&flow));
        if(flow!=eRender)winrt::throw_hresult(E_INVALIDARG);
        winrt::com_ptr<IAudioClient> client;
        winrt::check_hresult(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,client.put_void()));
        return client;
    }

    void Report(HRESULT result) {
        result_.store(result);
        SetEvent(changed_.get());
    }

    void Stream(std::wstring const& source,std::wstring const& target) {
        winrt::handle captured{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
        winrt::check_bool(static_cast<bool>(captured));
        winrt::handle writable{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
        winrt::check_bool(static_cast<bool>(writable));

        winrt::com_ptr<IMMDeviceEnumerator> devices;
        winrt::check_hresult(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,
            __uuidof(IMMDeviceEnumerator),devices.put_void()));
        auto input=Open(*devices.get(),source);
        WAVEFORMATEX* rawFormat=nullptr;
        winrt::check_hresult(input->GetMixFormat(&rawFormat));
        std::unique_ptr<WAVEFORMATEX,decltype(&CoTaskMemFree)> format(rawFormat,&CoTaskMemFree);
        auto rate=static_cast<UINT32>(format->nSamplesPerSec);
        auto frameBytes=format->nBlockAlign;
        if(!rate || !frameBytes)winrt::throw_hresult(AUDCLNT_E_UNSUPPORTED_FORMAT);

        constexpr DWORD eventMode=AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
        winrt::check_hresult(input->Initialize(AUDCLNT_SHAREMODE_SHARED,eventMode|AUDCLNT_STREAMFLAGS_LOOPBACK,
            0,0,format.get(),nullptr));
        winrt::check_hresult(input->SetEventHandle(captured.get()));
        winrt::com_ptr<IAudioCaptureClient> capture;
        winrt::check_hresult(input->GetService(__uuidof(IAudioCaptureClient),capture.put_void()));

        auto openMediaOutput=[&]{
            auto client=Open(*devices.get(),target);
            if(auto media=client.try_as<IAudioClient2>()){
                AudioClientProperties properties{sizeof(AudioClientProperties),FALSE,AudioCategory_Media,AUDCLNT_STREAMOPTIONS_NONE};
                winrt::check_hresult(media->SetClientProperties(&properties));
            }
            return client;
        };
        auto output=openMediaOutput();
        constexpr DWORD renderFlags=eventMode|AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|
            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY|AUDCLNT_STREAMFLAGS_NOPERSIST;
        auto openResult=output->Initialize(AUDCLNT_SHAREMODE_SHARED,renderFlags|AUDCLNT_STREAMFLAGS_RATEADJUST,
            0,0,format.get(),nullptr);
        winrt::com_ptr<IAudioClockAdjustment> clock;
        if(SUCCEEDED(openResult)){
            output->GetService(__uuidof(IAudioClockAdjustment),clock.put_void());
        }else{
            // Some audio engines reject rate adjustment together with format conversion.
            output=openMediaOutput();
            winrt::check_hresult(output->Initialize(AUDCLNT_SHAREMODE_SHARED,renderFlags,0,0,format.get(),nullptr));
        }
        winrt::check_hresult(output->SetEventHandle(writable.get()));
        winrt::com_ptr<IAudioRenderClient> render;
        winrt::check_hresult(output->GetService(__uuidof(IAudioRenderClient),render.put_void()));
        UINT32 capacity=0;
        winrt::check_hresult(output->GetBufferSize(&capacity));
        if(!capacity)winrt::throw_hresult(E_UNEXPECTED);
        REFERENCE_TIME enginePeriod=0;
        winrt::check_hresult(output->GetDevicePeriod(&enginePeriod,nullptr));
        auto periodFrames=std::clamp<UINT32>(static_cast<UINT32>((enginePeriod*rate+9999999)/10000000),1,capacity);
        auto queueTarget=std::max(rate/50,periodFrames);
        MirrorQueue queue(std::max(rate/4,queueTarget*3),frameBytes);

        BYTE* initial=nullptr;
        winrt::check_hresult(render->GetBuffer(periodFrames,&initial));
        winrt::check_hresult(render->ReleaseBuffer(periodFrames,AUDCLNT_BUFFERFLAGS_SILENT));
        if(WaitForSingleObject(stop_.get(),0)==WAIT_OBJECT_0)return;
        winrt::check_hresult(input->Start());
        winrt::check_hresult(output->Start());
        Report(S_OK);

        HANDLE events[]{stop_.get(),captured.get(),writable.get()};
        bool primed=false;
        ULONGLONG firstPacket=0;
        auto nextAdjustment=GetTickCount64()+125;
        auto bufferAverage=static_cast<float>(queueTarget);
        for(;;){
            auto ready=WaitForMultipleObjects(3,events,FALSE,250);
            if(ready==WAIT_OBJECT_0)break;
            if(ready==WAIT_FAILED)winrt::throw_last_error();

            // Drain capture before servicing render, including when both events are signalled.
            UINT32 packet=0;
            winrt::check_hresult(capture->GetNextPacketSize(&packet));
            while(packet){
                if(WaitForSingleObject(stop_.get(),0)==WAIT_OBJECT_0)return;
                BYTE* data=nullptr;
                UINT32 frames=0;
                DWORD flags=0;
                winrt::check_hresult(capture->GetBuffer(&data,&frames,&flags,nullptr,nullptr));
                if(!frames)break;
                if(flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY){
                    queue.Discard(queue.Size());
                    primed=false;
                }
                if(!primed && !queue.Size())firstPacket=GetTickCount64();
                queue.Write(flags&AUDCLNT_BUFFERFLAGS_SILENT?nullptr:data,frames);
                winrt::check_hresult(capture->ReleaseBuffer(frames));
                winrt::check_hresult(capture->GetNextPacketSize(&packet));
            }

            UINT32 padding=0;
            winrt::check_hresult(output->GetCurrentPadding(&padding));
            auto renderTarget=std::min(capacity,periodFrames*2);
            if(padding>=renderTarget)continue;
            auto frames=renderTarget-padding;
            auto now=GetTickCount64();
            if(!primed && queue.Size() && (queue.Size()>=queueTarget || now-firstPacket>=60))primed=true;
            if(queue.Size()>2*queueTarget+frames)queue.Discard(queue.Size()-queueTarget-frames);
            if(clock && primed){
                bufferAverage=0.98f*bufferAverage+0.02f*static_cast<float>(queue.Size());
                if(now>=nextAdjustment){
                    auto offset=(bufferAverage-static_cast<float>(queueTarget)-frames)/rate;
                    auto correction=std::clamp(offset*0.15f,-0.005f,0.005f);
                    if(FAILED(clock->SetSampleRate(rate*(1.0f+correction))))clock=nullptr;
                    nextAdjustment=now+125;
                }
            }
            BYTE* dst=nullptr;
            winrt::check_hresult(render->GetBuffer(frames,&dst));
            auto copied=primed?queue.Read(dst,frames):0;
            winrt::check_hresult(render->ReleaseBuffer(frames,copied?0:AUDCLNT_BUFFERFLAGS_SILENT));
            if(primed && copied<frames){
                primed=false;
                bufferAverage=static_cast<float>(queueTarget);
            }
        }
        output->Stop();
        input->Stop();
    }

public:
    static constexpr HRESULT Pending=HRESULT_FROM_WIN32(ERROR_IO_PENDING);

    ~AudioMirror(){ Stop(); }
    HANDLE Changed() const { return changed_.get(); }
    HRESULT Result() const { return result_.load(); }

    HRESULT Start(std::wstring source,std::wstring target) {
        if(source.empty() || target.empty() || source==target)return E_INVALIDARG;
        Stop();
        if(!stop_ || !changed_)return E_OUTOFMEMORY;
        ResetEvent(stop_.get());
        result_.store(Pending);
        try{
            worker_=std::thread([this,source=std::move(source),target=std::move(target)]{
                auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
                if(SUCCEEDED(hr)){
                    try{ Stream(source,target); }
                    catch(...){ hr=winrt::to_hresult(); }
                    CoUninitialize();
                }
                if(FAILED(hr))Report(hr);
            });
        }catch(...){
            result_.store(winrt::to_hresult());
            return Result();
        }
        return S_OK;
    }

    void Stop() {
        if(worker_.joinable()){
            SetEvent(stop_.get());
            worker_.join();
        }
        result_.store(S_FALSE);
    }
};

}
