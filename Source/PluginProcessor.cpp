#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <algorithm>
#include <locale>
#include <sstream>
#include <set>

namespace {
constexpr int modeIndex = MASHER_MODE;
constexpr double slowRates[] = {4, 8, 16, 32, 64};
constexpr double detailRates[] = {.25, .5, 1, 2, 4, 8};
constexpr double motifRates[] = {4, 8, 16};
const char* titles[] = {"Masher Sample Morph", "Masher Deep Current", "Masher Fragment Reply", "Masher Dub Relay", "Masher Tape Loom"};
masher::Mode currentMode() { return static_cast<masher::Mode>(modeIndex); }
}
juce::AudioProcessorValueTreeState::ParameterLayout MasherProcessor::layout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto f=[&](const char* id,const char* name,float def) {
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(id,1),name,
                    juce::NormalisableRange<float>(0,1,.001f),def));
    };
    f("shape",modeIndex==0?"Stretch / Grain":modeIndex==1?"Contour":modeIndex==2?"Fragment Size":modeIndex==3?"Echo Spread":"Elastic Time",.45f);
    f("tone",modeIndex==4?"Tape Tone":modeIndex==3?"Echo Tone":"Tone",.58f);
    f("drive",modeIndex==4?"Tape Colour":modeIndex==3?"Echo Character":"Character",modeIndex==4?.24f:modeIndex==3?.18f:.25f);
    f("space",modeIndex==4?"Tape Memory":modeIndex==3?"Feedback":"Space",modeIndex==4?.45f:modeIndex==3?.55f:.22f);
    f("answer",modeIndex==4?"Answer Bend":modeIndex==3?"Duck / Throw":"Reply",.55f);
    f("movement",modeIndex==4?"Tape Motion":modeIndex==3?"Stereo Motion":"Motion",modeIndex==4?.55f:.45f);
    f("mix","Mix",modeIndex==4?.34f:modeIndex==3?.30f:modeIndex==1?.32f:.38f);
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID("output",1),
                "Output",juce::NormalisableRange<float>(-18,6,.1f),-3.0f));
    f("slowdepth","Long Depth",modeIndex==4?.45f:.35f);
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID("slowrate",1),
                "Long Cycle",juce::StringArray{"1 bar","2 bars","4 bars","8 bars","16 bars"},3));
    f("detaildepth","Detail Depth",modeIndex==4?.12f:modeIndex==1?.08f:.15f);
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID("detailrate",1),
                "Detail Cycle",juce::StringArray{"1/16 note","1/8 note","1/4 note","1/2 note","1 bar","2 bars"},4));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("hold",1),"Hold",false));
    if(modeIndex==2)p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID("grid",1),
                "Fragment Grid",juce::StringArray{"1/16 note","1/8 note","1/4 note"},0));
    // Append new IDs: original parameter ordering remains stable.
    f("motifdepth","Motif Depth",modeIndex==4?.18f:.20f);
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID("motifrate",1),
                "Motif Cycle",juce::StringArray{"1 bar / 1/16 grid","2 bars / 1/8 grid","4 bars / 1/4 grid"},0));
    return {p.begin(),p.end()};
}
MasherProcessor::MasherProcessor()
    : AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
      state(*this,nullptr,"MasherState",layout()),engine(currentMode()) {
    // Resolve IDs once, outside processBlock. APVTS parameter adapters survive
    // replaceState, so audio reads need no temporary String or map lookup.
    constexpr const char* ids[RawCount]={"shape","tone","drive","space","answer","movement",
        "mix","output","slowdepth","slowrate","detaildepth","detailrate","hold","grid","motifdepth","motifrate"};
    for(int i=0;i<RawCount;++i)
        if(i!=Grid||modeIndex==2)rawParameters[static_cast<std::size_t>(i)]=state.getRawParameterValue(ids[i]);
}
const juce::String MasherProcessor::getName() const { return titles[modeIndex]; }
double MasherProcessor::getTailLengthSeconds() const { return modeIndex==3?240.0:32.0; }
bool MasherProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    return l.getMainInputChannelSet()==l.getMainOutputChannelSet()
        && (l.getMainOutputChannelSet()==juce::AudioChannelSet::stereo());
}
void MasherProcessor::prepareToPlay(double sampleRate,int maxBlock) {
    sampleRateSupported=std::isfinite(sampleRate)&&sampleRate>=8000&&sampleRate<=192000;
    sr=sampleRateSupported?sampleRate:48000.0;
    if(sampleRateSupported)engine.prepare(sr,static_cast<std::size_t>(std::max(1,maxBlock)));
    internalBeat=expectedBeat=0; hadBeat=false; clearRequested=false;
    handledHomeRevision=homeRevision.load();returningHome=false;homeProgress=0.0f;
    // prepare() cleared temporary engine audio. Publish that fact immediately:
    // a suspended host may not deliver another callback before the UI is read.
    captured=false;waiting=sampleRateSupported.load()&&modeIndex==2;synced=false;
}
float MasherProcessor::value(RawParameter id) const noexcept {
    const auto* raw=rawParameters[static_cast<std::size_t>(id)];
    return raw?raw->load():0.0f;
}
void MasherProcessor::requestHome() {
    homeRevision.fetch_add(1); // Arm before either parameter can reach dry.
    for (const auto* id : {"mix", "output"}) {
        auto* parameter=state.getParameter(id);
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(parameter->convertTo0to1(0.0f));
        parameter->endChangeGesture();
    }
    homeRevision.fetch_add(1); // Commit both targets as one audio action.
}
void MasherProcessor::processBlock(juce::AudioBuffer<float>& b,juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals; midi.clear();
    if(!sampleRateSupported)return;
    if(b.getNumChannels()<2) return;
    for(int c=2;c<b.getNumChannels();++c)b.clear(c,0,b.getNumSamples());
    masher::Context ctx; ctx.ppq=internalBeat;ctx.hasPosition=false;
    if(auto* playHead=getPlayHead()) {
        if(auto pos=playHead->getPosition()) {
            ctx.playing=pos->getIsPlaying();
            if(auto bpm=pos->getBpm();bpm&&std::isfinite(*bpm)&&*bpm>=20&&*bpm<=300)ctx.bpm=*bpm;
            if(auto beat=pos->getPpqPosition();beat&&std::isfinite(*beat)&&*beat>=0) {
                ctx.ppq=*beat;ctx.hasPosition=true;
            }
            if(auto ts=pos->getTimeSignature()) {ctx.numerator=ts->numerator;ctx.denominator=ts->denominator;}
        }
    }
    const bool clear=clearRequested.exchange(false);
    const double tolerance=std::max(.02,2.0*b.getNumSamples()*ctx.bpm/(60*sr));
    ctx.discontinuity=clear||(ctx.hasPosition&&hadBeat&&std::abs(ctx.ppq-expectedBeat)>tolerance);
    if(clear)engine.reset();
    const auto homeBefore=homeRevision.load();
    masher::Parameters p;
    p.shape=value(Shape);p.tone=value(Tone);p.drive=value(Drive);p.space=value(Space);
    p.answer=value(Answer);p.movement=value(Movement);p.mix=value(Mix);p.outputDb=value(Output);
    p.slowDepth=value(SlowDepth);p.detailDepth=value(DetailDepth);
    p.motifDepth=value(MotifDepth);
    p.legacyFragmentRead=legacyFragmentRead.load();
    p.motifBeats=motifRates[juce::jlimit(0,2,juce::roundToInt(value(MotifRate)))];
    p.slowBeats=slowRates[juce::jlimit(0,4,juce::roundToInt(value(SlowRate)))];
    p.detailBeats=detailRates[juce::jlimit(0,5,juce::roundToInt(value(DetailRate)))];
    p.hold=value(Hold)>.5f;
    if(modeIndex==2) {constexpr double grids[]={.25,.5,1.0};p.fragmentStepBeats=grids[juce::jlimit(0,2,juce::roundToInt(value(Grid)))];}
    const auto homeAfter=homeRevision.load();
    const bool homeStable=homeBefore==homeAfter && (homeAfter&1u)==0;
    if(!homeStable) {
        // Do not expose a half-committed dry target to the exact-bypass path.
        const auto prior=engine.getParameters();p.mix=prior.mix;p.outputDb=prior.outputDb;
    }
    engine.setParameters(p);
    if(homeStable && homeAfter!=handledHomeRevision) {
        handledHomeRevision=homeAfter;
        if(p.mix==0.0f && p.outputDb==0.0f && !clear) {
            const double bar=(ctx.numerator>0 && ctx.denominator>0)
                ? double(ctx.numerator)*4.0/double(ctx.denominator) : 4.0;
            engine.beginHome(bar);
        }
    }
    engine.process(b.getWritePointer(0),b.getWritePointer(1),static_cast<std::size_t>(b.getNumSamples()),ctx);
    expectedBeat=ctx.ppq+(ctx.playing?b.getNumSamples()*ctx.bpm/(60*sr):0);
    internalBeat=expectedBeat; hadBeat=ctx.hasPosition;
    const auto s=engine.getStatus();captured=s.hasCapturedAudio;waiting=s.waitingForCall;
    returningHome=s.homeActive;homeProgress=static_cast<float>(s.homeProgress);
    synced=ctx.hasPosition&&ctx.numerator==4&&ctx.denominator==4;
}
const juce::String MasherProcessor::getProgramName(int i) {
    return i==1?"Vivid":i==2?"Subtle":"Ready";
}
void MasherProcessor::setCurrentProgram(int i) {
    i=juce::jlimit(0,2,i);program=i;
    auto set=[&](const char* id,float v) { if(auto* p=state.getParameter(id)) {
        p->beginChangeGesture();p->setValueNotifyingHost(p->convertTo0to1(v));p->endChangeGesture();}};
    set("shape",i==1?(modeIndex==4?.65f:.7f):.45f);set("tone",i==1?.67f:.58f);
    set("drive",modeIndex==4?(i==1?.40f:i==2?.12f:.24f):modeIndex==3?(i==1?.35f:i==2?.12f:.18f):(i==1?.4f:.25f));
    set("space",modeIndex==4?(i==1?.62f:i==2?.28f:.45f):modeIndex==3?(i==1?.70f:i==2?.35f:.55f):(i==1?.35f:i==2?.12f:.22f));set("answer",i==1?.75f:.55f);
    set("movement",modeIndex==4?(i==1?.75f:i==2?.25f:.55f):(i==1?.65f:i==2?.2f:.45f));
    set("mix",modeIndex==4?(i==1?.52f:i==2?.22f:.34f):modeIndex==3?(i==1?.45f:i==2?.20f:.30f):(i==1?.55f:i==2?.2f:(modeIndex==1?.32f:.38f)));
    set("output",-3);set("slowdepth",modeIndex==4?(i==1?.65f:i==2?.20f:.45f):(i==1?.55f:i==2?.18f:.35f));
    set("detaildepth",modeIndex==4?(i==1?.22f:i==2?.04f:.12f):(i==1?.25f:i==2?.05f:(modeIndex==1?.08f:.15f)));
    set("slowrate",3);set("detailrate",4);set("hold",0);clearRequested=true;
    set("motifdepth",modeIndex==4?(i==1?.35f:i==2?.05f:.18f):(i==1?.45f:i==2?.08f:.20f));set("motifrate",0);
    if(modeIndex==2)set("grid",0);
    legacyFragmentRead=false;
}
juce::String MasherProcessor::statusText() const {
    if(!sampleRateSupported)return "Unsupported sample rate: use 8 - 192 kHz (dry passthrough)";
    juce::String time=synced.load()?"SYNC | 4/4":"INTERNAL TIME / non-4/4";
    if(returningHome.load())return time+"   |   Returning home "+juce::String(homeProgress.load()*100.0f,0)+" %";
    if(modeIndex==4)return time+"   |   Tape memory: Hold stops new input";
    if(modeIndex==3)return time+"   |   Dual echoes: Hold stops new input";
    if(modeIndex==1)return time+"   |   Play a sustained sound";
    if(waiting.load())return time+"   |   Waiting for a complete 4-bar call";
    return time+(captured.load()?"   |   Audio captured":"   |   Feed audio to capture");
}
void MasherProcessor::getStateInformation(juce::MemoryBlock& dest) {
    auto tree=state.copyState();tree.setProperty("schema",2,nullptr);tree.setProperty("mode",modeIndex,nullptr);
    tree.setProperty("program",program.load(),nullptr);
    tree.setProperty("fragmentReadMode",legacyFragmentRead.load()?"legacy":"positioned",nullptr);
    if(auto xml=tree.createXml())copyXmlToBinary(*xml,dest);
}
void MasherProcessor::setStateInformation(const void* data,int bytes) {
    if(!data||bytes<1||bytes>4*1024*1024)return;
    auto xml=getXmlFromBinary(data,bytes);
    const auto schema=xml?xml->getIntAttribute("schema",-1):-1;
    if(!xml||!xml->hasTagName("MasherState")||(schema!=1&&schema!=2)
       ||xml->getIntAttribute("mode",-1)!=modeIndex)return;
    const auto readMode=schema==1?juce::String("legacy"):
        xml->getStringAttribute("fragmentReadMode","legacy");
    if(readMode!="legacy"&&readMode!="positioned")return;
    std::set<juce::String> seen;
    std::vector<std::pair<juce::RangedAudioParameter*,float>> restored;
    for(auto* child=xml->getFirstChildElement();child;child=child->getNextElement()) {
        if(!child->hasTagName("PARAM"))return;
        const auto id=child->getStringAttribute("id");auto* p=state.getParameter(id);
        if(schema==1&&(id=="motifdepth"||id=="motifrate"))return;
        const auto raw=child->getStringAttribute("value");
        if(!p||raw.isEmpty()||!seen.insert(id).second)return;
        // This is host preset restoration, not the audio callback. Keep strict,
        // locale-independent parsing on standard libraries without floating from_chars.
        const auto token=raw.toStdString();
        if(token.front()=='+')return;
        std::istringstream input(token);
        input.imbue(std::locale::classic());
        double v=0;
        if(!(input>>std::noskipws>>v)||!input.eof())return;
        if(v==0.0) {
            const auto significand=token.substr(0,token.find_first_of("eE"));
            if(significand.find_first_of("123456789")!=std::string::npos)return;
        }
        const auto range=p->getNormalisableRange();
        if(!std::isfinite(v)||v<range.start||v>range.end)return;
        restored.emplace_back(p,range.snapToLegalValue(static_cast<float>(v)));
    }
    const auto expected=static_cast<std::size_t>(getParameters().size()-(schema==1?2:0));
    if(seen.size()!=expected)return;
    if(schema==1) {
        // Preserve existing songs: new motion is off for imported legacy states.
        // Selecting a new factory preset explicitly enables its motif setting.
        for(const auto* id:{"motifdepth","motifrate"}) {
            auto* child=xml->createNewChildElement("PARAM");
            child->setAttribute("id",id);child->setAttribute("value",0.0);
            restored.emplace_back(state.getParameter(id),0.0f);
        }
    }
    auto tree=juce::ValueTree::fromXml(*xml);
    if(tree.isValid()) {
        state.replaceState(tree);
        // A host may send a fractional value to a discrete parameter. JUCE's
        // APVTS raw value is already snapped and can skip an "unchanged" write,
        // leaving AudioParameterBool::getValue() at that fractional host value.
        // Explicitly restore each validated parameter as well as the tree.
        for(const auto& item:restored)
            item.first->setValueNotifyingHost(item.first->convertTo0to1(item.second));
        legacyFragmentRead=readMode=="legacy";
        program=juce::jlimit(0,2,xml->getIntAttribute("program",0));clearRequested=true;
    }
}
juce::AudioProcessorEditor* MasherProcessor::createEditor() {return new MasherEditor(*this);}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {return new MasherProcessor();}

