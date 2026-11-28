#include "kernel/physicalMappingCoverage.h"
#include <array>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
using Libs::LibKernel::Memory::PhysicalMappingCoverage;
void Check(bool condition,const char* what){if(!condition){std::fprintf(stderr,"%s\n",what);std::abort();}}
int main(){
    PhysicalMappingCoverage coverage;
    constexpr size_t N=512;
    std::array<unsigned,N> model{};
    struct Range{unsigned start,size;};
    std::vector<Range> live;
    std::mt19937 rng(0xC017);
    const auto change=[&](unsigned start,unsigned size,bool add){
        if(add)coverage.Add(start,size);else coverage.Remove(start,size);
        for(unsigned n=start;n<start+size;++n){
            if(add)++model[n];else{Check(model[n]>0,"bad model removal");--model[n];}
        }
    };
    const auto verify=[&](unsigned start,unsigned size){
        unsigned expected=start;
        coverage.ForEachUnmapped(start,size,[&](uint64_t at,uint64_t len){
            while(expected<start+size && model[expected])++expected;
            Check(at==expected && len && at+len<=start+size,"wrong uncovered start");
            for(uint64_t n=at;n<at+len;++n)Check(model[n]==0,"live alias reclaimed");
            expected=static_cast<unsigned>(at+len);
            Check(expected==start+size || model[expected]>0,"unmerged uncovered range");
        });
        while(expected<start+size && model[expected])++expected;
        Check(expected==start+size,"unmapped range lost");
    };
    change(0,64,true);change(16,32,true);change(0,64,false);verify(0,64);
    change(16,16,false);verify(0,64);change(32,16,false);verify(0,64);
    Check(coverage.BoundaryCount()==0,"boundaries not retired");
    for(unsigned i=0;i<100000;++i){
        if(live.empty() || (live.size()<200 && rng()%2)){
            unsigned start=rng()%N,size=1+rng()%(N-start);
            change(start,size,true);live.push_back({start,size});
        }else{
            const auto k=rng()%live.size();const auto range=live[k];
            live[k]=live.back();live.pop_back();
            const unsigned first=rng()%range.size,bytes=1+rng()%(range.size-first);
            change(range.start+first,bytes,false);
            if(first)live.push_back({range.start,first});
            if(first+bytes<range.size)live.push_back({range.start+first+bytes,range.size-first-bytes});
        }
        unsigned start=rng()%N;
        verify(start,1+rng()%(N-start));
        if(i%100==0)verify(0,N);
    }
    for(auto range:live)change(range.start,range.size,false);
    verify(0,N);Check(coverage.BoundaryCount()==0,"leaked coverage");
    coverage.Add(UINT64_MAX-1024,1024);
    coverage.Remove(UINT64_MAX-1024,512);
    unsigned found=0;
    coverage.ForEachUnmapped(UINT64_MAX-1024,1024,[&](uint64_t at,uint64_t n){
        Check(at==UINT64_MAX-1024 && n==512,"high address range");++found;
    });
    Check(found==1,"high address gap missing");
    std::puts("PhysicalMappingCoverageTests: PASS (100000 randomized mapping edits)");
}
