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
constexpr double sr=8000.0,bpm=120.0;
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
masher::Parameters isolated(){
    auto p=wetParams();p.shape=.45f;p.tone=.85f;p.drive=0;p.space=0;p.answer=0;p.movement=0;
    p.slowDepth=p.detailDepth=p.motifDepth=0;p.slowBeats=32;p.detailBeats=4;p.motifBeats=4;
    p.legacyFragmentRead=false;return p;
}
Stereo impulse(std::size_t count,float left=.6f,float right=.5f){
    Stereo x(count);if(count){x.l[0]=left;x.r[0]=right;}return x;
}
Stereo tone(std::size_t start,std::size_t count,double frequency=400,double rate=sr,bool identical=false){
    Stereo x(count);
    for(std::size_t i=0;i<count;++i){
        const auto t=double(start+i)/rate;
        x.l[i]=float(.18*std::sin(2*pi*frequency*t));
        x.r[i]=identical?x.l[i]:float(.16*std::sin(2*pi*frequency*t+.17));
    }
    return x;
}
Stereo signal(std::size_t start,std::size_t count,double rate=sr,bool bursts=false,bool identical=false){
    Stereo x(count);
    for(std::size_t i=0;i<count;++i){
        const auto t=double(start+i)/rate;
        const double gate=bursts?(std::fmod(t,.5)<.09?1.0:0.0):1.0;
        x.l[i]=float(gate*(.17*std::sin(2*pi*123*t)+.10*std::sin(2*pi*503*t)+.06*std::sin(2*pi*1601*t)));
        x.r[i]=identical?x.l[i]:float(gate*(.15*std::sin(2*pi*137*t+.2)+.09*std::sin(2*pi*547*t+.4)+.05*std::sin(2*pi*1693*t)));
    }
    return x;
}
double energy(const Stereo& x,std::size_t first,std::size_t last){
    const auto l=rms(x.l,first,last),r=rms(x.r,first,last);return std::sqrt((l*l+r*r)*.5);
}
double delta(const Stereo& a,const Stereo& b,std::size_t first,std::size_t last){
    check(a.l.size()==b.l.size(),"Tape comparison lengths differ");last=std::min(last,a.l.size());
    check(first<last,"Empty tape comparison window");double sum=0;
    for(auto i=first;i<last;++i){const double l=double(a.l[i])-b.l[i],r=double(a.r[i])-b.r[i];sum+=l*l+r*r;}
    return std::sqrt(sum/(2*double(last-first)));
}
double peak(const Stereo& x,std::size_t first,std::size_t last){
    double value=0;last=std::min(last,x.l.size());
    for(auto i=first;i<last;++i)value=std::max(value,std::max(std::abs(double(x.l[i])),std::abs(double(x.r[i]))));
    return value;
}
std::size_t firstAudible(const Stereo& x,double threshold=1e-8){
    for(std::size_t i=0;i<x.l.size();++i)
        if(std::max(std::abs(double(x.l[i])),std::abs(double(x.r[i])))>threshold)return i;
    return x.l.size();
}
double channelDifference(const Stereo& x,std::size_t first,std::size_t last){
    double value=0;last=std::min(last,x.l.size());
    for(auto i=first;i<last;++i)value=std::max(value,std::abs(double(x.l[i])-x.r[i]));return value;
}
double goertzel(const std::vector<float>& x,std::size_t first,std::size_t last,double frequency,double rate=sr){
    check(first<last&&last<=x.size(),"Invalid pitch analysis window");
    double mean=0;for(auto i=first;i<last;++i)mean+=x[i];mean/=double(last-first);
    const double coefficient=2*std::cos(2*pi*frequency/rate);double previous=0,previous2=0;
    for(auto i=first;i<last;++i){const double current=double(x[i])-mean+coefficient*previous-previous2;previous2=previous;previous=current;}
    return std::max(0.0,previous*previous+previous2*previous2-coefficient*previous*previous2)/std::pow(double(last-first),2);
}
void dominant(const Stereo& x,std::size_t first,std::size_t last,double wanted,const char* label){
    constexpr std::array<double,7> frequencies={250,300,350,400,450,500,550};
    double winner=0,runner=0,winningFrequency=0;
    for(auto frequency:frequencies){
        const auto power=goertzel(x.l,first,last,frequency);
        if(power>winner){runner=winner;winner=power;winningFrequency=frequency;}else runner=std::max(runner,power);
    }
    const auto margin=winner/std::max(runner,1e-30);
    std::cout<<"    pitch="<<label<<" expected_hz="<<wanted<<" dominant_hz="<<winningFrequency
             <<" spectral_margin="<<margin<<" power="<<winner<<'\n';
    check(winningFrequency==wanted&&winner>1e-7&&winner>runner*4,
          "Real tape output did not contain the expected dominant varispeed frequency");
}
struct Rig{
    masher::Engine engine{masher::Mode::TapeLoom};
    masher::Parameters p;double rate,beat=0;std::size_t block,position=0;bool first=true;
    explicit Rig(masher::Parameters params=isolated(),double sampleRate=sr,std::size_t blockSize=127,double startBeat=0)
        :p(params),rate(sampleRate),beat(startBeat),block(blockSize){engine.prepare(rate,block);engine.setParameters(p);}
    void apply(){engine.setParameters(p);}
    Stereo process(const Stereo& source,double tempo=bpm,bool playing=true,bool seek=false,
                   double anchor=std::numeric_limits<double>::quiet_NaN()){
        Stereo out=source;if(std::isfinite(anchor))beat=anchor;
        for(std::size_t offset=0;offset<out.l.size();){
            const auto count=std::min(block,out.l.size()-offset);
            masher::Context context;context.bpm=tempo;context.ppq=beat;context.playing=playing;
            context.hasPosition=true;context.discontinuity=first||(seek&&offset==0);
            engine.process(out.l.data()+offset,out.r.data()+offset,count,context);
            first=false;if(playing)beat+=double(count)*tempo/(60*rate);
            offset+=count;position+=count;
        }
        check(finite(out),"Tape emitted nonfinite PCM");return out;
    }
};

void fixedTimeAndStaticPitch(){
    for(const double rate:{8000.0,48000.0,96000.0})for(const float shape:{0.0f,1.0f}){
        auto p=isolated();p.shape=shape;
        const auto expected=(.070+.200*double(shape))*rate;
        const auto count=std::size_t(std::ceil(expected+.03*rate));
        const auto out=run(masher::Mode::TapeLoom,impulse(count),rate,bpm,127,p);
        const auto onset=firstAudible(out);
        std::cout<<"    rate="<<rate<<" shape="<<shape<<" expected_frame="<<expected<<" first_frame="<<onset<<'\n';
        check(std::abs(double(onset)-expected)<=2,"Static tape time did not match its declared 70..270ms range");
        const auto before=expected>3?std::size_t(std::floor(expected))-3:0;
        check(peak(out,0,before)<1e-10,"Tape leaked wet audio before its first memory read");
        check(peak(out,std::size_t(std::floor(expected)),count)>1e-5,"Static tape impulse is inaudible");
    }
    auto p=isolated();const auto in=tone(0,std::size_t(4*sr));
    const auto out=run(masher::Mode::TapeLoom,in,sr,bpm,127,p);
    dominant(out,std::size_t(2*sr),std::size_t(3.9*sr),400,"static_time");
}

void trueVarispeedPitch(){
    auto p=isolated();p.shape=0;Rig r(p);
    r.process(tone(r.position,std::size_t(2*sr)));
    r.p.shape=1;r.apply();
    const auto down=r.process(tone(r.position,std::size_t(2*sr)));
    dominant(down,std::size_t(.12*sr),std::size_t(.55*sr),300,"increasing_memory_time");
    dominant(down,std::size_t(1.5*sr),std::size_t(1.95*sr),400,"settled_long_time");
    r.p.shape=0;r.apply();
    const auto up=r.process(tone(r.position,std::size_t(2*sr)));
    dominant(up,std::size_t(.12*sr),std::size_t(.55*sr),500,"decreasing_memory_time");
    dominant(up,std::size_t(1.5*sr),std::size_t(1.95*sr),400,"settled_short_time");
}

void independentMotionLayers(){
    const auto in=signal(0,atBeat(32,sr,bpm));auto p=isolated();p.space=.4f;p.movement=1;
    const auto reference=run(masher::Mode::TapeLoom,in,sr,bpm,127,p);
    const auto begin=atBeat(8,sr,bpm),end=in.l.size();const auto level=energy(reference,begin,end);
    check(level>1e-5,"Tape motion fixture is silent");
    for(int layer=0;layer<3;++layer){
        auto active=p;
        if(layer==0)active.slowDepth=.8f;
        if(layer==1){active.detailDepth=.8f;active.detailBeats=1;}
        if(layer==2)active.motifDepth=.8f;
        const auto changed=run(masher::Mode::TapeLoom,in,sr,bpm,127,active);
        const auto difference=delta(reference,changed,begin,end);
        std::cout<<"    tape_layer="<<layer<<" difference_rms="<<difference<<" relative="<<difference/level<<'\n';
        check(difference>1e-5&&difference>level*.01,"A declared tape motion layer did not affect real wet PCM");
    }
    auto off=p;off.slowBeats=64;off.detailBeats=8;off.motifBeats=16;
    check(maxDiff(reference,run(masher::Mode::TapeLoom,in,sr,bpm,127,off))==0,
          "Disabled tape layers changed audio when only their cycles changed");
}

void relatedReplyWindow(){
    auto p=isolated();p.shape=.5f;p.movement=1;
    const auto in=impulse(std::size_t(2*sr));
    const auto questionOff=run(masher::Mode::TapeLoom,in,sr,bpm,127,p,8);
    const auto answerOff=run(masher::Mode::TapeLoom,in,sr,bpm,127,p,24);
    check(maxDiff(questionOff,answerOff)==0,"Reply-off tape changed identical local input only because of phrase half");
    p.answer=1;
    const auto question=run(masher::Mode::TapeLoom,in,sr,bpm,127,p,8);
    const auto answer=run(masher::Mode::TapeLoom,in,sr,bpm,127,p,24);
    check(maxDiff(questionOff,question)==0,"Tape Reply affected the first-four-bar question when other movement was off");
    const auto q=firstAudible(question),a=firstAudible(answer);
    std::cout<<"    question_onset="<<q<<" answer_onset="<<a<<" reply_difference_rms="<<delta(question,answer,0,in.l.size())<<'\n';
    check(a+std::size_t(.005*sr)<q,"Second-four-bar tape response did not bend its actual source read time earlier");
    check(delta(question,answer,0,in.l.size())>1e-4,"Tape Reply did not change actual PCM");
}

void memoryAndColourMacros(){
    const auto in=impulse(std::size_t(3*sr),.8f,.7f);auto p=isolated();p.shape=.5f;
    const auto onePass=run(masher::Mode::TapeLoom,in,sr,bpm,127,p);
    p.space=.9f;const auto memory=run(masher::Mode::TapeLoom,in,sr,bpm,127,p);
    check(energy(memory,std::size_t(sr),std::size_t(2*sr))>energy(onePass,std::size_t(sr),std::size_t(2*sr))+1e-6,
          "Tape memory feedback did not create real subsequent audio");
    const auto wide=signal(0,std::size_t(4*sr),sr,true);
    p.space=.5f;p.tone=0;p.drive=0;
    const auto dark=run(masher::Mode::TapeLoom,wide,sr,bpm,127,p);
    p.tone=1;const auto bright=run(masher::Mode::TapeLoom,wide,sr,bpm,127,p);
    check(delta(dark,bright,std::size_t(sr),wide.l.size())>1e-4,"Tape Tone did not change wet-band audio");
    auto loud=wide;for(auto& v:loud.l)v*=4;for(auto& v:loud.r)v*=4;
    p.tone=.65f;p.drive=0;const auto clean=run(masher::Mode::TapeLoom,loud,sr,bpm,127,p);
    p.drive=1;const auto colour=run(masher::Mode::TapeLoom,loud,sr,bpm,127,p);
    check(delta(clean,colour,std::size_t(sr),loud.l.size())>1e-4,"Tape Character did not alter real saturated PCM");
    p.drive=0;p.space=0;p.shape=0;const auto shortTime=run(masher::Mode::TapeLoom,wide,sr,bpm,127,p);
    p.shape=1;const auto longTime=run(masher::Mode::TapeLoom,wide,sr,bpm,127,p);
    check(delta(shortTime,longTime,std::size_t(sr),wide.l.size())>1e-3,"Tape Time did not move the source in actual PCM");
}

void boundedDecayAndInputSafety(){
    auto p=isolated();p.shape=p.tone=p.drive=p.space=p.answer=p.movement=1;
    p.slowDepth=p.detailDepth=p.motifDepth=1;
    const auto out=run(masher::Mode::TapeLoom,impulse(std::size_t(30*sr),.8f,.7f),sr,bpm,512,p);
    const auto early=energy(out,std::size_t(.02*sr),std::size_t(3*sr));
    const auto late=energy(out,std::size_t(28*sr),out.l.size());
    std::cout<<"    tape_maximum_peak="<<peak(out,0,out.l.size())<<" early_tail_rms="<<early<<" late_tail_rms="<<late<<'\n';
    check(finite(out)&&peak(out,0,out.l.size())<3,"Tape maximum-memory audio escaped the finite wet bound");
    check(early>1e-6&&late<early*.02,"Tape zero-input maximum-memory tail did not decay");
    Stereo silent(std::size_t(4*sr));
    check(peak(run(masher::Mode::TapeLoom,silent,sr,bpm,127,p),0,silent.l.size())==0,
          "Tape generated sound without input or stored memory");
    auto bad=signal(0,std::size_t(3*sr));bad.l[0]=std::numeric_limits<float>::quiet_NaN();
    bad.r[1]=std::numeric_limits<float>::infinity();bad.l[2]=-std::numeric_limits<float>::infinity();
    check(finite(run(masher::Mode::TapeLoom,bad,sr,bpm,127,p)),"Tape did not sanitize nonfinite source samples");
}

void blockBoundaryIndependence(){
    auto p=isolated();p.shape=.7f;p.space=.75f;p.answer=.8f;p.drive=.6f;p.movement=.65f;
    p.slowDepth=.5f;p.detailDepth=.4f;p.motifDepth=.5f;p.detailBeats=1;
    const auto in=signal(0,atBeat(24,sr,bpm));
    const auto reference=run(masher::Mode::TapeLoom,in,sr,bpm,32,p);
    for(const auto block:{127u,512u,1024u}){
        const auto compared=run(masher::Mode::TapeLoom,in,sr,bpm,block,p);
        const auto difference=maxDiff(reference,compared);
        std::cout<<"    tape_block="<<block<<" maxdiff="<<difference<<'\n';
        check(difference==0,"Tape audio depends on process block boundaries");
    }
}

void transportStereoAndInstances(){
    auto p=isolated();p.space=.8f;
    const auto seed=signal(0,std::size_t(2*sr));Stereo silent{std::size_t(sr)};
    Rig held(p),stopped(p);held.process(seed);stopped.process(seed);
    const auto heldBeat=held.engine.getStatus().phraseBeat,stoppedBeat=stopped.engine.getStatus().phraseBeat;
    held.p.hold=true;held.apply();
    const auto holdTail=held.process(silent,bpm,true),stopTail=stopped.process(silent,bpm,false);
    check(maxDiff(holdTail,stopTail)==0&&energy(holdTail,0,holdTail.l.size())>1e-6,
          "Tape Hold/Stop did not continue the same audio-time tail");
    check(std::abs(held.engine.getStatus().phraseBeat-heldBeat)<1e-9&&
          std::abs(stopped.engine.getStatus().phraseBeat-stoppedBeat)<1e-9,
          "Tape Hold/Stop advanced musical phase");
    auto h=p;h.hold=true;Rig unfilled(h);
    const auto ignored=unfilled.process(seed);
    check(peak(ignored,0,ignored.l.size())==0,"Held empty tape memory accepted fresh input");
    Rig dirty(p);dirty.process(seed);
    const auto sought=dirty.process(silent,bpm,true,true,0);
    check(peak(sought,0,sought.l.size())<1e-10,"Tape seek leaked memory from the previous timeline");
    dirty.process(seed);dirty.engine.reset();
    check(peak(dirty.process(silent,bpm,true,false,0),0,silent.l.size())<1e-10,"Tape reset exposed old ring samples");
    const auto replacement=tone(0,std::size_t(sr),880);
    Rig fresh(p);const auto expected=fresh.process(replacement);
    const auto actual=dirty.process(replacement,bpm,true,true,0);
    check(maxDiff(actual,expected)==0,"Tape seek did not rebuild the same memory as a fresh instance");
    auto wide=p;wide.movement=1;wide.slowDepth=.8f;
    const auto mono=signal(0,atBeat(12,sr,bpm),sr,false,true);
    const auto widened=run(masher::Mode::TapeLoom,mono,sr,bpm,127,wide);
    check(channelDifference(widened,std::size_t(sr),widened.l.size())>1e-4,
          "Tape stereo time offsets did not separate identical stereo source channels");
    auto oneSide=mono;std::fill(oneSide.r.begin(),oneSide.r.end(),0);
    const auto independent=run(masher::Mode::TapeLoom,oneSide,sr,bpm,127,wide);
    check(rms(independent.r,0,independent.r.size())<1e-10,"Tape leaked left memory into the independent right channel");
    Rig populated(p),empty(p);populated.process(seed);
    const auto untouched=empty.process(silent);
    check(peak(untouched,0,untouched.l.size())==0,"Separate tape instances shared captured audio");
}

void exactDryAndHome(){
    const auto input=signal(0,atBeat(8,sr,bpm));auto p=isolated();
    p.shape=.8f;p.space=p.movement=p.answer=1;p.slowDepth=p.detailDepth=p.motifDepth=1;
    p.mix=0;p.outputDb=0;
    check(maxDiff(input,run(masher::Mode::TapeLoom,input,sr,bpm,127,p))==0,
          "Tape time motion changed the sample-exact finite dry path");
    p=isolated();p.space=.8f;p.movement=.7f;p.slowDepth=.5f;
    Rig home(p);home.process(signal(0,std::size_t(2*sr)));
    home.p.hold=true;home.p.mix=0;home.p.outputDb=0;home.apply();home.engine.beginHome(4);
    home.process(signal(home.position,atBeat(4,sr,bpm)+3),bpm,false);
    check(!home.engine.getStatus().homeActive,"Tape Hold/Stop prevented the one-bar Home return");
    const auto finalInput=signal(home.position,512);const auto finalOutput=home.process(finalInput,bpm,false);
    check(maxDiff(finalInput,finalOutput)==0,"Tape Home did not finish at sample-exact dry");
    check(home.engine.getParameters().hold,"Tape Home released Hold instead of retaining the user's setting");
}
} // namespace

int main(){
    const std::vector<std::pair<const char*,std::function<void()>>> tests={
        {"tape-fixed-time-onset-and-static-pitch",fixedTimeAndStaticPitch},
        {"tape-real-varispeed-down-up",trueVarispeedPitch},
        {"tape-three-depths-and-cycle-isolation",independentMotionLayers},
        {"tape-related-second-half-response",relatedReplyWindow},
        {"tape-memory-time-tone-colour-pcm",memoryAndColourMacros},
        {"tape-bounded-decay-silent-nonfinite",boundedDecayAndInputSafety},
        {"tape-block-boundary-independence",blockBoundaryIndependence},
        {"tape-transport-stereo-instance-isolation",transportStereoAndInstances},
        {"tape-exact-dry-and-home",exactDryAndHome}};
    int failed=0;
    for(const auto& test:tests)try{test.second();std::cout<<"PASS "<<test.first<<'\n';}
    catch(const std::exception& exception){++failed;std::cerr<<"FAIL "<<test.first<<": "<<exception.what()<<'\n';}
    std::cout<<"TAPE DSP "<<tests.size()-failed<<'/'<<tests.size()
             <<"; original mathematical PCM only, no device/Live/listening acceptance\n";
    return failed?1:0;
}
