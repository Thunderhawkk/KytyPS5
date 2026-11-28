#include "graphics/host_gpu/renderer/drawPhaseProfile.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
using Libs::Graphics::DrawPhaseProfile;
int main(){
#if defined(_WIN32)
    _putenv_s("KYTY_DRAW_PHASES_CSV","draw-phase-profile-test.csv");
#else
    setenv("KYTY_DRAW_PHASES_CSV","draw-phase-profile-test.csv",1);
#endif
    for(unsigned i=0;i<8192;++i){
        DrawPhaseProfile p;
        DrawPhaseProfile::Mark(DrawPhaseProfile::ShaderTargets);
        DrawPhaseProfile::Describe(123,456,1280,720,100,2,0,false);
        {DrawPhaseProfile nested;DrawPhaseProfile::Describe(321,654,640,480,50,1,0,true);}
        DrawPhaseProfile::Mark(DrawPhaseProfile::Bindings);
        DrawPhaseProfile::Complete();
    }
    // File remains buffered until thread exit; the initial sample flushes.
    std::ifstream in("draw-phase-profile-test.csv");
    std::string header,line;
    if(!std::getline(in,header) || !std::getline(in,line) ||
       header.find("shader_targets_ns")==std::string::npos ||
       line.find(",123,456,1280,720,100,2,0,0,")==std::string::npos){
        std::fprintf(stderr,"draw sample missing or nested context corrupted\n");return 1;
    }
    std::puts("DrawPhaseProfileTests: PASS");
}
