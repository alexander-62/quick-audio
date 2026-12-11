#include "../src/shared.h"
#include "../src/volume.h"
#include <iostream>

int main(){
    qa::VolumeBalance balance;
    auto equal=[](float a,float b){return std::abs(a-b)<0.0001f;};
    balance.Reset({{L"source",0.4f},{L"louder",0.6f},{L"quiet",0.1f},{L"silent",0.0f}},L"source");
    auto half=balance.At(0.2f);
    auto clipped=balance.At(1.0f);
    auto silent=balance.At(0.0f);
    auto restored=balance.At(0.4f);
    if(!equal(half.at(L"louder"),0.3f) || !equal(half.at(L"quiet"),0.05f) ||
        !equal(half.at(L"silent"),0.0f) || !equal(clipped.at(L"louder"),1.0f) ||
        !equal(silent.at(L"louder"),0.0f) || !equal(restored.at(L"louder"),0.6f))return 1;
    balance.Reset({{L"source",0.0f},{L"other",0.0f}},L"source");
    if(!equal(balance.At(0.25f).at(L"other"),0.25f))return 2;
    std::cout<<"Proportional volume, clipping, zero and restoration: PASS\n";
    return 0;
}
