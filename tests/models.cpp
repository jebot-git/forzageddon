#include "game.hpp"
#include "md3.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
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
void verifyTrafficGroundPose() {
    const auto hillside=[](float x,float z){return 9.f+.20f*x-.32f*z;};
    for(float yaw:{0.f,.67f,1.8f,3.14f}) {
        const auto pose=trafficGroundPose(4.f,-8.f,yaw,hillside);
        const auto m=actorModelMatrix({4.f,pose.y,-8.f},yaw,pose.pitch,pose.roll);
        for(float axle:{-modelHalfWheelbase,modelHalfWheelbase}) {
            for(float track:{-modelHalfTrack,modelHalfTrack}) {
                const auto p=avp::point(m,{track,0,axle});
                require(std::abs(p[1]-hillside(p[0],p[2]))<.0001f,"All four traffic wheel contacts follow road pitch and camber");
            }
        }
    }
    const auto twist=[](float x,float z){return .07f*x*z;};
    const auto pose=trafficGroundPose(0,0,0,twist);
    require(std::abs(pose.y-twist(modelHalfTrack,modelHalfWheelbase))<.0001f &&
            std::abs(pose.pitch)+std::abs(pose.roll)<.0001f,"Twisted pavement supports traffic on its raised diagonal");
}
void verifyCar(const ActorModels& models,ModelKind kind) {
    const auto intact=render(models,kind,RallySetup::Tarmac);
    require(intact.size()>300,"Car lost its silhouette");
    const auto gravel=render(models,kind,RallySetup::Gravel),raid=render(models,kind,RallySetup::Raid);
    require(different(intact,gravel)&&different(gravel,raid)&&different(intact,raid),"Three distinct setups");
    const iron::Vec3 origin{116.f,-14.f,218.f};
    constexpr float yaw=1.6f,pitch=-.29f,roll=.08f;
    const auto pose=actorModelMatrix(origin,yaw,pitch,roll);
    Mesh placed;
    models.appendCar(placed,kind,origin,yaw,pitch,roll,{1,0,0},RallySetup::Gravel,{});
    require(placed.size()==gravel.size(),"Placing cached geometry preserves its vertex count");
    for(size_t i=0;i<placed.size();++i) {
        const auto p=gravel[i].position;
        const auto world=avp::point(pose,{p.x,p.y,p.z});
        require(close(placed[i].position,{world[0],world[1],world[2]}) && close(placed[i].color,gravel[i].color),
                "Cached model pose and paint match the CPU mesh");
    }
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
    // Compare identical steer/spin poses so only the four hub offsets can move a vertex.
    const std::array<float,4> rotation{.45f,.12f,-.21f,.31f}, travel{.04f,-.08f,-.05f,.025f};
    Mesh level,articulated;
    models.appendCar(level,kind,{},0,0,0,{1,0,0},RallySetup::Tarmac,{},.23f,rotation);
    models.appendCar(articulated,kind,{},0,0,0,{1,0,0},RallySetup::Tarmac,{},.23f,rotation,{},0,travel);
    std::array<size_t,4> moved{};
    size_t fixedShell=0;
    for(size_t i=0;i<level.size();++i) {
        const auto p=level[i].position, q=articulated[i].position;
        if(close(p,q)) {++fixedShell;continue;}
        const size_t corner=(p.z>0?0:2)+(p.x>0?1:0);
        require(close(q,p+iron::Vec3{0,travel[corner],0}),"Hub travel moves the intended wheel vertically");
        ++moved[corner];
    }
    require(fixedShell>100 && *std::min_element(moved.begin(),moved.end())>100,
            "The hull stays fixed and each wheel articulates independently");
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

std::map<std::string,size_t> materialTriangles(const std::filesystem::path& file) {
    std::map<std::string,size_t> counts;
    vesper::md3::Model model(file);
    for(const auto& surface:model.surfaces()) counts[surface.name]+=surface.triangles.size();
    return counts;
}

void verifyPedestrianTopology(const vesper::md3::Model& model) {
    using Point=std::array<int,3>;
    std::vector<std::set<std::array<Point,3>>> seen(model.frameCount());
    auto vector=[](const auto& p){return iron::Vec3{p[0],p[1],p[2]};};
    for(size_t si=0;si<model.surfaces().size();++si) {
        const auto& surface=model.surfaces()[si];
        const auto rest=model.sample(si,model.frameCount()>1?2.f:0.f);
        std::vector<bool> used(surface.uv.size());
        for(size_t f=0;f<model.frameCount();++f) {
            const auto pose=model.sample(si,float(f));
            for(auto face:surface.triangles) {
                std::array<Point,3> key{};
                const auto p=vector(pose.positions[face[0]]),q=vector(pose.positions[face[1]]),r=vector(pose.positions[face[2]]);
                const auto a=q-p,b=r-p;
                require(iron::length({a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x})>0.f,
                        "Pedestrian triangle collapsed on the MD3 quantization grid");
                for(size_t k=0;k<3;++k) {
                    const auto i=face[k],j=face[(k+1)%3];used[i]=true;
                    for(size_t d=0;d<3;++d)key[k][d]=int(std::lround(2048.f*pose.positions[i][d]));
                    require(iron::length(vector(pose.positions[i])-vector(pose.positions[j])) <
                            iron::length(vector(rest.positions[i])-vector(rest.positions[j]))+.09f,
                            "One animated pedestrian edge stretches away from the adjacent garment");
                    require(std::abs(iron::length(vector(pose.normals[i]))-1.f)<.002f,"Finite unit MD3 shading normal");
                }
                std::sort(key.begin(),key.end());
                require(seen[f].insert(key).second,"Coincident pedestrian triangles in a rendered pose");
            }
        }
        require(std::all_of(used.begin(),used.end(),[](bool u){return u;}),"Every pedestrian vertex belongs to a visible triangle");
    }
}

void verifyPedestrianImpact(const ActorModels& models,const std::filesystem::path& dir,PedestrianStyle style) {
    struct Expected { GibKind part; bool right; const char* suffix; ModelKind marshal,spectator; };
    constexpr std::array<Expected,6> expected{{
        {GibKind::Head,false,"head",ModelKind::GibHead,ModelKind::SpectatorHead},
        {GibKind::Torso,false,"torso",ModelKind::GibTorso,ModelKind::SpectatorTorso},
        {GibKind::Arm,false,"arm",ModelKind::GibArm,ModelKind::SpectatorArm},
        {GibKind::Arm,true,"right_arm",ModelKind::GibRightArm,ModelKind::SpectatorRightArm},
        {GibKind::Leg,false,"leg",ModelKind::GibLeg,ModelKind::SpectatorLeg},
        {GibKind::Leg,true,"right_leg",ModelKind::GibRightLeg,ModelKind::SpectatorRightLeg}
    }};

    // Strike a normally populated pedestrian through the live Game::step path.
    Game game;
    const auto victim=std::find_if(game.mayhem.actors.begin(),game.mayhem.actors.end(),
        [style](const Actor& a){return a.kind==ActorKind::Pedestrian && a.pedestrian==style;});
    require(victim!=game.mayhem.actors.end(),"District includes the source pedestrian");
    game.car.x=victim->x; game.car.z=victim->z-4.f; game.car.yaw=0;
    game.car.y=driveHeight(game.car.x,game.car.z); game.car.vz=18.f;
    for(int tick=0;tick<45 && victim->active;++tick) game.step({},1.f/120.f);
    require(!victim->active && game.mayhem.score.kills==1 && game.mayhem.gibs.size()==6,
            "One populated pedestrian hit releases six pieces");

    const bool female=style==PedestrianStyle::Spectator;
    const char* hair=female?"umber":"slate";
    const char* garment=female?"coat":"jacket";
    const std::string prefix=female?"spectator_gib_":"gib_";
    const auto intact=materialTriangles(dir/(female?"spectator.md3":"marshal.md3"));
    Mesh clothed;
    models.append(clothed,female?ModelKind::Spectator:ModelKind::Pedestrian,{},0,0,0,{1,1,1},2,victim->outfit);
    auto clothSample=[](const auto& v) {
        return std::array<int,3>{int(v.oneSided),int(std::lround(4096*v.u)),int(std::lround(4096*v.v))};
    };
    std::set<std::array<int,3>> bodyUVs,debrisUVs;
    for(const auto& v:clothed) if(v.textured==3) bodyUVs.insert(clothSample(v));
    std::map<std::string,iron::Vec3> pigmentRatios;
    auto verifyPigments=[&](ModelKind k) {
        Mesh base,dyedHair,dyedSkin;
        const auto append=[&](Mesh& out,unsigned appearance){models.append(out,k,{},0,0,0,{1,1,1},2,appearance);};
        append(base,0);append(dyedHair,8);append(dyedSkin,48);
        const vesper::md3::Model model(dir/modelAssetName(k));
        size_t corner=0;
        for(const auto& s:model.surfaces()) for(size_t i=0;i<3*s.triangles.size();++i,++corner) {
            const auto prior=base.at(corner).color, h=dyedHair.at(corner).color, c=dyedSkin.at(corner).color;
            require((s.name==hair)==!close(prior,h),"Hair dye only affects hair and scalp");
            require((s.name=="skin")==!close(prior,c),"Complexion only affects exposed skin");
            if(s.name!=hair && s.name!="skin") continue;
            const auto v=s.name==hair?h:c;
            const iron::Vec3 ratio{v.x/prior.x,v.y/prior.y,v.z/prior.z};
            const auto [first,inserted]=pigmentRatios.emplace(s.name,ratio);
            require(inserted || close(first->second,ratio),"Body and debris share the same pigment while retaining source shading");
        }
        require(corner==base.size(),"Checked every MD3 face and material channel");
    };
    verifyPigments(female?ModelKind::Spectator:ModelKind::Pedestrian);
    require(pigmentRatios.size()==2,"Both intact source models expose hair and skin separately");
    std::map<std::string,size_t> assembled;
    for(const auto& part:expected) {
        const auto piece=std::find_if(game.mayhem.gibs.begin(),game.mayhem.gibs.end(),[&](const Gib& g){
            return g.kind==part.part && g.rightSide==part.right;
        });
        require(piece!=game.mayhem.gibs.end() && piece->pedestrian==style,"Impact retains each source and side");
        const auto kind=female?part.spectator:part.marshal;
        verifyPigments(kind);
        const auto filename=prefix+part.suffix+".md3";
        require(filename==modelAssetName(kind),"Expected piece resolves to its own MD3 file");
        Mesh drawn,reference;
        models.appendGib(drawn,*piece);
        for(const auto& v:drawn) if(v.textured==3) debrisUVs.insert(clothSample(v));
        require(piece->outfit==victim->outfit,"Detached piece retains victim outfit");
        models.append(reference,kind,{piece->x,piece->y,piece->z},piece->yaw,piece->pitch,piece->roll,{1,1,1},0,victim->outfit);
        require(!drawn.empty() && !different(drawn,reference),"Live impact selects matching source and side geometry");
        for(size_t i=0;i<drawn.size();++i)
            require(close(drawn[i].color,reference[i].color),"Live debris retains source vertex colors");
        verifyPedestrianTopology(vesper::md3::Model(dir/filename));
        const auto counts=materialTriangles(dir/filename);
        require(counts.contains("wound"),"Each separated part has a closed cut surface");
        if(part.part==GibKind::Head)
            require(intact.contains(hair) && counts.contains(hair) && counts.at(hair)==intact.at(hair),"Detached head keeps the entire source hairstyle");
        if(part.part==GibKind::Torso)
            require(counts.contains(garment) && counts.at(garment)>0 && !counts.contains(female?"jacket":"coat"),"Torso wears the victim's garment");
        for(const auto& [material,count]:counts)
            if(material!="wound") assembled[material]+=count;
    }
    require(assembled==intact,"The six cuts preserve every source material and its triangle count");
    require(bodyUVs.size()>30 && bodyUVs==debrisUVs,"Detached fabric reconstructs the victim's pattern and original UV coordinates");
}

void run(const std::filesystem::path& dir) {
    verifyTrafficGroundPose();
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
        const vesper::md3::Model asset(dir/modelAssetName(kind));
        verifyPedestrianTopology(asset);
        require(asset.frameCount()==8,"Both bodies have a stand, flinch and four-phase sprint");
        Mesh idle,flinch,run,half,dressed,wrapped,repeat;
        auto draw=[&](Mesh& mesh,float frame,unsigned outfit) {
            models.append(mesh,kind,{},0,0,0,{1,1,1},frame,outfit);
        };
        draw(idle,2,0);draw(flinch,3,0);draw(run,4,0);draw(half,5.5f,0);draw(dressed,4,1);
        draw(wrapped,8,0);draw(repeat,4,0);
        require(different(idle,flinch) && different(run,right) && different(run,half) && !different(wrapped,repeat),
                "Startle, sprint and interpolated gait form a continuous loop");
        int cloth=0,unchanged=0;bool uvRange=false,newWeave=false;
        for(size_t i=0;i<run.size();++i) {
            require(close(run[i].position,dressed[i].position),"Wardrobe changes must preserve the skeleton");
            if(run[i].textured==3) {
                ++cloth;uvRange|=std::abs(run[i].u-run[0].u)>.1f;
                newWeave|=run[i].oneSided!=dressed[i].oneSided;
                require(!close(run[i].color,dressed[i].color),"Garment has per-person dye");
                require(std::abs(run[i].u-idle[i].u)<.00001f && std::abs(run[i].v-idle[i].v)<.00001f,
                        "Garment UVs move with their animated vertices");
            } else if(close(run[i].color,dressed[i].color)) ++unchanged;
        }
        require(cloth>100 && unchanged>100 && uvRange && newWeave,"Clothing varies its fabric atlas tile and other materials retain their own colors");
    }
    const auto dogKind=ModelKind::RallyDog;
    const vesper::md3::Model dogAsset(dir/modelAssetName(dogKind));
    require(dogAsset.frameCount()==1 && dogAsset.surfaces().size()==1,"Rally dog is a single static MD3 surface");
    Mesh dog;
    models.append(dog,dogKind,{},0);
    require(!dog.empty() && dog.size()<=1400*3,"Rally dog fits its triangle budget");
    float lowest=1.f,highest=0.f;
    bool orange=false,brown=false;
    for(const auto& v:dog) {
        const auto p=v.position;
        lowest=std::min(lowest,p.y);
        highest=std::max(highest,p.y);
        require(std::abs(p.x)<.16f && std::abs(p.z)<.31f,"Rally dog fits the passenger cushion");
        orange|=v.color.x>.65f && v.color.y<.41f && v.color.z<.24f;
        brown|=v.color.x>.35f && v.color.x<.61f && v.color.y<.42f && v.color.z<.28f;
    }
    require(std::abs(lowest)<.002f && highest>.43f && highest<.49f,"Rally dog pivot rests on the seat");
    require(orange && brown,"Rally dog carries colored helmet and fur");
    verifyPedestrianImpact(models,dir,PedestrianStyle::Spectator);
    verifyPedestrianImpact(models,dir,PedestrianStyle::Marshal);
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
