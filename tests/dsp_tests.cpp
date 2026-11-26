#include "dsp_test_support.h"
#include <cstring>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
using namespace masher_test;

static void require(bool ok,const std::string& what) { if(!ok)throw std::runtime_error(what); }
static const std::vector<masher::Mode> modes={masher::Mode::SampleMorph,masher::Mode::SynthCurrent,masher::Mode::FragmentDialogue};
static const char* modeName(masher::Mode m) {
    switch(m) { case masher::Mode::SampleMorph:return "sample";case masher::Mode::SynthCurrent:return "synth";default:return "fragment"; }
}
static void dryExact() {
    struct Row{double sr,bpm;std::size_t block;};
    const Row rows[]={{44100,80,32},{44100,140,127},{48000,100,512},{96000,140,1024},{96000,100,32}};
    for(auto m:modes)for(auto row:rows) {
        Stereo input=fixture("synth",row.sr,row.bpm,.5);auto p=wetParams();p.mix=0;p.outputDb=0;
        auto out=run(m,input,row.sr,row.bpm,row.block,p);
        require(std::memcmp(input.l.data(),out.l.data(),input.l.size()*sizeof(float))==0,std::string(modeName(m))+" dry left bit equality");
        require(std::memcmp(input.r.data(),out.r.data(),input.r.size()*sizeof(float))==0,std::string(modeName(m))+" dry right bit equality");
    }
}
static void silenceAndNan() {
    for(auto m:modes) {
        const double sr=48000,bpm=100;Stereo input(atBeat(2,sr,bpm));auto p=wetParams();
        auto out=run(m,input,sr,bpm,127,p);
        require(finite(out),std::string(modeName(m))+" zero input non-finite");
        require(rms(out.l,0,out.l.size())<1e-8 && rms(out.r,0,out.r.size())<1e-8,std::string(modeName(m))+" silent input produced output");
        input.l[100]=std::numeric_limits<float>::quiet_NaN();input.r[101]=std::numeric_limits<float>::infinity();
        out=run(m,input,sr,bpm,127,p);
        require(finite(out),std::string(modeName(m))+" non-finite input poisoned DSP output/state");
    }
}
static void stereoIndependent() {
    for(auto m:modes) {
        auto input=fixture(m==masher::Mode::FragmentDialogue?"dialogue":"bass",44100,140,8);
        std::fill(input.r.begin(),input.r.end(),0.f);auto p=wetParams();auto out=run(m,input,44100,140,127,p);
        require(finite(out),std::string(modeName(m))+" non-finite stereo");
        require(rms(out.r,0,out.r.size())<1e-7,std::string(modeName(m))+" unexpected left-to-right bleed with space=0");
    }
}
static void sampleTail() {
    const double sr=48000,bpm=100;auto p=wetParams();auto input=fixture("bass",sr,bpm,8);
    auto output=run(masher::Mode::SampleMorph,input,sr,bpm,127,p);
    auto a=static_cast<std::size_t>(.5*sr), b=static_cast<std::size_t>(2.5*sr);
    require(rms(input.l,a,b)<1e-9,"fixture unexpectedly not silent");
    const auto tail=rms(output.l,a,b);std::cout<<"    sample_tail_rms="<<tail<<'\n';
    require(tail>1e-6,"SampleMorph has no wet tail after short source ends");
}
static void sampleFreezeResume() {
    constexpr double sr=48000,bpm=100;constexpr std::size_t block=127;
    masher::Engine a(masher::Mode::SampleMorph), b(masher::Mode::SampleMorph);
    a.prepare(sr,block);b.prepare(sr,block);auto p=wetParams();a.setParameters(p);b.setParameters(p);
    const auto feed=fixture("bass",sr,bpm,1.0); std::size_t cursor=0;
    while(cursor<feed.l.size()) {
        auto n=std::min(block,feed.l.size()-cursor);std::vector<float> al(feed.l.begin()+cursor,feed.l.begin()+cursor+n), ar(feed.r.begin()+cursor,feed.r.begin()+cursor+n),bl=al,br=ar;
        masher::Context c;c.bpm=bpm;c.ppq=double(cursor)*bpm/(60.0*sr);c.discontinuity=cursor==0;
        a.process(al.data(),ar.data(),n,c);b.process(bl.data(),br.data(),n,c);cursor+=n;
    }
    require(a.getStatus().hasCapturedAudio && b.getStatus().hasCapturedAudio,"sample not captured before hold");
    p.hold=true;a.setParameters(p);b.setParameters(p);double frozenDiff=0;double frozenEnergy=0;
    for(std::size_t k=0;k<static_cast<std::size_t>(sr);k+=block) {
        auto n=std::min(block,static_cast<std::size_t>(sr)-k);std::vector<float> al(n,0),ar(n,0),bl(n),br(n);
        for(std::size_t i=0;i<n;++i)bl[i]=br[i]=float(.2*std::sin(2*pi*330*double(k+i)/sr));
        masher::Context c;c.bpm=bpm;c.ppq=double(cursor+k)*bpm/(60.0*sr);
        a.process(al.data(),ar.data(),n,c);b.process(bl.data(),br.data(),n,c);
        for(std::size_t i=0;i<n;++i){frozenDiff=std::max(frozenDiff,std::abs(double(al[i])-bl[i]));frozenEnergy+=double(al[i])*al[i];}
    }
    require(frozenEnergy>1e-8,"frozen capture produced no audio");
    require(frozenDiff<1e-6,"new input contaminated frozen capture");
    // A release must permit the new source to alter history; it is not an explicit retrigger API.
    p.hold=false;a.setParameters(p);b.setParameters(p);double resumedDiff=0;cursor+=static_cast<std::size_t>(sr);
    for(std::size_t k=0;k<static_cast<std::size_t>(sr*3);k+=block) {
        auto n=std::min(block,static_cast<std::size_t>(sr*3)-k);std::vector<float> al(n,0),ar(n,0),bl(n),br(n);
        for(std::size_t i=0;i<n;++i)bl[i]=br[i]=float(.2*std::sin(2*pi*330*double(k+i)/sr));
        masher::Context c;c.bpm=bpm;c.ppq=double(cursor+k)*bpm/(60.0*sr);
        a.process(al.data(),ar.data(),n,c);b.process(bl.data(),br.data(),n,c);
        if(k>static_cast<std::size_t>(sr*2))for(std::size_t i=0;i<n;++i)resumedDiff=std::max(resumedDiff,std::abs(double(al[i])-bl[i]));
    }
    std::cout<<"    frozen_diff="<<frozenDiff<<" resumed_diff="<<resumedDiff<<'\n';
    require(resumedDiff>1e-5,"released capture did not respond to new source");
}
static void fragmentCausality() {
    const double sr=48000,bpm=140;auto input=fixture("dialogue",sr,bpm,32);auto p=wetParams();
    auto output=run(masher::Mode::FragmentDialogue,input,sr,bpm,127,p);
    auto split=atBeat(16,sr,bpm),end=atBeat(32,sr,bpm);
    require(rms(input.l,split,end)<1e-9,"fixture answer interval must be silent");
    const double energy=rms(output.l,split,end);std::cout<<"    answer_rms="<<energy<<'\n';
    require(energy>1e-6,"FragmentDialogue produced no answer to its call");
    Stereo noCall(input.l.size());auto silence=run(masher::Mode::FragmentDialogue,noCall,sr,bpm,127,p);
    require(rms(silence.l,split,end)<1e-8,"empty call produced an answer");
    Stereo modified=input;for(std::size_t i=0;i<split;++i){modified.l[i]=-input.l[i];modified.r[i]=-input.r[i];}
    auto modifiedOutput=run(masher::Mode::FragmentDialogue,modified,sr,bpm,127,p);
    double diff=0;for(std::size_t i=split;i<end;++i)diff=std::max(diff,std::abs(double(output.l[i])-modifiedOutput.l[i]));
    std::cout<<"    answer_changed_when_call_changed="<<diff<<'\n';
    require(diff>1e-6,"answer did not respond to changed call audio");
    Stereo afterSeek(atBeat(4,sr,bpm));auto sought=run(masher::Mode::FragmentDialogue,afterSeek,sr,bpm,127,p,16,true);
    require(rms(sought.l,0,sought.l.size())<1e-8 && rms(sought.r,0,sought.r.size())<1e-8,"seek into answer without call emitted wet audio");
}
static void synthMovement() {
    const double sr=44100,bpm=140;auto input=fixture("synth",sr,bpm,16);auto p=wetParams();
    p.detailDepth=0;p.slowDepth=0;auto staticOut=run(masher::Mode::SynthCurrent,input,sr,bpm,512,p);
    p.slowDepth=.7f;auto moved=run(masher::Mode::SynthCurrent,input,sr,bpm,512,p);
    require(finite(moved),"SynthCurrent non-finite");double diff=maxDiff(staticOut,moved);
    std::cout<<"    synth_motion_maxdiff="<<diff<<'\n';require(diff>1e-5,"slow curve did not measurably change synth audio");
}
static void blockEquivalence() {
    const double sr=48000,bpm=100;auto p=wetParams();
    for(auto m:modes) {
        const char* kind=m==masher::Mode::SampleMorph?"bass":m==masher::Mode::SynthCurrent?"synth":"dialogue";
        auto input=fixture(kind,sr,bpm,32);auto a=run(m,input,sr,bpm,32,p);
        require(finite(a),std::string(modeName(m))+" reference is non-finite");
        for(auto block:{std::size_t(127),std::size_t(512),std::size_t(1024)}) {
            auto b=run(m,input,sr,bpm,block,p);require(finite(b),std::string(modeName(m))+" non-finite at block size");
            auto diff=maxDiff(a,b);std::cout<<"    "<<modeName(m)<<" block="<<block<<" maxdiff="<<diff<<'\n';
            require(diff<=1e-5,std::string(modeName(m))+" depends on block partition");
        }
    }
}
int main() {
    const std::vector<std::pair<const char*,std::function<void()>>> cases={
        {"dry-bit-exact",dryExact},{"silence-and-nan-guard",silenceAndNan},{"stereo-independent",stereoIndependent},
        {"sample-capture-tail",sampleTail},{"sample-freeze-resume",sampleFreezeResume},{"fragment-answer-causality-seek",fragmentCausality},
        {"synth-slow-curve",synthMovement},{"timeline-block-equivalence",blockEquivalence}};
    int failed=0;for(const auto& t:cases)try{t.second();std::cout<<"PASS "<<t.first<<'\n';}
    catch(const std::exception& e){++failed;std::cerr<<"FAIL "<<t.first<<": "<<e.what()<<'\n';}
    std::cout<<"Result: "<<(cases.size()-failed)<<'/'<<cases.size()<<"; audio/listening/VST host acceptance separate\n";
    return failed?1:0;
}
