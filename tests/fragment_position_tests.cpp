#include "dsp_test_support.h"
#include <array>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#include "fragment_lfo_probe.h"
#include "family_modulation_probe.h"
#include "fragment_transition_tests.h"
#include "fragment_shape_transition_tests.h"
#include "dsp_performance_probe.h"

using namespace masher_test;
namespace {
constexpr double sr=8000.0,bpm=120.0;
constexpr std::size_t framesPerBeat=4000,callFrames=16*framesPerBeat;
constexpr std::array<double,4> frequencies={137,311,587,997};
constexpr std::array<double,4> replacementFrequencies={179,359,719,1439};
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
masher::Parameters parameters(bool legacy=false) {
    auto p=wetParams();p.mix=1;p.outputDb=0;p.shape=1;p.tone=.85f;
    p.drive=p.space=p.movement=p.answer=p.slowDepth=p.detailDepth=0;
    p.motifDepth=0;p.legacyFragmentRead=legacy;p.fragmentStepBeats=.25;
    return p;
}
Stereo continuousCall(const std::array<double,4>& tones=frequencies) {
    Stereo x(32*framesPerBeat);
    for(std::size_t i=0;i<callFrames;++i) {
        const auto bar=std::min<std::size_t>(3,i/(4*framesPerBeat));
        const double phase=2*pi*tones[bar]*double(i)/sr;
        // Both channels are strictly nonzero throughout the call: exactly one
        // detected Segment, including transitions between the four source bars.
        x.l[i]=float(.20+.08*std::sin(phase));
        x.r[i]=float(.18+.07*std::sin(phase+.3));
    }
    return x;
}
Stereo sparseCall() {
    Stereo x(32*framesPerBeat);
    std::vector<std::size_t> starts={0,4*framesPerBeat,8*framesPerBeat,12*framesPerBeat,
                                   callFrames-24};
    for(std::size_t hit=0;hit<starts.size();++hit)for(std::size_t i=0;i<24;++i) {
        const double window=std::sin(pi*(double(i)+.5)/24.0);
        const double carrier=std::sin(2*pi*(220+73*hit)*double(i)/sr);
        x.l[starts[hit]+i]=float(window*(.18+.07*carrier));
        x.r[starts[hit]+i]=float(window*(.15+.06*carrier));
    }
    return x;
}
double deltaRms(const Stereo& a,const Stereo& b,std::size_t first,std::size_t last) {
    check(a.l.size()==b.l.size()&&first<last&&last<=a.l.size(),"Bad PCM comparison window");
    double sum=0;
    for(auto i=first;i<last;++i) {
        const double l=double(a.l[i])-b.l[i],r=double(a.r[i])-b.r[i];
        sum+=l*l+r*r;
    }
    return std::sqrt(sum/(2*double(last-first)));
}
double spectralPower(const std::vector<float>& x,std::size_t first,std::size_t last,double frequency) {
    check(first<last&&last<=x.size(),"Bad spectral comparison window");
    double mean=0;for(auto i=first;i<last;++i)mean+=x[i];mean/=double(last-first);
    const double coefficient=2*std::cos(2*pi*frequency/sr);
    double a=0,b=0;
    for(auto i=first;i<last;++i) {
        const double sample=double(x[i])-mean;
        const double next=sample+coefficient*a-b;b=a;a=next;
    }
    return std::max(0.0,a*a+b*b-coefficient*a*b);
}
void frequencyAt(const Stereo& x,double absoluteBeat,const std::array<double,4>& tones,
                 std::size_t expected,const char* label) {
    // Ignore trigger/filter onset and the final gate fade. 90 ms provides clear
    // separation of these four tones while remaining inside a 1/16-note gate.
    const auto first=atBeat(absoluteBeat,sr,bpm)+160;
    const auto last=atBeat(absoluteBeat,sr,bpm)+880;
    std::array<double,4> powers{};
    for(std::size_t i=0;i<4;++i)powers[i]=spectralPower(x.l,first,last,tones[i]);
    std::size_t winner=0;double runnerUp=0;
    for(std::size_t i=1;i<4;++i)if(powers[i]>powers[winner])winner=i;
    for(std::size_t i=0;i<4;++i)if(i!=expected)runnerUp=std::max(runnerUp,powers[i]);
    const double margin=powers[expected]/std::max(runnerUp,1e-12);
    std::cout<<"    "<<label<<" answer_beat="<<absoluteBeat<<" expected_hz="<<tones[expected]
             <<" dominant_hz="<<tones[winner]<<" spectral_margin="<<margin<<'\n';
    check(winner==expected&&powers[expected]>1e-5&&margin>4,
          "Answer PCM did not contain the expected source-bar frequency");
}
Stereo feed(masher::Engine& e,const Stereo& in,double startBeat=0,bool playing=true,
            bool discontinuity=false,std::size_t block=127) {
    Stereo out=in;
    for(std::size_t offset=0;offset<out.l.size();) {
        const auto n=std::min(block,out.l.size()-offset);
        masher::Context context;context.bpm=bpm;context.playing=playing;
        context.ppq=startBeat+(playing?double(offset)/framesPerBeat:0.0);
        context.discontinuity=discontinuity&&offset==0;
        e.process(out.l.data()+offset,out.r.data()+offset,n,context);offset+=n;
    }
    check(finite(out),"Positioned fragment emitted nonfinite PCM");return out;
}
Stereo slice(const Stereo& in,std::size_t first,std::size_t count) {
    check(first+count<=in.l.size(),"Slice outside fixture");Stereo result(count);
    std::copy_n(in.l.begin()+first,count,result.l.begin());
    std::copy_n(in.r.begin()+first,count,result.r.begin());return result;
}
void allFourSourceBars() {
    const auto in=continuousCall();
    const auto legacy=run(masher::Mode::FragmentDialogue,in,sr,bpm,127,parameters(true));
    const auto fresh=run(masher::Mode::FragmentDialogue,in,sr,bpm,127,parameters(false));
    check(finite(legacy)&&finite(fresh),"Source-position fixture produced nonfinite PCM");
    for(std::size_t bar=0;bar<4;++bar) {
        const double beat=16+4*double(bar);
        frequencyAt(legacy,beat,frequencies,0,"legacy");
        frequencyAt(fresh,beat,frequencies,bar,"positioned");
    }
    check(deltaRms(legacy,fresh,callFrames,32*framesPerBeat)>1e-3,
          "Positioned mode failed to change the continuous-call source selection");
}
void readMotionControls() {
    const auto in=continuousCall();
    for(const std::string control:{"Motion","Long Depth","Detail Depth"}) {
        for(bool legacy:{true,false}) {
            auto a=parameters(legacy),b=a;
            a.slowBeats=b.slowBeats=32;a.detailBeats=b.detailBeats=4;
            if(control=="Motion") {a.slowDepth=b.slowDepth=1;b.movement=1;}
            else if(control=="Long Depth") {a.movement=b.movement=1;b.slowDepth=1;}
            else b.detailDepth=1;
            const auto zero=run(masher::Mode::FragmentDialogue,in,sr,bpm,127,a);
            const auto one=run(masher::Mode::FragmentDialogue,in,sr,bpm,127,b);
            const double d=deltaRms(zero,one,callFrames,32*framesPerBeat);
            const double reference=rms(zero.l,callFrames,32*framesPerBeat);
            std::cout<<"    control="<<control<<" legacy="<<legacy<<" answer_pcm_delta_rms="<<d<<'\n';
            if(legacy)check(maxDiff(zero,one)==0,"Legacy read mode changed its historical continuous-segment behavior");
            else check(reference>1e-5&&d>1e-4&&d/reference>.01,
                       "Positioned read control did not materially change continuous-call PCM");
        }
    }
}
void shortHitsAndEdges() {
    const auto in=sparseCall();
    for(double grid:{.25,.5,1.0}) {
        auto p=parameters(true);p.answer=.8f;p.shape=.45f;p.fragmentStepBeats=grid;
        const auto legacy=run(masher::Mode::FragmentDialogue,in,sr,bpm,127,p);
        p.legacyFragmentRead=false;
        const auto fresh=run(masher::Mode::FragmentDialogue,in,sr,bpm,127,p);
        std::cout<<"    sparse_3ms grid="<<grid<<" legacy_positioned_maxdiff="<<maxDiff(legacy,fresh)<<'\n';
        check(finite(fresh)&&rms(fresh.l,callFrames,32*framesPerBeat)>1e-6,
              "Sparse-hit positioned fixture did not answer");
        check(maxDiff(legacy,fresh)==0,"Positioned read cut into a short hit instead of preserving its source head");
    }
    const auto continuous=continuousCall();
    auto p=parameters(false);p.fragmentStepBeats=1;p.slowDepth=1;p.movement=1;p.slowBeats=64;
    const auto right=run(masher::Mode::FragmentDialogue,continuous,sr,bpm,127,p);
    // At beat 31 a positive drift requests a source start beyond the last full
    // 1-beat gate. It must clamp back and still read the final source frequency.
    frequencyAt(right,31,frequencies,3,"right_edge_clamp");
    check(rms(right.l,atBeat(31.90,sr,bpm),atBeat(31.99,sr,bpm))>1e-5,
          "Clamping the final gate prematurely truncated a continuous source segment");
    p.slowBeats=20;
    const auto left=run(masher::Mode::FragmentDialogue,continuous,sr,bpm,127,p);
    frequencyAt(left,16,frequencies,0,"left_edge_clamp");
    for(std::size_t block:{32u,512u,1024u}) {
        const auto other=run(masher::Mode::FragmentDialogue,continuous,sr,bpm,block,p);
        check(maxDiff(left,other)==0,"Positioned read cache depends on process block size");
    }
}
void transportCacheAndHome() {
    const auto in=continuousCall();const std::size_t prefix=callFrames+400;
    const auto before=slice(in,0,prefix);const auto next=slice(in,prefix,512);
    for(bool useHold:{false,true}) {
        auto p=parameters(false);
        masher::Engine immediate(masher::Mode::FragmentDialogue),paused(masher::Mode::FragmentDialogue);
        immediate.prepare(sr,127);paused.prepare(sr,127);immediate.setParameters(p);paused.setParameters(p);
        feed(immediate,before,0,true,true);feed(paused,before,0,true,true);
        const auto reference=feed(immediate,next,16.1,true,false);
        p.hold=useHold;paused.setParameters(p);
        const auto frozenPhase=paused.getStatus().phraseBeat;
        const auto stopped=feed(paused,Stereo(4096),16.1,useHold,false);
        check(std::abs(paused.getStatus().phraseBeat-frozenPhase)<1e-9&&
              rms(stopped.l,0,stopped.l.size())==0,
              "Stop/Hold advanced cached fragments or emitted a new trigger");
        p.hold=false;paused.setParameters(p);
        const auto resumed=feed(paused,next,16.1+(useHold?4096.0/framesPerBeat:0),true,false);
        check(maxDiff(reference,resumed)==0,"Stop/Hold damaged the cached source position on resume");
    }
    auto p=parameters(false);
    masher::Engine reused(masher::Mode::FragmentDialogue);reused.prepare(sr,127);reused.setParameters(p);
    feed(reused,in,0,true,true);
    const auto replacement=continuousCall(replacementFrequencies);
    const auto sought=feed(reused,replacement,0,true,true);
    const auto expected=run(masher::Mode::FragmentDialogue,replacement,sr,bpm,127,p);
    check(maxDiff(sought,expected)==0,"Seek retained an old source-position cache or call bank");
    for(std::size_t bar=0;bar<4;++bar)frequencyAt(sought,16+4*double(bar),replacementFrequencies,bar,"seek_replacement");
    reused.reset();
    const auto afterReset=feed(reused,Stereo(512),20,true,true);
    check(!reused.getStatus().hasCapturedAudio&&rms(afterReset.l,0,afterReset.l.size())==0,
          "Reset leaked a cached positioned fragment from the prior call");

    // Changing the internal compatibility mode within a selected slot must
    // invalidate its old source start, rather than waiting for a later slot.
    p=parameters(true);masher::Engine changed(masher::Mode::FragmentDialogue);
    changed.prepare(sr,127);changed.setParameters(p);
    constexpr std::size_t switchPoint=20*framesPerBeat+80;
    feed(changed,slice(in,0,switchPoint),0,true,true);
    p.legacyFragmentRead=false;changed.setParameters(p);
    const auto switched=feed(changed,Stereo(1000),20.02,true,false);
    frequencyAt(switched,0,frequencies,1,"mid_slot_mode_switch");

    p=parameters(false);masher::Engine home(masher::Mode::FragmentDialogue);
    home.prepare(sr,127);home.setParameters(p);feed(home,before,0,true,true);
    p.hold=true;p.mix=0;p.outputDb=0;home.setParameters(p);home.beginHome(4);
    Stereo dry(4*framesPerBeat+3);
    for(std::size_t i=0;i<dry.l.size();++i){dry.l[i]=float(.1+.03*std::sin(2*pi*83*i/sr));dry.r[i]=-.8f*dry.l[i];}
    feed(home,dry,16.1,false,false);
    check(!home.getStatus().homeActive&&home.getStatus().hasCapturedAudio,
          "Home failed to finish or cleared a positioned call bank under Hold/Stop");
    Stereo finalDry(512);for(std::size_t i=0;i<512;++i){finalDry.l[i]=.15f;finalDry.r[i]=-.12f;}
    check(maxDiff(finalDry,feed(home,finalDry,16.1,false,false))==0,
          "Positioned fragment Home did not reach its exact dry endpoint");
}
} // namespace
#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) {
#else
int main(int argc,char** argv) {
#endif
    if(argc!=1) {
        try {
#if defined(_WIN32)
            if(argc==2&&std::wstring(argv[1])==L"--transition-regression")return fragmentTransitionTests::run();
            if(argc==2&&std::wstring(argv[1])==L"--shape-transition-regression")return fragmentShapeTransitionTests::run();
            if(argc==3&&std::wstring(argv[1])==L"--dsp-performance-probe")return dspPerformanceProbe::run(std::filesystem::path(argv[2]));
            if(argc==3&&std::wstring(argv[1])==L"--lfo-probe")return fragment_lfo_probe::run(std::filesystem::path(argv[2]));
            if(argc==3&&std::wstring(argv[1])==L"--family-lfo-probe")return familyModulationProbe::run(std::filesystem::path(argv[2]).string());
#else
            if(argc==2&&std::string(argv[1])=="--transition-regression")return fragmentTransitionTests::run();
            if(argc==2&&std::string(argv[1])=="--shape-transition-regression")return fragmentShapeTransitionTests::run();
            if(argc==3&&std::string(argv[1])=="--dsp-performance-probe")return dspPerformanceProbe::run(std::filesystem::path(argv[2]));
            if(argc==3&&std::string(argv[1])=="--lfo-probe")return fragment_lfo_probe::run(std::filesystem::path(argv[2]));
            if(argc==3&&std::string(argv[1])=="--family-lfo-probe")return familyModulationProbe::run(argv[2]);
#endif
            std::cerr<<"Usage: fragment_position_tests [--lfo-probe <new absolute F: directory>]\n";return 2;
        } catch(const std::exception& error) {
            std::cerr<<"FRAGMENT LFO PROBE failed: "<<error.what()<<'\n';return 1;
        }
    }
    const std::vector<std::pair<const char*,std::function<void()>>> tests={
        {"continuous-four-bar-source-position",allFourSourceBars},
        {"positioned-motion-long-detail-pcm",readMotionControls},
        {"positioned-short-hit-and-gate-edges",shortHitsAndEdges},
        {"positioned-stop-hold-seek-cache-home",transportCacheAndHome}};
    int failed=0;
    for(const auto& test:tests)try{test.second();std::cout<<"PASS "<<test.first<<'\n';}
    catch(const std::exception& exception){++failed;std::cerr<<"FAIL "<<test.first<<": "<<exception.what()<<'\n';}
    std::cout<<"FRAGMENT POSITION "<<tests.size()-failed<<'/'<<tests.size()
             <<"; original source-coded PCM, no Live/listening/device acceptance\n";
    return failed?1:0;
}
