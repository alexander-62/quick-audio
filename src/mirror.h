// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <winrt/base.h>
#include <algorithm>
#include <map>
#include <mutex>
#include <set>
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
public:
    using Targets = std::set<std::wstring>;
    using Results = std::map<std::wstring,HRESULT>;
    static constexpr HRESULT Pending=HRESULT_FROM_WIN32(ERROR_IO_PENDING);

private:
    winrt::handle stop_{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    winrt::handle updated_{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
    winrt::handle changed_{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
    mutable std::mutex mutex_;
    Results results_;
    HRESULT workerError_=S_OK;
    std::wstring source_;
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

    class Output {
        winrt::com_ptr<IAudioClient> client_;
        winrt::com_ptr<IAudioRenderClient> render_;
        winrt::com_ptr<IAudioClockAdjustment> clock_;
        std::unique_ptr<MirrorQueue> queue_;
        UINT32 rate_, renderTarget_=0, queueTarget_=0;
        bool primed_=false;
        ULONGLONG firstPacket_=0, nextAdjustment_=0;
        float bufferAverage_=0;

    public:
        Output(IMMDeviceEnumerator& devices,std::wstring const& id,HANDLE writable,WAVEFORMATEX& format)
            :rate_(format.nSamplesPerSec){
            auto openMediaOutput=[&]{
                auto client=Open(devices,id);
                if(auto media=client.try_as<IAudioClient2>()){
                    AudioClientProperties properties{sizeof(AudioClientProperties),FALSE,AudioCategory_Media,AUDCLNT_STREAMOPTIONS_NONE};
                    winrt::check_hresult(media->SetClientProperties(&properties));
                }
                return client;
            };
            constexpr DWORD flags=AUDCLNT_STREAMFLAGS_EVENTCALLBACK|AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|
                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY|AUDCLNT_STREAMFLAGS_NOPERSIST;
            client_=openMediaOutput();
            auto result=client_->Initialize(AUDCLNT_SHAREMODE_SHARED,flags|AUDCLNT_STREAMFLAGS_RATEADJUST,0,0,&format,nullptr);
            if(SUCCEEDED(result)){
                client_->GetService(__uuidof(IAudioClockAdjustment),clock_.put_void());
            }else{
                // Some audio engines reject rate adjustment together with format conversion.
                client_=openMediaOutput();
                winrt::check_hresult(client_->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,0,0,&format,nullptr));
            }
            winrt::check_hresult(client_->SetEventHandle(writable));
            winrt::check_hresult(client_->GetService(__uuidof(IAudioRenderClient),render_.put_void()));
            UINT32 capacity=0;
            winrt::check_hresult(client_->GetBufferSize(&capacity));
            if(!capacity)winrt::throw_hresult(E_UNEXPECTED);
            REFERENCE_TIME enginePeriod=0;
            winrt::check_hresult(client_->GetDevicePeriod(&enginePeriod,nullptr));
            auto period=std::clamp<UINT32>(static_cast<UINT32>((enginePeriod*rate_+9999999)/10000000),1,capacity);
            renderTarget_=std::min(capacity,period*2);
            queueTarget_=std::max(rate_/50,period);
            queue_=std::make_unique<MirrorQueue>(std::max(rate_/4,queueTarget_*3),format.nBlockAlign);
            bufferAverage_=static_cast<float>(queueTarget_);
            nextAdjustment_=GetTickCount64()+125;
            BYTE* initial=nullptr;
            winrt::check_hresult(render_->GetBuffer(period,&initial));
            winrt::check_hresult(render_->ReleaseBuffer(period,AUDCLNT_BUFFERFLAGS_SILENT));
            winrt::check_hresult(client_->Start());
        }
        ~Output(){ client_->Stop(); }

        void Receive(BYTE const* data,UINT32 frames,DWORD flags,ULONGLONG now){
            if(flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY){
                queue_->Discard(queue_->Size());
                primed_=false;
            }
            if(!primed_ && !queue_->Size())firstPacket_=now;
            queue_->Write(flags&AUDCLNT_BUFFERFLAGS_SILENT?nullptr:data,frames);
        }

        void Fill(ULONGLONG now){
            UINT32 padding=0;
            winrt::check_hresult(client_->GetCurrentPadding(&padding));
            if(padding>=renderTarget_)return;
            auto frames=renderTarget_-padding;
            if(!primed_ && queue_->Size() && (queue_->Size()>=queueTarget_ || now-firstPacket_>=60))primed_=true;
            if(queue_->Size()>2*queueTarget_+frames)queue_->Discard(queue_->Size()-queueTarget_-frames);
            if(clock_ && primed_){
                bufferAverage_=0.98f*bufferAverage_+0.02f*static_cast<float>(queue_->Size());
                if(now>=nextAdjustment_){
                    auto offset=(bufferAverage_-static_cast<float>(queueTarget_)-frames)/rate_;
                    auto correction=std::clamp(offset*0.15f,-0.005f,0.005f);
                    if(FAILED(clock_->SetSampleRate(rate_*(1.0f+correction))))clock_=nullptr;
                    nextAdjustment_=now+125;
                }
            }
            BYTE* dst=nullptr;
            winrt::check_hresult(render_->GetBuffer(frames,&dst));
            auto copied=primed_?queue_->Read(dst,frames):0;
            winrt::check_hresult(render_->ReleaseBuffer(frames,copied?0:AUDCLNT_BUFFERFLAGS_SILENT));
            if(primed_ && copied<frames){
                primed_=false;
                bufferAverage_=static_cast<float>(queueTarget_);
            }
        }
    };

    void Report(std::wstring const& id,HRESULT result){
        std::lock_guard lock(mutex_);
        if(auto it=results_.find(id);it!=results_.end()){
            it->second=result;
            SetEvent(changed_.get());
        }
    }
    void ReportFailure(HRESULT result){
        std::lock_guard lock(mutex_);
        workerError_=result;
        for(auto& entry:results_)entry.second=result;
        SetEvent(changed_.get());
    }

    void Stream(std::wstring const& source){
        winrt::handle captured{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
        winrt::check_bool(static_cast<bool>(captured));
        // All renderer clients can wake the same worker. Padding determines which ones need data.
        winrt::handle writable{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
        winrt::check_bool(static_cast<bool>(writable));
        winrt::com_ptr<IMMDeviceEnumerator> devices;
        winrt::check_hresult(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,
            __uuidof(IMMDeviceEnumerator),devices.put_void()));
        auto input=Open(*devices.get(),source);
        WAVEFORMATEX* rawFormat=nullptr;
        winrt::check_hresult(input->GetMixFormat(&rawFormat));
        std::unique_ptr<WAVEFORMATEX,decltype(&CoTaskMemFree)> format(rawFormat,&CoTaskMemFree);
        if(!format->nSamplesPerSec || !format->nBlockAlign)winrt::throw_hresult(AUDCLNT_E_UNSUPPORTED_FORMAT);
        winrt::check_hresult(input->Initialize(AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK|AUDCLNT_STREAMFLAGS_LOOPBACK,0,0,format.get(),nullptr));
        winrt::check_hresult(input->SetEventHandle(captured.get()));
        winrt::com_ptr<IAudioCaptureClient> capture;
        winrt::check_hresult(input->GetService(__uuidof(IAudioCaptureClient),capture.put_void()));
        winrt::check_hresult(input->Start());

        std::map<std::wstring,std::unique_ptr<Output>> outputs;
        auto sync=[&]{
            auto desired=Snapshot();
            std::erase_if(outputs,[&](auto const& entry){return !desired.contains(entry.first);});
            for(auto const& [id,result]:desired){
                if(result!=Pending)continue;
                if(outputs.contains(id)){Report(id,S_OK);continue;}
                if(WaitForSingleObject(stop_.get(),0)==WAIT_OBJECT_0)return;
                try{
                    outputs.emplace(id,std::make_unique<Output>(*devices.get(),id,writable.get(),*format));
                    Report(id,S_OK);
                }catch(...){Report(id,winrt::to_hresult());}
            }
        };
        HANDLE events[]{stop_.get(),updated_.get(),captured.get(),writable.get()};
        for(;;){
            auto ready=WaitForMultipleObjects(4,events,FALSE,250);
            if(ready==WAIT_OBJECT_0)break;
            if(ready==WAIT_FAILED)winrt::throw_last_error();
            if(ready==WAIT_OBJECT_0+1)sync();

            UINT32 packet=0;
            winrt::check_hresult(capture->GetNextPacketSize(&packet));
            while(packet){
                if(WaitForSingleObject(stop_.get(),0)==WAIT_OBJECT_0)return;
                BYTE* data=nullptr;
                UINT32 frames=0;
                DWORD flags=0;
                winrt::check_hresult(capture->GetBuffer(&data,&frames,&flags,nullptr,nullptr));
                if(!frames)break;
                auto now=GetTickCount64();
                for(auto& entry:outputs)entry.second->Receive(data,frames,flags,now);
                winrt::check_hresult(capture->ReleaseBuffer(frames));
                winrt::check_hresult(capture->GetNextPacketSize(&packet));
            }
            auto now=GetTickCount64();
            for(auto it=outputs.begin();it!=outputs.end();){
                try{it->second->Fill(now);++it;}
                catch(...){
                    Report(it->first,winrt::to_hresult());
                    it=outputs.erase(it);
                }
            }
        }
        outputs.clear();
        input->Stop();
    }

public:
    ~AudioMirror(){Stop();}
    HANDLE Changed() const {return changed_.get();}
    Results Snapshot() const {std::lock_guard lock(mutex_);return results_;}

    HRESULT SetTargets(std::wstring const& source,Targets const& targets){
        if(targets.empty()){
            Stop();
            return S_OK;
        }
        if(source.empty() || targets.contains(source) || targets.contains(L""))return E_INVALIDARG;
        if(!stop_ || !updated_ || !changed_)return E_OUTOFMEMORY;
        if(source_!=source)Stop();
        {
            std::lock_guard lock(mutex_);
            if(source_==source && results_.size()==targets.size() &&
                std::all_of(targets.begin(),targets.end(),[&](auto const& id){return results_.contains(id);}))return S_OK;
            std::erase_if(results_,[&](auto const& entry){return !targets.contains(entry.first);});
            for(auto const& id:targets)results_.try_emplace(id,FAILED(workerError_)?workerError_:Pending);
        }
        if(!worker_.joinable()){
            source_=source;
            ResetEvent(stop_.get());
            try{
                worker_=std::thread([this,source]{
                    auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
                    if(SUCCEEDED(hr)){
                        try{Stream(source);}
                        catch(...){hr=winrt::to_hresult();}
                        CoUninitialize();
                    }
                    if(FAILED(hr))ReportFailure(hr);
                });
            }catch(...){
                auto hr=winrt::to_hresult();
                Stop();
                return hr;
            }
        }
        SetEvent(updated_.get());
        return S_OK;
    }

    void Stop(){
        if(worker_.joinable()){
            SetEvent(stop_.get());
            worker_.join();
        }
        source_.clear();
        std::lock_guard lock(mutex_);
        results_.clear();
        workerError_=S_OK;
    }
};

}
