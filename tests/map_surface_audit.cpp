#include "materials.hpp"
#include "region.hpp"
#include "road_mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <set>
#include <string_view>

namespace {
using namespace fz;

struct Measurement {
    const char* name;
    std::uint64_t failures{};
    float worst{}, x{}, z{};
    void check(float error,float tolerance,float px,float pz) {
        if (!std::isfinite(error)) error=INFINITY;
        if (error>tolerance) ++failures;
        if (error>worst) { worst=error; x=px; z=pz; }
    }
};

bool checkRoadCentres() {
    size_t probes=0,wet=0,offRoad=0,blocked=0;
    for(const auto& road:regionRoads()) {
        for(size_t i=1;i<road.points.size();++i) {
            const auto a=road.points[i-1],b=road.points[i];
            const int count=std::max(1,int(std::ceil(std::hypot(b.x-a.x,b.z-a.z)/2.f)));
            for(int j=0;j<count;++j) {
                const float t=(j+.5f)/count,x=std::lerp(a.x,b.x,t),z=std::lerp(a.z,b.z,t);
                ++probes;
                wet+=regionWater(x,z).depth>0;
                offRoad+=surfaceAt(x,z)==Surface::Grass;
                const auto& walls=regionColliders(int(std::floor(x/regionChunkSize)),int(std::floor(z/regionChunkSize)));
                blocked+=std::any_of(walls.begin(),walls.end(),[&](const WorldBox& box) {
                    return x>box.minX && x<box.maxX && z>box.minZ && z<box.maxZ;
                });
            }
        }
    }
    std::cout << regionRoads().size() << " roads, " << probes << " centreline points, "
              << wet << " submerged, " << offRoad << " on grass, " << blocked << " inside static blockers\n";
    return probes>0 && !wet && !offRoad && !blocked;
}

struct Audit {
    Measurement finite{"triangles with nonfinite vertices"}, winding{"reversed triangle area (m2)"},
                coverage{"uncovered or excess triangle area (m2)"},
                height{"ground mesh/contact error (m)"}, seam{"edge height error (m)"},
                traction{"ground finish/tyre disagreement"}, dryWater{"visible water with zero depth"},
                wetLand{"water beneath a dry finish"};
    std::uint64_t triangles{}, slivers{}, water{}, dry{};
    std::array<std::uint64_t,static_cast<int>(Material::Count)> mismatches{};

    void mesh(const iron::WorldMesh& mesh,size_t count,bool regional,int cx=0,int cz=0) {
        double area=0;
        for (size_t i=0;i<count;i+=3) {
            const auto& v=mesh[i];
            const auto a=v.position,b=mesh[i+1].position,c=mesh[i+2].position;
            ++triangles;
            const auto valid=[](const auto& p) {
                return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
            };
            if (!valid(a) || !valid(b) || !valid(c)) {
                finite.check(1,0,cx*regionChunkSize,cz*regionChunkSize);
                continue;
            }
            const double twice=(double(b.z)-a.z)*(c.x-a.x)-(double(b.x)-a.x)*(c.z-a.z);
            area+=twice*.5;
            winding.check(std::max(-twice*.5,0.),.001f,a.x,a.z);
            const auto longest=std::max({std::hypot(b.x-a.x,b.z-a.z),std::hypot(c.x-b.x,c.z-b.z),std::hypot(a.x-c.x,a.z-c.z)});
            // A float centroid on a sub-centimetre sliver may round to the adjacent finish.
            if (twice<=longest*.012) { ++slivers; continue; }
            const float x=float((double(a.x)+b.x+c.x)/3),z=float((double(a.z)+b.z+c.z)/3);
            const float y=(a.y+b.y+c.y)/3;
            auto visibleHeight=regional?regionHeight:groundHeight;
            height.check(std::abs(visibleHeight(x,z)-y),.025f,x,z);
            for (auto [p,q]:{std::pair{a,b},std::pair{b,c},std::pair{c,a}}) {
                const float mx=(p.x+q.x)*.5f,mz=(p.z+q.z)*.5f;
                seam.check(std::abs(visibleHeight(mx,mz)-(p.y+q.y)*.5f),.035f,mx,mz);
            }
            const auto channel=regionWater(x,z);
            const auto tile=v.textured==3?Material(int(v.oneSided)):Material::Count;
            if (tile==Material::Water) {
                ++water;
                dryWater.check(channel.depth>0?0:1,0,x,z);
                height.check(std::abs(groundHeight(x,z)+channel.depth-y),.025f,x,z);
                continue;
            }
            ++dry;
            wetLand.check(channel.depth,0,x,z);
            // The untextured Foundry materials are paint over a sealed surface.
            Surface expected=Surface::Asphalt;
            if (tile==Material::Moor) expected=Surface::Grass;
            if (tile==Material::Gravel || tile==Material::Verge || tile==Material::Shingle) expected=Surface::Gravel;
            if (surfaceAt(x,z)!=expected) {
                traction.check(1,0,x,z);
                if(tile!=Material::Count) ++mismatches[int(tile)];
            }
        }
        double expected=504.*504.;
        if (regional) {
            auto overlap=[](int cell) {
                return std::max(0,std::min((cell+1)*regionChunkSize,252)-std::max(cell*regionChunkSize,-252));
            };
            expected=regionChunkSize*regionChunkSize-overlap(cx)*overlap(cz);
        }
        coverage.check(std::abs(area-expected),1.6f,cx*regionChunkSize,cz*regionChunkSize);
    }
    bool report() const {
        std::cout << triangles << " triangles, " << slivers << " precision slivers, "
                  << dry << " dry samples, " << water << " water samples\n";
        bool passed=true;
        for (auto check:{finite,winding,coverage,height,seam,traction,dryWater,wetLand}) {
            std::cout << check.name << ": " << check.failures << " outside tolerance, maximum "
                      << check.worst << " at (" << check.x << ", " << check.z << ")\n";
            if(check.failures) passed=false;
        }
        for (size_t i=0;i<mismatches.size();++i)
            if (mismatches[i]) std::cout << "material " << i << ": " << mismatches[i] << " disagreements\n";
        return passed;
    }
};
}

int main(int argc,char** argv) {
    const bool all=argc==2 && std::string_view(argv[1])=="--all-chunks";
    if (argc>1 && !all) return 2;
    std::set<std::pair<int,int>> cells;
    auto include=[&](float x,float z) {
        cells.emplace(int(std::floor(x/regionChunkSize)),int(std::floor(z/regionChunkSize)));
    };
    for (const auto& route:regionRoutes()) {
        include(route.start.x,route.start.z);
        include(route.gates.back().x,route.gates.back().z);
    }
    for (const auto& garage:regionGarages()) include(garage.spawn.x,garage.spawn.z);
    const auto& bounds=regionBounds();
    for (int z=int(bounds.minZ)/regionChunkSize;z<int(bounds.maxZ)/regionChunkSize;++z)
        for (int x=int(bounds.minX)/regionChunkSize;x<int(bounds.maxX)/regionChunkSize;++x)
            if (all || (x%13==0 && z%7==0)) cells.emplace(x,z);
    Audit audit;
    iron::WorldMesh foundry;
    paving::appendGround(foundry);
    audit.mesh(foundry,foundry.size(),false);
    for (auto [x,z]:cells) {
        size_t count;
        const auto mesh=regionGeometry(x,z,count);
        audit.mesh(mesh,count,true,x,z);
    }
    std::cout << cells.size() << " regional chunks and Foundry\n";
    const bool roadCentres=checkRoadCentres();
    return audit.report() && roadCentres ? 0 : 1;
}
