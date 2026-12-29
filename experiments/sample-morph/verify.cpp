// Linked with the sibling probe's VST3 host in a private build directory.
#include "public.sdk/source/common/memorystream.h"

using State = vector<char>;
State save(Unit& u){
    MemoryStream stream;
    ok(u.c->getState(&stream),"getState");
    need(stream.getSize()>0 && stream.getSize()<4194304,"state size");
    return {stream.getData(),stream.getData()+stream.getSize()};
}

struct Snapshot {
    State state;
    PCM reference;
    vector<ParamID> ids;
};

Snapshot capture(Module& m,bool bypass){
    Unit u(m);
    Changes q;
    q.add(u.mix,{{0,.12}});
    q.add(u.output,{{0,.25}});
    q.add(u.tone,{{0,.712}});
    q.add(u.bypass,{{0,bypass?1.:0.}});
    u.start();
    auto out=u.render(256,&q);
    u.stop();
    auto dryError=delta(out,stimulus(256));
    need(bypass ? dryError==0 : dryError>1e-5,"state control");
    return {save(u),out,u.ids};
}

void restore(Module& m,Snapshot& expected,bool bypass){
    Unit u(m);
    need(u.ids==expected.ids,"parameter identity");
    auto copy=expected.state;
    MemoryStream stream(copy.data(),copy.size());
    ok(u.c->setState(&stream),"setState");
    ok(stream.seek(0,IBStream::kIBSeekSet,nullptr),"rewind");
    ok(u.e->setComponentState(&stream),"controller state");
    for(auto [id,value]:std::map<ParamID,double>{{u.mix,.12},{u.output,.25},{u.tone,.712},{u.bypass,bypass?1.:0.}})
        need(std::abs(u.e->getParamNormalized(id)-value)<1e-5,"parameter recall");
    need(save(u)==expected.state,"state bytes");
    u.start();
    need(delta(u.render(256),expected.reference)<=1e-6,"restored audio");
    u.stop();
}

int main(int argc,char** argv){
    try{
        need(argc==3,"probe BASELINE_SO CANDIDATE_SO");
        std::cout<<std::setprecision(17);
        Snapshot snapshots[2];
        for(int i=0;i<3;++i){
            Module m(argv[i==1?2:1],"HuaiDJ Sample Morph",
                     "ABCDEF019182FAEB4D7368724D736D70","ABCDEF011234ABCD4D7368724D736D70");
            if(i<2)check(m,i==1);
            for(int dry=0;dry<=1;++dry){
                if(i>0)restore(m,snapshots[dry],dry!=0);
                if(i<2)snapshots[dry]=capture(m,dry!=0);
            }
            m.close();
        }
        report("state_roundtrips",4);
        return 0;
    }catch(const std::exception& e){std::cerr<<"host failure "<<e.what()<<"\n";return 2;}
}
