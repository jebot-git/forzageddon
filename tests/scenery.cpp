#include "game.hpp"
#include "materials.hpp"
#include "road_mesh.hpp"
#include <iomanip>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>

namespace {
struct Pt {double x,z;};
struct Face {std::array<Pt,3> points; int material;};
double side(Pt a,Pt b,Pt p) {return (b.x-a.x)*(p.z-a.z)-(b.z-a.z)*(p.x-a.x);}
bool separated(const Face& a,const Face& b) {
    for(int e=0;e<3;e++) {
        const auto start=a.points[e],end=a.points[(e+1)%3];
        // Stored ground triangles face up. Allow float rounding on a shared edge.
        const double tolerance=4e-5*std::hypot(end.x-start.x,end.z-start.z);
        if(std::all_of(b.points.begin(),b.points.end(),[&](Pt p){return side(start,end,p)>=-tolerance;}))
            return true;
    }
    return false;
}
bool verifyGround(const iron::WorldMesh& world) {
    using namespace fz;
    constexpr int n=42;
    constexpr double cell=12,half=n*cell/2;
    std::array<std::vector<Face>,n*n> bins;
    double area=0;
    for(size_t i=0;i<world.size();i+=3) {
        Face f;
        f.material=world[i].textured==3?int(world[i].oneSided):-1;
        double x=0,z=0;
        bool ground=true;
        for(int k=0;k<3;++k) {
            auto p=world[i+k].position;
            f.points[k]={p.x,p.z};
            x+=p.x/3.; z+=p.z/3.;
            ground&=std::abs(p.y-groundHeight(p.x,p.z))<.00015f;
        }
        const float interpolated=(world[i].position.y+world[i+1].position.y+world[i+2].position.y)/3.f;
        if(!ground || std::abs(interpolated-groundHeight(float(x),float(z)))>.00015f) {
            std::cerr<<"Road surface crosses or floats over the physics height field at "<<x<<", "<<z<<"\n";
            return false;
        }
        const double twice=-side(f.points[0],f.points[1],f.points[2]);
        if(twice<=0) {std::cerr<<"Degenerate or inverted road face\n";return false;}
        int ix=int(std::floor((x+half)/cell)),iz=int(std::floor((z+half)/cell));
        if(ix<0||iz<0||ix>=n||iz>=n) continue;
        double left=f.points[0].x,right=left,bottom=f.points[0].z,top=bottom;
        for(auto p:f.points) {
            left=std::min(left,p.x);right=std::max(right,p.x);
            bottom=std::min(bottom,p.z);top=std::max(top,p.z);
        }
        int x0=std::clamp(int(std::floor((left+half+.00005)/cell)),0,n-1);
        int x1=std::clamp(int(std::floor((right+half-.00005)/cell)),0,n-1);
        int z0=std::clamp(int(std::floor((bottom+half+.00005)/cell)),0,n-1);
        int z1=std::clamp(int(std::floor((top+half-.00005)/cell)),0,n-1);
        for(int j=z0;j<=z1;++j) for(int k=x0;k<=x1;++k) {
            bins[j*n+k].push_back(f);
            if(x0!=x1||z0!=z1) {
                // A larger road triangle may span multiple terrain cells only
                // where every underlying physics-grid corner is exactly level.
                for(int dz=0;dz<2;++dz) for(int dx=0;dx<2;++dx)
                    if(std::abs(groundHeight(float((k+dx)*cell-half),float((j+dz)*cell-half)))>.0001f) {
                        std::cerr<<"Ground triangle bridged nonplanar terrain\n";return false;
                    }
            }
        }
        area+=twice*.5;
    }
    for(const auto& bin:bins) for(size_t i=0;i<bin.size();++i) for(size_t j=0;j<i;++j) {
        if(!separated(bin[i],bin[j])&&!separated(bin[j],bin[i])) {
            std::cerr<<"Overlapping ground triangles at "<<bin[i].points[0].x<<", "<<bin[i].points[0].z<<" materials "<<bin[i].material<<" and "<<bin[j].material<<"\n";
            return false;
        }
    }
    if(std::abs(area-4*half*half)>.06) {
        std::cerr<<"Ground surface has holes or overlapping area: "<<std::setprecision(12)<<area<<" square metres\n";
        return false;
    }
    auto sample=[&](double x,double z) {
        const auto& bin=bins[int((z+half)/cell)*n+int((x+half)/cell)];
        for(const auto& f:bin) {
            bool contains=true;
            for(int e=0;e<3;++e)
                contains&=side(f.points[e],f.points[(e+1)%3],{x,z})<=.000001;
            if(contains) return f.material;
        }
        return -2;
    };
    constexpr int asphalt=int(Material::Asphalt),gravel=int(Material::Gravel);
    struct Probe {double x,z;int material;};
    for(auto p:{Probe{.23,38.17,asphalt},Probe{-79.8,-75.1,asphalt},Probe{85.3,110.2,asphalt},
                Probe{90.3,38.18,asphalt},Probe{95.3,38.18,gravel},
                Probe{89.3,-77.2,asphalt},Probe{94.1,-82.4,gravel},
                Probe{7.115,35.9,asphalt},Probe{7.115,26.23,-1},Probe{.24,9.33,-1},
                Probe{158.1,57.4,gravel},Probe{-180.16,30.23,int(Material::Moor)}})
        if(sample(p.x,p.z)!=p.material) {
            std::cerr<<"Incorrect ground finish at "<<p.x<<", "<<p.z<<"\n";
            return false;
        }
    return true;
}
}

int main() {
    using namespace fz;
    const auto world=staticWorld();
    iron::WorldMesh groundMesh;
    paving::appendGround(groundMesh);
    if(!verifyGround(groundMesh)) return 1;
    std::array<int,int(Material::Count)> use{};
    for(const auto& v:world) {
        if(v.textured!=3) continue;
        int tile=int(v.oneSided);
        if(tile<0 || tile>=int(use.size()) || !std::isfinite(v.u+v.v)) return 1;
        ++use[tile];
    }
    const auto dry=materialAtlas(0,0),wet=materialAtlas(1,0),snow=materialAtlas(0,1);
    auto sample=[&](Material mat,int x,int y) { return 4*((int(mat)/8*32+2+y)*256+int(mat)%8*32+2+x); };
    if(dry.size()!=256*256*4 || wet.size()!=dry.size() || snow.size()!=dry.size()) return 1;
    auto road=sample(Material::Asphalt,4,19), wall=sample(Material::Brick,7,3), window=sample(Material::LitGlass,18,8);
    if(!(wet[road]<dry[road] && dry[road]<snow[road] && wet[wall]==dry[wall] && dry[window+3]>0)) return 1;
    Game game;
    iron::WorldMesh roadside;
    for(const auto& actor:game.mayhem.actors)
        if(actor.kind==ActorKind::Lamp || actor.kind==ActorKind::Sign) appendRoadside(roadside,actor);
    int textured=0;
    for(int count:use) textured+=count/3;
    for(const auto& v:roadside) if(v.textured==3) ++use.at(int(v.oneSided));
    if(std::any_of(use.begin(),use.begin()+int(Material::Lamp)+1,[](int count){return count==0;})) return 1;
    const auto triangles=(world.size()+roadside.size())/3;
    std::cout<<world.size()/3<<" static triangles + "<<roadside.size()/3<<" roadside triangles, "
             <<textured<<" textured static triangles\n";
    // Includes both fixed and moveable scenery; the separate sky has 412 triangles.
    return triangles<=22000 && textured>7000 ? 0 : 1;
}
