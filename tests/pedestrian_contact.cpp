#include "pedestrian_contact.hpp"
#include "md3.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace fz;
namespace {
using V=std::array<float,3>;
using Triangle=std::array<V,3>;
void require(bool ok,const char* why){if(!ok) throw std::runtime_error(why);}

// An independent reference: clip each rendered triangle to the narrow source's
// X/Y cross section, then read the first remaining Z along the sweep.
float reference(const std::vector<Triangle>& tris,float x,float y) {
    float first=2.f;
    for(const auto& tri:tris) {
        const auto axisOverlap=[&](int axis,float lo,float hi){
            return std::max({tri[0][axis],tri[1][axis],tri[2][axis]})>=lo &&
                   std::min({tri[0][axis],tri[1][axis],tri[2][axis]})<=hi;
        };
        if(!axisOverlap(0,x-.01f,x+.01f) || !axisOverlap(1,y,y+.02f))continue;
        std::array<V,8> polygon{tri[0],tri[1],tri[2]};
        int n=3;
        auto clip=[&](int axis,float edge,float sign) {
            std::array<V,8> out{};int count=0;
            for(int i=0;i<n;++i) {
                const auto& a=polygon[i];const auto& b=polygon[(i+1)%n];
                const float u=sign*(a[axis]-edge),v=sign*(b[axis]-edge);
                if(u>=0)out[count++]=a;
                if((u>=0)!=(v>=0)) {
                    V intersection{};
                    for(size_t j=0;j<3;++j) intersection[j]=std::lerp(a[j],b[j],u/(u-v));
                    out[count++]=intersection;
                }
            }
            n=count;polygon=out;
        };
        clip(0,x-.01f,1);clip(0,x+.01f,-1);clip(1,y,1);clip(1,y+.02f,-1);
        for(int i=0;i<n;++i)first=std::min(first,(polygon[i][2]-.01f+3.f)/6.f);
    }
    return first;
}
std::vector<Triangle> triangles(const vesper::md3::Model& model,float frame,float yaw) {
    std::vector<Triangle> mesh;
    const int first=int(frame),next=first==7?4:first+1;
    for(size_t i=0;i<model.surfaces().size();++i) {
        const auto a=model.sample(i,float(first)),b=model.sample(i,float(next));
        for(auto face:model.surfaces()[i].triangles) {
            Triangle tri{};
            for(int j=0;j<3;++j) {
                auto p=a.positions[face[j]];
                for(int k=0;k<3;++k)p[k]=std::lerp(p[k],b.positions[face[j]][k],frame-first);
                tri[j]={std::cos(yaw)*p[0]+std::sin(yaw)*p[2],p[1],-std::sin(yaw)*p[0]+std::cos(yaw)*p[2]};
            }
            mesh.push_back(tri);
        }
    }
    return mesh;
}
void pose(Actor& a,float frame) {
    a.vx=frame==2.f?0.f:1.f;
    a.reactionTime=frame==3.f?.1f:0.f;a.panicTime=frame>=4.f?1.f:0.f;
    a.stridePhase=frame>=4.f?(frame-4.f)*.25f:frame<2.f?std::acos(2.f*frame-1.f)/(2*iron::pi):0.f;
}
bool runover(float speed,float lateral,float altitude) {
    Mayhem m;
    auto& pedestrian=m.add(ActorKind::Pedestrian,lateral,0,lateral,0,0);
    pedestrian.perceptionTime=1.f;
    Car car;car.y=altitude;car.z=3;car.vz=speed;
    m.step(car,0,-3,.05f,nullptr,{});
    return !pedestrian.active && m.score.kills==1;
}
}
int main(int argc,char** argv) {
    const std::filesystem::path assets=argc>1?argv[1]:"assets";
    const std::array<RoadPoint,4> probe{{{-.01f,-.01f},{.01f,-.01f},{.01f,.01f},{-.01f,.01f}}};
    int hits=0,misses=0;
    for(auto style:{PedestrianStyle::Marshal,PedestrianStyle::Spectator}) {
        Actor ped{};ped.pedestrian=style;
        const vesper::md3::Model model(assets/(style==PedestrianStyle::Marshal?"marshal.md3":"spectator.md3"));
        for(float frame:{0.f,.5f,1.f,2.f,3.f,4.f,5.f,5.5f,6.f,7.f,7.5f}) {
            pose(ped,frame);ped.yaw=.38f*frame;
            auto mesh=triangles(model,pedestrianFrame(ped),ped.yaw);
            for(float y:{.09f,.35f,.78f,1.10f,1.42f,1.65f,1.83f}) for(int line=-6;line<=6;++line) {
                const float x=line*.072f+.006f;
                const auto actual=sweepPedestrian({probe,{x,-3},{x,3},1,0},y,y,.02f,0,0,ped,0,0);
                float expected=reference(mesh,x,y);
                require(std::abs(actual.fraction-expected)<.00015f,"swept TOI differs from rendered and clipped MD3 triangles");
                if(actual.fraction<=1.f)++hits;else ++misses;
            }
        }
        // A sideways-moving pedestrian can cross a vehicle between two clear endpoints.
        pose(ped,2);ped.yaw=0;ped.previousX=-2;ped.x=2;
        const auto crossing=sweepPedestrian({probe,{0,0},{0,0},1,0},1.f,1.f,.04f,0,0,ped,0,0);
        require(crossing.fraction>.35f && crossing.fraction<.6f,"moving pedestrian crosses the vehicle");
    }
    require(hits>300 && misses>300,"both contact and silhouette gaps were exercised");
    require(runover(24.f,0,0) && !runover(3.f,0,0),"Mayhem scoring observes high- and low-speed crossings");
    require(!runover(24.f,1.7f,0) && !runover(24.f,0,2.1f),"Mayhem leaves a ped beside or beneath a passing car active");
    std::cout<<hits<<" contacts and "<<misses<<" clearances matched MD3 clipping.\n";
}
