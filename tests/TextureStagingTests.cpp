#include "graphics/host_gpu/renderer/cache/stagingBudget.h"
#include "graphics/host_gpu/renderer/cache/stagingOverflow.h"
#include "common/textureRefreshProvenance.h"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

namespace B=Libs::Graphics::StagingBudget;
namespace R=Libs::Graphics::StagingOverflow;
namespace P=Common::TextureRefresh;
static void Check(bool ok,const char* message) {
    if(!ok){std::fprintf(stderr,"%s\n",message);std::abort();}
}
int main() {
    constexpr auto MiB=B::MiB;
    static_assert(B::Divide(256*MiB,true,true).geometry==192*MiB);
    static_assert(B::Divide(256*MiB,true,true).texture==128*MiB);
    static_assert(B::Divide(256*MiB,false,true).geometry==256*MiB);
    static_assert(B::Divide(256*MiB,false,true).texture==64*MiB);
    static_assert(B::Divide(256*MiB,true,false).texture==64*MiB);
    for(uint64_t mb=16;mb<=4096;++mb) for(bool split:{false,true}) for(bool overflow:{false,true}){
        const auto b=B::Divide(mb*MiB,split,overflow);
        Check(b.geometry+b.texture==mb*MiB+(overflow?64*MiB:0),"pool budget exceeded");
        Check(b.geometry>=12*MiB && b.geometry%MiB==0 && b.texture%MiB==0,"invalid split");
    }
    {
        R::Ring geometry(192),texture(128);
        Check(geometry.Reserve(192,1,0)==0 && geometry.Commit(4),"geometry reserve");
        Check(texture.Reserve(96,1,0)==0,"texture blocked by geometry ring");
        Check(!texture.OldestTick() && texture.Open(),"uncommitted texture has retirement tick");
        Check(!texture.Reserve(1,1,100),"open reservation was reused");
        Check(texture.Commit(7),"final consuming tick");
        Check(texture.OldestTick()==7,"incorrect final tick");
        Check(!texture.Reserve(64,1,4),"texture reused before last consumer");
        Check(texture.Reserve(64,1,7)==0 && texture.Commit(8),"texture not reclaimed");
        Check(geometry.OldestTick()==4,"texture retirement affected geometry");
    }
    {
        P::Origin o;
        Check(o.Classify(true,false)==P::Reason::Initial,"initial classification");
        o.MarkCpu(P::Reason::CpuWrite,true);
        Check(o.Classify(true,false)==P::Reason::Initial,"initial cause overwritten");
        o.cpu=P::Reason::Recreated;
        o.buffer=P::Reason::GpuWrite;
        Check(o.Classify(true,true)==P::Reason::Recreated,"recreated classification");
        o.MarkCpu(P::Reason::CpuAlias,false);
        Check(o.Classify(true,false)==P::Reason::CpuAlias,"alias classification");
        o.MarkCpu(P::Reason::CpuWrite,true);
        Check(o.Classify(true,false)==P::Reason::CpuWrite,"direct CPU write classification");
        Check(o.Classify(true,true)==P::Reason::GpuWrite,"buffer dirty precedence");
        o.Grow(false);
        Check(o.Classify(true,false)==P::Reason::MipGrowth,"mip growth classification");
        o.Grow(true);
        Check(o.Classify(true,false)==P::Reason::MipGrowth,"repeated mip growth");
        o.buffer=P::Reason::Overlap;
        Check(o.Classify(false,true)==P::Reason::Overlap,"overlap classification");
        Check(o.Classify(false,false)==P::Reason::Unknown,"clean classification");
    }
    {
        P::Retired<8> history;
        P::Key a{0x12340000,65536,1,2,128,128,1,4,1,3,1};
        auto b=a;b.width=64;
        history.Remember(a);
        Check(!history.Take(b),"wrong shape classified as recreation");
        Check(history.Take(a) && !history.Take(a),"retirement match not consumed");
    }
    std::mt19937 rng(0x53a14);
    R::Ring texture(128);
    uint64_t completed=0,tick=1;
    struct Live {uint64_t offset,size,tick;};
    std::vector<Live> live;
    for(unsigned i=0;i<100000;++i){
        uint64_t size=4*(1+rng()%32);
        if(rng()%3==0 && completed<tick) ++completed;
        texture.Reclaim(completed);
        std::erase_if(live,[&](auto x){return x.tick<=completed;});
        auto off=texture.Reserve(size,4,completed);
        if(!off){
            auto oldest=texture.OldestTick();
            Check(oldest.has_value(),"valid request failed without in-flight ranges");
            completed=*oldest;
            texture.Reclaim(completed);
            std::erase_if(live,[&](auto x){return x.tick<=completed;});
            continue;
        }
        for(auto x:live) Check(*off+size<=x.offset || x.offset+x.size<=*off,"overlap with live texture data");
        tick+=1+rng()%3;
        Check(texture.Commit(tick),"reservation did not retain final consumer tick");
        live.push_back({*off,size,tick});
        Check(texture.Used()<=texture.Capacity(),"texture ring exceeded budget");
        Check(texture.OldestTick()==live.front().tick,"wrong wait target");
    }
    std::puts("TextureStagingTests: PASS (100000 randomized reservations)");
}
