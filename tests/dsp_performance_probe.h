#pragma once
// Optional Engine-level PCM/performance observation. No JUCE, GUI, host,
// audio/MIDI device, user recording or additional dependency is used.
#include "../Source/MasherDsp.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace dspPerformanceProbe {
namespace detail {
constexpr double pi=3.1415926535897932384626433832795;
constexpr double bpm=240.0,beats=32.0;
constexpr std::size_t controlFrames=64,normalBlock=257,repetitions=3;
enum class Trajectory { Static, Ready, Continuous, Steps };
inline void require(bool ok,const std::string& why){if(!ok)throw std::runtime_error(why);}
inline std::string quote(const std::string& value){
    std::ostringstream s;s<<'"';
    for(unsigned char c:value){
        if(c=='"'||c=='\\')s<<'\\'<<char(c);
        else if(c=='\n')s<<"\\n";else if(c=='\r')s<<"\\r";else if(c=='\t')s<<"\\t";
        else if(c<32)s<<"\\u00"<<std::hex<<std::setw(2)<<std::setfill('0')<<int(c)<<std::dec;
        else s<<char(c);
    }
    s<<'"';return s.str();
}
inline const char* modeName(masher::Mode mode){
    switch(mode){
    case masher::Mode::SampleMorph:return "SampleMorph";
    case masher::Mode::SynthCurrent:return "DeepCurrent";
    case masher::Mode::FragmentDialogue:return "FragmentReply";
    case masher::Mode::DubRelay:return "DubRelay";
    case masher::Mode::TapeLoom:return "TapeLoom";
    }
    return "Unknown";
}
inline const char* trajectoryName(Trajectory trajectory){
    switch(trajectory){
    case Trajectory::Static:return "static_zero_depth";
    case Trajectory::Ready:return "ready_internal_motion";
    case Trajectory::Continuous:return "continuous_64_frame_controls";
    case Trajectory::Steps:return "steps_hold_stop_reset_seek_meter";
    }
    return "unknown";
}
inline masher::Parameters initialParameters(){
    masher::Parameters p;
    p.shape=.45f;p.tone=.58f;p.drive=.25f;p.space=.22f;
    p.answer=p.movement=p.slowDepth=p.detailDepth=p.motifDepth=0;
    p.mix=1;p.outputDb=0;p.slowBeats=8;p.detailBeats=1;p.motifBeats=8;
    p.fragmentStepBeats=.25;p.hold=false;p.legacyFragmentRead=false;p.seed=1101;
    return p;
}
inline std::size_t frameAt(double beat,double rate){
    return static_cast<std::size_t>(std::llround(beat*rate*60.0/bpm));
}
struct Event {double beat;const char* kind;};
inline const std::array<Event,13>& stepEvents(){
    static const std::array<Event,13> events={{{8,"parameter_step_A"},{12,"parameter_step_B"},
        {18,"parameter_step_C_and_Grid"},{20,"Hold_on"},{20.125,"Hold_off"},
        {22,"transport_stop"},{22.125,"transport_resume"},{24,"Engine_reset"},
        {26,"seek_to_ppq_zero"},{28,"invalid_meter_3_4"},{28.125,"restore_meter_4_4"},
        {30,"parameter_step_D"},{32,"end"}}};
    return events;
}
struct Scenario {
    masher::Mode mode=masher::Mode::SampleMorph;
    Trajectory trajectory=Trajectory::Static;
    double rate=48000;
    std::size_t block=normalBlock;
    std::string id()const{return std::string(modeName(mode))+"_"+std::to_string(static_cast<int>(rate))+"_"+trajectoryName(trajectory);}
};
inline masher::Parameters parametersAt(const Scenario& scenario,std::size_t frame){
    if(scenario.trajectory==Trajectory::Ready)return masher::Parameters{};
    auto p=initialParameters();const double seconds=double(frame)/scenario.rate;
    if(scenario.trajectory==Trajectory::Continuous){
        const auto sine=[&](double hz,double phase){return std::sin(2*pi*hz*seconds+phase);};
        p.shape=static_cast<float>(.50+.35*sine(.43,0));
        p.tone=static_cast<float>(.55+.25*sine(.31,.2));
        p.drive=static_cast<float>(.35+.25*sine(.23,.4));
        p.space=static_cast<float>(.40+.25*sine(.17,.7));
        p.answer=static_cast<float>(.50+.30*sine(.19,.1));
        p.movement=static_cast<float>(.50+.35*sine(.29,.5));
        p.mix=static_cast<float>(.65+.25*sine(.11,.3));
        p.outputDb=static_cast<float>(-6+3*sine(.13,0));
        p.slowDepth=static_cast<float>(.35+.30*sine(.07,.4));
        p.detailDepth=static_cast<float>(.20+.18*sine(.37,.6));
        p.motifDepth=static_cast<float>(.25+.23*sine(.09,.2));
    }else if(scenario.trajectory==Trajectory::Steps){
        const auto at=[&](double beat){return frame>=frameAt(beat,scenario.rate);};
        if(at(8)){
            p.shape=.82f;p.tone=.22f;p.drive=.61f;p.space=.63f;
            p.answer=.78f;p.movement=.72f;p.mix=.70f;p.outputDb=-2;
        }
        if(at(12)){
            p.shape=.18f;p.tone=.88f;p.drive=.12f;p.space=.11f;
            p.answer=.22f;p.movement=.25f;p.slowDepth=.65f;
            p.detailDepth=.35f;p.motifDepth=.40f;p.detailBeats=.5;
        }
        if(at(18)){
            p.shape=.62f;p.tone=.44f;p.drive=.38f;p.space=.72f;
            p.answer=.43f;p.movement=.61f;p.mix=.83f;p.outputDb=-4;
            p.fragmentStepBeats=1;
        }
        p.hold=at(20)&&!at(20.125);
        if(at(30)){
            p.shape=.27f;p.tone=.72f;p.drive=.52f;p.space=.32f;
            p.mix=.57f;p.outputDb=-1;p.fragmentStepBeats=.5;
            p.slowDepth=.21f;p.detailDepth=.08f;p.motifDepth=.13f;
        }
    }
    return p;
}
inline void parametersJson(std::ostream& out,const masher::Parameters& p){
    out<<"{\"shape\":"<<p.shape<<",\"tone\":"<<p.tone<<",\"drive\":"<<p.drive
       <<",\"space\":"<<p.space<<",\"answer\":"<<p.answer<<",\"movement\":"<<p.movement
       <<",\"mix\":"<<p.mix<<",\"outputDb\":"<<p.outputDb<<",\"slowDepth\":"<<p.slowDepth
       <<",\"detailDepth\":"<<p.detailDepth<<",\"motifDepth\":"<<p.motifDepth
       <<",\"slowBeats\":"<<p.slowBeats<<",\"detailBeats\":"<<p.detailBeats
       <<",\"motifBeats\":"<<p.motifBeats<<",\"fragmentStepBeats\":"<<p.fragmentStepBeats
       <<",\"hold\":"<<(p.hold?"true":"false")
       <<",\"legacyFragmentRead\":"<<(p.legacyFragmentRead?"true":"false")<<",\"seed\":"<<p.seed<<'}';
}
inline void contextAt(const Scenario& scenario,std::size_t frame,masher::Context& context){
    context.bpm=bpm;context.hasPosition=true;context.playing=true;
    context.numerator=context.denominator=4;context.discontinuity=frame==0;
    context.ppq=double(frame)*bpm/(60.0*scenario.rate);
    if(scenario.trajectory!=Trajectory::Steps)return;
    const auto stop=frameAt(22,scenario.rate),resume=frameAt(22.125,scenario.rate);
    if(frame>=stop){
        context.playing=frame>=resume;
        context.ppq-=double(std::min(frame,resume)-stop)*bpm/(60.0*scenario.rate);
    }
    const auto seek=frameAt(26,scenario.rate);
    if(frame>=seek){context.ppq-=25.875;context.discontinuity=frame==seek;}
    if(frame>=frameAt(28,scenario.rate)&&frame<frameAt(28.125,scenario.rate))context.numerator=3;
}
inline std::size_t nextStepBoundary(const Scenario& scenario,std::size_t frame,std::size_t end){
    if(scenario.trajectory!=Trajectory::Steps)return end;
    for(const auto& event:stepEvents()){
        const auto boundary=frameAt(event.beat,scenario.rate);
        if(boundary>frame)return std::min(boundary,end);
    }
    return end;
}
inline bool isStepBoundary(const Scenario& scenario,std::size_t frame){
    if(scenario.trajectory!=Trajectory::Steps)return false;
    for(const auto& event:stepEvents())if(frame==frameAt(event.beat,scenario.rate))return true;
    return false;
}
struct Rendered {
    std::vector<float> interleaved;
    double processSeconds=0,peak=0,wetPeak=0,sumSquares=0;
    std::size_t processCalls=0,nonFinite=0;
    bool capturedAny=false;
};
inline std::vector<float> inputFor(const Scenario& scenario){
    const auto count=frameAt(beats,scenario.rate);std::vector<float> input(count*2);
    for(std::size_t i=0;i<count;++i){
        const double t=double(i)/scenario.rate,beat=double(i)*bpm/(60.0*scenario.rate);
        double l=0,r=0;
        if(scenario.mode==masher::Mode::FragmentDialogue){
            if(beat<16){
                const auto bar=std::min(3,static_cast<int>(beat/4));
                const double frequency=std::array<double,4>{{137,311,587,997}}[static_cast<std::size_t>(bar)];
                l=.16+.07*std::sin(2*pi*frequency*t);r=.14+.06*std::sin(2*pi*frequency*t+.3);
            }
        }else{
            const double local=std::fmod(beat,.5);
            const double drum=local<.12?.06*std::exp(-local*35)*std::sin(2*pi*190*t):0;
            l=.12*std::sin(2*pi*55*t)+.035*std::sin(2*pi*113*t)+.018*std::sin(2*pi*997*t)+drum;
            r=.10*std::sin(2*pi*55*t+.17)+.031*std::sin(2*pi*167*t)+.014*std::sin(2*pi*1499*t)+.8*drum;
        }
        input[2*i]=static_cast<float>(l);input[2*i+1]=static_cast<float>(r);
    }
    return input;
}
enum class Preparation {Prepare,Reset};
inline Rendered render(const Scenario& scenario,const std::vector<float>& input,
                       masher::Engine* reusable=nullptr,Preparation preparation=Preparation::Prepare){
    require(scenario.block>0&&scenario.block<=4096,"Unsupported diagnostic block size");
    const auto frames=frameAt(beats,scenario.rate);
    require(input.size()==frames*2,"Fixture size mismatch");
    std::unique_ptr<masher::Engine> owned;
    if(!reusable){owned=std::make_unique<masher::Engine>(scenario.mode);reusable=owned.get();}
    auto& engine=*reusable;
    if(preparation==Preparation::Prepare)engine.prepare(scenario.rate,scenario.block);
    else engine.reset();
    engine.setParameters(parametersAt(scenario,0));
    Rendered result;result.interleaved.resize(frames*2);
    std::vector<float> left(scenario.block),right(scenario.block);
    for(std::size_t offset=0;offset<frames;){
        if(scenario.trajectory==Trajectory::Steps&&offset==frameAt(24,scenario.rate))engine.reset();
        if(offset%controlFrames==0||isStepBoundary(scenario,offset))
            engine.setParameters(parametersAt(scenario,offset));
        const auto nextControl=offset+(controlFrames-offset%controlFrames);
        const auto nextBlock=offset+(scenario.block-offset%scenario.block);
        const auto end=std::min({frames,nextControl,nextBlock,nextStepBoundary(scenario,offset,frames)});
        const auto count=end-offset;
        require(count>0&&count<=scenario.block,"Invalid diagnostic scheduling split");
        for(std::size_t i=0;i<count;++i){left[i]=input[2*(offset+i)];right[i]=input[2*(offset+i)+1];}
        masher::Context context;contextAt(scenario,offset,context);
        const auto started=std::chrono::steady_clock::now();
        engine.process(left.data(),right.data(),count,context);
        const auto finished=std::chrono::steady_clock::now();
        result.processSeconds+=std::chrono::duration<double>(finished-started).count();
        ++result.processCalls;
        const auto status=engine.getStatus();result.capturedAny=result.capturedAny||status.hasCapturedAudio;
        result.wetPeak=std::max(result.wetPeak,double(status.wetPeak));
        for(std::size_t i=0;i<count;++i){
            const float l=left[i],r=right[i];
            if(!std::isfinite(l)||!std::isfinite(r))++result.nonFinite;
            result.peak=std::max(result.peak,std::max(std::abs(double(l)),std::abs(double(r))));
            result.sumSquares+=double(l)*l+double(r)*r;
            result.interleaved[2*(offset+i)]=l;result.interleaved[2*(offset+i)+1]=r;
        }
        offset=end;
    }
    require(result.nonFinite==0,"Non-finite output: "+scenario.id());
    require(result.wetPeak>1e-8,"Fixture did not exercise a wet voice: "+scenario.id());
    if(scenario.mode==masher::Mode::SampleMorph||scenario.mode==masher::Mode::FragmentDialogue)
        require(result.capturedAny,"Fixture never obtained captured audio: "+scenario.id());
    return result;
}
inline bool bitExact(const std::vector<float>& a,const std::vector<float>& b){
    return a.size()==b.size()&&std::memcmp(a.data(),b.data(),a.size()*sizeof(float))==0;
}
inline double maximumDifference(const std::vector<float>& a,const std::vector<float>& b){
    require(a.size()==b.size(),"Comparison PCM size mismatch");double result=0;
    for(std::size_t i=0;i<a.size();++i)result=std::max(result,std::abs(double(a[i])-b[i]));
    return result;
}
inline std::uint64_t fingerprint(const std::vector<float>& samples){
    std::uint64_t result=14695981039346656037ull;
    const auto* bytes=reinterpret_cast<const unsigned char*>(samples.data());
    for(std::size_t i=0;i<samples.size()*sizeof(float);++i){result^=bytes[i];result*=1099511628211ull;}
    return result;
}
inline void writePcm(const std::filesystem::path& path,const std::vector<float>& samples){
    std::ofstream file(path,std::ios::binary);require(bool(file),"Cannot open raw PCM output");
    file.write(reinterpret_cast<const char*>(samples.data()),static_cast<std::streamsize>(samples.size()*sizeof(float)));
    file.close();require(bool(file),"Cannot finish raw PCM output");
}
inline void warm(masher::Engine& engine,const Scenario& scenario,double rate){
    if(scenario.mode==masher::Mode::FragmentDialogue){
        auto captured=scenario;captured.rate=rate;captured.trajectory=Trajectory::Static;
        const auto input=inputFor(captured);render(captured,input,&engine,Preparation::Prepare);
        require(engine.getStatus().hasCapturedAudio,"Fragment lifecycle warmup did not establish a valid bank");
        return;
    }
    engine.prepare(rate,scenario.block);engine.setParameters(initialParameters());
    std::vector<float> l(512,.12f),r(512,.10f);
    masher::Context context;context.bpm=bpm;context.ppq=0;context.discontinuity=true;
    engine.process(l.data(),r.data(),l.size(),context);
}
inline std::string checkJson(const char* kind,const Scenario& scenario,std::size_t alternateBlock,
                             const Rendered& reference,const Rendered& changed){
    const bool equal=bitExact(reference.interleaved,changed.interleaved);
    std::ostringstream out;out.imbue(std::locale::classic());out<<std::setprecision(17);
    out<<"{\"kind\":"<<quote(kind)<<",\"id\":"<<quote(scenario.id())
       <<",\"reference_block\":"<<scenario.block<<",\"alternate_block\":"<<alternateBlock
       <<",\"sample_rate\":"<<scenario.rate<<",\"float_bit_exact\":"<<(equal?"true":"false")
       <<",\"max_float_difference\":"<<maximumDifference(reference.interleaved,changed.interleaved)
       <<",\"reference_fnv1a64\":"<<quote(std::to_string(fingerprint(reference.interleaved)))
       <<",\"alternate_fnv1a64\":"<<quote(std::to_string(fingerprint(changed.interleaved)))<<'}';
    require(equal,std::string(kind)+" changed PCM: "+scenario.id());return out.str();
}
inline std::string scenarioJson(const Scenario& scenario,const Rendered& rendered,
                                const std::array<double,repetitions>& seconds,const std::string& pcm){
    auto sorted=seconds;std::sort(sorted.begin(),sorted.end());
    std::ostringstream out;out.imbue(std::locale::classic());out<<std::setprecision(17);
    out<<"{\"id\":"<<quote(scenario.id())<<",\"mode\":"<<quote(modeName(scenario.mode))
       <<",\"trajectory\":"<<quote(trajectoryName(scenario.trajectory))
       <<",\"sample_rate\":"<<scenario.rate<<",\"bpm\":"<<bpm<<",\"beats\":"<<beats
       <<",\"frames\":"<<rendered.interleaved.size()/2<<",\"host_block\":"<<scenario.block
       <<",\"control_event_frames\":"<<controlFrames<<",\"process_calls_per_repeat\":"<<rendered.processCalls
       <<",\"process_wall_seconds_repeats\":["<<seconds[0]<<','<<seconds[1]<<','<<seconds[2]<<']'
       <<",\"process_wall_seconds_min\":"<<sorted.front()<<",\"process_wall_seconds_median\":"<<sorted[1]
       <<",\"process_wall_seconds_max\":"<<sorted.back()
       <<",\"audio_seconds\":"<<double(rendered.interleaved.size()/2)/scenario.rate
       <<",\"non_finite\":"<<rendered.nonFinite<<",\"peak\":"<<rendered.peak
       <<",\"stereo_rms\":"<<std::sqrt(rendered.sumSquares/double(rendered.interleaved.size()))
       <<",\"wet_peak_max\":"<<rendered.wetPeak<<",\"has_capture_observed\":"<<(rendered.capturedAny?"true":"false")
       <<",\"repeat_float_bit_exact\":true,\"pcm_file\":"<<quote(pcm)
       <<",\"pcm_bytes\":"<<rendered.interleaved.size()*sizeof(float)
       <<",\"pcm_fnv1a64_noncryptographic\":"<<quote(std::to_string(fingerprint(rendered.interleaved)))
       <<",\"initial_parameters\":";
    parametersJson(out,parametersAt(scenario,0));
    out<<",\"step_events\":[";
    if(scenario.trajectory==Trajectory::Steps){
        bool comma=false;for(const auto& event:stepEvents()){
            if(comma)out<<',';comma=true;
            out<<"{\"kind\":"<<quote(event.kind)<<",\"at_beat\":"<<event.beat
               <<",\"at_frame\":"<<frameAt(event.beat,scenario.rate)<<",\"parameters\":";
            parametersJson(out,parametersAt(scenario,frameAt(event.beat,scenario.rate)));out<<'}';
        }
    }
    out<<"]}";return out.str();
}
} // namespace detail

inline int run(const std::filesystem::path& output){
    using namespace detail;
    std::string current="path validation";
    try{
        require(sizeof(float)==4,"This probe requires 32-bit float PCM");
        const std::uint32_t endian=1;
        require(*reinterpret_cast<const unsigned char*>(&endian)==1,"This probe writes little-endian PCM only");
        const auto drive=output.root_name().string();
        require(output.is_absolute()&&drive.size()==2&&(drive[0]=='F'||drive[0]=='f')&&drive[1]==':',
                "Use a new absolute F: output directory");
        require(!std::filesystem::exists(output),"Output directory already exists; preserve earlier observations");
        std::filesystem::create_directories(output/"pcm");
        std::vector<std::string> scenarios,checks;std::uintmax_t pcmBytes=0;
        for(auto mode:{masher::Mode::SampleMorph,masher::Mode::SynthCurrent,masher::Mode::FragmentDialogue,
                      masher::Mode::DubRelay,masher::Mode::TapeLoom})
            for(double rate:{48000.0,96000.0})
                for(auto trajectory:{Trajectory::Static,Trajectory::Ready,Trajectory::Continuous,Trajectory::Steps}){
                    Scenario scenario;scenario.mode=mode;scenario.rate=rate;scenario.trajectory=trajectory;
                    current=scenario.id();const auto input=inputFor(scenario);
                    auto first=render(scenario,input);std::array<double,repetitions> seconds{};seconds[0]=first.processSeconds;
                    for(std::size_t repeat=1;repeat<repetitions;++repeat){
                        const auto next=render(scenario,input);seconds[repeat]=next.processSeconds;
                        require(bitExact(first.interleaved,next.interleaved),"Repeated render is not bit exact: "+current);
                    }
                    const auto name=current+".f32";writePcm(output/"pcm"/name,first.interleaved);
                    pcmBytes+=first.interleaved.size()*sizeof(float);
                    scenarios.push_back(scenarioJson(scenario,first,seconds,"pcm/"+name));
                    if(rate==48000&&trajectory==Trajectory::Continuous
                       &&(mode==masher::Mode::FragmentDialogue||mode==masher::Mode::TapeLoom)){
                        for(std::size_t block:{64u,1024u}){
                            auto alternate=scenario;alternate.block=block;
                            checks.push_back(checkJson("same_event_cross_block",scenario,block,first,render(alternate,input)));
                        }
                    }
                    if(rate==96000&&trajectory==Trajectory::Static){
                        masher::Engine reused(mode);warm(reused,scenario,48000);
                        checks.push_back(checkJson("same_instance_prepare_48000_to_96000",scenario,scenario.block,
                                                   first,render(scenario,input,&reused,Preparation::Prepare)));
                        warm(reused,scenario,96000);
                        checks.push_back(checkJson("same_instance_reset",scenario,scenario.block,
                                                   first,render(scenario,input,&reused,Preparation::Reset)));
                    }
                    auto sortedSeconds=seconds;std::sort(sortedSeconds.begin(),sortedSeconds.end());
                    std::cout<<"MEASURED "<<current<<" process-wall-median="<<std::setprecision(6)
                             <<sortedSeconds[1]
                             <<" raw-bytes="<<first.interleaved.size()*sizeof(float)<<'\n';
                }
        require(scenarios.size()==40&&checks.size()==14,"Unexpected probe scenario/check count");
        std::ofstream report(output/"dsp_performance_probe.json");require(bool(report),"Cannot create probe JSON");
        report.imbue(std::locale::classic());report<<std::setprecision(17);
        report<<"{\"schema\":\"HuaiDJ.DspPerformanceProbe.1\","
              <<"\"scope\":\"Engine-only deterministic mathematical stimuli; not VST3 wrapper, Live, hardware or listening acceptance\","
              <<"\"timing_scope\":\"Sum of steady_clock wall durations immediately around Engine::process; excludes fixture generation, parameter calls, preparation, result analysis and file IO. Includes clock and OS scheduling noise; not OS CPU-cycle measurement.\","
              <<"\"performance_quality_verdict\":\"UNASSESSED; no timing threshold\","
              <<"\"pcm_format\":\"IEEE754 float32 little-endian, interleaved LR, complete 32-beat render, no header or gain change\","
              <<"\"input_formula\":\"Fragment: DC-offset positive four-bar frequency-labelled call (137/311/587/997Hz), then silence. Others: original low bass/harmonic/small drum mathematical stereo fixture. No user audio.\","
              <<"\"continuous_schedule\":\"Each 64 frames: sin(2*pi*f*t+phase). shape=.50+.35*sin(.43Hz,0); tone=.55+.25*sin(.31Hz,.2); drive=.35+.25*sin(.23Hz,.4); space=.40+.25*sin(.17Hz,.7); answer=.50+.30*sin(.19Hz,.1); movement=.50+.35*sin(.29Hz,.5); mix=.65+.25*sin(.11Hz,.3); outputDb=-6+3*sin(.13Hz,0); slowDepth=.35+.30*sin(.07Hz,.4); detailDepth=.20+.18*sin(.37Hz,.6); motifDepth=.25+.23*sin(.09Hz,.2). Step/event positions are independent from block size.\","
              <<"\"step_recovery_limit\":\"The first complete call is captured before Hold/Stop/reset/seek. Post-reset/seek/meter paths are finite and deterministic; this 32-beat trajectory does not claim another complete post-seek Fragment call. Separate prepare/reset comparisons run full fresh 32-beat input.\","
              <<"\"ready_schedule\":\"Unmodified Parameters defaults, including internal Long/Detail/Motif motion (.35/.15/.20 depths), movement .45, answer .55, mix .38, output -3dB; cycles 32/4/4 beats. Distinct from the pure static zero-depth best case.\","
              <<"\"scenario_count\":"<<scenarios.size()<<",\"repeat_count\":"<<repetitions
              <<",\"same_event_block_checks\":4,\"same_instance_lifecycle_checks\":10,\"pcm_bytes\":"<<pcmBytes
              <<",\"all_output_finite\":true,\"all_repeats_bit_exact\":true,\"checks_pass\":true,"
              <<"\"audio_device_opened\":false,\"GUI_created\":false,\"Live_tested\":false,\"listening_accepted\":false,\"scenarios\":[";
        for(std::size_t i=0;i<scenarios.size();++i){if(i)report<<',';report<<'\n'<<scenarios[i];}
        report<<"\n],\"checks\":[";
        for(std::size_t i=0;i<checks.size();++i){if(i)report<<',';report<<'\n'<<checks[i];}
        report<<"\n]}\n";report.close();require(bool(report),"Cannot finish probe JSON");
        std::cout<<"DSP PERFORMANCE PROBE: 40 observed scenarios, 3 repeats, 4 block and 10 lifecycle checks; "
                 <<pcmBytes<<" raw bytes. Timing/quality unassessed; no Live/listening acceptance\n";
        return 0;
    }catch(const std::exception& error){
        std::cerr<<"DSP PERFORMANCE PROBE failed at "<<current<<": "<<error.what()<<'\n';
        if(std::filesystem::is_directory(output)){
            std::ofstream failure(output/"failure.json");
            failure<<"{\"pass\":false,\"context\":"<<quote(current)<<",\"error\":"<<quote(error.what())<<"}\n";
        }
        return 1;
    }
}
} // namespace dspPerformanceProbe
