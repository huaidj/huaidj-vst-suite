// Linux offline VST3 ABI test host. No device, graphics, file-backed audio or timers.
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include <dlfcn.h>
#include <algorithm>
#include <atomic>
#include <array>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <vector>
using namespace Steinberg;
using namespace Steinberg::Vst;
using std::string;
using std::vector;
using PCM=vector<float>;
using Points=vector<std::pair<int32,double>>;
void need(bool b,string s) { if(!b)throw std::runtime_error(s); }
void ok(tresult r,string s){need(r==kResultOk,s+" result="+std::to_string(r));}
template<typename T> void report(string k,T v){std::cout<<k<<"="<<v<<"\n";}
string hexuid(const TUID id){
    std::ostringstream s;
    for(int i=0;i<16;i++)s<<std::uppercase<<std::hex<<std::setw(2)<<std::setfill('0')<<int((unsigned char)id[i]);
    return s.str();
}
string ascii(const TChar* s){string v;for(int i=0;i<128&&s[i];i++)v+=s[i]<128?(char)s[i]:'?';return v;}
template<typename T> struct Interface: T {
    std::atomic<uint32> refs{1};
    tresult PLUGIN_API queryInterface(const TUID iid,void** p)override{
        *p=nullptr;
        if(!FUnknownPrivate::iidEqual(T::iid,iid)&&!FUnknownPrivate::iidEqual(FUnknown::iid,iid))return kNoInterface;
        *p=static_cast<T*>(this);addRef();return kResultOk;
    }
    uint32 PLUGIN_API addRef()override{return ++refs;}
    uint32 PLUGIN_API release()override{auto n=--refs;if(!n)delete this;return n;}
    virtual ~Interface()=default;
};
struct Handler:Interface<IComponentHandler>{
    tresult PLUGIN_API beginEdit(ParamID)override{return kResultOk;}
    tresult PLUGIN_API endEdit(ParamID)override{return kResultOk;}
    tresult PLUGIN_API performEdit(ParamID,ParamValue)override{return kResultOk;}
    tresult PLUGIN_API restartComponent(int32)override{return kResultOk;}
};
struct Queue:Interface<IParamValueQueue>{
    ParamID id;Points points;
    Queue(ParamID i,Points v):id(i),points(std::move(v)){}
    ParamID PLUGIN_API getParameterId()override{return id;}
    int32 PLUGIN_API getPointCount()override{return int32(points.size());}
    tresult PLUGIN_API getPoint(int32 i,int32& o,ParamValue& v)override{
        if(i<0||i>=getPointCount())return kInvalidArgument;
        o=points[i].first;v=points[i].second;return kResultOk;
    }
    tresult PLUGIN_API addPoint(int32,ParamValue,int32&)override{return kNotImplemented;}
};
struct Changes:Interface<IParameterChanges>{
    vector<IPtr<Queue>> q;
    int32 PLUGIN_API getParameterCount()override{return int32(q.size());}
    IParamValueQueue* PLUGIN_API getParameterData(int32 i)override{
        if(i<0||i>=getParameterCount())return nullptr;return q[i].get();
    }
    IParamValueQueue* PLUGIN_API addParameterData(const ParamID&,int32&)override{return nullptr;}
    void add(ParamID id,Points p){q.push_back(owned(new Queue(id,std::move(p))));}
};
struct Module{
    void* handle=nullptr;
    IPluginFactory* factory=nullptr;
    TUID cid{},controller{};
    IPtr<HostApplication> host=owned(new HostApplication());
    Module(const char* path,string product,string componentID,string controllerID){
        handle=dlopen(path,RTLD_LOCAL|RTLD_NOW);
        if(!handle)throw std::runtime_error(dlerror());
        auto enter=(bool(*)(void*))dlsym(handle,"ModuleEntry");
        auto get=(IPluginFactory*(*)())dlsym(handle,"GetPluginFactory");
        need(enter&&get&&enter(handle),"ModuleEntry");
        factory=get();need(factory,"factory");
        if(FUnknownPtr<IPluginFactory3> v3{factory})v3->setHostContext(host);
        int found=0;
        for(int i=0;i<factory->countClasses();i++){
            PClassInfo c{};ok(factory->getClassInfo(i,&c),"class info");
            if(hexuid(c.cid)==componentID){need(c.name==product,"product");memcpy(cid,c.cid,16);found|=1;}
            if(hexuid(c.cid)==controllerID){memcpy(controller,c.cid,16);found|=2;}
        }
        need(found==3,"CID mismatch");
        report("product",product);report("component",hexuid(cid));report("controller",hexuid(controller));
    }
    void close(){
        factory->release();factory=nullptr;
        auto out=(bool(*)())dlsym(handle,"ModuleExit");
        need(out&&out(),"ModuleExit");need(dlclose(handle)==0,"dlclose");
        report("exit_ok",1);
    }
};
template<class T> IPtr<T> make(IPluginFactory* f,const TUID id){
    T* v=nullptr;ok(f->createInstance(id,T::iid,(void**)&v),"factory.createInstance");need(v,"null result");return owned(v);
}
PCM stimulus(int n,int from=0){
    PCM x(2*n);
    for(int j=0;j<n;j++){x[j]=float(1+((j+from)*7)%23)/128;x[j+n]=-float(1+((j+from)*11)%19)/128;}
    return x;
}
double delta(const PCM& a,const PCM& b){
    need(a.size()==b.size(),"length mismatch");double d=0;
    for(size_t i=0;i<a.size();i++){need(std::isfinite(a[i])&&std::isfinite(b[i]),"nonfinite sample");d=std::max(d,std::abs(double(a[i])-b[i]));}
    return d;
}
struct Unit{
    IPtr<Handler> handler=owned(new Handler);
    IPtr<IComponent> c;
    IPtr<IEditController> e;
    FUnknownPtr<IAudioProcessor> p;
    FUnknownPtr<IConnectionPoint> cp,ep;
    ParamID output=0,mix=0,tone=0,bypass=0;
    vector<ParamID> ids;
    bool active=false;
    Unit(Module& m):c(make<IComponent>(m.factory,m.cid)),p(c.get()),cp(c.get()){
        need(p&&cp,"component interfaces");ok(c->initialize(m.host),"component.init");
        TUID ctrl{};ok(c->getControllerClassId(ctrl),"controller ID");need(!memcmp(ctrl,m.controller,16),"controller mismatch");
        e=make<IEditController>(m.factory,ctrl);
        ok(e->initialize(m.host),"controller.init");ok(e->setComponentHandler(handler),"handler");
        ep=FUnknownPtr<IConnectionPoint>(e.get());need(ep,"controller connection");
        ok(cp->connect(ep),"connect cp");ok(ep->connect(cp),"connect ep");
        int mask=0;
        for(int i=0;i<e->getParameterCount();i++){
            ParameterInfo v{};ok(e->getParameterInfo(i,v),"parameter");
            const string name=ascii(v.title);ids.push_back(v.id);
            if(name=="Output"){output=v.id;mask|=1;need(v.flags&ParameterInfo::kCanAutomate,"output flags");}
            if(name=="Mix"){mix=v.id;mask|=2;}
            if(name=="Tone"||name=="Echo Tone"||name=="Tape Tone"){tone=v.id;mask|=4;}
            if(v.flags&ParameterInfo::kIsBypass){bypass=v.id;mask|=8;need(v.stepCount==1,"bypass steps");}
        }
        need(mask==15,"parameter catalogue "+std::to_string(mask));
    }
    void start(double sr=48000){
        need(!active,"already active");SpeakerArrangement stereo=SpeakerArr::kStereo;
        ok(p->canProcessSampleSize(kSample32),"float32");ok(p->setBusArrangements(&stereo,1,&stereo,1),"stereo");
        for(auto d:{kInput,kOutput})ok(c->activateBus(kAudio,d,0,true),"activate bus");
        ProcessSetup s{kRealtime,kSample32,512,sr};
        ok(p->setupProcessing(s),"setup");ok(c->setActive(true),"activate");ok(p->setProcessing(true),"start");active=true;
    }
    void stop(){if(active){ok(p->setProcessing(false),"stop");ok(c->setActive(false),"deactivate");active=false;}}
    ~Unit(){
        if(active){p->setProcessing(false);c->setActive(false);}
        ep->disconnect(cp);cp->disconnect(ep);e->setComponentHandler(nullptr);
        e->terminate();c->terminate();
    }
    PCM render(int n,Changes* ch=nullptr,int from=0,ProcessContext* ctx=nullptr,bool alias=false,bool silent=false){
        need(active&&n>=1&&n<=512,"render bounds");
        if(ch)for(auto& q:ch->q)for(auto& [off,v]:q->points)need(off>=0&&off<n&&v>=0&&v<=1,"point bounds");
        auto x=silent?PCM(2*n,0.f):stimulus(n,from);PCM y(2*n,NAN);float* in[]={x.data(),x.data()+n};float* out[]={y.data(),y.data()+n};
        AudioBusBuffers a{},b{};a.numChannels=b.numChannels=2;a.channelBuffers32=in;b.channelBuffers32=alias?in:out;
        ProcessData data{};data.processMode=kRealtime;data.symbolicSampleSize=kSample32;
        data.numInputs=data.numOutputs=1;data.inputs=&a;data.outputs=&b;data.numSamples=n;
        data.processContext=ctx;data.inputParameterChanges=ch;
        ok(p->process(data),"process");auto& result=alias?x:y;delta(result,result);return result;
    }
};

// Compare a single host block to separate host calls over the same PCM.
// No render callback is shared with the implementation under test.
struct Test {
    int size;
    Points output, bypass;
    double rate;
    bool playing;
    bool cycle=false, extra=false, noTempo=false;
};
PCM render(Module& module,const Test& t,bool split,bool reverse=false,bool alias=false){
    Unit u(module);
    u.start(t.rate);
    u.render(256);
    std::map<int,bool> cuts{{0,true},{t.size,true}};
    if(split)for(auto* lane:{&t.output,&t.bypass}){
        for(size_t i=1;i<lane->size();++i)
            if((*lane)[i].second!=(*lane)[i-1].second)cuts[(*lane)[i].first]=true;
    }
    PCM block(2*t.size);
    for(auto it=cuts.begin();it->first<t.size;++it){
        int pos=it->first,n=std::next(it)->first-pos;
        Changes changes;
        for(bool gate:{reverse,!reverse}){
            auto points=gate?t.bypass:t.output;
            if(points.empty())continue;
            if(split){
                double v=points.front().second;
                for(auto [off,x]:points)if(off<=pos)v=x;
                points={{0,v}};
            }
            changes.add(gate?u.bypass:u.output,std::move(points));
        }
        if(t.extra)changes.add(u.mix,{{0,.7}});
        ProcessContext ctx{};
        ctx.state=ProcessContext::kPlaying|ProcessContext::kTempoValid|ProcessContext::kProjectTimeMusicValid;
        if(t.cycle)ctx.state|=ProcessContext::kCycleActive;
        if(t.noTempo)ctx.state&=~ProcessContext::kTempoValid;
        ctx.sampleRate=t.rate;ctx.tempo=128;ctx.projectTimeSamples=90000+pos;
        ctx.projectTimeMusic=4+pos*ctx.tempo/(60*t.rate);
        auto part=u.render(n,&changes,pos,t.playing?&ctx:nullptr,alias);
        for(int c=0;c<2;++c)
            std::copy_n(part.begin()+c*n,n,block.begin()+c*t.size+pos);
    }
    // Compare the next block too, including terminal parameter and bypass state.
    auto tail=u.render(128);
    block.insert(block.end(),tail.begin(),tail.end());
    u.stop();
    return block;
}
// The delay is excited only before bypass. Any output after release must
// come from its history. Keep engine input identical in the no-gap control.
PCM releaseTail(Module& m, int dryFrames, bool stepped, int jumpFrames=0, int block=512){
    Unit u(m);
    u.start(48000);
    ProcessContext ctx{};
    ctx.state=ProcessContext::kPlaying|ProcessContext::kTempoValid|ProcessContext::kProjectTimeMusicValid;
    ctx.sampleRate=48000;ctx.tempo=120;
    int cursor=0;
    auto run=[&](int frames,Changes* changes,bool silent){
        ctx.projectTimeSamples=cursor;
        ctx.projectTimeMusic=4+cursor/24000.0;
        cursor+=frames;
        return u.render(frames,changes,0,&ctx,false,silent);
    };
    run(512,nullptr,false);
    // First 3/4-beat tap at 18000 active frames, 32 frames into release.
    while(cursor<17968)run(std::min(512,17968-cursor),nullptr,true);
    if(dryFrames){
        Changes dry;dry.add(u.bypass,{{0,1}});
        need(delta(run(dryFrames,&dry,true),PCM(2*dryFrames))==0,"dry interval");
    }
    cursor+=jumpFrames;
    Changes resume;
    resume.add(u.bypass,{{0,0}});
    if(stepped)resume.add(u.output,{{0,.625},{63,.625},{64,.125},{191,.125},{192,.625}});
    auto tail=run(block,&resume,true);
    auto next=run(512,nullptr,true);
    tail.insert(tail.end(),next.begin(),next.end());
    u.stop();
    return tail;
}

void checkRelease(Module& m){
    const auto ref=releaseTail(m,0,true);
    const auto flat=releaseTail(m,512,false);
    const auto stepped=releaseTail(m,512,true);
    const PCM silence(ref.size());
    const auto peak=delta(ref,silence);
    const auto error=delta(ref,stepped);
    report("tail_control_peak",peak);
    report("tail_flat_peak",delta(flat,silence));
    report("tail_step_peak",delta(stepped,silence));
    report("tail_error",error);
    need(peak>1e-5 && delta(flat,silence)>1e-5,"missing control tail");
    need(delta(ref,flat)>1e-6,"Output step did not affect tail");
    // Both jumps exceed the original block tolerance but stay below the
    // engine's independent 0.05-beat guard. Do not mask a genuine seek.
    need(delta(releaseTail(m,0,true,1104),silence)==0,"seek retained stale echo");
    need(delta(releaseTail(m,0,true,720,256),PCM(2*(256+512)))==0,"short-block seek");
    need(error<=1e-6,"Output slicing cleared the echo after bypass");
}

void check(Module& m,bool candidate){
    {
        Unit u(m);
        need(u.ids.size()==17 && u.output==1141971201u && u.bypass==1652125811u,"catalogue");
        for(int i=0;i<17;i++){
            ParameterInfo p{};
            ok(u.e->getParameterInfo(i,p),"parameter");
            std::cout<<"param "<<p.id<<" "<<ascii(p.title)<<" "<<p.stepCount<<" "
                     <<p.flags<<" "<<p.defaultNormalizedValue<<" "
                     <<u.e->normalizedParamToPlain(p.id,0)<<" "<<u.e->normalizedParamToPlain(p.id,1)<<"\n";
        }
    }
    Points gain={{0,.625},{63,.625},{64,.125},{191,.125},{192,.625},{255,.625}};
    Points gate={{0,0},{63,0},{64,1},{191,1},{192,0},{255,0}};
    vector<Test> tests={
        {256,gain,{},48000,false}, {256,{},gate,48000,false},
        {256,{{0,.625},{15,.625},{16,.875},{127,.875},{128,.625},{255,.625}}, {},44100,true},
        {256,{},{{0,0},{191,0},{192,1},{255,1}},48000,true},
        {257,gain,gate,96000,true},
        {257,gain,{{0,0},{8,0},{9,1},{16,1},{17,0}},44100,true},
        {17,{{0,.25},{1,.875},{15,.875},{16,.5}},{{0,0},{1,1},{2,0}},48000,false},
        {2,{},{{0,0},{1,1}},48000,false}
    };
    Points dense;
    for(int i=0;i<64;i++)dense.emplace_back(i,i%2?.125:.625);
    tests.push_back({512,dense,{},48000,true});
    int index=0;
    for(auto& t:tests){
        auto actual=render(m,t,false);
        auto error=delta(actual,render(m,t,true));
        report("split_error_"+std::to_string(++index),error);
        need(delta(actual,render(m,t,false,true))<=1e-6,"queue order");
        need(delta(actual,render(m,t,false,false,true))<=1e-6,"in-place");
        if(candidate)need(error<=1e-6,"step mismatch");
        else if(index<=4)need(error>1e-6,"expected baseline miss");
    }
    Points over;
    for(int i=0;i<65;i++)over.emplace_back(i,i%2?.125:.625);
    for(auto lane:vector<Points>{{{0,.625},{255,.125}},{{0,.625},{1,.5},{16,.125}},
                                  {{1,.625},{2,.125}},{{0,.625},{0,.125}},over}){
        auto actual=render(m,{256,lane,{},48000,false},false);
        auto stock=render(m,{256,{{0,lane.back().second}}, {},48000,false},false);
        need(delta(actual,stock)<=1e-6,"legacy fallback");
    }
    for(int i=0;i<3;i++){
        Test t{256,gain,gate,48000,true,i==0,i==1,i==2};
        auto actual=render(m,t,false);
        t.output={{0,.625}};t.bypass={{0,0}};
        need(delta(actual,render(m,t,false))<=1e-6,"context or mixed-lane fallback");
    }
    report("fallback_cases",8);
    if(candidate)checkRelease(m);
}
int main(int argc,char** argv){
    try{
        need(argc==3 && (string(argv[2])=="baseline"||string(argv[2])=="candidate"),"probe SO baseline|candidate");
        std::cout<<std::setprecision(17);
        Module m(argv[1],"HuaiDJ Dub Relay","ABCDEF019182FAEB4D7368724D647562","ABCDEF011234ABCD4D7368724D647562");
        check(m,string(argv[2])=="candidate");
        m.close();
        return 0;
    }catch(const std::exception& e){std::cerr<<"host failure "<<e.what()<<"\n";return 2;}
}
