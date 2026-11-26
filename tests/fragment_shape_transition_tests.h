#pragma once
#include "fragment_transition_tests.h"
#include <array>
#include <cmath>
#include <iostream>
#include <string>

// Optional, bounded Engine-level tests. No GUI, host, audio device or files.
// These assertions specify scheduling, cancellation and output continuity at
// known fade boundaries; they do not specify an audibility threshold.
namespace fragmentShapeTransitionTests {
using fragmentTransitionTests::Sample;
using fragmentTransitionTests::Fixture;
using fragmentTransitionTests::require;
using fragmentTransitionTests::equalSample;
using fragmentTransitionTests::atBeat;
using fragmentTransitionTests::blockSize;
constexpr double bpm=fragmentTransitionTests::bpm;
struct Rig : fragmentTransitionTests::Rig {
    Rig(double rate,Fixture fixture,double grid,float initialShape)
        :fragmentTransitionTests::Rig(rate,fixture,grid){shape(initialShape);}
    void shape(float value){params.shape=value;engine.setParameters(params);}
};
inline std::size_t firstFadeEvent(double rate){
    // The call-to-answer boundary need not fall on an integer sample. The
    // event is inside the first 1 ms fade at every tested rate, including 8k.
    return static_cast<std::size_t>(std::ceil(16.0*rate*60.0/bpm))
         +std::max<std::size_t>(2,static_cast<std::size_t>(std::ceil(rate*.00025)));
}
inline Sample identicalPrefix(Rig& control,Rig& changed,std::size_t event){
    Sample previous;
    for(std::size_t done=0;done<event;){
        const auto n=std::min(blockSize,event-done);
        const auto a=control.process(n),b=changed.process(n);
        for(std::size_t i=0;i<n;++i)
            require(a.l[i]==b.l[i]&&a.r[i]==b.r[i],"Shape event changed its scheduled prefix");
        previous={b.l[n-1],b.r[n-1]};done+=n;
    }
    require(control.engine.getStatus().hasCapturedAudio&&changed.engine.getStatus().hasCapturedAudio,
            "Shape regression did not capture a complete call");
    return previous;
}
inline void fadeAndRestart(double rate,double grid,Fixture fixture){
    Rig control(rate,fixture,grid,.5f),changed(rate,fixture,grid,.5f);
    auto previous=identicalPrefix(control,changed,firstFadeEvent(rate));
    require(previous.l!=0&&previous.r!=0,"Shape fade event has no preceding voice");
    const auto spacing=std::max<std::size_t>(1,static_cast<std::size_t>(std::floor(rate*.000125)));
    // All three target changes take place inside the already sounding first
    // fade, so immediate continuity is a deliberate contract at these events.
    for(float target:{.1f,.9f,.2f}){
        changed.shape(target);const auto first=changed.one();
        equalSample(first,previous,"Shape fade target/restart did not begin at the previous output");
        previous=first;
        if(spacing>1)previous=changed.render(spacing-1,true);
    }
    changed.render(static_cast<std::size_t>(std::ceil(rate*.004)),true);
}
inline void staticReassert(double rate,double grid,Fixture fixture){
    Rig control(rate,fixture,grid,.5f),changed(rate,fixture,grid,.5f);
    identicalPrefix(control,changed,firstFadeEvent(rate));changed.shape(.5f);
    // Reassert the same public value during a fade. No parameter movement
    // occurred; the complete gate including its trailing fade stays exact.
    const auto count=atBeat(grid*1.2,rate);
    for(std::size_t done=0;done<count;){
        const auto n=std::min(blockSize,count-done);
        const auto a=control.process(n,true),b=changed.process(n,true);
        for(std::size_t i=0;i<n;++i)
            require(a.l[i]==b.l[i]&&a.r[i]==b.r[i],"Unchanged Shape reassertion altered static PCM");
        done+=n;
    }
}
inline void gateStep(double rate,double grid,bool increasing){
    const float initial=increasing?0.0f:1.0f,target=increasing?1.0f:0.0f;
    Rig control(rate,Fixture::Dc,grid,initial),changed(rate,Fixture::Dc,grid,initial);
    identicalPrefix(control,changed,atBeat(16.0+grid*.6,rate));changed.shape(target);
    double difference=0;
    // Crossing a moving gate can occur later than the control event because
    // Shape is smoothed. Assert that the event actually exercised audio, and
    // rely on Rig's fixture-derived finite/convex bounds for every sample.
    const auto count=atBeat(grid*.7,rate);
    for(std::size_t done=0;done<count;){
        const auto n=std::min(blockSize,count-done);
        const auto a=control.process(n,true),b=changed.process(n,true);
        for(std::size_t i=0;i<n;++i)
            difference=std::max(difference,std::max(std::abs(double(a.l[i])-b.l[i]),std::abs(double(a.r[i])-b.r[i])));
        done+=n;
    }
    require(difference>0,"Shape gate step did not exercise a changed wet voice");
}
inline void motion(double rate,double grid,double hz){
    Rig control(rate,Fixture::Dc,grid,.5f),changed(rate,Fixture::Dc,grid,.5f);
    identicalPrefix(control,changed,firstFadeEvent(rate));
    constexpr std::size_t quantum=64;
    const auto count=atBeat(3.5,rate);double difference=0;
    for(std::size_t done=0;done<count;){
        const double triangle=(2.0/masher_test::pi)*std::asin(std::sin(2.0*masher_test::pi*hz*double(done)/rate));
        changed.shape(static_cast<float>(.5+.5*triangle));
        const auto n=std::min(quantum,count-done);
        const auto a=control.process(n,true),b=changed.process(n,true);
        for(std::size_t i=0;i<n;++i)
            difference=std::max(difference,std::max(std::abs(double(a.l[i])-b.l[i]),std::abs(double(a.r[i])-b.r[i])));
        done+=n;
    }
    require(difference>0,"Shape motion trajectory did not change the wet voice");
}
inline void simultaneous(double rate,Fixture fixture){
    Rig control(rate,fixture,1.0,.5f),changed(rate,fixture,1.0,.5f);
    const auto previous=identicalPrefix(control,changed,atBeat(16.3,rate));
    require(previous.l!=0&&previous.r!=0,"Simultaneous event has no preceding voice");
    changed.params.shape=.1f;changed.params.fragmentStepBeats=.25;
    changed.engine.setParameters(changed.params);
    equalSample(changed.one(),previous,"Simultaneous Grid/Shape event is not continuous");
    changed.render(static_cast<std::size_t>(std::ceil(rate*.006)),true);
}
inline void cancellation(double rate,const std::string& action){
    Rig rig(rate,Fixture::Dc,1.0,.5f);
    const auto previous=rig.render(firstFadeEvent(rate));
    require(rig.engine.getStatus().hasCapturedAudio&&previous.l!=0,"Shape cancellation has no source voice");
    rig.shape(.1f);equalSample(rig.one(),previous,"Shape cancellation fixture did not start a bridge");
    const auto count=std::max<std::size_t>(8,static_cast<std::size_t>(std::ceil(rate*.003)));
    if(action=="reset"){
        rig.engine.reset();rig.render(count,true,true,true,false,true);
        require(!rig.engine.getStatus().hasCapturedAudio,"Shape reset retained the source bank");
    }else if(action=="seek"){
        rig.beat=20.0;rig.render(count,true,true,true,true,true);
        require(!rig.engine.getStatus().hasCapturedAudio,"Shape seek retained the source bank");
    }else if(action=="invalid_meter"){
        rig.render(count,true,true,false,false,true);rig.render(count,true,true,true,false,true);
        require(!rig.engine.getStatus().hasCapturedAudio,"Invalid meter retained the Shape source bank");
    }else if(action=="hold"){
        rig.hold(true);rig.render(count,true,true,true,false,true);rig.hold(false);
        // Resume is allowed to play a valid captured fragment at this phase.
        rig.render(count,true);
    }else if(action=="stop"){
        rig.render(count,true,false,true,false,true);rig.render(count,true);
    }else throw std::runtime_error("Unknown Shape cancellation action");
}
inline void settledTargetStopsBridging(double rate,double grid){
    Rig staticTarget(rate,Fixture::Dc,grid,1.0f),changed(rate,Fixture::Dc,grid,0.0f);
    // Capture and all call-phase PCM are identical even though Shape differs.
    const auto event=firstFadeEvent(rate);
    for(std::size_t done=0;done<event;){
        const auto n=std::min(blockSize,event-done);
        staticTarget.process(n);changed.process(n);done+=n;
    }
    changed.shape(1.0f);
    // The DC tone filter reaches the identical float fixed point during the
    // first gate. After >0.64 s the Shape one-pole has stopped changing too.
    // At the next selected slot's leading fade, output does not depend on the
    // remaining tiny Shape-to-target residual or its later gate-end rounding.
    // A residual-based perpetual "moving" flag would wrongly bridge this
    // ordinary static attack and fail this external audio comparison.
    const double nextSlot=grid==1.0?2.0:1.5;
    const auto next=static_cast<std::size_t>(std::ceil((16.0+nextSlot)*rate*60.0/bpm));
    for(std::size_t done=event;done<next;){
        const auto n=std::min(blockSize,next-done);
        staticTarget.process(n,true);changed.process(n,true);done+=n;
    }
    bool audible=false;
    const auto count=std::max<std::size_t>(2,static_cast<std::size_t>(std::ceil(rate*.00075)));
    for(std::size_t i=0;i<count;++i){
        const auto a=staticTarget.one(),b=changed.one();
        audible=audible||a.l!=0||a.r!=0;
        equalSample(b,a,"Settled Shape target kept bridging ordinary static gate/fade boundaries");
    }
    require(audible,"Settled Shape oracle inspected no selected attack");
}
inline int run(){
    std::string context;std::size_t fade=0,steps=0,moving=0,stationary=0,combined=0,cancelled=0,settled=0;
    try{
        for(double rate:{8000.0,44100.0,48000.0,96000.0,192000.0}){
            for(double grid:{.25,.5,1.0}){
                for(Fixture fixture:{Fixture::Dc,Fixture::Sine}){
                    context="fade/restart rate="+std::to_string(rate)+" grid="+std::to_string(grid)+" fixture="+fragmentTransitionTests::fixtureName(fixture);
                    fadeAndRestart(rate,grid,fixture);++fade;
                    context="static reassert rate="+std::to_string(rate)+" grid="+std::to_string(grid);
                    staticReassert(rate,grid,fixture);++stationary;
                }
                for(bool increasing:{false,true}){
                    context="gate step rate="+std::to_string(rate)+" grid="+std::to_string(grid)+" increasing="+std::to_string(increasing);
                    gateStep(rate,grid,increasing);++steps;
                }
                for(double hz:{4.0,20.0}){
                    context="motion rate="+std::to_string(rate)+" grid="+std::to_string(grid)+" hz="+std::to_string(hz);
                    motion(rate,grid,hz);++moving;
                }
                context="settled target rate="+std::to_string(rate)+" grid="+std::to_string(grid);
                settledTargetStopsBridging(rate,grid);++settled;
            }
            for(Fixture fixture:{Fixture::Dc,Fixture::Sine}){
                context="simultaneous rate="+std::to_string(rate);simultaneous(rate,fixture);++combined;
            }
        }
        for(double rate:{8000.0,48000.0,192000.0})
            for(const std::string action:{"reset","seek","hold","stop","invalid_meter"}){
                context="cancellation rate="+std::to_string(rate)+" action="+action;cancellation(rate,action);++cancelled;
            }
        std::cout<<"PASS FRAGMENT SHAPE fade_restart="<<fade<<" gate_steps="<<steps<<" motion="<<moving
                 <<" static_reassert="<<stationary<<" simultaneous="<<combined<<" cancellation="<<cancelled
                 <<" settled_target="<<settled<<" total="<<(fade+steps+moving+stationary+combined+cancelled+settled)
                 <<"; finite fixture bounds, exact scheduled prefixes, known-fade continuity; no Live/listening acceptance\n";
        return 0;
    }catch(const std::exception& error){
        std::cerr<<"FAIL FRAGMENT SHAPE "<<context<<": "<<error.what()<<'\n';return 1;
    }
}
} // namespace fragmentShapeTransitionTests
