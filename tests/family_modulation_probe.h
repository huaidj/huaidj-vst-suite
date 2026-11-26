#pragma once
// Pure Engine measurements. No JUCE, GUI, audio device, or host mapping.
// The results describe these stimuli, not a listening/quality verdict.
#include "../Source/MasherDsp.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace familyModulationProbe {
namespace detail {
constexpr double rate=48000.0,bpm=140.0;
constexpr double pi=3.1415926535897932384626433832795;
constexpr std::size_t eventFrames=48,windowFrames=2400;
inline void require(bool ok,const std::string& why){if(!ok)throw std::runtime_error(why);}
inline std::string quoted(const std::string& text){
    std::ostringstream s;s<<'"';
    for(unsigned char c:text){
        if(c=='"'||c=='\\')s<<'\\'<<char(c);
        else if(c=='\n')s<<"\\n";else if(c=='\r')s<<"\\r";else if(c=='\t')s<<"\\t";
        else if(c<32)s<<"\\u00"<<std::hex<<std::setw(2)<<std::setfill('0')<<int(c)<<std::dec;
        else s<<char(c);
    }
    s<<'"';return s.str();
}
inline void number(std::ostream& out,const std::optional<double>& v){if(v&&std::isfinite(*v))out<<*v;else out<<"null";}
inline void csvNumber(std::ostream& out,const std::optional<double>& v){if(v&&std::isfinite(*v))out<<*v;}
inline masher::Parameters cleanParameters(){
    masher::Parameters p;p.mix=1;p.outputDb=0;p.shape=.45f;p.tone=.85f;
    p.drive=p.space=p.answer=p.movement=p.slowDepth=p.detailDepth=p.motifDepth=0;
    p.slowBeats=4;p.detailBeats=1;p.motifBeats=4;p.hold=false;p.seed=1101;return p;
}
inline void parametersJson(std::ostream& s,const masher::Parameters& p){
    s<<"{\"shape\":"<<p.shape<<",\"tone\":"<<p.tone<<",\"drive\":"<<p.drive<<",\"space\":"<<p.space
     <<",\"answer\":"<<p.answer<<",\"movement\":"<<p.movement<<",\"mix\":"<<p.mix<<",\"outputDb\":"<<p.outputDb
     <<",\"slowDepth\":"<<p.slowDepth<<",\"detailDepth\":"<<p.detailDepth<<",\"motifDepth\":"<<p.motifDepth
     <<",\"slowBeats\":"<<p.slowBeats<<",\"detailBeats\":"<<p.detailBeats<<",\"motifBeats\":"<<p.motifBeats
     <<",\"fragmentStepBeats\":"<<p.fragmentStepBeats<<",\"hold\":"<<(p.hold?"true":"false")<<",\"seed\":"<<p.seed<<'}';
}
struct Window{
    std::size_t begin=0,count=0;
    double inputEnergy=0,leftEnergy=0,rightEnergy=0,monoEnergy=0,peak=0,maxDifference=0;
    double rms()const{return count?std::sqrt((leftEnergy+rightEnergy)/(2.0*count)):0;}
};
struct Spread{std::size_t windows=0;double mean=0,min=0,max=0;std::optional<double> cv;};
struct Scenario{
    std::string id,product,kind,inputFormula,schedule;
    masher::Mode mode=masher::Mode::SampleMorph;
    masher::Parameters p=cleanParameters();
    double seconds=12,frequency=0,span=0,motion=0,lfFrequency=0;
    std::size_t hostBlock=256;
};
struct Result{
    Scenario scenario;
    std::size_t samples=0,nonFinite=0,projectionSamples=0;
    double inputEnergy=0,leftEnergy=0,rightEnergy=0,monoEnergy=0,peak=0,maxDifference=0,dryDeviation=0;
    double event2Difference=0,event4Difference=0,inCos=0,inSin=0,outCos=0,outSin=0;
    std::uint64_t fingerprint=14695981039346656037ull;
    std::vector<Window> windows;
    std::vector<double> pitchProxy;
    std::vector<float> keptL,keptR;
    std::optional<double> blockReferenceDifference;
    double rms()const{return samples?std::sqrt((leftEnergy+rightEnergy)/(2.0*samples)):0;}
    std::optional<double> monoRatio()const{
        const auto e=(leftEnergy+rightEnergy)*.5;
        return e>0?std::optional<double>(std::sqrt(monoEnergy/e)):std::nullopt;
    }
    std::optional<double> lfGain()const{
        const auto in=std::hypot(inCos,inSin),out=std::hypot(outCos,outSin);
        return projectionSamples&&in>1e-15&&out>1e-15?std::optional<double>(20*std::log10(out/in)):std::nullopt;
    }
    Spread spread(double begin,double end)const{
        std::vector<double> values;
        for(const auto& w:windows)
            if(double(w.begin)/rate>=begin&&double(w.begin+w.count)/rate<=end+1e-9)values.push_back(w.rms());
        Spread s;s.windows=values.size();if(values.empty())return s;
        s.min=*std::min_element(values.begin(),values.end());s.max=*std::max_element(values.begin(),values.end());
        for(auto v:values)s.mean+=v;s.mean/=values.size();
        double variance=0;for(auto v:values)variance+=(v-s.mean)*(v-s.mean);variance/=values.size();
        if(s.mean>1e-15)s.cv=std::sqrt(variance)/s.mean;return s;
    }
    double rmsBetween(double begin,double end)const{
        double energy=0;std::size_t n=0;
        for(const auto& w:windows)
            if(double(w.begin)/rate>=begin&&double(w.begin+w.count)/rate<=end+1e-9){
                energy+=w.leftEnergy+w.rightEnergy;n+=w.count;
            }
        return n?std::sqrt(energy/(2.0*n)):0;
    }
    std::optional<double> tailRms(double begin,double end)const{
        return scenario.mode==masher::Mode::DubRelay?std::optional<double>(rmsBetween(begin,end)):std::nullopt;
    }
};
inline void fingerprintFloat(std::uint64_t& h,float v){
    std::uint32_t bits=0;std::memcpy(&bits,&v,sizeof(bits));
    for(unsigned shift=0;shift<32;shift+=8){h^=(bits>>shift)&255u;h*=1099511628211ull;}
}
inline masher::Parameters atTime(const Scenario& s,std::size_t frame){
    auto p=s.p;const double t=double(frame)/rate;
    if(s.kind=="sample_static"||s.kind=="sample_shape_sweep"){
        p.hold=t>=2.0;
        if(s.kind=="sample_shape_sweep"&&t>=4&&t<8)p.shape=float(.45+.40*std::sin(2*pi*.5*(t-4)));
    }else if(s.kind=="dub_step"){
        p.space=t>=2?.80f:.15f;p.movement=t>=4?.95f:.05f;
    }else if(s.kind=="dub_space_sine")p.space=float(.45+.35*std::sin(2*pi*t));
    else if(s.kind=="dub_motion_sine")p.movement=float(.5+.5*std::sin(2*pi*t));
    else if(s.kind=="tape_shape_sine")p.shape=float(.5+.5*s.span*std::sin(2*pi*s.frequency*t));
    return p;
}
inline std::pair<float,float> inputAt(const Scenario& s,std::size_t frame){
    const double t=double(frame)/rate;
    if(s.mode==masher::Mode::SampleMorph){
        const auto x=float(.10*std::sin(2*pi*400*t));return {x,x};
    }
    if(s.mode==masher::Mode::SynthCurrent){
        const auto x=float(.10*std::sin(2*pi*s.lfFrequency*t)+.025*std::sin(2*pi*660*t)+.015*std::sin(2*pi*997*t));return {x,x};
    }
    if(s.mode==masher::Mode::TapeLoom){
        const auto x=float(.08*std::sin(2*pi*400*t));return {x,x};
    }
    if(t>=2.0)return {0,0};
    const double beatSeconds=60.0/bpm;
    auto drum=[&](double offset,double f,double a){
        const double phase=t-offset;if(phase<0)return 0.0;
        const double local=std::fmod(phase,beatSeconds);if(local>=.1)return 0.0;
        return a*std::sin(2*pi*f*local)*std::exp(-local/.03)+.025*std::sin(2*pi*3100*local)*std::exp(-local/.004);
    };
    return {float(drum(0,100,.12)),float(drum(.05,150,.10))};
}
inline Result render(const Scenario& scenario,bool keep=false){
    require(scenario.hostBlock>0&&scenario.hostBlock<=4096,"Invalid diagnostic block size");
    Result r;r.scenario=scenario;const auto frames=std::size_t(std::llround(scenario.seconds*rate));
    masher::Engine engine(scenario.mode);engine.prepare(rate,scenario.hostBlock);
    std::vector<float> left(scenario.hostBlock),right(scenario.hostBlock),inputL(scenario.hostBlock),inputR(scenario.hostBlock);
    if(keep){r.keptL.reserve(frames);r.keptR.reserve(frames);}
    Window window;float previousL=0,previousR=0;bool hasPrevious=false;
    std::size_t pitchCount=0,pitchCrossings=0;
    for(std::size_t offset=0;offset<frames;){
        if(offset%eventFrames==0)engine.setParameters(atTime(scenario,offset));
        const auto n=std::min({frames-offset,scenario.hostBlock-offset%scenario.hostBlock,eventFrames-offset%eventFrames});
        for(std::size_t i=0;i<n;++i){
            const auto input=inputAt(scenario,offset+i);inputL[i]=left[i]=input.first;inputR[i]=right[i]=input.second;
        }
        masher::Context context;context.bpm=bpm;context.ppq=double(offset)/rate*bpm/60.0;
        context.hasPosition=true;context.playing=true;context.numerator=context.denominator=4;
        engine.process(left.data(),right.data(),n,context);
        for(std::size_t i=0;i<n;++i){
            const auto frame=offset+i;const double t=double(frame)/rate;const float l=left[i],rr=right[i];
            require(std::isfinite(inputL[i])&&std::isfinite(inputR[i]),"Invalid generated input");
            if(!std::isfinite(l)||!std::isfinite(rr)){++r.nonFinite;throw std::runtime_error("Non-finite output in "+scenario.id);}
            const double eL=double(l)*l,eR=double(rr)*rr,mono=(double(l)+rr)*.5,eM=mono*mono;
            const double eIn=(double(inputL[i])*inputL[i]+double(inputR[i])*inputR[i])*.5;
            const double peak=std::max(std::abs(double(l)),std::abs(double(rr)));
            const double difference=hasPrevious?std::max(std::abs(double(l)-previousL),std::abs(double(rr)-previousR)):0;
            r.inputEnergy+=eIn;r.leftEnergy+=eL;r.rightEnergy+=eR;r.monoEnergy+=eM;
            r.peak=std::max(r.peak,peak);r.maxDifference=std::max(r.maxDifference,difference);
            r.dryDeviation=std::max(r.dryDeviation,std::max(std::abs(double(l)-inputL[i]),std::abs(double(rr)-inputR[i])));
            if(std::abs(t-2.0)<=.005)r.event2Difference=std::max(r.event2Difference,difference);
            if(std::abs(t-4.0)<=.005)r.event4Difference=std::max(r.event4Difference,difference);
            if(scenario.lfFrequency>0&&t>=4&&t<8){
                const double a=2*pi*scenario.lfFrequency*t;
                r.inCos+=inputL[i]*std::cos(a);r.inSin+=inputL[i]*std::sin(a);
                r.outCos+=l*std::cos(a);r.outSin+=l*std::sin(a);++r.projectionSamples;
            }
            if(window.count==0)window.begin=frame;
            ++window.count;window.inputEnergy+=eIn;window.leftEnergy+=eL;window.rightEnergy+=eR;window.monoEnergy+=eM;
            window.peak=std::max(window.peak,peak);window.maxDifference=std::max(window.maxDifference,difference);
            if(window.count==windowFrames){r.windows.push_back(window);window={};}
            if(scenario.mode==masher::Mode::TapeLoom&&t>=2){
                if(hasPrevious&&previousL<=0&&l>0)++pitchCrossings;++pitchCount;
                if(pitchCount==4800){r.pitchProxy.push_back(double(pitchCrossings)*rate/pitchCount);pitchCount=pitchCrossings=0;}
            }
            fingerprintFloat(r.fingerprint,l);fingerprintFloat(r.fingerprint,rr);
            if(keep){r.keptL.push_back(l);r.keptR.push_back(rr);}
            previousL=l;previousR=rr;hasPrevious=true;++r.samples;
        }
        offset+=n;
    }
    if(window.count)r.windows.push_back(window);
    require(r.samples==frames&&r.inputEnergy>0,"Incomplete or silent generated fixture");
    if(scenario.mode==masher::Mode::SampleMorph)require(engine.getStatus().hasCapturedAudio,"Sample fixture failed to retain captured audio");
    if(scenario.mode==masher::Mode::SynthCurrent&&scenario.p.mix==0)require(r.dryDeviation==0,"Mix0/output0 explicit dry contract failed");
    return r;
}
inline void spreadJson(std::ostream& out,const Spread& s){
    out<<"{\"windows\":"<<s.windows<<",\"rms_mean\":"<<s.mean<<",\"rms_min\":"<<s.min<<",\"rms_max\":"<<s.max<<",\"rms_cv\":";
    number(out,s.cv);out<<'}';
}
inline void resultJson(std::ostream& out,const Result& r){
    const auto& s=r.scenario;
    out<<"{\"id\":"<<quoted(s.id)<<",\"product\":"<<quoted(s.product)<<",\"kind\":"<<quoted(s.kind)
       <<",\"input_formula\":"<<quoted(s.inputFormula)<<",\"parameter_schedule\":"<<quoted(s.schedule)
       <<",\"seconds\":"<<s.seconds<<",\"host_block_frames\":"<<s.hostBlock<<",\"control_event_frames\":"<<eventFrames
       <<",\"lfo_frequency_hz\":"<<s.frequency<<",\"lfo_peak_to_peak_normalized_span\":"<<s.span<<",\"initial_dsp_parameters\":";
    parametersJson(out,s.p);
    out<<",\"sample_frames\":"<<r.samples<<",\"input_stereo_rms\":"<<std::sqrt(r.inputEnergy/r.samples)
       <<",\"output_stereo_rms\":"<<r.rms()<<",\"output_peak\":"<<r.peak<<",\"max_adjacent_difference\":"<<r.maxDifference
       <<",\"transition_2s_max_adjacent_difference_plus_minus_5ms\":"<<r.event2Difference
       <<",\"transition_4s_max_adjacent_difference_plus_minus_5ms\":"<<r.event4Difference
       <<",\"non_finite_samples\":"<<r.nonFinite<<",\"mono_to_stereo_rms_ratio\":";number(out,r.monoRatio());
    out<<",\"lf_projection_frequency_hz\":"<<s.lfFrequency<<",\"lf_projection_window_seconds\":[4,8],\"lf_amplitude_gain_db\":";number(out,r.lfGain());
    out<<",\"rms_windows_2_4s\":";spreadJson(out,r.spread(2,4));
    out<<",\"rms_windows_4_8s\":";spreadJson(out,r.spread(4,8));
    out<<",\"rms_windows_8_12s\":";spreadJson(out,r.spread(8,12));
    out<<",\"tail_rms_2_4s\":";number(out,r.tailRms(2,4));
    out<<",\"tail_rms_6_8s\":";number(out,r.tailRms(6,8));
    out<<",\"float_output_fnv1a64_noncryptographic\":"<<quoted(std::to_string(r.fingerprint))<<",\"block_reference_max_float_difference\":";
    number(out,r.blockReferenceDifference);
    out<<",\"left_positive_zero_crossing_proxy_hz_in_100ms_windows_after_2s\":[";
    for(std::size_t i=0;i<r.pitchProxy.size();++i){if(i)out<<',';out<<r.pitchProxy[i];}out<<"]}";
}
inline std::vector<Scenario> scenarios(){
    std::vector<Scenario> list;
    for(bool sweep:{false,true}){
        Scenario s;s.id=sweep?"sample_shape_sweep_return":"sample_static_hold";s.product="HuaiDJ Sample Morph";s.mode=masher::Mode::SampleMorph;
        s.kind=sweep?"sample_shape_sweep":"sample_static";s.inputFormula="identical L/R 0.10*sin(2*pi*400*t), continuous even during Hold";
        s.schedule=sweep?"Hold=1 at2s; Shape=.45 before4s, .45+.40*sin(2*pi*.5*(t-4)) during[4,8), then.45; others fixed":"Hold=1 at2s; Shape=.45 throughout; others fixed";
        if(sweep){s.frequency=.5;s.span=.8;}list.push_back(s);
    }
    for(double f:{40.0,80.0,160.0})for(float mix:{0.0f,.32f,1.0f}){
        Scenario s;s.id="deep_lf"+std::to_string(int(f))+"_mix"+std::to_string(int(std::lround(mix*100)));
        s.product="HuaiDJ Deep Current";s.mode=masher::Mode::SynthCurrent;s.kind="deep_fixed_mix";s.seconds=8;s.p.mix=mix;s.lfFrequency=f;
        s.inputFormula="identical L/R .10*sin(2*pi*f*t)+.025*sin(2*pi*660*t)+.015*sin(2*pi*997*t)";
        s.schedule="fixed Mix; .32 is Ready Mix value ONLY, not a whole factory program; no slow/detail/motif/reply modulation";list.push_back(s);
    }
    for(const std::string kind:{"dub_static","dub_step","dub_space_sine","dub_motion_sine"}){
        Scenario s;s.id=kind;s.product="HuaiDJ Dub Relay";s.mode=masher::Mode::DubRelay;s.kind=kind;s.seconds=8;
        s.p.space=.5f;s.p.movement=.45f;s.p.answer=.55f;s.p.tone=.6f;
        s.inputFormula="L: quarter-note 100Hz decaying drum plus3100Hz transient; R:150Hz drum delayed50ms; input stops at2s; exact formula in header";
        s.schedule=kind=="dub_step"?"Space .15->.80 at2s; Movement .05->.95 at4s":kind=="dub_space_sine"?"Space=.45+.35*sin(2*pi*1*t)":kind=="dub_motion_sine"?"Movement=.5+.5*sin(2*pi*1*t); Space=.65":"Space=.5 and Movement=.45 fixed";
        if(kind=="dub_step"){s.p.space=.15f;s.p.movement=.05f;}
        if(kind=="dub_motion_sine"){s.p.space=.65f;s.frequency=1;s.span=1;}
        if(kind=="dub_space_sine"){s.frequency=1;s.span=.7;}list.push_back(s);
    }
    for(double f:{.1,1.0,4.0})for(double span:{.1,1.0})for(double motion:{0.0,.55,1.0}){
        Scenario s;s.id="tape_rate"+std::to_string(f)+"_span"+std::to_string(span)+"_motion"+std::to_string(motion);
        s.product="HuaiDJ Tape Loom";s.mode=masher::Mode::TapeLoom;s.kind="tape_shape_sine";
        s.p.shape=.5f;s.p.movement=float(motion);s.p.slowDepth=.45f;s.p.slowBeats=4;s.p.tone=1;
        s.frequency=f;s.span=span;s.motion=motion;s.inputFormula="identical L/R .08*sin(2*pi*400*t), continuous";
        s.schedule="Shape=.5+.5*span*sin(2*pi*f*t), 48-frame fixed events; internal SlowDepth=.45/4beats; Motion0 isolates external time sweep; Motion>0 also bends time internally; Space/Reply/Detail/Motif/Drive0";
        list.push_back(s);
    }
    return list;
}
inline std::filesystem::path newOutput(const std::string& value){
    require(value.size()>=4&&(value[0]=='F'||value[0]=='f')&&value[1]==':'&&(value[2]=='\\'||value[2]=='/'),"Use a new absolute local F: directory");
    std::filesystem::path path(value);require(path.is_absolute()&&!path.filename().empty(),"Absolute named output directory required");
    for(const auto& part:path)require(part!="..","Parent traversal is not allowed");
    require(!std::filesystem::exists(path),"Output already exists; previous evidence preserved");
    const auto parent=std::filesystem::canonical(path.parent_path());const auto prefix=parent.string();
    require(prefix.size()>=2&&(prefix[0]=='F'||prefix[0]=='f')&&prefix[1]==':',"Resolved output parent must remain on F:");
    path=parent/path.filename();require(std::filesystem::create_directory(path),"Could not create new output directory");return path;
}
} // namespace detail

inline int run(const std::string& newAbsoluteFOutput){
    using namespace detail;
    try{
        const auto output=newOutput(newAbsoluteFOutput);
        std::ofstream summary(output/"measurements.json"),csv(output/"measurements.csv"),windows(output/"rms_windows.csv");
        require(summary&&csv&&windows,"Could not create measurement files");
        summary<<std::setprecision(17);csv<<std::setprecision(17);windows<<std::setprecision(17);
        summary<<"{\"scope\":\"OFFLINE_ENGINE_MEASUREMENTS_NOT_LIVE_OR_LISTENING\",\"sample_rate\":48000,\"bpm\":140,\"control_event_frames\":48,\"rms_window_frames\":2400,\"native_live_mapping_tested\":false,\"audio_device_opened\":false,\"preference_or_quality_pass_asserted\":false,\"notes\":[\"All parameter updates occur at identical absolute 48-sample positions, splitting process calls at events and host-block boundaries. This is a deterministic Engine event stream, not actual Live LFO scheduling.\",\"Tape pitch values are positive zero-crossing counts in 100ms windows, not an estimator of arbitrary musical pitch. Motion>0 includes internal slow bend.\",\"Deep LF gain reflects current ordinary Mix topology, not a defect verdict or whole Ready program.\",\"Sample RMS spread includes grain source phase/random-read effects, not only overlap weights.\",\"Fragment modulation is measured by the separate fragment_lfo_probe helper.\"],\"scenarios\":[\n";
        csv<<"id,product,block_frames,sample_frames,input_rms,output_rms,peak,max_adjacent_difference,mono_stereo_rms_ratio,lf_gain_db,event2s_diff,event4s_diff,tail_rms_2_4s,tail_rms_6_8s,block_reference_max_diff\n";
        windows<<"id,start_frame,count,stereo_rms,mono_rms,peak,max_adjacent_difference\n";
        bool first=true;std::size_t count=0;std::optional<Result> reference;Scenario referenceScenario;
        auto emit=[&](const Result& r){
            if(!first)summary<<",\n";first=false;resultJson(summary,r);summary.flush();++count;
            const auto& s=r.scenario;
            csv<<quoted(s.id)<<','<<quoted(s.product)<<','<<s.hostBlock<<','<<r.samples<<','<<std::sqrt(r.inputEnergy/r.samples)<<','<<r.rms()<<','<<r.peak<<','<<r.maxDifference<<',';
            csvNumber(csv,r.monoRatio());csv<<',';csvNumber(csv,r.lfGain());
            csv<<','<<r.event2Difference<<','<<r.event4Difference<<',';csvNumber(csv,r.tailRms(2,4));csv<<',';csvNumber(csv,r.tailRms(6,8));csv<<',';csvNumber(csv,r.blockReferenceDifference);csv<<'\n';csv.flush();
            for(const auto& w:r.windows)
                windows<<quoted(s.id)<<','<<w.begin<<','<<w.count<<','<<w.rms()<<','<<std::sqrt(w.monoEnergy/w.count)<<','<<w.peak<<','<<w.maxDifference<<'\n';
            windows.flush();
            std::cout<<"MEASURE "<<s.id<<" finite=true peak="<<r.peak<<" rms="<<r.rms()<<'\n';
        };
        for(const auto& s:scenarios()){
            const bool keep=s.mode==masher::Mode::TapeLoom&&s.frequency==1.0&&s.span==1.0&&s.motion==.55;
            auto r=render(s,keep);emit(r);if(keep){referenceScenario=s;reference=std::move(r);}
        }
        require(reference.has_value(),"Missing deterministic block reference");
        for(std::size_t block:{std::size_t(128),std::size_t(1024)}){
            auto s=referenceScenario;s.id+="_block"+std::to_string(block);s.hostBlock=block;auto r=render(s,true);
            require(r.keptL.size()==reference->keptL.size(),"Block comparison frame count mismatch");
            double difference=0;
            for(std::size_t i=0;i<r.keptL.size();++i)
                difference=std::max({difference,std::abs(double(r.keptL[i])-reference->keptL[i]),std::abs(double(r.keptR[i])-reference->keptR[i])});
            r.blockReferenceDifference=difference;emit(r);
        }
        require(count==35,"Unexpected measurement scenario count");
        summary<<"\n],\"scenario_count\":"<<count<<",\"all_output_finite\":true,\"status\":\"MEASURED_NO_QUALITY_VERDICT\"}\n";
        require(bool(summary)&&bool(csv)&&bool(windows),"Failed writing measurement files");
        std::cout<<"FAMILY MODULATION "<<count<<" scenarios measured; no host/GUI/device/listening pass implied\n";return 0;
    }catch(const std::exception& e){std::cerr<<"Family modulation probe: "<<e.what()<<'\n';return 1;}
}
} // namespace familyModulationProbe
