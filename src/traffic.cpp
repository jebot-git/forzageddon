#include "traffic.hpp"
#include "mayhem.hpp"
#include "arms.hpp"
#include "traffic_coachwork.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>

namespace fz {
namespace {
using iron::Vec3;
using enum RallySetup;
constexpr std::array<TrafficSpec,trafficBodies> sizes{{
    {1.82f,1.43f,4.14f,Tarmac},{1.86f,1.32f,4.40f,Tarmac},{1.87f,1.48f,4.69f,Tarmac},
    {1.67f,1.42f,4.03f,Tarmac},{1.59f,1.40f,3.55f,Tarmac},{1.99f,1.79f,4.94f,Tarmac},
    {2.01f,1.52f,5.04f,Tarmac},{1.77f,1.83f,4.48f,Tarmac},{2.15f,2.77f,5.72f,Tarmac},
    {1.99f,2.09f,4.44f,Gravel},{1.88f,1.82f,4.11f,Gravel},{1.98f,1.21f,4.50f,Tarmac},
    {1.99f,1.69f,5.02f,Gravel}
}};
constexpr std::array<TrafficLook,trafficVariants> looks{{
    {0,0x32708f},{1,0xa93338},{2,0x5c7767},{3,0xecc78d},{4,0xe68c47},{5,0xaeb4be},
    {6,0x313947},{7,0x5a6246},{8,0xe0bb67},{9,0x92995c},{10,0x508882},{11,0xd18c52},
    {12,0x883b30},{0,0xbe4937},{1,0x788494},{2,0x883f50},{3,0x35678a},{4,0x87a893},
    {5,0x496580},{6,0xb6bac3},{7,0x682f39},{8,0xa9d2cd},{9,0xc0ad82},{12,0x466078}
}};
Vec3 rgb(unsigned color){return {((color>>16)&255)/255.f,((color>>8)&255)/255.f,(color&255)/255.f};}
using Data=std::vector<std::uint8_t>;
void pack(Data& out,unsigned value,int count){for(int i=0;i<count;++i)out.push_back(std::uint8_t(value>>(i*8)));}
unsigned get(const Data& in,size_t& pos,int count){
    if(pos+count>in.size())throw std::out_of_range("Truncated traffic mesh");
    unsigned result=0;
    for(int i=0;i<count;++i)result|=unsigned(in[pos++])<<(i*8);
    return result;
}
unsigned hash(const Data& d){unsigned h=2166136261u;for(auto v:d)h=(h^v)*16777619u;return h;}
constexpr unsigned signature=0x33435a46; // FZC3, millimetre positions and indexed faces

}
const TrafficLook& trafficLook(int v){return looks.at(size_t(v));}
const TrafficSpec& trafficSpec(int v){return sizes[trafficLook(v).body];}
TrafficGroundPose trafficPoseAt(const Actor& a,float x,float z,float (*height)(float,float)){
    const auto& s=trafficSpec(a.trafficVariant);
    return trafficGroundPose(x,z,a.yaw,height,s.halfTrack(),s.halfWheelbase());
}
TrafficGroundPose trafficPose(const Actor& a,float (*height)(float,float)){
    return trafficPoseAt(a,a.x,a.z,height);
}
TrafficFleet::TrafficFleet(const std::filesystem::path& directory){
    if(!read(directory/"traffic/fleet.bin"))build();
}
void TrafficFleet::Body::wheels(const std::array<Wheel,4>& wheels,int bodyIndex){
    constexpr int sides=12;
    for(const auto& w:wheels){
        const int sign=w.center.x<0?-1:1;
        auto point=[&](float x,float radius,int spoke){
            const float a=spoke*2*iron::pi/sides;
            Point p{};
            p.mm={std::int16_t(std::lround(1000*(w.center.x+sign*x))),
                  std::int16_t(std::lround(1000*(w.center.y+radius*std::cos(a)))),
                  std::int16_t(std::lround(1000*(w.center.z+radius*std::sin(a))))};
            points.push_back(p);return std::uint16_t(points.size()-1);
        };
        auto face=[&](std::uint16_t a,std::uint16_t b,std::uint16_t c,unsigned col){
            if(sign<0)std::swap(b,c);
            faces.push_back({{a,b,c},col});
        };
        const float h=w.halfWidth,r=w.radius;
        std::array<std::array<std::uint16_t,sides>,4> rings;
        const std::array section{std::pair{-h,r},std::pair{h*.76f,r},std::pair{h,r*.92f},std::pair{h*1.04f,r*.63f}};
        for(int j=0;j<4;++j)for(int i=0;i<sides;++i)rings[j][i]=point(section[j].first,section[j].second,i);
        constexpr std::array rubber{0x2a2d2eu,0x242729u,0x303335u};
        for(int j=0;j<3;++j)for(int i=0;i<sides;++i){
            const int k=(i+1)%sides;
            face(rings[j][i],rings[j][k],rings[j+1][k],rubber[j]);
            face(rings[j][i],rings[j+1][k],rings[j+1][i],rubber[j]);
        }
        const auto center=point(h*1.17f,0,0),inside=point(-h,0,0);
        const bool steel=bodyIndex==7||bodyIndex==8||bodyIndex==9||bodyIndex==12;
        std::array<std::uint16_t,sides> hub;
        for(int i=0;i<sides;++i)hub[i]=point(h*1.15f,r*.25f,i);
        for(int i=0;i<sides;++i){
            const int k=(i+1)%sides;
            const unsigned spoke=(i%2)?(steel?0x4a5151:0x677278):(steel?0x87908c:0xc2cbca);
            face(hub[i],rings[3][i],rings[3][k],spoke);
            face(hub[i],rings[3][k],hub[k],spoke);
            face(center,hub[i],hub[k],steel?0xb1b5a8:0xc6ceca);
            face(inside,rings[0][k],rings[0][i],0x25282b);
        }
    }
}
std::span<const RoadPoint> trafficOutline(int variant){
    static const auto shapes=[] {
        std::array<std::vector<RoadPoint>,trafficBodies> all;
        for(int i=0;i<trafficBodies;++i)all[i]=coachwork::outline(i,sizes[i]);
        return all;
    }();
    return shapes[trafficLook(variant).body];
}
void TrafficFleet::Body::coachwork(int body){
    const auto& spec=sizes[body];
    coachwork::Shell shell(body,spec);
    shell.build();
    std::map<std::array<std::int16_t,3>,std::uint16_t> lookup;
    for(const auto& tri:shell.triangles){
        Face face{{},tri.color};
        for(int k=0;k<3;++k){
            const auto v=tri.v[k];
            std::array key{std::int16_t(std::lround(1000*v.x)),std::int16_t(std::lround(1000*v.y)),std::int16_t(std::lround(1000*v.z))};
            auto [it,inserted]=lookup.try_emplace(key,static_cast<std::uint16_t>(points.size()));
            if(inserted)points.push_back({key,{}});
            face.vertices[k]=it->second;
        }
        faces.push_back(face);
    }
    std::array<Wheel,4> tires{};
    int i=0;
    for(int dir:{-1,1})for(int side:{-1,1})tires[i++]={{side*spec.halfTrack(),shell.radius,dir*spec.halfWheelbase()},shell.radius,.056f*spec.width};
    wheels(tires,body);
    damageFields(spec);
    if(faces.size()>trafficTriangleLimit)throw std::runtime_error("Traffic coachwork exceeds budget: body "+std::to_string(body)+" has "+std::to_string(faces.size()));
}
namespace {
using Dents=std::array<std::array<std::int16_t,3>,4>;
Dents crush(const TrafficSpec& spec,float x,float z){
    // Smooth, monotone compression in each struck half. Sharing the same
    // field across bodywork, glazing and fittings keeps their joins intact.
    auto press=[](float pos,float extent,float onset,float fraction){
        float t=std::clamp((pos/extent-onset)/(1-onset),0.f,1.f);
        return std::int16_t(std::lround(1000*extent*fraction*t*t));
    };
    Dents dents{};
    dents[0][2]=-press(z,spec.length/2,.27f,.198f);
    dents[1][2]= press(-z,spec.length/2,.28f,.184f);
    dents[2][0]= press(-x,spec.width/2,.17f,.219f);
    dents[3][0]=-press(x,spec.width/2,.17f,.219f);
    return dents;
}
}
RoadPoint trafficDentPoint(int variant,const Damage& damage,RoadPoint local){
    const auto dents=crush(trafficSpec(variant),local.x,local.z);
    const std::array levels{damage.front,damage.rear,damage.left,damage.right};
    for(int i=0;i<4;++i){
        local.x+=dents[i][0]*std::clamp(levels[i],0,3)/3000.f;
        local.z+=dents[i][2]*std::clamp(levels[i],0,3)/3000.f;
    }
    return local;
}
void TrafficFleet::Body::damageFields(const TrafficSpec& spec){
    for(auto& p:points)p.dents=crush(spec,p.mm[0]*.001f,p.mm[2]*.001f);
}
void TrafficFleet::build(){
    for(int i=0;i<trafficBodies;++i){bodies[i]={};bodies[i].coachwork(i);}
}
void TrafficFleet::write(const std::filesystem::path& path) const{
    Data d;pack(d,signature,4);
    for(const auto& b:bodies){
        pack(d,b.points.size(),2);pack(d,b.faces.size(),2);
        for(const auto& p:b.points){
            for(auto v:p.mm)pack(d,std::bit_cast<std::uint16_t>(v),2);
        }
        for(const auto& f:b.faces){for(auto v:f.vertices)pack(d,v,2);pack(d,f.color,4);}
    }
    pack(d,hash(d),4);
    std::ofstream out(path,std::ios::binary);
    if(!out.write(reinterpret_cast<const char*>(d.data()),d.size()))throw std::runtime_error("Cannot write traffic fleet");
}
bool TrafficFleet::read(const std::filesystem::path& path){
    std::ifstream in(path,std::ios::binary|std::ios::ate);auto size=in.tellg();
    if(size<8||size>1024*1024)return false;
    Data d(size_t(size)-4);in.seekg(0);
    if(!in.read(reinterpret_cast<char*>(d.data()),d.size()))return false;
    unsigned checksum=0;for(int i=0;i<4;++i)checksum|=unsigned(in.get())<<(8*i);
    if(!in||hash(d)!=checksum)return false;
    try{
        size_t pos=0;if(get(d,pos,4)!=signature)return false;
        for(int i=0;i<trafficBodies;++i){
            auto& b=bodies[i];
            unsigned nv=get(d,pos,2),nf=get(d,pos,2);
            if(!nv||!nf||nf>trafficTriangleLimit||nv>nf*3)return false;
            b.points.resize(nv);b.faces.resize(nf);
            for(auto& p:b.points){
                for(auto& v:p.mm)v=std::bit_cast<std::int16_t>(std::uint16_t(get(d,pos,2)));
            }
            b.damageFields(sizes[i]);
            for(auto& f:b.faces){
                for(auto& v:f.vertices){v=get(d,pos,2);if(v>=nv)return false;}
                f.color=get(d,pos,4);
            }
        }
        return pos==d.size();
    }catch(const std::out_of_range&){return false;}
}
void TrafficFleet::bake(const std::filesystem::path&,const std::filesystem::path& output){
    TrafficFleet fleet;fleet.build();fleet.write(output);
}
void TrafficFleet::append(iron::WorldMesh& out,int variant,Vec3 origin,float yaw,float pitch,float roll,const Damage& damage) const {
    const auto& look=trafficLook(variant);const auto& b=bodies[look.body];auto paint=rgb(look.paint);
    const auto pose=actorModelMatrix(origin,yaw,pitch,roll);
    const std::array levels{damage.front,damage.rear,damage.left,damage.right};
    std::vector<Vec3> positions;positions.reserve(b.points.size());
    for(const auto& v:b.points){
        std::array<float,3> p{v.mm[0]*.001f,v.mm[1]*.001f,v.mm[2]*.001f};
        for(int i=0;i<4;++i)if(levels[i])for(int j=0;j<3;++j)p[j]+=v.dents[i][j]*std::clamp(levels[i],0,3)/3000.f;
        const auto q=avp::point(pose,p);positions.push_back({q[0],q[1],q[2]});
    }
    for(const auto& f:b.faces){
        auto c=rgb(f.color);
        if(f.color&(1u<<24))c={c.x*paint.x,c.y*paint.y,c.z*paint.z};
        if(damage.totalled&&!damage.flooded)c=c*.19f+Vec3{.043f,.037f,.034f};
        for(auto v:f.vertices)out.push_back({positions[v],c});
    }
}
}
