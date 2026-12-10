#include "region.hpp"
#include "materials.hpp"
#include "region_props.hpp"
#include "arms.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
using namespace fz;
namespace {
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
float gap(RoadPoint a,RoadPoint b){return std::hypot(b.x-a.x,b.z-a.z);}
void checkMesh(int cx,int cz){
    size_t groundVertices;const auto mesh=regionGeometry(cx,cz,groundVertices);
    double area=0;
    for(size_t i=0;i<groundVertices;i+=3){
        const auto& v=mesh[i]; const auto a=v.position,b=mesh[i+1].position,c=mesh[i+2].position;
        require(std::isfinite(a.x+a.y+a.z+b.x+b.y+b.z+c.x+c.y+c.z),"nonfinite mesh");
        require(v.textured==3,"untextured regional ground");
        double tri=((double(b.z)-a.z)*(c.x-a.x)-(double(b.x)-a.x)*(c.z-a.z))*.5;
        require(tri>=-1.e-3,"ground triangle winding");
        area+=tri;
        double longest=std::max({std::hypot(a.x-b.x,a.z-b.z),std::hypot(b.x-c.x,b.z-c.z),std::hypot(c.x-a.x,c.z-a.z)});
        // Vertices are submitted to XR64 as floats. A centroid inside a sliver
        // thinner than the local coordinate precision can round into its neighbour.
        if(2*tri>longest*.012){
            float mx=(a.x+b.x+c.x)/3,mz=(a.z+b.z+c.z)/3;
            float expected=(a.y+b.y+c.y)/3;
            require(std::abs(regionHeight(mx,mz)-expected)<.025f,"render/tyre triangle disagreement");
            for(auto pp:{std::pair{a,b},std::pair{b,c},std::pair{c,a}}){
                float x=(pp.first.x+pp.second.x)*.5f,z=(pp.first.z+pp.second.z)*.5f;
                require(std::abs(regionHeight(x,z)-(pp.first.y+pp.second.y)*.5f)<.035f,"crack on shared terrain edge");
            }
        }

    }
    const float l=cx*256.f,b=cz*256.f;
    float cutX=std::max(0.f,std::min(l+256,252.f)-std::max(l,-252.f));
    float cutZ=std::max(0.f,std::min(b+256,252.f)-std::max(b,-252.f));
    require(std::abs(area-(65536-cutX*cutZ))<1.6,"road/water/terrain partition coverage");
}
}
int main(){
    try{
        const auto& roads=regionRoads();
        std::map<std::pair<int,int>,size_t> ids;std::vector<size_t> parents;
        auto node=[&](RoadPoint p){
            auto [it,inserted]=ids.emplace(std::make_pair(std::lround(10*p.x),std::lround(10*p.z)),parents.size());
            if(inserted)parents.push_back(it->second);
            return it->second;
        };
        auto root=[&](size_t k){while(k!=parents[k])k=parents[k];return k;};
        double length=0;
        for(auto& road:roads){
            require(road.points.size()>1,"empty road");
            size_t a=node(road.points.front()),b=node(road.points.back());parents[root(a)]=root(b);
            for(size_t j=1;j<road.points.size();++j){
                auto p=road.points[j-1],q=road.points[j];
                length+=gap(p,q);
                require(regionSurface((p.x+q.x)/2,(p.z+q.z)/2)!=Surface::Grass,"missing road centre");
            }
        }
        for(auto id:parents)require(root(id)==root(0),"disconnected road graph");
        require(length>230000&&roads.size()>780,"road mileage");
        int circuits=0,rallies=0;
        std::set<std::pair<int,int>> starts;
        for(auto& route:regionRoutes()){
            if(route.circuit)++circuits;else ++rallies;
            require(route.gates.size()>10&&route.length>2000,"event length");
            require((gap(route.path.front(),route.path.back())<.2f)==route.circuit,"event closure");
            require(starts.emplace(int(route.start.x),int(route.start.z)).second,"duplicate start");
            float dist=0;
            for(size_t i=1;i<route.path.size();++i){
                auto a=route.path[i-1],b=route.path[i];float len=gap(a,b);dist+=len;
                float ux=(b.x-a.x)/len,uz=(b.z-a.z)/len;
                for(float step=0;step<len;step+=3){
                    float x=a.x+ux*step,z=a.z+uz*step;
                    auto slope=[&](float dx,float dz){return std::abs(driveHeight(x+.5f*dx,z+.5f*dz)-driveHeight(x-.5f*dx,z-.5f*dz));};
                    require(slope(ux,uz)<.23f,"excessive road-axis grade");
                    require(slope(uz,-ux)<.16f,"excessive road camber");
                }
            }
            require(std::abs(route.length-dist)<2,"event measured length");
            for(auto g:route.gates)require(surfaceAt(g.x,g.z)!=Surface::Grass,"gate surface");
        }
        require(circuits==4&&rallies==3,"events");
        for(const auto& route:regionRoutes())if(route.name=="Corris Town Circuit"){
            const auto g=route.start;
            float dx=.78f*std::cos(g.yaw),dz=-.78f*std::sin(g.yaw);
            float camber=std::abs(driveHeight(g.x+dx,g.z+dz)-driveHeight(g.x-dx,g.z-dz))/1.56f;
            require(camber<.09f,"Corris grid camber");
        }
        require(regionSettlements().size()==6&&regionGarages().size()==7,"garage coverage");
        for(auto& garage:regionGarages()){
            const auto g=garage.spawn;
            require(surfaceAt(g.x,g.z)==Surface::Asphalt,"garage grip");
            int cx=int(std::floor(g.x/256)),cz=int(std::floor(g.z/256));
            for(auto b:regionColliders(cx,cz))require(g.x<b.minX||g.x>b.maxX||g.z<b.minZ||g.z>b.maxZ,"garage collision");
            checkMesh(cx,cz);
        }
        for(int x=238;x<=279;++x){
            require(surfaceAt(float(x),140)==Surface::Asphalt,"foundry exit grip");
            require(std::abs(groundHeight(x,140)-groundHeight(x+.05f,140))<.06f,"foundry exit step");
        }
        checkMesh(0,0);checkMesh(1,0);checkMesh(20,-19);
        // The mapped river reach at Aberllefenni has a submerged
        // driveable bed, shallow shingle edges and a downstream current.
        float deepest=0,shallowest=10;
        for(float x=5156;x<5186;x+=.25f){
            auto water=regionWater(x,5.2f);
            if(water.depth<=0)continue;
            deepest=std::max(deepest,water.depth);shallowest=std::min(shallowest,water.depth);
            require(std::abs(water.surfaceY-groundHeight(x,5.2f)-water.depth)<.002f,"riverbed height");
            require(std::abs(driveHeight(x,5.2f)-groundHeight(x,5.2f))<.002f,"wet tyre contact");
            require(std::hypot(water.flowX,water.flowZ)>.3f,"missing river current");
        }
        require(deepest>2.2f&&shallowest<.25f,"river cross section");
        for(const auto& road:roads)for(auto p:road.points)
            require(regionWater(p.x,p.z).depth==0,"wet roadway or bridge");
        // A service canopy must have exterior and under-roof lighting.
        iron::WorldMesh canopy;appendServiceTent(canopy,0,0,0,.4f);
        int outer=0,under=0;
        for(size_t i=0;i<canopy.size();i+=3){
            auto a=canopy[i],b=canopy[i+1],c=canopy[i+2];
            require(a.textured==3,"invalid service prop backface selector");
            if(a.oneSided!=float(Material::Canvas)||a.position.y<4.f)continue;
            auto n=iron::cross(b.position-a.position,c.position-a.position);
            if(n.y>.01f)++outer;
            if(n.y<-.01f)++under;
        }
        require(outer>=8&&under>=8,"missing canopy normals");
        require(regionGeometry(-40,0).empty(),"out-of-bounds chunk");
        std::cout<<roads.size()<<" connected roads, "<<length/1000<<" km, "<<circuits<<" paved circuits and "<<rallies<<" forest stages\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
