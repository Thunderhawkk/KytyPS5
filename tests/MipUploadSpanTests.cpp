#include "graphics/host_gpu/renderer/cache/mipUploadSpan.h"
#include <array>
#include <cstdio>
#include <cstdlib>
namespace A=Libs::Graphics::MipUploadSpan;
static void Check(bool ok,const char* why) {if(!ok){std::fprintf(stderr,"%s\n",why);std::abort();}}
int main() {
        struct Mip{uint64_t offset,size;};
        const std::array<Mip,4> mips{{{49152,16384},{32768,16384},{16384,16384},{0,16384}}};
        const auto span=A::NewMipSpan(std::span<const Mip>(mips),2,3,65536);
        Check(span && span->offset==32768 && span->size==32768,"backwards mip range");
        Check(!A::NewMipSpan(std::span<const Mip>(mips),4,4,65536),"full chain truncated");
        Check(!A::NewMipSpan(std::span<const Mip>(mips),2,1,65536),"tail truncated");
    return 0;
}
