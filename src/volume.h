// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <winrt/base.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace qa {

inline constexpr GUID VolumeContext{0x2d531a4f,0x5424,0x4ea2,{0x9b,0x62,0x91,0x17,0x36,0x5c,0x4b,0xe1}};

// Keep unclipped ratios so reducing the master after a device reaches 100%
// restores the original balance. The same reference survives a master level of zero.
class VolumeBalance {
    std::map<std::wstring,float> ratios_;

public:
    using Levels=std::map<std::wstring,float>;

    void Reset(Levels const& levels,std::wstring const& source){
        ratios_.clear();
        auto base=levels.contains(source)?levels.at(source):0.0f;
        if(base<=0.0f)for(auto const& entry:levels)base=std::max(base,entry.second);
        for(auto const& [id,level]:levels)ratios_.emplace(id,base>0.0f?level/base:1.0f);
    }

    Levels At(float master) const {
        Levels levels;
        for(auto const& [id,ratio]:ratios_)levels.emplace(id,std::clamp(master*ratio,0.0f,1.0f));
        return levels;
    }
};

class OutputVolumes {
    struct Change {std::wstring id; float level;};
    struct Queue {
        winrt::handle event{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
        std::mutex mutex;
        std::vector<Change> pending;
    };
    struct Callback : winrt::implements<Callback,IAudioEndpointVolumeCallback> {
        std::shared_ptr<Queue> queue;
        std::wstring id;

        Callback(std::shared_ptr<Queue> changes,std::wstring endpoint):queue(std::move(changes)),id(std::move(endpoint)){}

        HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA data) noexcept override {
            if(!data)return E_POINTER;
            if(IsEqualGUID(data->guidEventContext,VolumeContext))return S_OK;
            try{
                std::lock_guard lock(queue->mutex);
                // Only the most recent level from each device is needed between agent iterations.
                std::erase_if(queue->pending,[&](auto const& change){return change.id==id;});
                queue->pending.push_back({id,data->fMasterVolume});
                SetEvent(queue->event.get());
                return S_OK;
            }catch(...){return winrt::to_hresult();}
        }
    };
    struct Endpoint {
        winrt::com_ptr<IAudioEndpointVolume> volume;
        winrt::com_ptr<Callback> callback;
        float level=0.0f;
        bool readable=false;

        ~Endpoint(){if(callback)volume->UnregisterControlChangeNotify(callback.get());}
        void Read(){readable=SUCCEEDED(volume->GetMasterVolumeLevelScalar(&level));}
        HRESULT Set(float value){
            auto result=volume->SetMasterVolumeLevelScalar(value,&VolumeContext);
            if(SUCCEEDED(result))Read();
            return result;
        }
    };

    std::shared_ptr<Queue> queue_=std::make_shared<Queue>();
    std::map<std::wstring,std::unique_ptr<Endpoint>> endpoints_;
    std::wstring source_;
    VolumeBalance balance_;

    void Rebase(){
        VolumeBalance::Levels levels;
        for(auto const& [id,endpoint]:endpoints_)if(endpoint->readable)levels.emplace(id,endpoint->level);
        balance_.Reset(levels,source_);
    }

    std::unique_ptr<Endpoint> Open(IMMDeviceEnumerator& devices,std::wstring const& id){
        winrt::com_ptr<IMMDevice> device;
        if(FAILED(devices.GetDevice(id.c_str(),device.put())))return nullptr;
        auto endpoint=std::make_unique<Endpoint>();
        if(FAILED(device->Activate(__uuidof(IAudioEndpointVolume),CLSCTX_ALL,nullptr,endpoint->volume.put_void())))return nullptr;
        endpoint->Read();
        if(queue_->event){
            auto callback=winrt::make_self<Callback>(queue_,id);
            if(SUCCEEDED(endpoint->volume->RegisterControlChangeNotify(callback.get())))endpoint->callback=std::move(callback);
        }
        return endpoint;
    }

public:
    HANDLE Changed() const {return queue_->event.get();}

    void Bind(IMMDeviceEnumerator& devices,std::wstring source,std::set<std::wstring> const& selected){
        bool rebase=source_!=source;
        source_=std::move(source);
        rebase=std::erase_if(endpoints_,[&](auto const& entry){return !selected.contains(entry.first);})!=0 || rebase;
        for(auto const& id:selected){
            if(endpoints_.contains(id))continue;
            if(auto endpoint=Open(devices,id)){
                endpoints_.emplace(id,std::move(endpoint));
                rebase=true;
            }
        }
        if(rebase)Rebase();
    }

    HRESULT SetOne(std::wstring const& id,DWORD percent){
        if(percent>100)return E_INVALIDARG;
        auto endpoint=endpoints_.find(id);
        if(endpoint==endpoints_.end())return HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_AVAILABLE);
        auto result=endpoint->second->Set(static_cast<float>(percent)/100.0f);
        if(SUCCEEDED(result))Rebase();
        return result;
    }

    HRESULT ApplyChanges(){
        std::vector<Change> pending;
        {
            std::lock_guard lock(queue_->mutex);
            pending.swap(queue_->pending);
        }
        HRESULT result=S_OK;
        for(auto const& [id,level]:pending){
            auto endpoint=endpoints_.find(id);
            if(endpoint==endpoints_.end())continue;
            auto& current=*endpoint->second;
            if(current.readable && std::abs(current.level-level)<0.0001f)continue;
            current.level=level;
            current.readable=true;
            if(id!=source_){Rebase();continue;}
            for(auto const& [other,value]:balance_.At(level)){
                auto target=endpoints_.find(other);
                if(other==source_ || target==endpoints_.end())continue;
                auto hr=target->second->Set(value);
                if(FAILED(hr))result=hr;
            }
        }
        return result;
    }

    DWORD Percent(std::wstring const& id) const {
        auto endpoint=endpoints_.find(id);
        if(endpoint==endpoints_.end() || !endpoint->second->readable)return VolumeUnavailable;
        return static_cast<DWORD>(std::lround(100.0f*endpoint->second->level));
    }
};

}
