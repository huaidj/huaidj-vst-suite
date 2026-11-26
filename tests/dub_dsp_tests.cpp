#include "dsp_test_support.h"
#include <array>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace masher_test;
namespace {
constexpr double sr = 8000.0, bpm = 120.0;
void check(bool ok,const char* why) { if(!ok)throw std::runtime_error(why); }
masher::Parameters isolated() {
    auto p=wetParams();
    p.shape=.5f;p.tone=.65f;p.drive=0;p.space=0;p.answer=0;p.movement=0;
    p.slowDepth=p.detailDepth=p.motifDepth=0;
    p.slowBeats=32;p.detailBeats=4;p.motifBeats=4;
    p.legacyFragmentRead=false;return p;
}
Stereo impulse(std::size_t frames,float left=.5f,float right=.4f) {
    Stereo x(frames);if(frames){x.l[0]=left;x.r[0]=right;}return x;
}
Stereo signal(std::size_t start,std::size_t count,double rate=sr,bool bursts=false) {
    Stereo x(count);
    for(std::size_t i=0;i<count;++i) {
        const double t=double(start+i)/rate;
        const double gate=bursts?(std::fmod(t,.5)<.09?1.0:0.0):1.0;
        x.l[i]=float(gate*(.17*std::sin(2*pi*123*t)+.10*std::sin(2*pi*503*t)+.06*std::sin(2*pi*1601*t)));
        x.r[i]=float(gate*(.15*std::sin(2*pi*137*t+.2)+.09*std::sin(2*pi*547*t+.4)+.05*std::sin(2*pi*1693*t+.1)));
    }
    return x;
}
double energy(const Stereo& x,std::size_t first,std::size_t last) {
    const auto a=rms(x.l,first,last),b=rms(x.r,first,last);return std::sqrt((a*a+b*b)*.5);
}
double delta(const Stereo& a,const Stereo& b,std::size_t first,std::size_t last) {
    check(a.l.size()==b.l.size(),"Unequal PCM lengths");last=std::min(last,a.l.size());
    check(first<last,"Empty PCM comparison");double sum=0;
    for(auto i=first;i<last;++i){const auto l=double(a.l[i])-b.l[i],r=double(a.r[i])-b.r[i];sum+=l*l+r*r;}
    return std::sqrt(sum/(2*double(last-first)));
}
double peak(const Stereo& x,std::size_t first,std::size_t last) {
    double p=0;last=std::min(last,x.l.size());
    for(auto i=first;i<last;++i)p=std::max(p,std::max(std::abs(double(x.l[i])),std::abs(double(x.r[i]))));
    return p;
}
std::size_t firstAudible(const Stereo& x,double threshold=1e-8) {
    for(std::size_t i=0;i<x.l.size();++i)
        if(std::max(std::abs(double(x.l[i])),std::abs(double(x.r[i])))>threshold)return i;
    return x.l.size();
}
Stereo slice(const Stereo& x,std::size_t start,std::size_t count) {
    Stereo part(count);std::copy_n(x.l.data()+start,count,part.l.data());
    std::copy_n(x.r.data()+start,count,part.r.data());return part;
}
struct Rig {
    masher::Engine engine{masher::Mode::DubRelay};
    masher::Parameters p;
    double rate,beat=0;
    std::size_t block,position=0;
    bool first=true;
    explicit Rig(masher::Parameters params=isolated(),double sampleRate=sr,
                 std::size_t blockSize=127,double startBeat=0)
        :p(params),rate(sampleRate),beat(startBeat),block(blockSize) {
        engine.prepare(rate,block);engine.setParameters(p);
    }
    void apply(){engine.setParameters(p);}
    Stereo process(const Stereo& source,double tempo=bpm,bool playing=true,
                   bool seek=false,double anchor=std::numeric_limits<double>::quiet_NaN()) {
        Stereo out=source;if(std::isfinite(anchor))beat=anchor;
        for(std::size_t pos=0;pos<out.l.size();) {
            const auto n=std::min(block,out.l.size()-pos);
            masher::Context c;c.bpm=tempo;c.ppq=beat;c.playing=playing;c.hasPosition=true;
            c.discontinuity=first||(seek&&pos==0);
            engine.process(out.l.data()+pos,out.r.data()+pos,n,c);
            first=false;if(playing)beat+=double(n)*tempo/(60*rate);
            position+=n;pos+=n;
        }
        check(finite(out),"Dub processing emitted nonfinite PCM");return out;
    }
};

void tapsAtSupportedRates() {
    struct Case{double rate,tempo;};
    for(const auto test:std::array<Case,3>{{{8000,120},{16000,140},{96000,20}}}) {
        for(const float shape:{0.0f,1.0f}) {
            auto p=isolated();p.shape=shape;
            const double tap=shape==0?0.75:1.5;
            const double expected=tap*60.0*test.rate/test.tempo;
            const auto frames=std::size_t(std::ceil(expected+test.rate*.03));
            const auto out=run(masher::Mode::DubRelay,impulse(frames),test.rate,test.tempo,127,p);
            const auto onset=firstAudible(out);
            std::cout<<"    rate="<<test.rate<<" bpm="<<test.tempo<<" tap_beats="<<tap
                     <<" expected_frame="<<expected<<" first_frame="<<onset<<'\n';
            check(finite(out)&&std::abs(double(onset)-expected)<=2.0,
                  "Stable-tempo tap onset is not at its declared musical delay");
            const auto before=expected>3?std::size_t(std::floor(expected))-3:0;
            check(peak(out,0,before)<1e-10,"Dub leaked wet PCM before its first musical tap");
            check(peak(out,std::size_t(std::floor(expected)),frames)>1e-5,"Declared tap is inaudible");
        }
    }
}

void macroAudioEffects() {
    const auto length=std::size_t(3*sr);
    const auto in=impulse(length,.8f,.7f);
    auto p=isolated();p.shape=0;
    const auto near=run(masher::Mode::DubRelay,in,sr,bpm,127,p);
    p.shape=1;const auto far=run(masher::Mode::DubRelay,in,sr,bpm,127,p);
    const auto atNear=atBeat(.75,sr,bpm),atFar=atBeat(1.5,sr,bpm),window=std::size_t(sr*.03);
    check(peak(near,atNear,atNear+window)>1e-4&&peak(far,atNear,atNear+window)<1e-10,
          "Echo Spread did not move the one-pass signal between near/far taps");
    check(peak(far,atFar,atFar+window)>1e-4,"Far spread endpoint has no far echo");
    p.shape=.5f;p.space=0;
    const auto noFeedback=run(masher::Mode::DubRelay,in,sr,bpm,127,p);
    p.space=.9f;const auto feedback=run(masher::Mode::DubRelay,in,sr,bpm,127,p);
    const auto late=atBeat(2.25,sr,bpm);
    check(energy(feedback,late,late+window)>energy(noFeedback,late,late+window)+1e-5,
          "Feedback did not create subsequent repeats");
    const auto wide=signal(0,std::size_t(4*sr),sr,true);
    p.space=.5f;p.tone=0;p.drive=0;
    const auto dark=run(masher::Mode::DubRelay,wide,sr,bpm,127,p);
    p.tone=1;const auto bright=run(masher::Mode::DubRelay,wide,sr,bpm,127,p);
    check(delta(dark,bright,std::size_t(sr),wide.l.size())>1e-4,"Echo Tone has no real PCM effect");
    auto loud=wide;for(auto& v:loud.l)v*=4;for(auto& v:loud.r)v*=4;
    p.tone=.65f;p.drive=0;const auto clean=run(masher::Mode::DubRelay,loud,sr,bpm,127,p);
    p.drive=1;const auto driven=run(masher::Mode::DubRelay,loud,sr,bpm,127,p);
    check(delta(clean,driven,std::size_t(sr),loud.l.size())>1e-4,"Echo Character has no real PCM effect");
}

void duckAndFourBarThrow() {
    auto p=isolated();p.shape=.5f;p.space=.8f;p.answer=1;
    Rig released(p),occupied(p);
    const auto seed=signal(0,std::size_t(2*sr),sr,true);
    released.process(seed);occupied.process(seed);
    released.p.hold=occupied.p.hold=true;released.apply();occupied.apply();
    Stereo silent{std::size_t(sr)};auto monitored=signal(0,std::size_t(sr));
    for(auto& v:monitored.l)v*=2;for(auto& v:monitored.r)v*=2;
    const auto freeTail=released.process(silent),duckedTail=occupied.process(monitored);
    const auto a=std::size_t(sr*.20),b=std::size_t(sr*.85);
    const auto freeRms=energy(freeTail,a,b),duckRms=energy(duckedTail,a,b);
    std::cout<<"    released_tail_rms="<<freeRms<<" occupied_tail_rms="<<duckRms<<'\n';
    check(freeRms>1e-5&&duckRms<freeRms*.85,
          "Input sidechain did not duck an otherwise identical held echo memory");

    p.answer=0;p.space=.7f;
    const auto hit=impulse(std::size_t(4*sr),.6f,.5f);
    const auto question0=run(masher::Mode::DubRelay,hit,sr,bpm,127,p,8);
    const auto answer0=run(masher::Mode::DubRelay,hit,sr,bpm,127,p,24);
    check(maxDiff(question0,answer0)==0,"Reply-off changed identical local audio merely because of phrase half");
    p.answer=1;
    const auto question=run(masher::Mode::DubRelay,hit,sr,bpm,127,p,8);
    const auto answer=run(masher::Mode::DubRelay,hit,sr,bpm,127,p,24);
    const auto q=energy(question,std::size_t(sr),std::size_t(3*sr));
    const auto r=energy(answer,std::size_t(sr),std::size_t(3*sr));
    std::cout<<"    question_tail_rms="<<q<<" answer_tail_rms="<<r<<'\n';
    check(q>1e-6&&r>q*1.05,"Reply did not make the second-four-bar throw audible in real PCM");
}

void threeMotionLayers() {
    const auto in=signal(0,atBeat(32,sr,bpm));
    auto base=isolated();base.space=.65f;base.movement=1;base.tone=.45f;
    const auto reference=run(masher::Mode::DubRelay,in,sr,bpm,127,base);
    const auto first=atBeat(8,sr,bpm),last=in.l.size();const auto level=energy(reference,first,last);
    check(level>1e-5,"Dub motion fixture is silent");
    for(int layer=0;layer<3;++layer) {
        auto active=base;
        if(layer==0)active.slowDepth=.8f;
        if(layer==1){active.detailDepth=.8f;active.detailBeats=1;}
        if(layer==2)active.motifDepth=.8f;
        const auto result=run(masher::Mode::DubRelay,in,sr,bpm,127,active);
        const auto difference=delta(reference,result,first,last);
        std::cout<<"    layer="<<layer<<" wet_rms="<<level<<" difference_rms="<<difference
                 <<" relative="<<difference/level<<'\n';
        check(difference>1e-5&&difference/level>.01,"A declared Dub motion layer does not materially affect real wet PCM");
    }
}

void boundedDecaySilenceAndNonfinite() {
    auto p=isolated();p.space=p.shape=p.drive=p.tone=p.answer=p.movement=1;
    p.slowDepth=p.detailDepth=p.motifDepth=1;
    const auto out=run(masher::Mode::DubRelay,impulse(std::size_t(30*sr),.8f,.7f),sr,bpm,512,p);
    const auto early=energy(out,std::size_t(sr*.3),std::size_t(3*sr));
    const auto late=energy(out,std::size_t(28*sr),out.l.size());
    std::cout<<"    maximum_feedback_peak="<<peak(out,0,out.l.size())
             <<" early_tail_rms="<<early<<" late_tail_rms="<<late<<'\n';
    check(finite(out)&&peak(out,0,out.l.size())<3.0,"Maximum feedback escaped its declared finite wet bound");
    check(early>1e-6&&late<early*.02,"Zero-input maximum-feedback tail failed to decay instead of sustaining itself");
    Stereo silence(std::size_t(4*sr));
    const auto zero=run(masher::Mode::DubRelay,silence,sr,bpm,127,p);
    check(peak(zero,0,zero.l.size())==0,"Dub generated audio without source or stored history");
    auto bad=signal(0,std::size_t(3*sr));
    bad.l[0]=std::numeric_limits<float>::quiet_NaN();bad.r[1]=std::numeric_limits<float>::infinity();
    bad.l[2]=-std::numeric_limits<float>::infinity();
    check(finite(run(masher::Mode::DubRelay,bad,sr,bpm,127,p)),"Dub did not sanitize nonfinite source samples");
}

void blockSizeAndTempoRetime() {
    auto p=isolated();p.space=.75f;p.answer=.8f;p.drive=.6f;p.shape=.8f;p.movement=.65f;
    p.slowDepth=.5f;p.detailDepth=.25f;p.motifDepth=.45f;
    const auto in=signal(0,atBeat(32,sr,bpm),sr,true);
    const auto reference=run(masher::Mode::DubRelay,in,sr,bpm,32,p);
    for(const auto block:{127u,512u,1024u}) {
        const auto candidate=run(masher::Mode::DubRelay,in,sr,bpm,block,p);
        const auto difference=maxDiff(reference,candidate);
        std::cout<<"    block="<<block<<" maxdiff="<<difference<<'\n';
        check(difference==0,"Dub processing changed with host block boundaries");
    }
    for(const float spread:{0.0f,1.0f}) {
        auto fixed=isolated();fixed.shape=spread;Rig r(fixed);
        r.process(Stereo(std::size_t(2*sr)),120);
        r.process(Stereo(std::size_t(3*sr)),100); // Allow the deliberate bounded retime glide to settle.
        const double target=(spread==0?.75:1.5)*60*sr/100;
        const auto candidate=r.process(impulse(std::size_t(target+sr*.03)),100);
        const auto onset=firstAudible(candidate);
        std::cout<<"    retimed_bpm=100 shape="<<spread<<" expected_frame="<<target<<" first_frame="<<onset<<'\n';
        check(std::abs(double(onset)-target)<=3,"Tempo retime failed to settle at the new musical tap");
    }
}

void holdStopSeekAndClear() {
    auto p=isolated();p.space=.7f;
    Rig heldTone(p),heldZero(p);
    const auto seed=signal(0,std::size_t(sr*.25),sr,true);
    heldTone.process(seed);heldZero.process(seed);
    heldTone.p.hold=heldZero.p.hold=true;heldTone.apply();heldZero.apply();
    const auto phase=heldTone.engine.getStatus().phraseBeat;
    const auto tone=heldTone.process(signal(0,std::size_t(sr*1.75)));
    const auto zero=heldZero.process(Stereo(std::size_t(sr*1.75)));
    check(maxDiff(tone,zero)==0,"Hold admitted new source into an otherwise identical delay memory");
    check(energy(zero,0,zero.l.size())>1e-6,"Hold froze or erased the echo tail instead of letting it continue");
    check(heldTone.engine.getStatus().phraseBeat==phase,"Hold advanced Dub musical phase");
    Rig stopped(p);stopped.process(seed);const auto stoppedPhase=stopped.engine.getStatus().phraseBeat;
    const auto stopTail=stopped.process(Stereo(std::size_t(2*sr)),bpm,false);
    check(energy(stopTail,0,stopTail.l.size())>1e-6,"Transport stop incorrectly silenced the stored audio tail");
    check(stopped.engine.getStatus().phraseBeat==stoppedPhase,"Transport stop advanced Dub musical phase");
    const auto afterSeek=stopped.process(Stereo(std::size_t(2*sr)),bpm,true,true,17.5);
    check(peak(afterSeek,0,afterSeek.l.size())==0,"Seek leaked audio from the previous timeline");
    Rig cleared(p);cleared.process(seed);cleared.engine.reset();
    const auto afterClear=cleared.process(Stereo(std::size_t(2*sr)));
    check(peak(afterClear,0,afterClear.l.size())==0,"Reset exposed stale delay memory");
}

void stereoAndInstanceIsolation() {
    auto p=isolated();p.shape=1;p.movement=0;
    const auto in=impulse(std::size_t(2*sr),.5f,0);
    const auto same=run(masher::Mode::DubRelay,in,sr,bpm,127,p);
    check(rms(same.r,0,same.r.size())==0&&rms(same.l,0,same.l.size())>1e-5,
          "Zero stereo cross leaked a one-sided source");
    p.movement=1;const auto crossed=run(masher::Mode::DubRelay,in,sr,bpm,127,p);
    check(rms(crossed.l,0,crossed.l.size())==0&&rms(crossed.r,0,crossed.r.size())>1e-5,
          "Full far-tap stereo cross failed to exchange the source side");
    p.shape=.65f;p.space=.65f;p.movement=.4f;
    const auto reference=run(masher::Mode::DubRelay,in,sr,bpm,127,p);
    Rig voice(p),other(p);Stereo interleaved(in.l.size());
    for(std::size_t pos=0;pos<in.l.size();) {
        const auto n=std::min(std::size_t(127),in.l.size()-pos);
        const auto part=voice.process(slice(in,pos,n));
        const auto silent=other.process(Stereo(n));
        check(peak(silent,0,n)==0,"A second instance acquired the first instance's echo memory");
        std::copy(part.l.begin(),part.l.end(),interleaved.l.begin()+pos);
        std::copy(part.r.begin(),part.r.end(),interleaved.r.begin()+pos);pos+=n;
    }
    check(maxDiff(reference,interleaved)==0,"Interleaving another instance altered Dub PCM");
}

void dryAndHomeEndpoint() {
    auto p=isolated();p.space=.9f;p.answer=.8f;p.movement=.7f;
    p.slowDepth=.4f;p.detailDepth=.25f;p.motifDepth=.6f;
    const auto input=signal(0,std::size_t(3*sr));
    p.mix=0;p.outputDb=0;
    check(maxDiff(input,run(masher::Mode::DubRelay,input,sr,bpm,127,p))==0,
          "Dub broke finite sample-exact dry bypass");
    p.mix=.7f;p.outputDb=-6;Rig home(p);home.process(input);
    home.p.hold=true;home.p.mix=0;home.p.outputDb=0;home.apply();home.engine.beginHome(4);
    const auto during=home.process(signal(0,1),bpm,false);
    check(home.engine.getStatus().homeActive&&finite(during),"Dub Home did not start while Hold/transport were stopped");
    home.process(signal(1,std::size_t(2*sr)+3),bpm,false);
    check(!home.engine.getStatus().homeActive,"Dub Home did not finish its declared bar duration");
    const auto finalInput=signal(0,512);const auto finalOutput=home.process(finalInput,bpm,false);
    check(maxDiff(finalInput,finalOutput)==0,"Dub Home did not reach a sample-exact dry endpoint");
    check(home.engine.getParameters().hold,"Home unexpectedly released Dub Hold");
}
} // namespace

int main() {
    const std::vector<std::pair<const char*,std::function<void()>>> tests={
        {"dub-musical-tap-onsets-and-rates",tapsAtSupportedRates},
        {"dub-shape-feedback-tone-character-pcm",macroAudioEffects},
        {"dub-input-duck-and-four-bar-throw",duckAndFourBarThrow},
        {"dub-three-motion-layers-pcm",threeMotionLayers},
        {"dub-bounded-decay-silence-nonfinite",boundedDecaySilenceAndNonfinite},
        {"dub-block-equivalence-and-tempo-retime",blockSizeAndTempoRetime},
        {"dub-hold-stop-seek-reset",holdStopSeekAndClear},
        {"dub-stereo-and-instance-isolation",stereoAndInstanceIsolation},
        {"dub-exact-dry-and-home",dryAndHomeEndpoint}};
    int failed=0;
    for(const auto& test:tests)try{test.second();std::cout<<"PASS "<<test.first<<'\n';}
    catch(const std::exception& exception){++failed;std::cerr<<"FAIL "<<test.first<<": "<<exception.what()<<'\n';}
    std::cout<<"DUB DSP "<<tests.size()-failed<<'/'<<tests.size()
             <<"; original mathematical PCM only, no device/Live/listening acceptance\n";
    return failed?1:0;
}
