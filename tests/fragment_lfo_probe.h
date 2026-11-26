#pragma once
#include "dsp_test_support.h"
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

// Optional Engine-level observation tool. No quality threshold, GUI, host,
// audio device, user audio, or change to the no-argument regression gates.
namespace fragment_lfo_probe {
constexpr double rate=48000.0, tempo=140.0;
constexpr std::size_t blockFrames=127, controlQuantum=64;
constexpr double pi=3.14159265358979323846;
enum class Change { Grid, Shape, ShapeTriangle };
struct Scenario {
    std::string id;
    Change change=Change::Grid;
    double requestedAnswerBeat=0;
    double initialGrid=.25, targetGrid=.25;
    float initialShape=1, targetShape=1;
    double lfoHz=0;
};
struct Metrics {
    double peak=0, rms=0;
    double maxFirstDifference=0;
    std::size_t firstDifferenceFrame=0;
    int firstDifferenceChannel=0;
};
struct Rendered {
    masher_test::Stereo audio;
    bool captured=false;
};
struct Observation {
    Scenario scenario;
    std::string fixture;
    std::size_t eventFrame=0, first=0, last=0;
    Metrics baseline, changed;
    double beforeEventMaxDifference=0, windowDifferencePeak=0, windowDifferenceRms=0;
    std::array<double,4> baselineAtEvent{}, changedAtEvent{}; // L[-1],L[0],R[-1],R[0]
};
inline void require(bool condition,const char* reason) {
    if(!condition)throw std::runtime_error(reason);
}
inline std::size_t frameAt(double beat) {
    return static_cast<std::size_t>(std::llround(beat*rate*60.0/tempo));
}
inline masher::Parameters settings(const Scenario& scenario) {
    auto p=masher_test::wetParams();
    p.mix=1;p.outputDb=0;p.shape=scenario.initialShape;p.tone=.85f;
    p.drive=p.space=p.movement=p.answer=p.slowDepth=p.detailDepth=0;
    p.motifDepth=0;p.fragmentStepBeats=scenario.initialGrid;
    p.legacyFragmentRead=false;p.seed=1101;
    return p;
}
inline masher_test::Stereo fixture(bool withSine) {
    const auto count=frameAt(32.0),callCount=frameAt(16.0);
    masher_test::Stereo input(count);
    constexpr std::array<double,4> tones={137,311,587,997};
    for(std::size_t i=0;i<callCount;++i) {
        const double beat=double(i)*tempo/(60.0*rate);
        const auto bar=std::min<std::size_t>(3,static_cast<std::size_t>(beat/4.0));
        const double angle=2*pi*tones[bar]*double(i)/rate;
        // Positive offset keeps a single detected source Segment. The sine is
        // the same labelled four-bar mathematical fixture as the static tests.
        input.l[i]=static_cast<float>(.20+(withSine?.08*std::sin(angle):0.0));
        input.r[i]=static_cast<float>(.18+(withSine?.07*std::sin(angle+.3):0.0));
    }
    return input;
}
inline Rendered render(const masher_test::Stereo& input,const Scenario& scenario,bool change) {
    Rendered result{input,false};
    masher::Engine engine(masher::Mode::FragmentDialogue);
    engine.prepare(rate,blockFrames);auto parameters=settings(scenario);engine.setParameters(parameters);
    const auto event=frameAt(16.0+scenario.requestedAnswerBeat);
    require(event>frameAt(16.0)&&event<input.l.size(),"Probe event is outside the reply");
    std::size_t nextControl=event;
    for(std::size_t offset=0;offset<input.l.size();) {
        if(offset==event) {
            if(change&&scenario.change==Change::Grid)parameters.fragmentStepBeats=scenario.targetGrid;
            if(change&&scenario.change==Change::Shape)parameters.shape=scenario.targetShape;
            // Baseline is split at identical event/control positions, so its
            // prefix tests exactly the same input, parameters and scheduling.
            engine.setParameters(parameters);
        }
        if(scenario.change==Change::ShapeTriangle&&offset>=event&&offset==nextControl) {
            if(change) {
                const double t=double(offset-event)/rate;
                const double triangle=(2.0/pi)*std::asin(std::sin(2*pi*scenario.lfoHz*t));
                parameters.shape=static_cast<float>(.5+.5*triangle);
                engine.setParameters(parameters);
            }
            nextControl+=controlQuantum;
        }
        auto n=std::min(blockFrames,input.l.size()-offset);
        if(offset<event)n=std::min(n,event-offset);
        else if(scenario.change==Change::ShapeTriangle)n=std::min(n,nextControl-offset);
        require(n>0,"Probe scheduler produced an empty block");
        masher::Context context;context.bpm=tempo;
        context.ppq=double(offset)*tempo/(60.0*rate);context.hasPosition=true;
        context.playing=true;context.discontinuity=offset==0;
        engine.process(result.audio.l.data()+offset,result.audio.r.data()+offset,n,context);
        offset+=n;
    }
    require(masher_test::finite(result.audio),"Probe emitted non-finite output");
    result.captured=engine.getStatus().hasCapturedAudio;
    require(result.captured,"Probe failed to capture a complete four-bar source");
    return result;
}
inline Metrics measure(const masher_test::Stereo& audio,std::size_t first,std::size_t last) {
    require(first>0&&first<last&&last<=audio.l.size(),"Bad probe measurement window");
    Metrics metrics;double energy=0;
    for(std::size_t i=first;i<last;++i)for(int channel=0;channel<2;++channel) {
        const auto& samples=channel==0?audio.l:audio.r;
        const double sample=samples[i],difference=std::abs(sample-double(samples[i-1]));
        metrics.peak=std::max(metrics.peak,std::abs(sample));energy+=sample*sample;
        if(difference>metrics.maxFirstDifference) {
            metrics.maxFirstDifference=difference;metrics.firstDifferenceFrame=i;metrics.firstDifferenceChannel=channel;
        }
    }
    metrics.rms=std::sqrt(energy/(2.0*double(last-first)));
    return metrics;
}
inline Observation observe(const masher_test::Stereo& input,const Scenario& scenario,const std::string& fixtureName) {
    const auto baseline=render(input,scenario,false),changed=render(input,scenario,true);
    Observation result;result.scenario=scenario;result.fixture=fixtureName;
    result.eventFrame=frameAt(16.0+scenario.requestedAnswerBeat);
    const auto pre=static_cast<std::size_t>(std::llround(.020*rate));
    const auto post=static_cast<std::size_t>(std::llround(.080*rate));
    result.first=result.eventFrame-pre;result.last=std::min(input.l.size(),result.eventFrame+post);
    result.baseline=measure(baseline.audio,result.first,result.last);
    result.changed=measure(changed.audio,result.first,result.last);
    require(masher_test::rms(baseline.audio.l,frameAt(16.0),baseline.audio.l.size())>0,
            "Probe baseline has no audible-path reply samples");
    double energy=0;
    for(std::size_t i=0;i<input.l.size();++i)for(int channel=0;channel<2;++channel) {
        const auto& a=channel==0?baseline.audio.l:baseline.audio.r;
        const auto& b=channel==0?changed.audio.l:changed.audio.r;
        const double difference=double(b[i])-a[i];
        if(i<result.eventFrame)result.beforeEventMaxDifference=std::max(result.beforeEventMaxDifference,std::abs(difference));
        if(i>=result.first&&i<result.last) {
            result.windowDifferencePeak=std::max(result.windowDifferencePeak,std::abs(difference));energy+=difference*difference;
        }
    }
    require(result.beforeEventMaxDifference==0,"Baseline and changed render differ before the scheduled parameter event");
    result.windowDifferenceRms=std::sqrt(energy/(2.0*double(result.last-result.first)));
    const auto i=result.eventFrame;
    result.baselineAtEvent={baseline.audio.l[i-1],baseline.audio.l[i],baseline.audio.r[i-1],baseline.audio.r[i]};
    result.changedAtEvent={changed.audio.l[i-1],changed.audio.l[i],changed.audio.r[i-1],changed.audio.r[i]};
    return result;
}
inline const char* changeName(Change change) {
    return change==Change::Grid?"grid_step":change==Change::Shape?"shape_step":"shape_triangle_lfo";
}
inline std::vector<Scenario> scenarios() {
    std::vector<Scenario> result;
    const std::array<double,6> gridOffsets={.02,.20,.30,.49,.76,1.30};
    for(int direction=0;direction<2;++direction)for(std::size_t n=0;n<gridOffsets.size();++n) {
        Scenario s;s.id="grid_"+std::to_string(direction)+"_offset_"+std::to_string(n);
        s.change=Change::Grid;s.requestedAnswerBeat=gridOffsets[n];s.initialGrid=direction?1.0:.25;s.targetGrid=direction?.25:1.0;
        result.push_back(s);
    }
    const std::array<double,5> shapeOffsets={.10,.40,.46,.70,.90};
    for(int direction=0;direction<2;++direction)for(std::size_t n=0;n<shapeOffsets.size();++n) {
        Scenario s;s.id="shape_"+std::to_string(direction)+"_offset_"+std::to_string(n);
        s.change=Change::Shape;s.requestedAnswerBeat=shapeOffsets[n];s.initialGrid=s.targetGrid=1;
        s.initialShape=direction?0.0f:1.0f;s.targetShape=direction?1.0f:0.0f;result.push_back(s);
    }
    for(double hz:{4.0,20.0}) {
        Scenario s;s.id=hz==4.0?"shape_triangle_4hz":"shape_triangle_20hz";
        s.change=Change::ShapeTriangle;s.requestedAnswerBeat=.70;s.initialGrid=s.targetGrid=1;
        s.initialShape=s.targetShape=.5f;s.lfoHz=hz;result.push_back(s);
    }
    return result;
}
inline void jsonMetrics(std::ostream& out,const Metrics& metrics) {
    out<<"{\"peak\":"<<metrics.peak<<",\"rms\":"<<metrics.rms
       <<",\"max_first_difference\":"<<metrics.maxFirstDifference
       <<",\"max_first_difference_frame\":"<<metrics.firstDifferenceFrame
       <<",\"max_first_difference_channel\":\""<<(metrics.firstDifferenceChannel==0?"left":"right")<<"\"}";
}
inline void jsonSamples(std::ostream& out,const std::array<double,4>& samples) {
    out<<'[';for(std::size_t n=0;n<samples.size();++n){if(n)out<<',';out<<samples[n];}out<<']';
}
inline void writeResults(const std::filesystem::path& output,const std::vector<Observation>& results) {
    std::ofstream json(output/"fragment_lfo_probe.json",std::ios::out|std::ios::binary);
    std::ofstream csv(output/"fragment_lfo_probe.csv",std::ios::out|std::ios::binary);
    require(json.good()&&csv.good(),"Cannot create probe results");json<<std::setprecision(17);csv<<std::setprecision(17);
    json<<"{\n\"schema\":\"HuaiDJ.FragmentLfoProbe.1\",\n"
        <<"\"scope\":\"Engine-level scheduled controls; not actual Live, host automation, or listening acceptance\",\n"
        <<"\"source\":\"Original mathematical DC and DC-offset four-bar labelled sine fixture; four-bar call then four-bar reply\",\n"
        <<"\"sample_rate\":"<<rate<<",\"bpm\":"<<tempo<<",\"frames\":"<<frameAt(32.0)
        <<",\"nominal_block_frames\":"<<blockFrames<<",\"lfo_control_quantum_frames\":"<<controlQuantum
        <<",\"legacy_fragment_read\":false,\"wet_mix\":1,\"output_db\":0,\"seed\":1101,\n"
        <<"\"window_pre_seconds\":0.02,\"window_post_seconds\":0.08,\n"
        <<"\"first_difference_definition\":\"max(abs(y[n]-y[n-1])) over both channels and the stated window; not a listening threshold\",\n"
        <<"\"triangle_definition\":\"Shape=0.5+asin(sin(2*pi*hz*t))/pi after event, updated each 64 frames; baseline stays at 0.5\",\n"
        <<"\"probe_execution_valid\":true,\"all_output_finite\":true,\"quality_verdict\":\"UNASSESSED\",\n\"cases\":[\n";
    csv<<"id,fixture,change,requested_answer_beat,event_frame,actual_answer_beat,window_first,window_last_exclusive,initial_grid_beats,target_grid_beats,initial_shape,target_shape,lfo_hz,baseline_peak,changed_peak,baseline_rms,changed_rms,baseline_max_first_difference,changed_max_first_difference,changed_first_difference_frame,changed_first_difference_channel,prefix_max_difference,window_delta_peak,window_delta_rms\n";
    for(std::size_t n=0;n<results.size();++n) {
        const auto& r=results[n];const auto& s=r.scenario;
        if(n)json<<",\n";
        json<<"{\"id\":\""<<r.fixture<<'_'<<s.id<<"\",\"fixture\":\""<<r.fixture
            <<"\",\"change\":\""<<changeName(s.change)<<"\",\"requested_answer_beat\":"<<s.requestedAnswerBeat
            <<",\"event_frame\":"<<r.eventFrame<<",\"actual_ppq\":"<<double(r.eventFrame)*tempo/(60.0*rate)
            <<",\"actual_answer_beat\":"<<double(r.eventFrame)*tempo/(60.0*rate)-16.0
            <<",\"window_first\":"<<r.first<<",\"window_last_exclusive\":"<<r.last
            <<",\"initial_grid_beats\":"<<s.initialGrid<<",\"target_grid_beats\":"<<s.targetGrid
            <<",\"initial_shape\":"<<s.initialShape<<",\"target_shape\":"<<s.targetShape<<",\"lfo_hz\":"<<s.lfoHz
            <<",\"before_event_max_difference\":"<<r.beforeEventMaxDifference
            <<",\"window_delta_peak\":"<<r.windowDifferencePeak<<",\"window_delta_rms\":"<<r.windowDifferenceRms<<",\"baseline\":";
        jsonMetrics(json,r.baseline);json<<",\"changed\":";jsonMetrics(json,r.changed);
        json<<",\"event_samples_order\":\"L[-1],L[0],R[-1],R[0]\",\"baseline_event_samples\":";
        jsonSamples(json,r.baselineAtEvent);json<<",\"changed_event_samples\":";jsonSamples(json,r.changedAtEvent);json<<'}';
        csv<<r.fixture<<'_'<<s.id<<','<<r.fixture<<','<<changeName(s.change)<<','<<s.requestedAnswerBeat<<','<<r.eventFrame<<','
           <<double(r.eventFrame)*tempo/(60.0*rate)-16.0<<','<<r.first<<','<<r.last<<','<<s.initialGrid<<','<<s.targetGrid<<','
           <<s.initialShape<<','<<s.targetShape<<','<<s.lfoHz<<','<<r.baseline.peak<<','<<r.changed.peak<<','
           <<r.baseline.rms<<','<<r.changed.rms<<','<<r.baseline.maxFirstDifference<<','<<r.changed.maxFirstDifference<<','
           <<r.changed.firstDifferenceFrame<<','<<(r.changed.firstDifferenceChannel==0?"left":"right")<<','
           <<r.beforeEventMaxDifference<<','<<r.windowDifferencePeak<<','<<r.windowDifferenceRms<<'\n';
    }
    json<<"\n]}\n";json.flush();csv.flush();require(json.good()&&csv.good(),"Writing probe results failed");
}
inline int run(const std::filesystem::path& requestedOutput) {
    require(requestedOutput.is_absolute(),"Probe output must be an absolute F: directory");
    const auto volume=requestedOutput.root_name().string();
    require(volume.size()==2&&std::toupper(static_cast<unsigned char>(volume[0]))=='F'&&volume[1]==':',
            "Probe output must be on local F:; network paths are not accepted");
    for(const auto& component:requestedOutput)require(component!="..","Probe output must not contain parent traversal");
    const auto output=requestedOutput.lexically_normal();
    require(!std::filesystem::exists(output)&&!std::filesystem::is_symlink(std::filesystem::symlink_status(output)),
            "Probe output already exists; no overwrite is permitted");
    require(std::filesystem::is_directory(output.parent_path()),"Probe output parent must already exist");
    require(std::filesystem::create_directory(output),"Cannot create the new probe output directory");
    std::vector<Observation> observations;const auto cases=scenarios();observations.reserve(cases.size()*2);
    for(bool sine:{false,true}) {
        const auto input=fixture(sine);const std::string name=sine?"dc_offset_sine":"dc";
        for(const auto& scenario:cases)observations.push_back(observe(input,scenario,name));
    }
    writeResults(output,observations);
    std::cout<<"FRAGMENT LFO PROBE cases="<<observations.size()
             <<" finite=true prefix_identical=true; observations only, no Live/listening/quality pass\n";
    return 0;
}
} // namespace fragment_lfo_probe
