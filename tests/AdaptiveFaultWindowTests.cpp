#include "graphics/host_gpu/renderer/adaptiveFaultWindow.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

namespace W = Libs::Graphics::AdaptiveFaultWindow;
static void Check(bool pass,const char* message) {
    if (!pass) { std::fprintf(stderr,"%s\n",message); std::abort(); }
}
static constexpr uint64_t Base=0x40000000;
static constexpr auto All=[](uint64_t,uint64_t){return true;};
int main() {
    {
        W::Predictor p;
        auto s=p.Select(Base+123,All);
        Check(s.begin==Base+123 && s.size==1 && s.tier==0,"cold fault not exact");
        s=p.Select(Base+512*1024+11,All);
        Check(s.tier==0,"isolated write expanded");
        s=p.Select(Base+512*1024+11,All);
        Check(s.tier==0,"same-page refault expanded");
    }
    for (int direction:{1,-1}) {
        W::Predictor p;
        uint64_t address=direction>0 ? Base : Base+W::Region-W::Page;
        unsigned highest=0;
        uint64_t previous_begin=0,previous_end=0;
        for(unsigned i=0;i<20;++i) {
            auto s=p.Select(address+7,All);
            auto begin=s.tier?s.begin:address;
            auto size=W::Windows[s.tier];
            Check(begin<=address && address<begin+size,"fault outside selected range");
            if(i && address/W::Region==(previous_begin/W::Region)) {
                Check(s.tier<=4,"tier limit exceeded");
                if (direction>0) Check(address==previous_end,"bad forward boundary model");
                else Check(address+W::Page==previous_begin,"bad reverse boundary model");
            }
            highest=std::max(highest,s.tier);
            previous_begin=begin;previous_end=begin+size;
            address=direction>0?previous_end:previous_begin-W::Page;
        }
        Check(highest==4,"stream did not recover 512 KiB behavior");
    }
    {
        W::Predictor p;
        uint64_t address=Base;
        for(unsigned i=0;i<12;++i) {
            auto s=p.Select(address,All);
            address=(s.tier?s.begin:address)+W::Windows[s.tier];
        }
        auto s=p.Select(address,[](uint64_t,uint64_t size){return size<=16*1024;});
        Check(s.tier<=1 && s.rejected>0,"unsafe large candidate accepted");
        address=(s.tier?s.begin:address)+W::Windows[s.tier];
        s=p.Select(address,[](uint64_t,uint64_t){return false;});
        Check(s.size==1 && s.begin==address && s.tier==0,"GPU-owned or unmapped fallback changed");
    }
    {
        // Two interleaved streams in different direct-mapped entries.
        W::Predictor p;
        uint64_t a=Base,b=Base+W::Region;
        unsigned high_a=0,high_b=0;
        for(unsigned i=0;i<12;++i) {
            auto x=p.Select(a,All),y=p.Select(b,All);
            high_a=std::max(high_a,x.tier);high_b=std::max(high_b,y.tier);
            a=(x.tier?x.begin:a)+W::Windows[x.tier];
            b=(y.tier?y.begin:b)+W::Windows[y.tier];
        }
        Check(high_a>=3 && high_b>=3,"interleaved streams lost locality");
    }
    {
        W::Predictor p;
        uint64_t address=Base;
        for(unsigned i=0;i<12;++i) {
            auto s=p.Select(address,All);
            address=(s.tier?s.begin:address)+W::Windows[s.tier];
        }
        for(unsigned i=0;i<80;++i) p.Select(Base+16*W::Region+123,All);
        Check(p.Select(address,All).tier==0,"stale history not reset");
        std::vector<uint64_t> tried;
        auto s=W::Legacy(Base+7,[&](uint64_t,uint64_t size){tried.push_back(size);return size==65536;});
        Check(tried==std::vector<uint64_t>({524288,262144,65536}) && s.tier==2,"legacy path differs");
    }
    // Simulate faults over mapped CPU-owned pages and arbitrary GPU-owned
    // neighbors. A prediction must never admit an invalid wider window.
    std::mt19937 rng(0x8706);
    W::Predictor p;
    uint64_t old_requested=0,new_requested=0;
    for(unsigned i=0;i<100000;++i) {
        const uint64_t address=Base+(rng()%1024)*W::Page+rng()%W::Page;
        const uint64_t mapped_begin=Base+(rng()%32)*W::Page;
        const uint64_t mapped_end=Base+W::Region-(rng()%32)*W::Page;
        const uint64_t gpu=Base+(rng()%1024)*W::Page;
        auto safe=[&](uint64_t b,uint64_t s){
            return b>=mapped_begin && b+s<=mapped_end && !(b<gpu+W::Page && gpu<b+s);
        };
        auto a=p.Select(address,safe),b=W::Legacy(address,safe);
        Check(a.tier<5 && a.begin<=address && address-a.begin<a.size,"invalid selection");
        Check(a.tier==0?(a.size==1 && a.begin==address):safe(a.begin,a.size),"unsafe expansion");
        new_requested+=W::Windows[a.tier];old_requested+=W::Windows[b.tier];
    }
    Check(new_requested<old_requested/8,"scattered-write model did not reduce expansion");
    std::puts("AdaptiveFaultWindowTests: PASS (100000 randomized cases)");
}
