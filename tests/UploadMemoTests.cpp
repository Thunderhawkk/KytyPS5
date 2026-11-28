#include "graphics/host_gpu/renderer/pipeline/bufferRebindReuse.h"
#include "graphics/host_gpu/renderer/pipeline/mipTailMemo.h"
#include <random>
#include <cstdio>
#include <cstdlib>
#include <vector>
using Libs::Graphics::BufferRebindReuse::UploadMemo;
void Check(bool ok,const char* why){if(!ok){std::fprintf(stderr,"%s\n",why);std::abort();}}
int main(){
#if defined(_WIN32)
    _putenv_s("KYTY_LARGE_FLAT_UPLOAD_MEMO","1");
#else
    setenv("KYTY_LARGE_FLAT_UPLOAD_MEMO","1",1);
#endif
    UploadMemo<unsigned> large(262144),small;
    int owner=0,other=0;
    std::vector<uint32_t> words(200000,17);
    large.Store(21,&owner,words,123);
    Check(large.Find(21,&owner,words)==123,"large exact payload missed");
    words.back()=18;
    Check(!large.Find(21,&owner,words),"changed last word reused");
    words.back()=17;
    Check(!large.Find(22,&owner,words),"retired tick reused");
    Check(!large.Find(21,&other,words),"different stream reused");
    small.Store(21,&owner,words,123);
    Check(!small.Find(21,&owner,words),"small cap exceeded");
    large.Clear();
    Check(!large.Find(21,&owner,words),"cleared memo reused");
    words.resize(262145);
    large.Store(21,&owner,words,123);
    Check(!large.Find(21,&owner,words),"large cap exceeded");
    Libs::Graphics::MipTailMemo tail;
    using Key=Libs::Graphics::MipTailMemo::Key;
    std::mt19937 random(0x37);
    for(unsigned i=0;i<10000;++i){
        Key k{uint32_t(random()%300u),uint32_t(random()%32u),uint32_t(random()%16384u+1u),uint32_t(random()%16384u+1u),uint32_t(random()%16u+1u)};
        // A deterministic oracle that depends on every field, even when
        // several geometries choose the same direct-mapped cache slot.
        const auto calc=[&]{return k[0]*31u+k[1]*17u+k[2]*3u+k[3]*5u+k[4];};
        bool hit=false;
        Check(tail.Get(k,calc,hit)==calc(),"wrong memo geometry");
        Check(tail.Get(k,calc,hit)==calc() && hit,"immediate geometry repeat missed");
        auto changed=k;changed[i%5]^=1;
        const auto other=[&]{return changed[0]*31u+changed[1]*17u+changed[2]*3u+changed[3]*5u+changed[4];};
        Check(tail.Get(changed,other,hit)==other(),"changed geometry accepted old value");
    }
    std::puts("UploadMemoTests: PASS (including 10000 mip-tail cache key checks)");
}
