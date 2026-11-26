#include "dsp_test_support.h"
#include <functional>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

using namespace masher_test;
namespace {
constexpr double sr = 8000.0, bpm = 120.0;
constexpr std::size_t framesPerBeat = 4000;
const masher::Mode modes[] = {masher::Mode::SampleMorph, masher::Mode::SynthCurrent,
                              masher::Mode::FragmentDialogue};

void check(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }
const char* modeName(masher::Mode mode) {
    return mode == masher::Mode::SampleMorph ? "sample" :
           mode == masher::Mode::SynthCurrent ? "current" : "fragment";
}
// Original deterministic wide-band source. Each 1/16-note cell at this tempo
// contains an integer number of every carrier cycle. Window-energy changes
// therefore reveal modulation, rather than unrelated carrier-phase changes.
Stereo signal(std::size_t offset, std::size_t count) {
    Stereo x(count);
    for (std::size_t i = 0; i < count; ++i) {
        const double t = double(offset + i) / sr;
        x.l[i] = float(.14 * std::sin(2*pi*80*t) + .09 * std::sin(2*pi*320*t) +
                       .07 * std::sin(2*pi*1120*t) + .05 * std::sin(2*pi*2320*t));
        x.r[i] = float(.12 * std::sin(2*pi*80*t+.2) + .08 * std::sin(2*pi*320*t+.4) +
                       .06 * std::sin(2*pi*1120*t+.3) + .04 * std::sin(2*pi*2320*t+.1));
    }
    return x;
}
masher::Parameters isolated(float depth = .9f, double cycle = 4.0, float reply = 0.0f) {
    auto p = wetParams();
    p.shape = .45f; p.tone = .35f; p.drive = .12f; p.space = 0;
    p.slowDepth = p.detailDepth = p.movement = 0;
    p.answer = reply; p.motifDepth = depth; p.motifBeats = cycle;
    p.legacyFragmentRead = false;
    return p;
}
double difference(const Stereo& a, const Stereo& b, std::size_t first, std::size_t last) {
    check(a.l.size() == b.l.size(), "Cannot compare unequal PCM lengths");
    last = std::min(last, a.l.size()); check(first < last, "Empty PCM comparison");
    double sum = 0;
    for (auto i = first; i < last; ++i) {
        const double l = double(a.l[i])-b.l[i], r = double(a.r[i])-b.r[i];
        sum += l*l+r*r;
    }
    return std::sqrt(sum / (2*double(last-first)));
}
double stereoRms(const Stereo& x, std::size_t first, std::size_t last) {
    const auto l = rms(x.l, first, last), r = rms(x.r, first, last);
    return std::sqrt((l*l+r*r)*.5);
}
double vectorRms(const std::vector<double>& x) {
    double sum = 0; for (auto v : x) sum += v*v;
    return std::sqrt(sum / double(x.size()));
}
double relativeVectorError(const std::vector<double>& a, const std::vector<double>& b) {
    check(a.size() == b.size() && !a.empty(), "Bad window trace size");
    std::vector<double> d(a.size());
    for (std::size_t i=0;i<a.size();++i) d[i] = a[i]-b[i];
    return vectorRms(d) / std::max(1e-12, vectorRms(a));
}
double coefficientOfVariation(const std::vector<double>& x) {
    const double mean = std::accumulate(x.begin(),x.end(),0.0) / double(x.size());
    double sum = 0; for (auto v : x) sum += (v-mean)*(v-mean);
    return std::sqrt(sum/double(x.size()))/std::max(1e-12,std::abs(mean));
}
std::vector<double> cellEnergy(const Stereo& x, double startBeat, double cycle) {
    std::vector<double> result;
    for (int slot=0;slot<16;++slot) {
        const double a = startBeat + cycle*slot/16.0;
        result.push_back(stereoRms(x,atBeat(a,sr,bpm),atBeat(a+cycle/16.0,sr,bpm)));
    }
    return result;
}
// Central pulse windows exclude the preceding slot's 12 ms smoothing tail.
// These are actual active-minus-disabled PCM measurements, not Status values.
double pulseDifference(const Stereo& active, const Stereo& disabled, double bar, int slot) {
    const double first = bar + .25*(double(slot)+.22);
    const double last = bar + .25*(double(slot)+.58);
    return difference(active,disabled,atBeat(first,sr,bpm),atBeat(last,sr,bpm));
}

void audibleAllModes() {
    const auto in = signal(0,32*framesPerBeat);
    for (auto mode : modes) {
        auto p=isolated(0,4,.8f);
        const auto off=run(mode,in,sr,bpm,127,p);
        p.motifDepth=.9f;
        const auto on=run(mode,in,sr,bpm,127,p);
        const auto a=16*framesPerBeat,b=32*framesPerBeat;
        const double d=difference(on,off,a,b), reference=stereoRms(off,a,b);
        std::cout << "    " << modeName(mode) << " wet_reference_rms=" << reference
                  << " motif_difference_rms=" << d << " relative=" << d/std::max(reference,1e-12) << '\n';
        check(finite(off)&&finite(on)&&reference>1e-5, "Motif fixture did not produce finite audible source wet PCM");
        check(d>1e-5 && d/reference>.02, "Nonzero motif depth did not materially change a mode's wet PCM");
    }
}
void disabledDepthIsolation() {
    const auto in=signal(0,32*framesPerBeat);
    for (auto mode:modes) {
        const auto reference=run(mode,in,sr,bpm,127,isolated(0,4,.8f));
        for (double cycle:{8.0,16.0}) {
            const auto changed=run(mode,in,sr,bpm,127,isolated(0,cycle,.8f));
            check(maxDiff(reference,changed)==0.0, "Motif cycle changed PCM while its depth was zero");
        }
        std::cout << "    " << modeName(mode) << " depth0_4_8_16beats_pcm_exact=true\n";
    }
}
void realCycleEnergy() {
    // SynthCurrent is intentionally used here: its stable carriers permit an
    // independent audio-energy period measurement without grain-read jitter.
    const auto in=signal(0,64*framesPerBeat);
    std::vector<Stereo> outputs;
    for (double cycle:{4.0,8.0,16.0}) {
        auto out=run(masher::Mode::SynthCurrent,in,sr,bpm,127,isolated(.9f,cycle,0));
        const auto one=cellEnergy(out,16,cycle),two=cellEnergy(out,16+cycle,cycle);
        const double repeatError=relativeVectorError(one,two),contrast=coefficientOfVariation(one);
        std::cout << "    cycle_beats=" << cycle << " audio_repeat_relative_deviation=" << repeatError
                  << " cell_energy_cv=" << contrast << '\n';
        check(finite(out)&&repeatError<.02, "PCM cell-energy pattern did not repeat at the selected motif cycle");
        check(contrast>.03, "Selected motif cycle had no material rhythmic PCM-energy contrast");
        outputs.push_back(std::move(out));
    }
    for (std::size_t i=0;i<outputs.size();++i) for (std::size_t j=i+1;j<outputs.size();++j)
        check(difference(outputs[i],outputs[j],16*framesPerBeat,48*framesPerBeat)>1e-4,
              "Distinct motif cycles produced indistinguishable PCM timing");
}
void motherAndReplyAudio() {
    const auto in=signal(0,32*framesPerBeat);
    const auto call=run(masher::Mode::SynthCurrent,in,sr,bpm,127,isolated(.9f,4,0));
    const auto callOff=run(masher::Mode::SynthCurrent,in,sr,bpm,127,isolated(0,4,0));
    const auto reply=run(masher::Mode::SynthCurrent,in,sr,bpm,127,isolated(.9f,4,1));
    const auto replyOff=run(masher::Mode::SynthCurrent,in,sr,bpm,127,isolated(0,4,1));
    check(difference(call,reply,4*framesPerBeat,16*framesPerBeat)==0,
          "Reply changed the motif's first four-bar mother phrase");
    // The documented fixed rotation moves mother slot 6 into answer slot 14.
    // Mother 14 is empty; answer 6 receives mother 14 (empty). Reply's smooth
    // 4-bar envelope is strongest around beat 24, so use that answer bar.
    const double mother6=pulseDifference(call,callOff,8,6);
    const double mother14=pulseDifference(call,callOff,8,14);
    const double zeroReply6=pulseDifference(call,callOff,24,6);
    const double zeroReply14=pulseDifference(call,callOff,24,14);
    const double answer6=pulseDifference(reply,replyOff,24,6);
    const double answer14=pulseDifference(reply,replyOff,24,14);
    std::cout << "    mother_slot6=" << mother6 << " mother_slot14=" << mother14
              << " reply0_slot6=" << zeroReply6 << " reply0_slot14=" << zeroReply14
              << " reply1_slot6=" << answer6 << " reply1_slot14=" << answer14 << '\n';
    check(mother6>1e-4 && mother14<mother6*.15,
          "Mother PCM did not contain the documented sparse slot 6/14 relationship");
    check(std::abs(zeroReply6-mother6)<mother6*.03 &&
          std::abs(zeroReply14-mother14)<mother6*.03,
          "Reply=0 failed to preserve the mother PCM motif into the answer half");
    check(answer14>mother6*.25 && answer14>mother14*4+1e-5 && answer6<mother6*.60,
          "Reply PCM did not demonstrate the mother's fixed slot-6-to-slot-14 transformation");
}
void blocks() {
    const auto in=signal(0,32*framesPerBeat);
    for (auto mode:modes) {
        auto p=isolated(.9f,8,.85f);p.slowDepth=.3f;p.detailDepth=.2f;p.movement=.65f;
        const auto reference=run(mode,in,sr,bpm,32,p);
        for (std::size_t block:{127u,512u,1024u}) {
            const auto other=run(mode,in,sr,bpm,block,p);
            const double d=maxDiff(reference,other);
            std::cout << "    " << modeName(mode) << " block=" << block << " maxdiff=" << d << '\n';
            check(d==0.0, "Motif PCM depends on block size");
        }
    }
}
struct Rig {
    masher::Engine engine;
    masher::Parameters p;
    std::size_t position=0;
    double ppq=0;
    explicit Rig(masher::Mode mode):engine(mode),p(isolated(.9f,4,0)) {
        engine.prepare(sr,127);engine.setParameters(p);
    }
    Stereo render(std::size_t count,bool playing=true,bool seek=false) {
        auto out=signal(position,count);
        for (std::size_t offset=0;offset<count;) {
            const auto n=std::min<std::size_t>(127,count-offset);
            masher::Context ctx;ctx.bpm=bpm;ctx.ppq=ppq;ctx.playing=playing;
            ctx.discontinuity=(position==0||seek)&&offset==0;
            engine.process(out.l.data()+offset,out.r.data()+offset,n,ctx);
            if(playing)ppq+=double(n)/framesPerBeat;
            position+=n;offset+=n;
        }
        check(finite(out),"Motif transport emitted nonfinite PCM");return out;
    }
};
void frozenAndSeek() {
    for (auto mode:modes) {
        for(bool useHold:{false,true}) {
            Rig r(mode);r.render(18*framesPerBeat+548);
            r.p.hold=useHold;r.engine.setParameters(r.p);
            r.render(2*framesPerBeat,!useHold?false:true);
            const auto before=r.engine.getStatus();
            const auto frozen=r.render(4*framesPerBeat,!useHold?false:true);
            const auto after=r.engine.getStatus();
            check(std::abs(before.phraseBeat-after.phraseBeat)<1e-10 &&
                  std::abs(before.motifPhase-after.motifPhase)<1e-10,
                  "Hold/stop advanced motif musical phase");
            check(std::abs(before.motifValue-after.motifValue)<1e-5,
                  "Frozen motif failed to settle to a stable value");
            if(mode==masher::Mode::SynthCurrent) {
                const double cv=coefficientOfVariation(cellEnergy(frozen,0,4));
                std::cout << "    current " << (useHold?"Hold":"Stop") << " frozen_pcm_energy_cv=" << cv << '\n';
                check(cv<.003,"Hold/stop froze the status but left rhythmic motif movement in steady PCM");
            }
        }
        Rig r(mode);r.render(18*framesPerBeat+548);
        r.ppq=9.137;const auto sought=r.render(framesPerBeat/4,true,true);
        const auto status=r.engine.getStatus();const double expected=9.387;
        check(std::abs(status.phraseBeat-expected)<1e-8 &&
              std::abs(status.motifPhase-std::fmod(expected,4.0)/4.0)<1e-8,
              "Seek failed to reanchor motif to the new musical position");
        if(mode==masher::Mode::FragmentDialogue)
            check(!status.hasCapturedAudio&&stereoRms(sought,0,sought.l.size())==0,
                  "Fragment motif leaked a stale call after seek");
    }
    Rig moving(masher::Mode::SynthCurrent);moving.render(8*framesPerBeat);
    const auto live=moving.render(4*framesPerBeat);
    check(coefficientOfVariation(cellEnergy(live,0,4))>.03,
          "Frozen-PCM fixture was uninformative: playing motif did not move");
}
void audioSafetyAndHome() {
    const auto in=signal(0,32*framesPerBeat);
    for(auto mode:modes) {
        auto p=isolated(1,16,1);
        Stereo silence(in.l.size());const auto silent=run(mode,silence,sr,bpm,127,p);
        check(finite(silent)&&stereoRms(silent,0,silent.l.size())==0,"Motif generated audio from silent input");
        auto bad=in;bad.l[2]=std::numeric_limits<float>::quiet_NaN();
        bad.r[7]=std::numeric_limits<float>::infinity();
        check(finite(run(mode,bad,sr,bpm,127,p)),"Motif failed to sanitize nonfinite input");
        p.mix=0;p.outputDb=0;
        check(maxDiff(in,run(mode,in,sr,bpm,127,p))==0,"Motif broke sample-exact finite dry bypass");
        Rig r(mode);r.render(18*framesPerBeat);
        r.p.hold=true;r.p.mix=0;r.p.outputDb=0;r.engine.setParameters(r.p);r.engine.beginHome(4);
        r.render(4*framesPerBeat+3,false);
        check(!r.engine.getStatus().homeActive,"Motif/Hold/stop prevented Home completion");
        const auto start=r.position;const auto dry=r.render(512,false);
        check(maxDiff(dry,signal(start,512))==0,"Active motif prevented Home's sample-exact dry endpoint");
    }
}
} // namespace
int main() {
    const std::vector<std::pair<const char*,std::function<void()>>> tests={
        {"motif-three-mode-pcm-depth",audibleAllModes},
        {"motif-zero-depth-cycle-isolation",disabledDepthIsolation},
        {"motif-real-pcm-cycle-energy",realCycleEnergy},
        {"motif-mother-to-reply-pcm-transform",motherAndReplyAudio},
        {"motif-block-size-invariance",blocks},
        {"motif-hold-stop-seek-pcm",frozenAndSeek},
        {"motif-silence-nonfinite-dry-home",audioSafetyAndHome}};
    int failed=0;
    for(const auto& test:tests)try{test.second();std::cout<<"PASS "<<test.first<<'\n';}
    catch(const std::exception& e){++failed;std::cerr<<"FAIL "<<test.first<<": "<<e.what()<<'\n';}
    std::cout<<"MOTIF DSP "<<tests.size()-failed<<'/'<<tests.size()
             <<"; original PCM/numeric regression only, no listening/Live acceptance\n";
    return failed?1:0;
}
