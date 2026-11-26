#include "dsp_test_support.h"
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace masher_test;
static void check(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
static Stereo sparse(double sr,double bpm,double ms=3) {
    Stereo input(atBeat(32,sr,bpm));const std::size_t len=std::size_t(std::round(sr*ms/1000.0));
    for(int bar=0;bar<4;++bar){auto start=atBeat(bar*4,sr,bpm);for(std::size_t i=0;i<len;++i){auto pos=start+i;double env=std::sin(pi*double(i)/len);double x=.5*env*std::sin(2*pi*(220+55*bar)*double(i)/sr);input.l[pos]=float(x);input.r[pos]=float(x*.8);}}
    return input;
}
static Stereo steady(double sr,double bpm){Stereo x(atBeat(32,sr,bpm));for(auto i=std::size_t(0);i<atBeat(16,sr,bpm);++i){double t=double(i)/sr;x.l[i]=float(.25*std::sin(2*pi*110*t)+.1*std::sin(2*pi*220*t));x.r[i]=.8f*x.l[i];}return x;}
static std::string mask(const Stereo& x,double sr,double bpm){std::string m;for(int i=0;i<64;++i){auto a=atBeat(16+i*.25,sr,bpm),b=atBeat(16+(i+1)*.25,sr,bpm);m+=rms(x.l,a,b)>1e-6?'1':'0';}return m;}
static double peak(const std::vector<float>& x,std::size_t a,std::size_t b){double p=0;b=std::min(b,x.size());for(;a<b;++a)p=std::max(p,std::abs(double(x[a])));return p;}
static void movement(){auto in=fixture("bass",48000,140,32);auto p=wetParams();p.movement=0;auto a=run(masher::Mode::SampleMorph,in,48000,140,127,p);p.movement=1;auto b=run(masher::Mode::SampleMorph,in,48000,140,127,p);auto d=maxDiff(a,b);std::cout<<"    sample movement maxdiff="<<d<<'\n';check(finite(a)&&finite(b)&&d>1e-6,"SampleMorph movement did not change audio");}
static void rhythm(){auto in=steady(48000,140);auto p=wetParams();std::string masks[3];const double steps[]={.25,.5,1.};for(int i=0;i<3;++i){p.fragmentStepBeats=steps[i];auto x=run(masher::Mode::FragmentDialogue,in,48000,140,127,p);check(finite(x),"fragment nonfinite");masks[i]=mask(x,48000,140);std::cout<<"    step="<<steps[i]<<" mask="<<masks[i]<<'\n';}check(masks[0]!=masks[1]&&masks[1]!=masks[2]&&masks[0]!=masks[2],"Fragment step sizes did not change note slots");}
static void sparseReply(){constexpr double sr=48000,bpm=140;masher::Parameters p;auto a=atBeat(16,sr,bpm),b=atBeat(32,sr,bpm);for(const auto label:{"dialogue","3ms"}){auto in=std::string(label)=="3ms"?sparse(sr,bpm):fixture("dialogue",sr,bpm,32);auto out=run(masher::Mode::FragmentDialogue,in,sr,bpm,127,p);auto r=rms(out.l,a,b),pk=peak(out.l,a,b);std::cout<<"    sparse="<<label<<" call_rms="<<rms(in.l,0,a)<<" answer_rms="<<r<<" answer_both_rms="<<std::sqrt((r*r+std::pow(rms(out.r,a,b),2))/2)<<" peak="<<pk<<'\n';check(finite(out)&&r>1e-6&&pk>1e-5,"default sparse answer missing");}}
static void lowBpm96(){constexpr double sr=96000,bpm=20;auto in=sparse(sr,bpm);masher::Parameters p;auto out=run(masher::Mode::FragmentDialogue,in,sr,bpm,1024,p);auto a=atBeat(16,sr,bpm),b=atBeat(32,sr,bpm);auto r=rms(out.l,a,b),pk=peak(out.l,a,b);std::cout<<"    20bpm 96k call_samples="<<a<<" answer_rms="<<r<<" answer_both_rms="<<std::sqrt((r*r+std::pow(rms(out.r,a,b),2))/2)<<" peak="<<pk<<'\n';check(a==4608000,"wrong four-bar length");check(finite(out)&&r>1e-6&&pk>1e-5,"20BPM complete call did not produce answer");}
static void outputGain(){constexpr double sr=48000,bpm=140;masher::Engine e(masher::Mode::SynthCurrent);e.prepare(sr,512);auto p=wetParams();p.mix=1;p.outputDb=0;e.setParameters(p);float prev=0,prev2=0;std::size_t n=0;bool found=false;masher::Context c;c.bpm=bpm;
    for(;n<48000;++n){float l=float(.2*std::sin(2*pi*55*double(n)/sr)),r=l;c.ppq=double(n)*bpm/(60*sr);c.discontinuity=n==0;e.process(&l,&r,1,c);if(n>2000 && std::abs(l)>.03 && std::abs(l-prev)<1e-4){prev2=prev;prev=l;found=true;++n;break;}prev2=prev;prev=l;}
    check(found,"could not find nonzero stable output at control change");p.outputDb=-12;e.setParameters(p);float l=float(.2*std::sin(2*pi*55*double(n)/sr)),r=l;c.ppq=double(n)*bpm/(60*sr);c.discontinuity=false;e.process(&l,&r,1,c);
    double actual=std::abs(double(l)-prev), direct=std::abs(double(prev)*(1-std::pow(10.,-12./20.))), bound=std::abs(double(prev)-prev2)*3+std::abs(double(prev))*.1;
    std::cout<<"    output_dB boundary_delta="<<actual<<" old_direct_estimate="<<direct<<" bound="<<bound<<'\n';check(actual<bound && actual<direct*.2,"output gain switched abruptly");}
static void transport(){
    constexpr double sr=48000,bpm=140;constexpr std::size_t block=127;auto in=steady(sr,bpm);auto params=wetParams();params.space=0;
    masher::Engine e(masher::Mode::FragmentDialogue);e.prepare(sr,block);e.setParameters(params);const auto captureEnd=atBeat(16,sr,bpm)+block;
    std::size_t pos=0;while(pos<captureEnd){auto n=std::min(block,captureEnd-pos);std::vector<float> l(in.l.begin()+pos,in.l.begin()+pos+n),r(in.r.begin()+pos,in.r.begin()+pos+n);masher::Context c;c.bpm=bpm;c.ppq=double(pos)*bpm/(60*sr);c.discontinuity=pos==0;e.process(l.data(),r.data(),n,c);pos+=n;}
    check(e.getStatus().hasCapturedAudio,"call not captured before stop");const auto frozen=e.getStatus().phraseBeat;std::vector<float> l(4096,0),r(4096,0);masher::Context c;c.bpm=bpm;c.ppq=double(pos)*bpm/(60*sr);c.playing=false;
    e.process(l.data(),r.data(),l.size(),c);auto stopped=e.getStatus();check(std::abs(stopped.phraseBeat-frozen)<1e-9,"stop advanced phrase phase");check(rms(l,0,l.size())<1e-7 && rms(r,0,r.size())<1e-7,"stop leaked fragments with zero tail");
    c.playing=true;std::fill(l.begin(),l.end(),0.f);std::fill(r.begin(),r.end(),0.f);e.process(l.data(),r.data(),l.size(),c);check(e.getStatus().hasCapturedAudio,"resume lost complete call");
    c.ppq=20;c.discontinuity=true;std::fill(l.begin(),l.end(),0.f);std::fill(r.begin(),r.end(),0.f);e.process(l.data(),r.data(),l.size(),c);auto sought=e.getStatus();
    std::cout<<"    stopped_phase="<<frozen<<" seek_wet_rms="<<rms(l,0,l.size())<<'\n';check(!sought.hasCapturedAudio && rms(l,0,l.size())<1e-8,"seek leaked previous call");
}
int main(int argc,char**argv){const bool sparseOnly=argc==2 && std::string(argv[1])=="--sparse-only";const bool transportOnly=argc==2 && std::string(argv[1])=="--transport-only";std::vector<std::pair<const char*,std::function<void()>>> ts={{"sample-movement",movement},{"fragment-step-pattern",rhythm},{"fragment-sparse-default",sparseReply},{"fragment-20bpm-96k",lowBpm96},{"output-smoothing",outputGain},{"stop-resume-seek",transport}};int bad=0;int ran=0;for(const auto&t:ts) {if(sparseOnly && std::string(t.first)!="fragment-sparse-default")continue;if(transportOnly && std::string(t.first)!="stop-resume-seek")continue;++ran;try{t.second();std::cout<<"PASS "<<t.first<<'\n';}catch(const std::exception&e){++bad;std::cerr<<"FAIL "<<t.first<<": "<<e.what()<<'\n';}}std::cout<<"REGRESSIONS "<<(ran-bad)<<'/'<<ran<<"; numeric only, no listening or VST host\n";return bad?1:0;}
