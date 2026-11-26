#pragma once
#include "../Source/MasherDsp.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace masher_test {
constexpr double pi = 3.14159265358979323846;
struct Stereo { std::vector<float> l, r; explicit Stereo(std::size_t n=0):l(n,0.f),r(n,0.f) {} };
inline std::size_t atBeat(double beat, double sr, double bpm) {
    return static_cast<std::size_t>(std::llround(beat * sr * 60.0 / bpm));
}
// Every sound below is generated from simple math. No copyrighted recordings or live input.
inline Stereo fixture(const char* kind, double sr, double bpm, double beats=32.0) {
    Stereo out(atBeat(beats,sr,bpm));
    for (std::size_t i=0;i<out.l.size();++i) {
        double sec = static_cast<double>(i) / sr;
        double beat = sec*bpm/60.0;
        double left=0.0,right=0.0;
        switch (kind[0]) {
        case 'b': { // 0.32s short bass sample
            if(sec < .32) {
                double env=std::min(1.0,sec/.01)*std::exp(-sec*3.5);
                left=.38*env*(std::sin(2*pi*55*sec)+.2*std::sin(2*pi*110*sec));
                right=.34*env*(std::sin(2*pi*55*sec+.08)+.2*std::sin(2*pi*110*sec));
            }
            break;
        }
        case 's': // continuous synthesizer-like waveform
            left=.20*(std::sin(2*pi*55*sec)+.25*std::sin(2*pi*110*sec));
            right=.17*(std::sin(2*pi*55*sec+.2)+.20*std::sin(2*pi*165*sec));
            break;
        case 'd': { // four labelled, band-separated call bursts in first four bars
            int group=static_cast<int>(beat/4.0); double local=beat-group*4.0;
            if(group<4 && local<.70) {
                double freq=110.0+55.0*group;
                double env=std::sin(pi*std::min(1.0,local/.70));
                left=.32*env*std::sin(2*pi*freq*sec);
                right=.25*env*std::sin(2*pi*freq*sec+.1);
            }
            break;
        }
        case 'p': { // percussive filtered clicks with pitch-coded decay
            double local=std::fmod(beat,.5); if(local<.10) {
                double e=std::exp(-local*40.0); left=.35*e*std::sin(2*pi*240*sec);
                right=.28*e*std::sin(2*pi*280*sec);
            } break;
        }
        default: break;
        }
        out.l[i]=static_cast<float>(left);out.r[i]=static_cast<float>(right);
    }
    return out;
}
inline masher::Parameters wetParams() {
    masher::Parameters p; p.mix=1.f;p.outputDb=0.f;p.shape=.5f;p.tone=.58f;
    p.drive=.2f;p.space=0.f;p.answer=.8f;p.movement=.5f;
    // Original regression fixtures exercise the legacy two-layer path.
    // Motif-specific tests explicitly enable the new independent layer.
    p.slowDepth=.35f;p.detailDepth=.15f;p.motifDepth=0.0f;
    p.legacyFragmentRead=true;p.seed=1101;return p;
}
// Position follows exact absolute sample count; slicing deliberately includes short final blocks.
inline Stereo run(masher::Mode mode, const Stereo& in, double sr,double bpm,
                  std::size_t block,masher::Parameters params,double startBeat=0.0,
                  bool discontinuity=true, bool playing=true) {
    Stereo out=in;masher::Engine engine(mode);engine.prepare(sr,block);engine.reset();engine.setParameters(params);
    for(std::size_t i=0;i<out.l.size();) {
        const auto n=std::min(block,out.l.size()-i);
        masher::Context c;c.bpm=bpm;c.ppq=startBeat+static_cast<double>(i)*bpm/(60.0*sr);
        c.playing=playing;c.hasPosition=true;c.discontinuity=discontinuity && i==0;
        engine.process(out.l.data()+i,out.r.data()+i,n,c);i+=n;
    }
    return out;
}
inline double rms(const std::vector<float>& x,std::size_t start,std::size_t end) {
    end=std::min(end,x.size());if(start>=end)return 0;double sum=0;
    for(auto i=start;i<end;++i)sum+=static_cast<double>(x[i])*x[i];
    return std::sqrt(sum/static_cast<double>(end-start));
}
inline double maxDiff(const Stereo&a,const Stereo&b) {
    if(a.l.size()!=b.l.size())return INFINITY;double m=0;
    for(std::size_t i=0;i<a.l.size();++i)m=std::max(m,std::max(std::abs(double(a.l[i])-b.l[i]),std::abs(double(a.r[i])-b.r[i])));
    return m;
}
inline bool finite(const Stereo& x) {
    for(auto v:x.l)if(!std::isfinite(v))return false;
    for(auto v:x.r)if(!std::isfinite(v))return false;return true;
}
} // namespace masher_test
