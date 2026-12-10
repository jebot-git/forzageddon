#include "world.hpp"
#include "md3.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <map>
#include <string_view>
#include <stdexcept>

namespace {
using namespace fz;
using Mesh=iron::WorldMesh;
void require(bool ok,const char* why) { if(!ok) throw std::runtime_error(why); }
bool close(iron::Vec3 a,iron::Vec3 b) { return iron::length(a-b)<.0002f; }
bool different(const Mesh& a,const Mesh& b) {
    if(a.size()!=b.size()) return true;
    for(size_t i=0;i<a.size();++i)
        if(!close(a[i].position,b[i].position)) return true;
    return false;
}
Mesh render(const ActorModels& model,ModelKind kind,RallySetup setup,Damage damage={},
            float steer=0,float spin=0,iron::Vec3 paint={1,0,0}) {
    Mesh result;
    model.appendCar(result,kind,{},0,0,0,paint,setup,damage,steer,spin);
    return result;
}
void verifyCar(const ActorModels& models,ModelKind kind) {
    const auto intact=render(models,kind,RallySetup::Tarmac);
    require(intact.size()>300,"Car lost its silhouette");
    const auto gravel=render(models,kind,RallySetup::Gravel),raid=render(models,kind,RallySetup::Raid);
    require(different(intact,gravel)&&different(gravel,raid)&&different(intact,raid),"Three distinct setups");
    auto customized=[&](int kit,int tires,int springs) {
        Mesh mesh;
        VehicleTune tune;
        setTuneIndex(tune,TuneItem::Tires,tires);
        setTuneIndex(tune,TuneItem::Suspension,springs);
        models.appendCar(mesh,kind,{},0,0,0,{1,0,0},RallySetup::Tarmac,{},0,std::array<float,4>{},tune,kit);
        return mesh;
    };
    auto sport=customized(1,0,0),works=customized(2,0,0);
    require(different(intact,sport)&&different(sport,works)&&different(intact,works),"Three independent body kits");
    require(different(works,customized(2,2,0)),"Tire tuning changes the fitted tire");
    auto soft=customized(0,0,1),firm=customized(0,0,2);
    require(soft.size()==intact.size()&&firm.size()==intact.size(),"Spring changes preserve the shell");
    size_t raised=0,fixed=0;
    for(size_t i=0;i<intact.size();++i) {
        const float delta=soft[i].position.y-firm[i].position.y;
        if(std::abs(delta)<.0001f) ++fixed;
        else {require(delta>.15f,"Soft springs raise the chassis");++raised;}
    }
    require(raised>100&&fixed>100,"Tire contact height is independent of springs");
    const auto yawed=render(models,kind,RallySetup::Tarmac,{},.4f);
    const auto rolling=render(models,kind,RallySetup::Tarmac,{},0,1.3f);
    require(different(intact,yawed)&&different(intact,rolling),"Wheel poses change geometry");
    Mesh burnout;
    models.appendCar(burnout,kind,{},0,0,0,{1,0,0},RallySetup::Tarmac,{},0,{1.3f,.6f,0.f,0.f});
    std::array<bool,2> frontSpin{};
    bool rearSpin=false,frontSteer=false;
    for(size_t i=0;i<intact.size();++i) {
        auto p=intact[i].position;
        if(p.z<0) {
            require(close(p,yawed[i].position),"Steering must leave rear wheels fixed");
            rearSpin|=!close(p,rolling[i].position);
            require(close(p,burnout[i].position),"Burnout leaves both rear wheels fixed");
        } else {
            frontSteer|=!close(p,yawed[i].position);
            frontSpin[p.x>0]|=!close(p,burnout[i].position);
        }
    }
    require(frontSpin[0]&&frontSpin[1],"Burnout spins both front wheels");
    require(rearSpin&&frontSteer,"Wheel motion reaches the intended axles");
    for(int panel=0;panel<4;panel++) {
        float previous=0;
        for(int stage=1;stage<=3;stage++) {
            Damage d{};
            const std::array<int Damage::*,4> panels{&Damage::front,&Damage::rear,&Damage::left,&Damage::right};
            d.*panels[panel]=stage;
            auto hit=render(models,kind,RallySetup::Tarmac,d);
            require(hit.size()==intact.size(),"Damage must preserve topology");
            float total=0;
            for(size_t i=0;i<intact.size();++i) {
                auto p=intact[i].position;
                float axis=panel<2?p.z:p.x;
                if(panel==1||panel==2) axis=-axis;
                if(axis<0) require(close(hit[i].position,p),"Opposite flank deformed");
                total+=iron::length(hit[i].position-p);
            }
            require(total>previous+1,"Damage stages must increase deformation");
            previous=total;
        }
    }
    auto front=render(models,kind,RallySetup::Tarmac,{3,0,0,0});
    auto left=render(models,kind,RallySetup::Tarmac,{0,0,2,0});
    auto both=render(models,kind,RallySetup::Tarmac,{3,0,2,0});
    auto blue=render(models,kind,RallySetup::Tarmac,{},0,0,{0,0,1});
    size_t repainted=0;
    for(size_t i=0;i<intact.size();++i) {
        require(close(both[i].position,front[i].position+left[i].position-intact[i].position),
                "Front and side damage compose");
        repainted+=!close(blue[i].color,intact[i].color);
    }
    require(repainted>0&&repainted<intact.size(),"Livery changes only painted surfaces");
}
void verifyLoadouts(const ActorModels& models, ModelKind kind) {
    // All factory stage, cosmetic kit, tyre and spring combinations. Steering
    // and spinning the axles covers the rim/tread envelope, including the front.
    for (auto stage : {RallySetup::Tarmac,RallySetup::Gravel,RallySetup::Raid}) {
        for (int kit=0;kit<3;++kit) for (int tyre=0;tyre<3;++tyre) for (int spring=0;spring<3;++spring) {
            VehicleTune tune;
            setTuneIndex(tune,TuneItem::Tires,tyre);
            setTuneIndex(tune,TuneItem::Suspension,spring);
            Mesh mesh;
            models.appendCar(mesh,kind,{},0,0,0,{1,1,1},stage,{},.46f,
                             std::array<float,4>{.71f,1.08f,1.78f,2.1f},tune,kit);
            std::array<float,4> contact{9,9,9,9};
            for (const auto& v:mesh) {
                auto p=v.position;
                require(std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z),"Finite mounted part");
                require(std::abs(p.x)<1.50f&&std::abs(p.z)<2.78f&&p.y<3.12f&&p.y>-.025f,
                        "Loadout extends outside the roster's road-car envelope");
                const size_t corner=(p.x>0?1u:0u)+(p.z>0?0u:2u);
                if (std::abs(std::abs(p.x)-.895f)<.28f&&std::abs(std::abs(p.z)-1.30f)<.28f)
                    contact[corner]=std::min(contact[corner],p.y);
            }
            for (float height:contact) require(std::abs(height)<.021f,"All four tyre patches reach the road");
        }
    }
}

void verifyCoatings(const vesper::md3::Model& model) {
    using Position=std::array<int,3>;
    using Triangle=std::array<Position,3>;
    std::map<Triangle,unsigned> previous;
    const std::array<std::string_view,7> groups{"common","club","sport","works","tarmac","gravel","raid"};
    for (size_t s=0;s<model.surfaces().size();++s) {
        const auto& surface=model.surfaces()[s];
        std::string_view name=surface.name;
        const auto group=name.substr(0,name.find('.'));
        const int index=int(std::find(groups.begin(),groups.end(),group)-groups.begin());
        require(index<int(groups.size()),"Unknown equipment group");
        const auto pose=model.sample(s,0);
        const unsigned bit=1u<<index;
        const unsigned conflict=index==0?127u:(index<4?(1u|bit|112u):(1u|bit|14u));
        for (auto face:surface.triangles) {
            Triangle key;
            for (size_t k=0;k<3;++k) {
                for (size_t a=0;a<3;++a) key[k][a]=int(std::lround(2048.f*pose.positions[face[k]][a]));
            }
            std::sort(key.begin(),key.end());
            auto& mask=previous[key];
            require(!(conflict&mask),"Coincident render faces in a mounted loadout");
            mask|=bit;
        }
    }
}

void verifyWheelTubs(const vesper::md3::Model& model) {
    for (size_t s=0;s<model.surfaces().size();++s) {
        const auto& surface=model.surfaces()[s];
        if (surface.name.find(".wheel")!=std::string::npos) continue;
        auto sample=model.sample(s,0);
        for (const auto& p:sample.positions) {
            const float dx=std::abs(p[0]),dy=(p[1]-.430f)/.440f,dz=(std::abs(p[2])-1.30f)/.503f;
            // Parts behind the recessed wheel tub and the flange at its edge
            // are intentional. The rotating part of the arch must remain clear.
            if (dx>.54f) require(dy*dy+dz*dz>.995f,"Rigid kit or body intrudes into the tyre envelope");
        }
    }
}

void run(const std::filesystem::path& dir) {
    ActorModels models(dir);
    std::array<iron::Vec3,16> dimensions;
    for(size_t i=0;i<dimensions.size();++i) {
        const auto kind=modelForCar(int(i));
        vesper::md3::Model model(dir/modelAssetName(kind));
        require(model.frameCount()==13,"Every chassis has four sets of crush frames");
        require(model.frames().back().name=="right_3","Frame order matches impact regions");
        require(model.surfaces().size()<=32,"MD3 v15 surface budget");
        for(const auto& surface:model.surfaces())
            require(surface.uv.size()<=4096&&surface.triangles.size()<=8192,"MD3 v15 index limits");
        verifyCar(models,kind);
        verifyLoadouts(models,kind);
        verifyWheelTubs(model);
        verifyCoatings(model);
        const auto intact=render(models,kind,RallySetup::Tarmac);
        iron::Vec3 lo=intact.front().position,hi=lo;
        for(auto v:intact) {
            lo={std::min(lo.x,v.position.x),std::min(lo.y,v.position.y),std::min(lo.z,v.position.z)};
            hi={std::max(hi.x,v.position.x),std::max(hi.y,v.position.y),std::max(hi.z,v.position.z)};
        }
        dimensions[i]=hi-lo;
        for(size_t j=0;j<i;++j)
            require(iron::length(dimensions[j]-dimensions[i])>.015f,"Every base car has a distinct silhouette envelope");
    }
    require(modelForCar(-1)==ModelKind::Car&&modelForCar(16)==ModelKind::Car,"Invalid roster ID uses starter");
    for(auto kind:{ModelKind::Pedestrian,ModelKind::Spectator}) {
        Mesh left,right;
        models.append(left,kind,{},0,0,0,{1,1,1},0);
        models.append(right,kind,{},0,0,0,{1,1,1},1);
        require(left.size()==right.size()&&different(left,right),"Animated pedestrian gait");
    }
    constexpr std::array marshal{ModelKind::GibHead,ModelKind::GibTorso,ModelKind::GibArm,
        ModelKind::GibRightArm,ModelKind::GibLeg,ModelKind::GibRightLeg};
    constexpr std::array spectator{ModelKind::SpectatorHead,ModelKind::SpectatorTorso,ModelKind::SpectatorArm,
        ModelKind::SpectatorRightArm,ModelKind::SpectatorLeg,ModelKind::SpectatorRightLeg};
    for(size_t i=0;i<marshal.size();++i) {
        Mesh a,b;
        models.append(a,marshal[i],{},0); models.append(b,spectator[i],{},0);
        require(different(a,b),"Every corresponding debris part has source-specific geometry");
    }
    for(auto kind:{ModelKind::GibHead,ModelKind::GibTorso,ModelKind::GibArm,ModelKind::GibLeg,
                   ModelKind::GibRightArm,ModelKind::GibRightLeg,ModelKind::SpectatorHead,ModelKind::SpectatorTorso,
                   ModelKind::SpectatorArm,ModelKind::SpectatorRightArm,ModelKind::SpectatorLeg,ModelKind::SpectatorRightLeg,ModelKind::Crate}) {
        Mesh model;
        models.append(model,kind,{},0);
        require(!model.empty(),"Debris and cargo meshes load");
        if(kind==ModelKind::Crate) continue;
        iron::Vec3 lo=model.front().position,hi=lo;
        for(auto v:model) {
            lo={std::min(lo.x,v.position.x),std::min(lo.y,v.position.y),std::min(lo.z,v.position.z)};
            hi={std::max(hi.x,v.position.x),std::max(hi.y,v.position.y),std::max(hi.z,v.position.z)};
        }
        require(iron::length(lo+hi)<.002f,"Debris rotates about its own center");
    }
}
}
int main(int argc,char** argv) {
    try { if(argc!=2) throw std::runtime_error("Expected asset directory"); run(argv[1]); }
    catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
