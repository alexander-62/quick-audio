// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <map>

// Uses the same native XAML controls and dispatcher as the QuickAudio device list.
class VolumePanel : public std::enable_shared_from_this<VolumePanel> {
    struct Row {
        std::wstring id,name;
        ctl::Slider slider{nullptr};
        ctl::TextBlock percent{nullptr};
    };

    winrt::weak_ref<ctl::Panel> host_;
    ctl::StackPanel block_{nullptr},items_{nullptr};
    ctl::TextBlock heading_{nullptr},feedback_{nullptr};
    xaml::DispatcherTimer timer_{nullptr};
    ctl::RowDefinition insertedRow_{nullptr};
    std::vector<Row> rows_;
    std::map<std::wstring,DWORD> pending_;
    std::wstring inFlight_;
    unsigned long long request_=0;
    bool applying_=false;

    void Feedback(std::wstring const& message){
        feedback_.Text(message);
        feedback_.Visibility(message.empty()?xaml::Visibility::Collapsed:xaml::Visibility::Visible);
    }

    void SendPending(){
        if(request_)return;
        if(pending_.empty()){timer_.Stop();return;}
        auto bus=std::atomic_load(&sharedBus);
        auto next=pending_.begin();
        if(!bus || !bus->Send(qa::VolumeCommand,next->second,next->first,L"",&request_))return;
        inFlight_=next->first;
        pending_.erase(next);
    }

    void Changed(std::wstring const& id,double value){
        if(applying_)return;
        auto percent=static_cast<DWORD>(std::lround(std::clamp(value,0.0,100.0)));
        if(auto row=std::find_if(rows_.begin(),rows_.end(),[&](auto const& item){return item.id==id;});row!=rows_.end())
            row->percent.Text(std::to_wstring(percent)+L"%");
        Feedback(L"");
        pending_[id]=percent;
        SendPending();
        if(!pending_.empty() || request_)timer_.Start();
    }

    Row MakeRow(std::wstring id,std::wstring name){
        ctl::Grid line;
        line.MinHeight(32);
        Column(line,118);Column(line,1,true);Column(line,42);
        auto label=Label(name,13);
        label.VerticalAlignment(xaml::VerticalAlignment::Center);
        label.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        ctl::ToolTipService::SetToolTip(label,winrt::box_value(name));
        line.Children().Append(label);

        Row row{std::move(id),std::move(name),ctl::Slider(),Label(L"",12)};
        row.slider.Minimum(0);row.slider.Maximum(100);row.slider.StepFrequency(1);
        row.slider.VerticalAlignment(xaml::VerticalAlignment::Center);
        row.slider.Margin({8,0,8,0});
        xaml::Automation::AutomationProperties::SetName(row.slider,row.name);
        xaml::Automation::AutomationProperties::SetAutomationId(row.slider,L"QuickAudioVolume_"+row.id);
        ctl::Grid::SetColumn(row.slider,1);line.Children().Append(row.slider);
        row.percent.VerticalAlignment(xaml::VerticalAlignment::Center);
        row.percent.TextAlignment(xaml::TextAlignment::Right);
        ctl::Grid::SetColumn(row.percent,2);line.Children().Append(row.percent);
        items_.Children().Append(line);
        auto weak=weak_from_this();
        row.slider.ValueChanged([weak,id=row.id](wf::IInspectable const&,ctl::Primitives::RangeBaseValueChangedEventArgs const& e){
            if(auto panel=weak.lock())panel->Changed(id,e.NewValue());
        });
        return row;
    }

public:
    auto Host() const {return host_.get();}

    void Attach(ctl::Panel const& host,uint32_t index,int gridRow=-1){
        host_=winrt::make_weak(host);
        block_=ctl::StackPanel();
        block_.Name(L"QuickAudioVolumes");
        block_.Spacing(4);
        block_.Margin({16,6,16,10});
        block_.Visibility(xaml::Visibility::Collapsed);
        heading_=Label(qa::Text(L"Громкость колонок",L"Speaker volume"),14);
        heading_.FontWeight({600});
        block_.Children().Append(heading_);
        items_=ctl::StackPanel();
        block_.Children().Append(items_);
        feedback_=Label(L"",12);
        feedback_.TextWrapping(xaml::TextWrapping::Wrap);
        feedback_.Visibility(xaml::Visibility::Collapsed);
        xaml::Automation::AutomationProperties::SetLiveSetting(feedback_,peers::AutomationLiveSetting::Polite);
        block_.Children().Append(feedback_);
        auto weak=weak_from_this();
        timer_=xaml::DispatcherTimer();
        timer_.Interval(std::chrono::milliseconds(45));
        timer_.Tick([weak](wf::IInspectable const&,wf::IInspectable const&){if(auto panel=weak.lock())panel->SendPending();});
        if(gridRow>=0){
            auto grid=host.as<ctl::Grid>();
            insertedRow_=ctl::RowDefinition();
            insertedRow_.Height({1,xaml::GridUnitType::Auto});
            for(auto child:grid.Children())if(auto element=child.try_as<xaml::FrameworkElement>()){
                auto row=ctl::Grid::GetRow(element);
                if(row>=gridRow)ctl::Grid::SetRow(element,row+1);
            }
            grid.RowDefinitions().InsertAt(gridRow,insertedRow_);
            ctl::Grid::SetRow(block_,gridRow);
            ctl::Grid::SetColumnSpan(block_,std::max(1,static_cast<int>(grid.ColumnDefinitions().Size())));
        }
        host.Children().InsertAt(index,block_);
        Log(L"VOLUME_PANEL_INSERTED");
    }

    void Apply(qa::State const& state){
        if(!block_)return;
        if(request_ && state.completed>=request_){
            if(state.lastHresult)Feedback(state.status);
            request_=0;inFlight_.clear();
            SendPending();
        }
        std::vector<DWORD> selected;
        for(DWORD i=0;i<state.count[0];++i)if(state.outputs[i]!=qa::Playback::Off)selected.push_back(i);
        block_.Visibility(selected.size()>1?xaml::Visibility::Visible:xaml::Visibility::Collapsed);
        if(selected.size()<2){pending_.clear();return;}
        heading_.Text(qa::Text(L"Громкость колонок",L"Speaker volume"));
        auto nameOf=[&](DWORD i){auto const& d=state.devices[0][i];return d.alias[0]?d.alias:d.name;};
        bool rebuild=selected.size()!=rows_.size();
        if(!rebuild)for(size_t i=0;i<selected.size();++i){
            auto index=selected[i];
            if(rows_[i].id!=state.devices[0][index].id || rows_[i].name!=nameOf(index)){rebuild=true;break;}
        }
        applying_=true;
        if(rebuild){
            items_.Children().Clear();rows_.clear();
            for(auto index:selected)rows_.push_back(MakeRow(state.devices[0][index].id,nameOf(index)));
            std::erase_if(pending_,[&](auto const& item){
                return std::none_of(rows_.begin(),rows_.end(),[&](auto const& row){return item.first==row.id;});
            });
        }
        for(size_t i=0;i<rows_.size();++i){
            auto& row=rows_[i];
            auto volume=state.volumes[selected[i]];
            row.slider.IsEnabled(volume<=100);
            if(inFlight_==row.id || pending_.contains(row.id))continue;
            if(volume<=100){row.slider.Value(volume);row.percent.Text(std::to_wstring(volume)+L"%");}
            else row.percent.Text(L"—");
        }
        applying_=false;
    }

    void Detach(){
        if(timer_)timer_.Stop();
        if(auto host=Host();host && block_){
            uint32_t index=0;
            if(host.Children().IndexOf(block_,index))host.Children().RemoveAt(index);
            if(auto grid=host.try_as<ctl::Grid>();grid && insertedRow_ && grid.RowDefinitions().IndexOf(insertedRow_,index)){
                for(auto child:grid.Children())if(auto element=child.try_as<xaml::FrameworkElement>()){
                    auto row=ctl::Grid::GetRow(element);
                    if(row>static_cast<int>(index))ctl::Grid::SetRow(element,row-1);
                }
                grid.RowDefinitions().RemoveAt(index);
            }
        }
        block_=nullptr;
    }
};
