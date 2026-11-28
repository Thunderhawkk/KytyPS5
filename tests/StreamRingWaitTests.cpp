#include "graphics/host_gpu/renderer/cache/streamRingWait.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

namespace Ring = Libs::Graphics::StreamRingWait;
struct Watch { uint64_t tick, upper_bound; };
static void Check(bool pass, const char* why) {
    if (!pass) { std::fprintf(stderr, "%s\n", why); std::abort(); }
}
struct Harness {
    uint64_t completed = 0;
    uint64_t current = 12;
    unsigned submits = 0;
    std::vector<uint64_t> waits, polls, priority;
    bool Run(const auto& watches, size_t limit, uint64_t end, bool allow_wait,
             bool download, bool coalesce, size_t& cursor, uint64_t& bound, Ring::Stats& stats) {
        return Ring::Reserve(watches, limit, end, allow_wait, download, coalesce, cursor, bound,
            [&](uint64_t tick) { polls.push_back(tick); return tick <= completed; },
            [&](uint64_t tick) {
                Check(tick <= current, "future tick waited");
                if (tick == current) { ++submits; ++current; }
                waits.push_back(tick);
                completed = std::max(completed, tick);
            },
            [&](uint64_t tick) {
                Check(tick <= completed, "callback before GPU completion");
                priority.push_back(tick);
            }, stats);
    }
};
int main() {
    const std::array<Watch, 4> w{{{4,16},{8,32},{10,48},{12,64}}};
    {
        Harness h; size_t cursor=0; uint64_t bound=0; Ring::Stats s;
        Check(h.Run(w,4,33,true,false,true,cursor,bound,s), "prefix failed");
        Check(h.waits == std::vector<uint64_t>{10} && cursor==3 && bound==48, "wrong prefix wait");
        Check(s.covered==3 && s.wait_calls==1 && h.submits==0, "prefix stats");
        Check(h.Run(w,4,48,true,false,true,cursor,bound,s) && h.waits.size()==1, "already safe range waited");
        Check(h.Run(w,4,49,true,false,true,cursor,bound,s), "wrap tail failed");
        Check(h.waits == std::vector<uint64_t>({10,12}) && h.submits==1 && cursor==4 && bound==64,
              "current tick must be submitted through scheduler");
        Check(h.Run(w,4,100,true,false,true,cursor,bound,s) && h.waits.size()==2, "unoccupied tail waited");
    }
    {
        Harness h; h.completed=8; size_t cursor=0; uint64_t bound=0; Ring::Stats s;
        Check(!h.Run(w,4,33,false,false,true,cursor,bound,s), "nonblocking reservation accepted busy data");
        Check(cursor==0 && bound==0 && h.waits.empty() && h.submits==0 && s.refused==1,
              "failed reservation mutated cursor or submitted");
        Check(h.Run(w,4,32,false,false,true,cursor,bound,s), "completed nonblocking range refused");
        Check(h.waits==std::vector<uint64_t>{8} && cursor==2 && bound==32, "nonblocking target");
    }
    {
        Harness h; size_t cursor=0; uint64_t bound=0; Ring::Stats s;
        Check(h.Run(w,4,49,true,true,true,cursor,bound,s), "download failed");
        Check(h.waits==std::vector<uint64_t>({4,8,10,12}) && h.waits==h.priority &&
              s.wait_calls==s.covered, "download callback order changed");
    }
    {
        // Even a surprising tick sequence must wait the maximum of the
        // selected prefix, not merely its final element.
        const std::array<Watch,3> unusual{{{10,16},{4,32},{12,48}}};
        Harness h; size_t cursor=0; uint64_t bound=0; Ring::Stats s;
        Check(h.Run(unusual,3,32,true,false,true,cursor,bound,s) &&
              h.waits==std::vector<uint64_t>{10}, "nonmonotonic prefix tick");
    }
    // Differential coverage against the sequential path over random ring
    // generations, prefix boundaries, nonblocking outcomes and partial reuse.
    std::mt19937 rng(0x521c);
    for (int trial=0; trial<10000; ++trial) {
        std::vector<Watch> watches;
        uint64_t tick=1, upper=0;
        const size_t limit=rng()%80;
        for (size_t i=0; i<limit; ++i) {
            tick+=rng()%3;
            upper+=1+rng()%128;
            watches.push_back({tick,upper});
        }
        const size_t begin=limit ? rng()%(limit+1) : 0;
        const uint64_t first=begin ? watches[begin-1].upper_bound : 0;
        const auto requested=uint64_t(rng()%(upper+256));
        const bool allow=(rng()%2)!=0;
        Harness old, fast;
        old.current=fast.current=tick+1;
        old.completed=fast.completed=rng()%(tick+1);
        size_t a=begin,b=begin; uint64_t x=first,y=first; Ring::Stats sa,sb;
        const bool ra=old.Run(watches,limit,requested,allow,false,false,a,x,sa);
        const bool rb=fast.Run(watches,limit,requested,allow,false,true,b,y,sb);
        Check(ra==rb && a==b && x==y, "sequential/coalesced reservation mismatch");
        if (ra) Check(old.completed==fast.completed && sb.wait_calls<=sa.wait_calls &&
                       sb.covered==sa.covered && sb.wait_calls<=1, "completion/coverage mismatch");
        else Check(fast.waits.empty() && a==begin && b==begin, "failed nonblocking reservation advanced");
    }
    std::puts("StreamRingWaitTests: PASS (10000 differential cases)");
}
