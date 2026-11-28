#include "graphics/host_gpu/renderer/pipeline/imageHeapVersions.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

namespace V=Libs::Graphics::ImageHeapVersions;
static void Check(bool ok,const char* message) {
    if(!ok){std::fprintf(stderr,"%s\n",message);std::abort();}
}
int main() {
    {
        V::State state;state.Initialize(2,16);
        state.Change(3);state.Change(3);state.Change(4);
        Check(state.Dirty(0).size()==2 && state.Dirty(1).size()==2,"duplicate dirty keys");
        auto first=state.Select(0);
        Check(first==0,"initial selection");
        state.Applied(first);state.Bound(first,1);
        Check(state.Select(0)==first,"unchanged in-flight reuse");
        state.Bound(first,2);
        state.Change(3);
        auto second=state.Select(0);
        Check(second==1 && state.Dirty(second).size()==2,"new version missed earlier changes");
        state.Applied(second);state.Bound(second,2);
        state.Change(7);
        Check(state.Select(1)==V::NoVersion && state.Oldest()==2,"pending version overwritten");
        auto next=state.Select(2);
        Check(next!=V::NoVersion,"completed versions not reusable");
    }
    for(unsigned count=1;count<=V::MaxVersions;++count) {
        constexpr unsigned Keys=128;
        V::State state;state.Initialize(count,Keys);
        std::array<uint64_t,Keys> shadow{};
        std::array<std::array<uint64_t,Keys>,V::MaxVersions> actual{};
        struct Use {unsigned version;uint64_t tick;std::array<uint64_t,Keys> snapshot;};
        std::vector<Use> pending;
        std::mt19937 rng(0x198967f6+count);
        uint64_t completed=0,tick=1;
        for(unsigned i=0;i<20000;++i) {
            if(rng()%4==0 && completed<tick-1)++completed;
            std::erase_if(pending,[&](const auto& u){return u.tick<=completed;});
            // Preflight before resource preparation, with a bounded set pool.
            if(state.Writable(completed)==V::NoVersion) {
                completed=state.Oldest();
                if(completed==tick)++tick;
                std::erase_if(pending,[&](const auto& u){return u.tick<=completed;});
            }
            if(rng()%3==0) {
                for(unsigned n=0;n<1+rng()%8;++n){
                    const auto key=rng()%Keys;
                    shadow[key]=rng()%4?i+1:0; // null descriptors and info clears
                    state.Change(key);state.Change(key);
                }
            }
            auto chosen=state.Select(completed);
            Check(chosen!=V::NoVersion,"preflight did not guarantee a version");
            if(!state.Dirty(chosen).empty()) {
                Check(state.LastUse(chosen)<=completed,"write while pending");
                std::array<bool,Keys> seen{};
                for(auto key:state.Dirty(chosen)){
                    Check(!seen[key],"duplicate delta");seen[key]=true;
                    actual[chosen][key]=shadow[key];
                }
                state.Applied(chosen);
            }
            Check(actual[chosen]==shadow,"descriptor/info snapshot not current");
            for(const auto& use:pending)Check(actual[use.version]==use.snapshot,"earlier draw snapshot mutated");
            state.Bound(chosen,tick);
            pending.push_back({chosen,tick,shadow});
            if(rng()%3==0)++tick;
        }
    }
    std::puts("ImageHeapVersionsTests: PASS (160000 randomized draw/dispatch operations)");
}
