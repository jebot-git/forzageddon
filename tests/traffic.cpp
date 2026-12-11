#include "game.hpp"
#include "traffic.hpp"
#include "region.hpp"
#include "roster.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
using namespace fz;
namespace {
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
}
int main(int argc,char** argv){
    try{
        const std::filesystem::path root=argc>1?argv[1]:"assets";
        require(std::filesystem::file_size(root/"traffic/fleet.bin")<1024*1024,"Missing or oversized shipped fleet");
        ActorModels donors(root);TrafficFleet fleet(root,donors);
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
            if(v<trafficBodies)base[body]=mesh;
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
        TrafficFleet missing(root/"traffic",donors);
        for(int v=0;v<trafficBodies;++v){
            iron::WorldMesh rebuilt;missing.append(rebuilt,v);
            require(rebuilt.size()==base[v].size(),"Missing asset changed fallback topology");
            for(size_t i=0;i<rebuilt.size();++i)
                require(iron::length(rebuilt[i].position-base[v][i].position)<.00001f &&
                        iron::length(rebuilt[i].color-base[v][i].color)<.00001f,
                        "Reconstructed traffic differs from shipped model");
        }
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
