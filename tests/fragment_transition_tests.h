#pragma once
#include "dsp_test_support.h"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

// Behavioral regressions for live Grid changes. No GUI, files, user audio or
// host claims. The parent runner chooses when to execute this bounded suite.
namespace fragmentTransitionTests {
constexpr double bpm=140.0;
constexpr std::size_t blockSize=127;
struct Sample {float l=0,r=0;};
struct Block {std::array<float,blockSize> l{},r{};std::size_t size=0;};
enum class Fixture { Dc, Sine };
inline void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
inline const char* fixtureName(Fixture f){return f==Fixture::Dc?"dc":"dc_offset_sine";}
inline std::size_t atBeat(double beat,double rate){return static_cast<std::size_t>(std::llround(beat*rate*60.0/bpm));}
inline masher::Parameters parameters(double grid){
    auto p=masher_test::wetParams();p.mix=1;p.outputDb=0;p.shape=1;p.tone=.85f;
    p.drive=p.space=p.answer=p.movement=p.slowDepth=p.detailDepth=p.motifDepth=0;
    p.hold=false;p.legacyFragmentRead=false;p.fragmentStepBeats=grid;p.seed=1101;
    return p;
}
struct Rig {
    masher::Engine engine{masher::Mode::FragmentDialogue};
    masher::Parameters params;
    double rate=48000,beat=0;
    std::size_t frame=0;
    Fixture fixture=Fixture::Dc;
    double observedPeak=0;
    Rig(double sampleRate,Fixture f,double grid):params(parameters(grid)),rate(sampleRate),fixture(f){
        engine.prepare(rate,blockSize);engine.setParameters(params);
    }
    void grid(double value){params.fragmentStepBeats=value;engine.setParameters(params);}
    void hold(bool value){params.hold=value;engine.setParameters(params);}
    Sample input(std::size_t index,bool silent) const {
        if(silent||double(index)*bpm/(60.0*rate)>=16.0)return {};
        if(fixture==Fixture::Dc)return {.20f,.18f};
        constexpr std::array<double,4> frequencies={137,311,587,997};
        const auto bar=std::min<std::size_t>(3,static_cast<std::size_t>(double(index)*bpm/(240.0*rate)));
        const double angle=2*masher_test::pi*frequencies[bar]*double(index)/rate;
        return {static_cast<float>(.20+.08*std::sin(angle)),static_cast<float>(.18+.07*std::sin(angle+.3))};
    }
    void inspect(float l,float r){
        require(std::isfinite(l)&&std::isfinite(r),"Grid regression emitted non-finite PCM");
        // At Drive=0, Reply=0 and Space=0, convex tone filtering, tanh and
        // safeWet cannot exceed 0.3 times the fixture's channel input bound.
        // This is a fixture-derived level bound, not an audibility threshold.
        const double boundL=.3*(fixture==Fixture::Dc?.20:.28);
        const double boundR=.3*(fixture==Fixture::Dc?.18:.25);
        const double roundoff=32.0*std::numeric_limits<float>::epsilon();
        require(std::abs(double(l))<=boundL+roundoff&&std::abs(double(r))<=boundR+roundoff,
                "Grid transition exceeded the known wet-only fixture bound");
        observedPeak=std::max(observedPeak,std::max(std::abs(double(l)),std::abs(double(r))));
    }
    Block process(std::size_t count,bool silent=false,bool playing=true,bool validMeter=true,bool discontinuity=false){
        require(count>0&&count<=blockSize,"Bad transition regression block size");Block out;out.size=count;
        for(std::size_t i=0;i<count;++i){const auto sample=input(frame+i,silent);out.l[i]=sample.l;out.r[i]=sample.r;}
        masher::Context context;context.bpm=bpm;context.ppq=beat;context.playing=playing;
        context.hasPosition=true;context.discontinuity=discontinuity;context.numerator=validMeter?4:3;context.denominator=4;
        engine.process(out.l.data(),out.r.data(),count,context);
        for(std::size_t i=0;i<count;++i)inspect(out.l[i],out.r[i]);
        frame+=count;if(playing)beat+=double(count)*bpm/(60.0*rate);return out;
    }
    Sample one(bool silent=true,bool playing=true,bool validMeter=true,bool discontinuity=false){
        const auto out=process(1,silent,playing,validMeter,discontinuity);return {out.l[0],out.r[0]};
    }
    Sample render(std::size_t count,bool silent=false,bool playing=true,bool validMeter=true,bool discontinuity=false,bool mustBeSilent=false){
        Sample last;
        for(std::size_t done=0;done<count;){const auto n=std::min(blockSize,count-done);
            const auto out=process(n,silent,playing,validMeter,discontinuity&&done==0);
            for(std::size_t i=0;i<n;++i)if(mustBeSilent)require(out.l[i]==0&&out.r[i]==0,"Interrupted handover resurrected audio on the silent path");
            last={out.l[n-1],out.r[n-1]};done+=n;
        }
        return last;
    }
};
inline void equalSample(Sample actual,Sample expected,const char* reason){require(actual.l==expected.l&&actual.r==expected.r,reason);}
inline Sample warm(Rig& rig,double absoluteBeat=16.3){
    const auto end=atBeat(absoluteBeat,rig.rate);const auto last=rig.render(end);
    require(rig.engine.getStatus().hasCapturedAudio,"Regression did not establish a complete call bank");return last;
}
inline void transitionCase(double rate,Fixture fixture,double from,double to){
    // Identical input and process boundaries through the event; compare every
    // sample rather than trusting a hash or a differently sampled LFO curve.
    Rig control(rate,fixture,from),changed(rate,fixture,from);const auto event=atBeat(16.3,rate);
    Sample previous;
    for(std::size_t done=0;done<event;){const auto n=std::min(blockSize,event-done);
        const auto a=control.process(n),b=changed.process(n);
        for(std::size_t i=0;i<n;++i)require(a.l[i]==b.l[i]&&a.r[i]==b.r[i],"Static prefix changed before the scheduled Grid event");
        previous={b.l[n-1],b.r[n-1]};done+=n;
    }
    require(control.engine.getStatus().hasCapturedAudio&&changed.engine.getStatus().hasCapturedAudio,"Transition source bank is invalid");
    changed.grid(to);const auto first=changed.one();
    equalSample(first,previous,"First Grid-transition sample is not continuous with the previous output");
    const auto spacing=std::max<std::size_t>(2,static_cast<std::size_t>(std::ceil(rate*.00025)));
    Sample beforeSecond=first;
    if(spacing>1)beforeSecond=changed.render(spacing-1,true);
    changed.grid(from);const auto restart=changed.one();
    equalSample(restart,beforeSecond,"A second Grid change inside 1 ms did not restart continuously");
    changed.render(static_cast<std::size_t>(std::ceil(rate*.003)),true);
    std::cout<<"    transition rate="<<rate<<" fixture="<<fixtureName(fixture)<<" from="<<from<<" to="<<to
             <<" event_frame="<<event<<" first_l="<<first.l<<" first_r="<<first.r
             <<" second_event_spacing_frames="<<spacing<<" prefix_equal=true restart_equal=true peak="<<changed.observedPeak<<'\n';
}
inline Sample beginAudibleBridge(Rig& rig){
    const auto previous=warm(rig);require(previous.l!=0&&previous.r!=0,"Interruption fixture has no preceding voice");
    rig.grid(.25);const auto first=rig.one();
    equalSample(first,previous,"Interruption fixture did not begin a continuous handover");return first;
}
inline void interrupted(double rate,const std::string& action){
    Rig rig(rate,Fixture::Dc,1.0);beginAudibleBridge(rig);
    const auto count=std::max<std::size_t>(8,static_cast<std::size_t>(std::ceil(rate*.003)));
    if(action=="reset_clear_equivalent"){
        rig.engine.reset();rig.render(count,true,true,true,false,true);
        require(!rig.engine.getStatus().hasCapturedAudio,"Reset retained the old call bank");
    }else if(action=="seek_discontinuity"){
        rig.beat=20.0;rig.render(count,true,true,true,true,true);
        require(!rig.engine.getStatus().hasCapturedAudio,"Seek retained the old call bank");
    }else if(action=="hold"){
        rig.hold(true);rig.render(count,true,true,true,false,true);
        rig.hold(false);rig.render(count,true,true,true,false,true);
    }else if(action=="stop"){
        rig.render(count,true,false,true,false,true);rig.render(count,true,true,true,false,true);
    }else if(action=="invalid_meter"){
        rig.render(count,true,true,false,false,true);rig.render(count,true,true,true,false,true);
        require(!rig.engine.getStatus().hasCapturedAudio,"Invalid meter and recovery retained an old call bank");
    }else throw std::runtime_error("Unknown transition interruption case");
    // Hold/Stop resume here is deliberately in the silent .25-grid slot at
    // answerBeat .3. General resume may legitimately play captured audio.
    std::cout<<"    interruption rate="<<rate<<" action="<<action<<" silent=true peak_before_interrupt="<<rig.observedPeak<<'\n';
}
inline void naturalCallAndEmptyBank(double rate){
    Rig rig(rate,Fixture::Dc,1.0);
    const auto boundary=static_cast<std::size_t>(std::ceil(32.0*rate*60.0/bpm));
    const auto distance=std::max<std::size_t>(2,static_cast<std::size_t>(std::ceil(rate*.00025)));
    const auto previous=rig.render(boundary-distance);
    require(rig.engine.getStatus().hasCapturedAudio&&previous.l!=0&&previous.r!=0,"Natural-boundary fixture has no preceding valid voice");
    rig.grid(.25);equalSample(rig.one(),previous,"Pre-boundary Grid handover is not continuous");
    bool sawCall=false;
    const auto observe=static_cast<std::size_t>(std::ceil(rate*.003));
    for(std::size_t i=0;i<observe;++i){
        // getStatus().phraseBeat describes the next sample phase. A final
        // answer sample is not falsely called a new-call sample after it wraps.
        const bool inCall=rig.engine.getStatus().phraseBeat<16.0;
        const auto sample=rig.one();
        if(inCall){sawCall=true;require(sample.l==0&&sample.r==0,"Natural new call resurrected an active handover sample");}
    }
    require(sawCall,"Natural call boundary was not crossed");
    // The following complete call contains only zeros. Its bank-close boundary
    // must invalidate the old source instead of reviving the previous bridge.
    rig.render(atBeat(16.0,rate)+observe,true,true,true,false,true);
    require(!rig.engine.getStatus().hasCapturedAudio,"Empty replacement call was published as captured audio");
    std::cout<<"    interruption rate="<<rate<<" action=natural_call_then_empty_bank silent=true discontinuity=false\n";
}
inline int run(){
    std::string context;
    try{
        std::size_t transitions=0,interruptions=0;
        for(double rate:{8000.0,44100.0,48000.0,96000.0,192000.0})
            for(Fixture fixture:{Fixture::Dc,Fixture::Sine})
                for(double from:{.25,.5,1.0})for(double to:{.25,.5,1.0})if(from!=to){
                    context="transition rate="+std::to_string(rate)+" fixture="+fixtureName(fixture)+" from="+std::to_string(from)+" to="+std::to_string(to);
                    transitionCase(rate,fixture,from,to);++transitions;
                }
        // Exercise low, standard and high sample-rate cancellation, without
        // multiplying every reset/transport case by the full transition matrix.
        for(double rate:{8000.0,48000.0,192000.0}){
            for(const std::string action:{"reset_clear_equivalent","seek_discontinuity","hold","stop","invalid_meter"}){
                context="interruption rate="+std::to_string(rate)+" action="+action;interrupted(rate,action);++interruptions;
            }
            context="natural boundary rate="+std::to_string(rate);naturalCallAndEmptyBank(rate);++interruptions;
        }
        std::cout<<"PASS FRAGMENT TRANSITIONS transitions="<<transitions<<" interruptions="<<interruptions
                 <<"; finite, fixture-bounded, exact first/restart and static-prefix continuity; no Live/listening acceptance\n";
        return 0;
    }catch(const std::exception& error){std::cerr<<"FAIL FRAGMENT TRANSITIONS "<<context<<": "<<error.what()<<'\n';return 1;}
}
} // namespace fragmentTransitionTests
