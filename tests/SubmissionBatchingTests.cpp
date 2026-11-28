#include "graphics/guest_gpu/submissionBatching.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <random>
namespace B=Libs::Graphics::SubmissionBatching;
static void Check(bool ok,const char* msg){
    if(!ok){std::fprintf(stderr,"%s\n",msg);std::abort();}
}
int main() {
    B::Conditions safe{true,true,true,false,false,false,false,true};
    B::State state;
    Check(state.Decide(1,100,safe)==B::Boundary::Deferred,"safe slice refused");
    state.Defer(1,0,100);
    Check(state.Pending(1) && state.Slices()==1,"defer lost");
    Check(state.CanContinue(1,0,101,true,false,false),"same queue refused");
    Check(!state.CanContinue(1,1,101,true,false,false),"cross queue allowed");
    Check(!state.CanContinue(1,0,101,false,false,false),"flip/suspend allowed");
    Check(!state.CanContinue(1,0,101,true,true,false),"heap change allowed");
    Check(!state.CanContinue(1,0,101,true,false,true),"resumed slice allowed");
    Check(!state.CanContinue(1,0,100+B::MaxAgeNs,true,false,false),"age boundary ignored");
    Check(state.Expired(100+B::MaxAgeNs),"deadline ignored");
    for(auto member:{&B::Conditions::enabled,&B::Conditions::complete,&B::Conditions::safe_packets,&B::Conditions::next_same_queue}){
        auto c=safe;c.*member=false;
        Check(state.Decide(1,101,c)!=B::Boundary::Deferred,"mandatory boundary skipped");
    }
    for(auto member:{&B::Conditions::priority,&B::Conditions::sparse,&B::Conditions::preflush,&B::Conditions::occlusion}){
        auto c=safe;c.*member=true;
        Check(state.Decide(1,101,c)!=B::Boundary::Deferred,"dependency boundary skipped");
    }
    state.Defer(1,0,101);state.Defer(1,0,102);
    Check(state.Decide(1,103,safe)==B::Boundary::Limit,"slice cap ignored");
    state.Observe(2);
    Check(!state.HasDeferred(),"already submitted tick retained");
    Check(state.Decide(2,103,safe)==B::Boundary::Deferred,"new tick blocked");
    // Simulate ordered slices, external command/queue changes and mandatory
    // submits within lists. Every logical operation must arrive in order.
    std::mt19937 rng(0x721fa);
    uint64_t tick=1,now=1,submitted=0,recorded=0,last=0;
    unsigned open_slices=0;
    auto flush=[&] {
        Check(recorded>=submitted,"submission reordered");
        submitted=recorded; ++tick;open_slices=0;state.Reset();
    };
    for(unsigned i=0;i<100000;++i) {
        const unsigned queue=rng()%3;
        const bool commands=rng()%8!=0,heap=rng()%8==0,resumed=rng()%8==0;
        now+=rng()%250000;
        if(state.HasDeferred() && !state.CanContinue(tick,queue,now,commands,heap,resumed))flush();
        if(rng()%7==0){ // explicit submission partway through a slice
            submitted=recorded;++tick;open_slices=0;state.Observe(tick);
        }
        ++recorded;++open_slices;
        auto c=safe;c.complete=!resumed;c.safe_packets=commands && rng()%7!=0;
        c.priority=rng()%9==0;c.sparse=rng()%9==0;c.preflush=rng()%9==0;c.occlusion=rng()%9==0;
        c.next_same_queue=rng()%3==0;
        auto decision=state.Decide(tick,now,c);
        if(decision==B::Boundary::Deferred) {
            Check(c.complete && c.safe_packets && !c.priority && !c.sparse && !c.preflush && !c.occlusion && c.next_same_queue,"unsafe randomized defer");
            state.Defer(tick,queue,now);
            Check(open_slices<B::MaxSlices,"batch slice bound exceeded");
        }else{
            flush();Check(submitted==recorded,"mandatory submit not sent");
        }
        Check(submitted>=last,"nonmonotonic completion");last=submitted;
    }
    flush();Check(submitted==100000 && !state.HasDeferred(),"shutdown lost work");
    std::puts("SubmissionBatchingTests: PASS (100000 randomized boundaries)");
}
