#include "graphics/host_gpu/renderer/cache/textureAcquisitionMemo.h"
#include <cstdio>
#include <cstdlib>
#include <random>

namespace T=Libs::Graphics::TextureAcquisition;
struct Info {
    unsigned format=1,mip=0,layer=0,swizzle=0,aspect=1,lod=0,usage=1;
    bool operator==(const Info&) const = default;
};
static void Check(bool pass,const char* message) {
    if(!pass){std::fprintf(stderr,"%s\n",message);std::abort();}
}
int main() {
    T::Memo<Info,uint64_t,uint64_t,8> cache;
    T::State state{true,true,true,true,true,false,false};
    Info info;
    cache.Remember(1,1,100,info,state,200);
    Check(cache.Find(1,1,100,info,state)==200,"unchanged binding missed");
    Check(!cache.Find(2,1,100,info,state),"recycled image lifetime reused");
    Check(!cache.Find(1,2,100,info,state),"changed ownership stamp reused");
    Check(!cache.Find(1,1,101,info,state),"changed native backing reused");
    for(auto member:{&Info::format,&Info::mip,&Info::layer,&Info::swizzle,&Info::aspect,&Info::lod,&Info::usage}){
        auto changed=info; ++(changed.*member);
        Check(!cache.Find(1,1,100,changed,state),"different descriptor reused");
    }
    for(auto member:{&T::State::registered,&T::State::valid_backing,&T::State::fully_tracked,&T::State::clean,&T::State::ordinary}){
        auto changed=state; changed.*member=false;
        Check(!cache.Find(1,1,100,info,changed),"unsafe binding reused");
        cache.Remember(1,1,100,info,changed,300);
        Check(cache.Find(1,1,100,info,state)==200,"unsafe acquisition populated cache");
    }
    auto storage=state;storage.storage=true;
    Check(!cache.Find(1,1,100,info,storage),"storage transition reused");
    storage.gpu_modified=true;
    cache.Remember(1,1,100,info,storage,400);
    Check(cache.Find(1,1,100,info,storage)==400,"clean GPU-owned storage missed");
    storage.gpu_modified=false;
    Check(!cache.Find(1,1,100,info,storage),"storage first write bypassed");
    Check(!cache.Find(1,1,100,info,state),"storage view used for sampling");
    std::mt19937 rng(0x734);
    T::Memo<Info,uint64_t,uint64_t,8> random_cache;
    struct Truth {uint64_t serial=0,stamp=0,backing=0,view=0;Info info;T::State state{};};
    Truth entries[8]{};
    for(unsigned i=0;i<100000;++i){
        uint64_t serial=1+rng()%64,stamp=1+rng()%3,backing=1+rng()%3;
        Info key;key.mip=rng()%4;key.layer=rng()%4;
        auto s=state;s.clean=rng()%4!=0;s.fully_tracked=rng()%4!=0;
        s.storage=rng()%2;s.gpu_modified=rng()%2;
        auto& e=entries[serial&7];
        uint64_t expected=(s.Reusable()&&e.serial==serial&&e.stamp==stamp&&e.backing==backing&&
            e.info==key&&e.state.storage==s.storage)?e.view:0;
        Check(random_cache.Find(serial,stamp,backing,key,s)==expected,"random acquisition mismatch");
        if(s.Reusable()) {e={serial,stamp,backing,i+1,key,s};random_cache.Remember(serial,stamp,backing,key,s,i+1);}
    }
    std::puts("TextureAcquisitionTests: PASS (100000 randomized cases)");
}
