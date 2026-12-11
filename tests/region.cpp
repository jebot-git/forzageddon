#include "region.hpp"
#include "radio_region.hpp"
#include "materials.hpp"
#include "region_props.hpp"
#include "arms.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
using namespace fz;
namespace {
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
float gap(RoadPoint a,RoadPoint b){return std::hypot(b.x-a.x,b.z-a.z);}
float distanceToSegment(RoadPoint p,RoadPoint a,RoadPoint b) {
    const float dx=b.x-a.x,dz=b.z-a.z;
    const float fraction=std::clamp(((p.x-a.x)*dx+(p.z-a.z)*dz)/(dx*dx+dz*dz),0.f,1.f);
    return gap(p,{a.x+fraction*dx,a.z+fraction*dz});
}
bool segmentsCrowd(RoadPoint a,RoadPoint b,RoadPoint c,RoadPoint d,float clearance) {
    if(std::max(a.x,b.x)+clearance<std::min(c.x,d.x) || std::max(c.x,d.x)+clearance<std::min(a.x,b.x) ||
       std::max(a.z,b.z)+clearance<std::min(c.z,d.z) || std::max(c.z,d.z)+clearance<std::min(a.z,b.z)) return false;
    if(std::min({distanceToSegment(a,c,d),distanceToSegment(b,c,d),
                 distanceToSegment(c,a,b),distanceToSegment(d,a,b)})<clearance) return true;
    auto turn=[](RoadPoint p,RoadPoint q,RoadPoint r){return (q.x-p.x)*(r.z-p.z)-(q.z-p.z)*(r.x-p.x);};
    return (turn(a,b,c)>0)!=(turn(a,b,d)>0) && (turn(c,d,a)>0)!=(turn(c,d,b)>0);
}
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
        // At both outer flanks the old short SRTM crop extended a single
        // sampled height across kilometres. Check relief between source posts.
        require(std::abs(regionHeight(-4608,-4032)-regionHeight(-5056,-4032)-145.f)<.3f,
                "western SRTM hillside missing");
        require(std::abs(regionHeight(11136,1920)-regionHeight(10496,1920)-132.25f)<.3f,
                "eastern SRTM hillside missing");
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
        std::set<std::pair<std::pair<float,float>,std::pair<float,float>>> courseSegments;
        using enum RadioRegion;
        require(radioRegionAt(0,0)==CinderVale && radioRegionAt(251,251)==CinderVale &&
                radioRegionAt(252,140)==Dyfi,"tune from Cinder Vale to Dyfi at the district boundary");
        for(const auto& town:regionSettlements())
            require(radioRegionAt(town.center.x,town.center.z)==Dyfi,"Dyfi village station");
        std::set<RadioRegion> rallyStations;
        for(auto& route:regionRoutes()){
            const bool circuit=route.kind==RegionEvent::Circuit,rally=route.kind==RegionEvent::Rally;
            if(circuit) ++circuits;
            if(rally) {
                ++rallies;
                const auto expected=route.name.starts_with("Great Orme")?GreatOrme:
                                    route.name.starts_with("Mydroilyn")?Mydroilyn:
                                    route.name.starts_with("Nant y Moch")?NantYMoch:
                                    route.name.starts_with("Y Diafol")?YDiafol:Dyfi;
                for(auto p:route.path)
                    require(radioRegionAt(p.x,p.z)==expected,"rally changes station inside its venue");
                rallyStations.insert(expected);
            }
            const bool shortChallenge=route.kind==RegionEvent::Drag || route.kind==RegionEvent::Stunt;
            require(route.gates.size()>=(shortChallenge?1u:4u) && route.length>(rally?2000.f:shortChallenge?100.f:450.f),"event length");
            require((gap(route.path.front(),route.path.back())<.2f)==(circuit || route.kind==RegionEvent::Urban || route.kind==RegionEvent::Drift),"event closure");
            require(starts.emplace(int(route.start.x),int(route.start.z)).second,"duplicate start");
            float dist=0;
            for(size_t i=1;i<route.path.size();++i){
                auto a=route.path[i-1],b=route.path[i];float len=gap(a,b);dist+=len;
                const std::pair first{a.x,a.z},last{b.x,b.z};
                const auto [low,high]=std::minmax(first,last);
                require(courseSegments.emplace(low,high).second,"shared race-course segment");
                float ux=(b.x-a.x)/len,uz=(b.z-a.z)/len;
                for(float step=0;step<len;step+=3){
                    float x=a.x+ux*step,z=a.z+uz*step;
                    // The jump deck intentionally rises above its drivable base and has a drop at its lip.
                    auto height=route.kind==RegionEvent::Stunt?groundHeight:driveHeight;
                    auto slope=[&](float dx,float dz){return std::abs(height(x+.5f*dx,z+.5f*dz)-height(x-.5f*dx,z-.5f*dz));};
                    require(slope(ux,uz)<.23f,"excessive road-axis grade");
                    require(slope(uz,-ux)<.16f,"excessive road camber");
                }
            }
            require(std::abs(route.length-dist)<2,"event measured length");
            for(auto g:route.gates)require(surfaceAt(g.x,g.z)!=Surface::Grass,"gate surface");
        }
        require(rallyStations.size()==5,"five distinct regional rally stations");
        require(circuits==6&&rallies==7,"balanced regional road events");
        auto distanceToRoute=[](RoadPoint p,const RegionRoute& route) {
            float nearest=std::numeric_limits<float>::max();
            for(size_t i=1;i<route.path.size();++i)
                nearest=std::min(nearest,distanceToSegment(p,route.path[i-1],route.path[i]));
            return nearest;
        };
        const auto& routes=regionRoutes();
        for(size_t i=0;i<routes.size();++i)for(size_t j=0;j<i;++j) {
            const auto& a=routes[i];
            const auto& b=routes[j];
            for(size_t u=1;u<a.path.size();++u)for(size_t v=1;v<b.path.size();++v)
                if(segmentsCrowd(a.path[u-1],a.path[u],b.path[v-1],b.path[v],100.f))
                    throw std::runtime_error(a.name+" passes within 100 m of "+b.name);
        }
        for(const auto& site:regionScoreSites()) {
            const RoadPoint grid{site.start.x,site.start.z};
            for(const auto& route:regionRoutes())
                require(distanceToRoute(grid,route)>=120,"score attack encroaches on a road course");
            require(surfaceAt(grid.x,grid.z)==Surface::Asphalt,"score attack paved grid");
        }
        require(regionSettlements().size()==7&&regionGarages().size()==8,"garage coverage");
        size_t urbanBuildings=0;
        for(int z=-4;z<=5;++z)for(int x=33;x<=42;++x)for(const auto& block:regionBuildings(x,z)){
            if(!block.urban)continue;
            const auto& box=block.footprint;
            const float cx=(box.minX+box.maxX)*.5f,cz=(box.minZ+box.maxZ)*.5f;
            const auto& colliders=regionColliders(x,z);
            require(std::any_of(colliders.begin(),colliders.end(),[&](const auto& collider){
                return collider.contains(cx,cz) && collider.roofSlope==0 && std::isfinite(collider.topY);
            }),"Cardiff block lacks its solid roof");
            ++urbanBuildings;
        }
        require(urbanBuildings>4500,"Cardiff streets lost their built frontage");
        require(std::count_if(routes.begin(),routes.end(),[](const auto& r){return r.kind==RegionEvent::Urban;})==2 &&
                std::count_if(routes.begin(),routes.end(),[](const auto& r){return r.kind==RegionEvent::Drift;})==2,
                "Cardiff event coverage");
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
        // Great Orme's 16 m coastal mask crosses road detail boundaries here.
        checkMesh(-4,2);checkMesh(-3,2);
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
        // A terrain raster samples the valley below the narrow Nant y Moch
        // dam. The mapped roadway must stay level above the upstream water.
        const float reservoir=regionWater(10158.f,-4415.f).surfaceY;
        const float deck=driveHeight(10339.7f,-4919.1f);
        require(deck>reservoir+1.f && deck<reservoir+6.f,"dam carriageway above reservoir");
        for(auto p:{RoadPoint{10417,-4898.34f},RoadPoint{10262.6f,-4940.32f},RoadPoint{10185.5f,-4961.76f}})
            require(std::abs(driveHeight(p.x,p.z)-deck)<.05f && regionWater(p.x,p.z).depth==0,
                    "level dry surface across the dam");
        // Interior samples on the Great Orme coast and Nant y Moch reservoir.
        for(auto p:{RoadPoint{-1719,1392},RoadPoint{10158,-4415}}){
            const auto still=regionWater(p.x,p.z);
            require(still.depth>2.f && still.flowX==0 && still.flowZ==0,"missing mapped standing water");
            require(std::abs(still.surfaceY-groundHeight(p.x,p.z)-still.depth)<.002f,"standing water bed");
            for(auto q:{RoadPoint{p.x+50,p.z},RoadPoint{p.x,p.z+50}})
                require(std::abs(regionWater(q.x,q.z).surfaceY-still.surfaceY)<.02f,"standing water surface slopes");
            auto mesh=regionGeometry(int(std::floor(p.x/256)),int(std::floor(p.z/256)));
            require(std::any_of(mesh.begin(),mesh.end(),[](auto v){return v.oneSided==float(Material::Water);}),
                    "standing water missing from terrain mesh");
        }
        auto canopyVertices=[](int cx,int cz){
            const auto mesh=regionGeometry(cx,cz);
            return std::count_if(mesh.begin(),mesh.end(),[](auto v){
                return v.oneSided==float(Material::Needles) || v.oneSided==float(Material::Leaves);
            });
        };
        require(canopyVertices(-14,4)==0,"trees on open Great Orme headland");
        require(canopyVertices(-4,-11)>0,"tree cover missing on Y Diafol forest road");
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
        std::cout<<roads.size()<<" connected roads, "<<length/1000<<" km, "<<circuits<<" paved circuits and "<<rallies<<" special stages, "<<urbanBuildings<<" Cardiff building sections\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
