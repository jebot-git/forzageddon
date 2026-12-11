#include "game.hpp"
#include "traffic.hpp"
#include "vehicle_contact.hpp"
#include "region.hpp"
#include "roster.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
using namespace fz;
namespace {
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
using Mesh=iron::WorldMesh;
using P=iron::Vec3;
using Key=std::array<int,3>;
Key key(P p){return {int(std::lround(1000*p.x)),int(std::lround(1000*p.y)),int(std::lround(1000*p.z))};}
unsigned color(P c){
    return unsigned(std::lround(255*c.x))<<16 | unsigned(std::lround(255*c.y))<<8 | unsigned(std::lround(255*c.z));
}
P normal(const Mesh& mesh,size_t i) {
    auto u=mesh[i+1].position-mesh[i].position,v=mesh[i+2].position-mesh[i].position;
    return {u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
}
float dot(P p,P q){return p.x*q.x+p.y*q.y+p.z*q.z;}
bool lens(unsigned rgb){return rgb==0xe9e9cf || rgb==0xe54739 || rgb==0xd39b57 || rgb==0xe17944;}

void verifyExterior(const Mesh& mesh,int variant) {
    std::map<Key,std::vector<Key>> edges;
    std::set<Key> paint;
    std::vector<Key> optics;
    for(size_t i=0;i<mesh.size();i+=3){
        require(iron::length(normal(mesh,i))>1.e-7f,"Collapsed triangle on parked traffic");
        for(size_t j=0;j<3;++j) {
            const Key a=key(mesh[i+j].position),b=key(mesh[i+(j+1)%3].position);
            edges[a].push_back(b);edges[b].push_back(a);
            auto ink=color(mesh[i+j].color);
            if(ink==trafficLook(variant).paint)paint.insert(a);
            if(lens(ink))optics.push_back(a);
        }
    }
    for(const auto& [p,neighbors]:edges)
        require(edges.contains({-p[0],p[1],p[2]}),"Parked traffic has asymmetric shell or off-center fittings");
    std::vector<Key> visit(paint.begin(),paint.end());
    while(!visit.empty()){
        Key k=visit.back();visit.pop_back();
        for(Key v:edges.at(k))if(paint.insert(v).second)visit.push_back(v);
    }
    for(Key v:optics)require(paint.contains(v),"Lamp assembly floats free of the body");

    // Look through each wheel from outside. No opaque bodywork may mask the exposed rubber.
    const auto& spec=trafficSpec(variant);
    for(int side:{-1,1})for(int dir:{-1,1}) {
        float minY=999,maxY=-999,minZ=999,maxZ=-999,maxSide=0;
        for(const auto& v:mesh)if(color(v.color)==0x2a2d2e && v.position.x*side>0 && v.position.z*dir>0){
            minY=std::min(minY,v.position.y);maxY=std::max(maxY,v.position.y);
            minZ=std::min(minZ,v.position.z);maxZ=std::max(maxZ,v.position.z);
            maxSide=std::max(maxSide,side*v.position.x);
        }
        const float radius=(maxY-minY)/2,hubY=(maxY+minY)/2,hubZ=(maxZ+minZ)/2;
        require(radius>.2f && std::abs(hubZ-dir*spec.length*.307f)<.002f,"Wheel axle departs from road contact point");
        for(float h:{-.55f,-.15f,.25f})for(float l:{-.55f,0.f,.55f}){
            const float y=hubY+h*radius,z=hubZ+l*radius;
            for(size_t i=0;i<mesh.size();i+=3){
                if(color(mesh[i].color)!=trafficLook(variant).paint)continue;
                P a=mesh[i].position,b=mesh[i+1].position-a,c=mesh[i+2].position-a;
                const float det=b.y*c.z-b.z*c.y;
                if(std::abs(det)<1e-8f)continue;
                const float u=((y-a.y)*c.z-(z-a.z)*c.y)/det,v=(b.y*(z-a.z)-b.z*(y-a.y))/det;
                if(u>=0 && v>=0 && u+v<=1)
                    require(side*(a.x+u*b.x+v*c.x)<maxSide+.005f,"Wheel arch has an outer panel over the visible tyre");
            }
        }
    }
}

float support(std::span<const RoadPoint> points,float x,float z) {
    float hi=-999;
    for(auto p:points)hi=std::max(hi,p.x*x+p.z*z);
    return hi;
}
std::vector<RoadPoint> planView(const Mesh& mesh) {
    std::vector<RoadPoint> p;p.reserve(mesh.size());
    for(const auto& v:mesh)p.push_back({v.position.x,v.position.z});
    return p;
}
float supportError(std::span<const RoadPoint> physics,std::span<const RoadPoint> visual) {
    float worst=0;
    for(int i=0;i<144;++i) {
        float angle=i*iron::pi/72.f,x=std::cos(angle),z=std::sin(angle);
        worst=std::max(worst,std::abs(support(physics,x,z)-support(visual,x,z)));
    }
    return worst;
}
void verifyCrush(const TrafficFleet& fleet,int variant,const Mesh& base,float& maxError) {
    for(int mask=0;mask<16;++mask){
        Damage damage{.front=3*(mask&1),.rear=3*((mask>>1)&1),.left=3*((mask>>2)&1),.right=3*((mask>>3)&1)};
        Mesh after;fleet.append(after,variant,{},0,0,0,damage);
        TrafficContour scratch;
        const float error=supportError(trafficContactOutline(variant,damage,scratch),planView(after));
        maxError=std::max(maxError,error);
        require(error<(mask?.015f:.002f),"Civilian contact nose, flank or tail departs from its visible mesh");
        std::map<Key,Key> seams;
        for(size_t i=0;i<base.size();i+=3) {
            P before=normal(base,i),now=normal(after,i);
            require(iron::length(now)>1.e-8f,"Crash collapsed a triangle");
            require(iron::length(before)<.004f || iron::length(now)<.002f || dot(before,now)>0,
                    "Crash reverses a substantial panel winding");
            for(size_t j=0;j<3;++j) {
                Key old=key(base[i+j].position),moved=key(after[i+j].position);
                auto [it,inserted]=seams.emplace(old,moved);
                require(inserted || it->second==moved,"Damage tears apart an exterior or lamp seam");
            }
        }
    }
}

// Use face/vertex support measured from the render mesh to set up a trajectory with a known contact time.
RoadPoint supportCenter(const Mesh& mesh,RoadPoint n) {
    const float top=support(planView(mesh),n.x,n.z);
    const RoadPoint t{n.z,-n.x};
    float lo=999,hi=-999;
    for(const auto& v:mesh) {
        auto p=v.position;
        if(top-(p.x*n.x+p.z*n.z)>.0005f)continue;
        float offset=p.x*t.x+p.z*t.z;
        lo=std::min(lo,offset);hi=std::max(hi,offset);
    }
    const float m=(lo+hi)*.5f;
    return {n.x*top+t.x*m,n.z*top+t.z*m};
}
void verifyPasses(const ActorModels& donors,const TrafficFleet& fleet) {
    for(int model=0;model<carCount;++model) {
        int variant=(model*5)%trafficBodies;
        const float playerYaw=.21f*model-.8f,targetYaw=.34f*model+.2f;
        Mesh stock,car,parked;
        donors.appendCar(stock,modelForCar(model),{},0,0,0,{1,1,1},RallySetup::Tarmac,{});
        require(supportError(playerOutline(model),planView(stock))<.00015f,"Stock player hull bake disagrees with MD3");
        float roof=-999;for(auto v:stock)roof=std::max(roof,v.position.y);
        require(std::abs(playerRoofHeight(model)-roof)<.00015f,"Player contact roof differs from rendered MD3");
        donors.appendCar(car,modelForCar(model),{},playerYaw,0,0,{1,1,1},RallySetup::Tarmac,{});
        for(int mask:{0,1}) {
            Damage dent{.front=3*mask};
            parked.clear();fleet.append(parked,variant,{},targetYaw,0,0,dent);
            for(float az:{.04f,1.22f,2.52f,3.98f,5.23f}) {
                RoadPoint n{std::sin(az+targetYaw),std::cos(az+targetYaw)};
                auto player=supportCenter(car,{-n.x,-n.z}),traffic=supportCenter(parked,n);
                RoadPoint hit{traffic.x-player.x,traffic.z-player.z};
                for(float gap:{.035f,-.075f}) {
                    Mayhem city;
                    auto& actor=city.add(ActorKind::Traffic,0,0,0,0,0);
                    const auto& spec=trafficSpec(variant);
                    actor.trafficVariant=variant;actor.halfWidth=spec.width*.5f;actor.halfLength=spec.length*.5f;
                    actor.height=spec.height;actor.yaw=targetYaw;actor.damage=dent;
                    Car moving;moving.modelIndex=model;moving.yaw=playerYaw;
                    moving.x=hit.x+gap*n.x;moving.z=hit.z+gap*n.z;
                    moving.vx=-n.x*32;moving.vz=-n.z*32;
                    city.step(moving,hit.x+2*n.x,hit.z+2*n.z,(2-gap)/32);
                    require(actor.loose==(gap<0),"Parked civilian registers a hit outside, or misses inside, the rendered footprint");
                }
            }
        }
    }
}
void verifyBumperImpulses() {
    auto collision=[](float x,float yaw) {
        Mayhem city;
        auto& traffic=city.add(ActorKind::Traffic,0,0,0,0,0);
        traffic.yaw=iron::pi;
        Car car;car.x=x;car.z=-4;car.vz=25;car.yaw=yaw;
        city.step(car,x,-4.5f,.02f);
        require(traffic.loose && traffic.vz>10.f,"Front bumper transfers forward momentum");
        return traffic.spin;
    };
    for(float x:{-.02f,0.f,.02f})for(float angle:{-.004f,0.f,.004f})
        require(std::abs(collision(x,angle))<.25f,"A nearly square bumper impact spins the receiving car");
    const float left=collision(-.65f,0),right=collision(.65f,0);
    require(left>1 && right< -1 && std::abs(left+right)<.1f,"Offset impacts must spin the car in opposite directions");
}
}
int main(int argc,char** argv){
    try{
        const std::filesystem::path root=argc>1?argv[1]:"assets";
        require(std::filesystem::file_size(root/"traffic/fleet.bin")<1024*1024,"Missing or oversized shipped fleet");
        ActorModels donors(root);TrafficFleet fleet(root);
        float maxError=0;
        std::array<iron::WorldMesh,trafficBodies> base;
        size_t triangles=0;
        for(int v=0;v<trafficVariants;++v){
            iron::WorldMesh mesh;fleet.append(mesh,v);
            require(mesh.size()>=60 && mesh.size()%3==0 && mesh.size()<=3*trafficTriangleLimit,"Traffic mesh budget");
            triangles+=mesh.size()/3;
            iron::Vec3 lo{999,999,999},hi{-999,-999,-999};
            for(auto& p:mesh){
                lo={std::min(lo.x,p.position.x),std::min(lo.y,p.position.y),std::min(lo.z,p.position.z)};
                hi={std::max(hi.x,p.position.x),std::max(hi.y,p.position.y),std::max(hi.z,p.position.z)};
            }
            const auto& s=trafficSpec(v);
            require(std::abs(hi.x-s.width/2)<.002f && std::abs(lo.x+s.width/2)<.002f &&
                    std::abs(hi.z-s.length/2)<.002f && std::abs(lo.z+s.length/2)<.002f &&
                    std::abs(lo.y)<.002f && std::abs(hi.y-s.height)<.002f,"Physical envelope departs from parked mesh");
            std::array<int,4> tires{},rims{};
            std::array<int,2> headlights{},taillights{};
            for(const auto& p:mesh){
                auto c=p.color;auto xyz=p.position;
                int side=xyz.x>0,corner=side+(xyz.z>0?0:2);
                if(c.x==42.f/255 && c.y==45.f/255 && c.z==46.f/255)++tires[corner];
                if((c.x==194.f/255 && c.y==203.f/255) || (c.x==135.f/255 && c.y==144.f/255))++rims[corner];
                if(c.x==233.f/255 && c.y==233.f/255 && xyz.z>s.length*.24f)++headlights[side];
                if(c.x==229.f/255 && c.y==71.f/255 && xyz.z<-s.length*.24f)++taillights[side];
            }
            require(*std::min_element(tires.begin(),tires.end())>=30 &&
                    *std::min_element(rims.begin(),rims.end())>=12,"Missing tyre tread or rim at wheel hub");
            require(*std::min_element(headlights.begin(),headlights.end())>=6 &&
                    *std::min_element(taillights.begin(),taillights.end())>=6,"Missing paired exterior lenses");
            const auto body=trafficLook(v).body;
            if(v<trafficBodies){
                base[body]=mesh;verifyExterior(mesh,v);verifyCrush(fleet,v,mesh,maxError);
            }
            else{
                size_t painted=0,unchanged=0;
                for(size_t i=0;i<mesh.size();++i){
                    auto a=base[body][i],b=mesh[i];
                    require(iron::length(a.position-b.position)<.001f,"Paint changed traffic mesh");
                    if(iron::length(a.color-b.color)>.01f)++painted;else ++unchanged;
                }
                require(painted>10 && unchanged>50,"Repaint also recoloured glass or tires");
            }
            for(const auto damage:{Damage{.front=3},Damage{.rear=3},Damage{.left=3},Damage{.right=3}}){
                iron::WorldMesh wreck;fleet.append(wreck,v,{},0,0,0,damage);
                require(mesh.size()==wreck.size(),"Traffic crash changed donor topology");
                size_t bent=0;
                for(size_t i=0;i<wreck.size();++i){
                    if(iron::length(wreck[i].position-mesh[i].position)>.02f)++bent;
                    require(iron::length(wreck[i].color-mesh[i].color)<.001f,"Traffic dent repainted its livery");
                }
                require(bent>6,"Traffic donor lacks a regional dent");
            }
        }
        verifyPasses(donors,fleet);verifyBumperImpulses();
        TrafficFleet missing(root/"traffic");
        for(int v=0;v<trafficBodies;++v){
            iron::WorldMesh rebuilt;missing.append(rebuilt,v);
            require(rebuilt.size()==base[v].size(),"Missing asset changed fallback topology");
            for(size_t i=0;i<rebuilt.size();++i)
                require(iron::length(rebuilt[i].position-base[v][i].position)<.00001f &&
                        iron::length(rebuilt[i].color-base[v][i].color)<.00001f,
                        "Reconstructed traffic differs from shipped model");
        }
        std::cout<<"Peak civilian visual-to-contact support difference "<<1000*maxError<<" mm\n";
        Game game;std::set<int> shapes,colors;int gravel=0,asphalt=0;
        for(const auto& a:game.mayhem.actors)if(a.kind==ActorKind::Traffic){
            auto& spec=trafficSpec(a.trafficVariant);int shape=trafficLook(a.trafficVariant).body;
            shapes.insert(shape);colors.insert(a.trafficVariant);
            require(std::abs(a.height-spec.height)<.001f && std::abs(a.halfWidth*2-spec.width)<.001f &&
                    std::abs(a.halfLength*2-spec.length)<.001f && std::abs(a.mass-carSpec(shape).massKg)<.01f,
                    "Traffic instance mass or hull disagrees with assigned chassis");
            require(a.trafficPath!=nullptr,"Unrouted traffic");
            const auto surface=driveSurface(a.x,a.z);
            require(surface!=Surface::Grass,"Traffic spawned outside road");
            if(surface==Surface::Gravel)++gravel;else ++asphalt;
        }
        require(shapes.size()==trafficBodies && colors.size()>=18 && gravel>=4 && asphalt>=30,"Unrepresentative traffic population");
        std::cout<<shapes.size()<<" bodies, "<<colors.size()<<" active variants, "<<asphalt<<" paved / "<<gravel
                 <<" gravel patrols, "<<triangles<<" triangles in shared traffic catalog\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
