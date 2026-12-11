#include "../src/shared.h"
#include "../src/mirror.h"
#include <array>
#include <iostream>
#include <stdexcept>

using Frame = std::array<BYTE,2>;

void Require(bool condition,char const* message) {
    if(!condition)throw std::runtime_error(message);
}

int main() {
    try{
        qa::MirrorQueue queue(4,sizeof(Frame));
        std::array<Frame,6> input{{{1,11},{2,12},{3,13},{4,14},{5,15},{6,16}}};
        std::array<Frame,6> result{};
        auto* src=reinterpret_cast<BYTE const*>(input.data());
        auto* dst=reinterpret_cast<BYTE*>(result.data());
        queue.Write(src,3);
        Require(queue.Read(dst,2)==2 && result[1]==input[1],"partial read");
        queue.Write(src+3*sizeof(Frame),3);
        Require(queue.Read(dst,4)==4 && std::equal(result.begin(),result.begin()+4,input.begin()+2),"wraparound preserves frame order");
        queue.Write(src,6);
        Require(queue.Read(dst,5)==4 && std::equal(result.begin(),result.begin()+4,input.begin()+2) && result[4]==Frame{},"oversize write keeps newest frames and reads silence after underrun");
        queue.Write(src,3);
        queue.Write(nullptr,2);
        Require(queue.Read(dst,4)==4 && result[0]==input[1] && result[1]==input[2] && result[2]==Frame{} && result[3]==Frame{},"silent packet wraps and drops oldest frames");
        Require(queue.Size()==0,"queue drained");

        qa::AudioMirror mirror;
        Require(mirror.SetTargets(L"same",{L"other",L"same"})==E_INVALIDARG,"source must not be a target");
        Require(mirror.SetTargets(L"",{L"speaker"})==E_INVALIDARG,"missing source must be rejected");
        Require(mirror.SetTargets(L"source",{L"",L"speaker"})==E_INVALIDARG,"empty target must be rejected");
        Require(mirror.SetTargets(L"",{})==S_OK && mirror.Snapshot().empty(),"empty selection stops all copied streams");
        std::cout<<"Mirror queue and endpoint validation: PASS\n";
        return 0;
    }catch(std::exception const& error){
        std::cerr<<"Mirror test failed: "<<error.what()<<'\n';
        return 1;
    }
}
