#include "graphics/host_gpu/renderer/cache/stagingOverflow.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

namespace O = Libs::Graphics::StagingOverflow;
static void Check(bool pass, const char* message) {
    if (!pass) { std::fprintf(stderr, "%s\n", message); std::abort(); }
}
int main() {
    static_assert(O::Budget == 67108864);
    {
        O::Ring ring;
        Check(ring.Reserve(O::Budget,256,0)==0, "full budget not available");
        Check(ring.Used()==O::Budget && ring.Open(), "reservation not pinned");
        Check(!ring.Reserve(256,256,100), "uncommitted reservation reused");
        Check(ring.Commit(102), "last-use tick not committed");
        Check(!ring.Reserve(256,256,101), "early reuse");
        Check(ring.Reserve(256,256,102)==0, "completed capacity not reclaimed");
        Check(ring.Commit(103), "second commit failed");
        ring.Reclaim(103);
        Check(ring.Used()==0 && !ring.Open(), "pool failed to empty");
        Check(!ring.Reserve(O::Budget+256,256,103), "oversized accepted");
        Check(!ring.Reserve(0,256,103), "empty accepted");
        Check(!ring.Reserve(256,3,103), "invalid alignment accepted");
    }
    {
        O::Ring ring(64);
        Check(ring.Reserve(24,8,0)==0 && ring.Commit(2), "first reservation");
        Check(ring.Reserve(32,8,0)==24 && ring.Commit(3), "second reservation");
        Check(!ring.Reserve(16,8,0), "overlap on wrap accepted");
        Check(ring.EarliestFit(16,8,0)==2,"first sufficient retirement");
        Check(ring.EarliestFit(64,8,0)==3,"entire ring retirement");
        Check(!ring.EarliestFit(65,8,0),"impossible fit");
        Check(ring.EarliestFit(16,8,2)==2,"already sufficient retirement");
        Check(ring.Reserve(16,8,2)==0 && ring.Commit(4), "wrap after partial retirement");
        Check(ring.Used()==56, "wrap padding not accounted");
        Check(!ring.Reserve(16,8,2), "wrap over live range");
        Check(ring.Reserve(16,8,3)==16 && ring.Commit(4), "same tick coalescing");
        Check(ring.Groups()==1, "same tick did not coalesce");
        ring.Reclaim(3);
        Check(ring.Used()>0, "incomplete tick reclaimed");
        ring.Reclaim(4);
        Check(ring.Used()==0, "completed tick not reclaimed");
    }
    struct Live { uint64_t offset, size, tick; };
    std::mt19937 rng(0x64);
    for (unsigned trial=0; trial<200; ++trial) {
        O::Ring ring(4096);
        std::vector<Live> live;
        uint64_t tick=1, completed=0;
        for (unsigned i=0; i<500; ++i) {
            if (rng()%4==0 && completed<tick) ++completed;
            if (rng()%3==0) ++tick;
            std::erase_if(live,[&](auto& l){return l.tick<=completed;});
            uint64_t align=1ull<<(rng()%7);
            uint64_t size=(1+rng()%32)*align;
            const auto predicted=ring.EarliestFit(size,align,completed);
            if(predicted){
                auto copy=ring;
                Check(copy.Reserve(size,align,*predicted).has_value(),"earliest fit prediction false");
                if(*predicted>completed){
                    auto earlier=ring;
                    Check(!earlier.Reserve(size,align,*predicted-1),"earlier retirement possible");
                }
            }
            auto offset=ring.Reserve(size,align,completed);
            if (offset) {
                Check(*offset%align==0 && *offset+size<=4096, "misaligned/overflowed range");
                for (auto& l:live)
                    Check(*offset+size<=l.offset || l.offset+l.size<=*offset, "live GPU range overwritten");
                Check(!ring.Reserve(align,align,completed), "second open reservation accepted");
                // Model command-buffer advance inside detiling/copy recording.
                tick+=rng()%3;
                Check(ring.Commit(tick), "commit of recorded use failed");
                live.push_back({*offset,size,tick});
            }
            Check(ring.Used()<=4096, "capacity exceeded");
        }
        ring.Reclaim(tick);
        Check(ring.Used()==0, "all ranges not reclaimed");
    }
    std::puts("StagingOverflowTests: PASS (100000 randomized reservation/lifetime operations)");
}
