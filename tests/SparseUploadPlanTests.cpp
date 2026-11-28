#include "graphics/host_gpu/renderer/cache/sparseUploadPlan.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <random>

namespace P = Libs::Graphics::SparseUploadPlan;
static void Check(bool pass,const char* message) {
    if (!pass) {std::fprintf(stderr,"%s\n",message);std::abort();}
}
int main() {
    using Pair=std::pair<uint64_t,uint64_t>;
    // 16-byte tracker pages, 64-byte Vulkan sparse pages; mapped ranges
    // can occupy part of a sparse page, holes may still have old backing.
    {
        const std::array<Pair,2> mapped{{{16,48},{96,112}}};
        P::Plan p;
        P::Partition(p,0,192,0,64,mapped,[](uint64_t off){return off<128;});
        Check(p.copied==48 && p.filled==80 && p.skipped==64,"basic partition");
        Check(p.runs.size()==6 && p.runs[0].kind==P::Kind::Fill &&
              p.runs[1].kind==P::Kind::Copy && p.runs.back().kind==P::Kind::Skip,
              "mixed backed and unbacked holes");
    }
    {
        P::Plan p;
        const std::array<Pair,1> mapped{{{32,160}}};
        P::Partition(p,48,64,0,64,mapped,[](uint64_t){return true;});
        P::Partition(p,128,144,0,64,mapped,[](uint64_t){return true;});
        Check(p.copied==32 && p.runs.size()==2,"clean gap between dirty spans must not be merged");
    }
    {
        // Reproduce the observed geometry pool: 496.48 MiB mapped,
        // 2228 MiB unmapped. No upload plan allocation scales with bytes.
        constexpr uint64_t MiB=1ull<<20;
        const std::array<Pair,1> mapped{{{0,520601600}}};
        P::Plan p;
        P::Partition(p,0,2856828928,0,65536,mapped,[](uint64_t o){return o<520601600;});
        Check(p.copied==520601600 && p.filled+p.skipped==2228*MiB,"large transfer partition");
        Check(p.runs.size()<=3,"large hole did not coalesce");
    }
    std::mt19937 rng(0x57287);
    constexpr uint64_t base=0x100000, pages=128, tracker=16, sparse=64;
    for (unsigned trial=0;trial<10000;++trial) {
        std::array<bool,pages> mapped{},dirty{};
        std::array<bool,pages/4> backed{};
        for (auto& x:mapped) x=rng()%3==0;
        for (auto& x:dirty) x=rng()%2==0;
        for (auto& x:backed) x=rng()%2==0;
        std::vector<Pair> ranges;
        for (uint64_t i=0;i<pages;++i) if (mapped[i]) {
            auto a=base+i*tracker,b=a+tracker;
            if (!ranges.empty() && ranges.back().second==a) ranges.back().second=b;
            else ranges.emplace_back(a,b);
        }
        P::Plan p;
        for (uint64_t i=0;i<pages;) {
            if (!dirty[i]) {++i;continue;}
            uint64_t end=i+1;while(end<pages && dirty[end]) ++end;
            P::Partition(p,base+i*tracker,base+end*tracker,base,sparse,ranges,
                         [&](uint64_t o){return backed[o/sparse];});
            i=end;
        }
        std::array<unsigned,pages> seen{};
        uint64_t copy=0,fill=0,skip=0;
        for (const auto& run:p.runs) {
            Check(run.begin>=base && run.end<=base+pages*tracker && run.begin<run.end,
                  "out of bounds");
            Check((run.begin-base)%tracker==0 && (run.end-base)%tracker==0,"unaligned");
            for(auto i=(run.begin-base)/tracker;i<(run.end-base)/tracker;++i) {
                Check(dirty[i] && ++seen[i]==1,"clean page included or duplicate dirty page");
                const auto expected=mapped[i]?P::Kind::Copy:backed[i/4]?P::Kind::Fill:P::Kind::Skip;
                Check(run.kind==expected,"page semantics changed");
                if(expected==P::Kind::Copy) copy+=tracker;
                else if(expected==P::Kind::Fill) fill+=tracker;
                else skip+=tracker;
            }
        }
        for (uint64_t i=0;i<pages;++i) Check(seen[i]==unsigned(dirty[i]),"dirty page lost");
        Check(p.copied==copy && p.filled==fill && p.skipped==skip,"incorrect byte totals");
    }
    std::puts("SparseUploadPlanTests: PASS (10000 randomized cases)");
}
