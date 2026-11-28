// Offline diagnostic only: no Vulkan device, guest execution, or live cache.
#include "common/assert.h"
#include "graphics/shader/recompiler/frontend/decode/ShaderDecoder.h"
#include "xxhash.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <limits>
#include <span>
#include <string>
#include <vector>
namespace D=Libs::Graphics::ShaderRecompiler::Decoder;
struct Result {
    std::string status="no_terminal",detail;
    uint32_t instructions=0,unsupported=0,calls=0;
};
Result Probe(std::span<const uint32_t> code,bool front){
    Result result;
    std::vector<uint32_t> starts,targets;
    uint32_t furthest=0;
    bool past_end=false;
    try {
        Common::ScopedExitThrows throws;
        // Decoder's production contract assumes a trusted span. Supply a
        // small readable guard, then reject any instruction crossing the
        // declared code boundary. Validate branches before indexing anything.
        std::vector<uint32_t> padded(code.begin(),code.end());
        padded.resize(code.size()+16);
        for(uint32_t at=0;at<code.size();){
            D::Instruction inst{};
            D::DecodeInstruction(padded,at,inst);
            if(!inst.word_count || inst.word_count>D::MaxInstructionRawWords ||
               inst.word_count>code.size()-at){
                result.status="truncated_instruction";return result;
            }
            starts.push_back(at);
            ++result.instructions;
            if(inst.opcode==D::Opcode::UNSUPPORTED){
                ++result.unsupported;
                if(result.detail.empty())result.detail=std::string(inst.unsupported_reason);
            }
            if(inst.opcode==D::Opcode::S_SWAPPC_B64)++result.calls;
            if(D::IsDirectBranch(inst.opcode)){
                if(inst.branch_target%4 || inst.branch_target/4>=code.size()){
                    result.status="branch_outside_code";return result;
                }
                auto target=inst.branch_target/4;
                targets.push_back(target);furthest=std::max(furthest,target);
            }
            at+=inst.word_count;
            const bool more=furthest>=at && at<code.size();
            if(front && inst.opcode==D::Opcode::S_SETPC_B64 && !more){
                result.status="front_handoff";break;
            }
            if(inst.opcode==D::Opcode::S_ENDPGM){
                if(!more){result.status="decoded";break;}
                past_end=true;
            }else if(past_end && inst.opcode==D::Opcode::S_BRANCH && !more){
                result.status="decoded";break;
            }
        }
        for(auto target:targets)if(!std::binary_search(starts.begin(),starts.end(),target)){
            result.status="branch_not_instruction";return result;
        }
        if(result.unsupported)result.status="unsupported_opcode";
    }catch(const Common::ExitException& e){
        result.status="decoder_exception";result.detail=e.message;
    }catch(const std::exception& e){
        result.status="exception";result.detail=e.what();
    }
    return result;
}
template<class T>bool Read(std::ifstream& f,T& v){
    return bool(f.read(reinterpret_cast<char*>(&v),sizeof(v)));
}
std::string Escape(std::string v){
    std::string out="\"";
    for(char c:v){if(c=='"')out+="\"\"";else if(c=='\n'||c=='\r')out+=' ';else out+=c;}
    return out+'"';
}
int main(int argc,char** argv){
    if(argc==2 && std::string(argv[1])=="--self-test"){
        const std::array<uint32_t,1> end{0xbf810000u},bad{0xbf82ffffu};
        if(Probe(end,false).status!="decoded" || Probe({},false).status!="no_terminal" ||
           Probe(bad,false).status=="decoded")return 1;
        std::puts("offline decoder self-test passed");return 0;
    }
    if(argc!=3){std::fprintf(stderr,"usage: offline_shader_decode input.bin output.csv\n");return 2;}
    std::ifstream in(argv[1],std::ios::binary);
    std::ofstream out(argv[2],std::ios::trunc);
    std::array<char,8> magic{};
    uint32_t n=0;
    if(!in.read(magic.data(),magic.size()) || std::string(magic.data(),8)!="KYOFFDEC" ||
       !Read(in,n)||n>1000000||!out)return 3;
    out<<"xxh3,shader_type,status,instructions,unsupported,calls,detail\n";
    for(uint32_t i=0;i<n;++i){
        uint64_t hash=0;uint32_t type=0,size=0,code_bytes=0;
        if(!Read(in,hash)||!Read(in,type)||!Read(in,size)||!Read(in,code_bytes)||
           !size||size%4||size>(16u<<20)||!code_bytes||code_bytes%4||code_bytes>size)return 4;
        std::vector<uint32_t> code(size/4);
        if(!in.read(reinterpret_cast<char*>(code.data()),size))return 5;
        if(XXH3_64bits(code.data(),size)!=hash)return 6;
        const auto r=Probe(std::span<const uint32_t>(code).first(code_bytes/4),type==4||type==5);
        out<<std::hex<<std::setw(16)<<std::setfill('0')<<hash<<std::dec<<','<<type<<','<<r.status<<','
           <<r.instructions<<','<<r.unsupported<<','<<r.calls<<','<<Escape(r.detail)<<'\n';
        if(i%128==0)out.flush();
        if((i+1)%1000==0)std::printf("decoded %u/%u\n",i+1,n);
    }
    if(in.peek()!=std::char_traits<char>::eof())return 7;
    out.flush();
    return out?0:8;
}
