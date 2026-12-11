#include "traffic.hpp"
#include "mayhem.hpp"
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
unsigned bytes(Vec3 c){
    auto channel=[](float x){return unsigned(std::lround(255*std::clamp(x,0.f,1.f)));};
    return channel(c.x)<<16|channel(c.y)<<8|channel(c.z);
}
using Data=std::vector<std::uint8_t>;
void pack(Data& out,unsigned value,int count){for(int i=0;i<count;++i)out.push_back(std::uint8_t(value>>(i*8)));}
unsigned get(const Data& in,size_t& pos,int count){
    if(pos+count>in.size())throw std::out_of_range("Truncated traffic mesh");
    unsigned result=0;
    for(int i=0;i<count;++i)result|=unsigned(in[pos++])<<(i*8);
    return result;
}
unsigned hash(const Data& d){unsigned h=2166136261u;for(auto v:d)h=(h^v)*16777619u;return h;}
constexpr unsigned signature=0x32435a46; // FZC2, little endian
struct Samples {
    Vec3 p{};
    std::array<Vec3,4> delta{};
    int n{};
};
}
const TrafficLook& trafficLook(int v){return looks.at(size_t(v));}
const TrafficSpec& trafficSpec(int v){return sizes[trafficLook(v).body];}
TrafficGroundPose trafficPoseAt(const Actor& a,float x,float z,float (*height)(float,float)){
    const auto& s=trafficSpec(a.trafficVariant);
    return trafficGroundPose(x,z,a.yaw,height,s.width*.405f,s.length*.307f);
}
TrafficGroundPose trafficPose(const Actor& a,float (*height)(float,float)){
    return trafficPoseAt(a,a.x,a.z,height);
}
TrafficFleet::TrafficFleet(const std::filesystem::path& directory,const ActorModels& donors){
    if(!read(directory/"traffic/fleet.bin"))build(donors);
}
void TrafficFleet::Body::wheels(const std::array<Wheel,4>& wheels,int donor){
    constexpr int sides=12;
    for(const auto& w:wheels){
        const int sign=w.center.x<0?-1:1;
        auto point=[&](float x,float radius,int spoke){
            const float a=spoke*2*iron::pi/sides;
            Point p=w.hub;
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
        std::array<std::array<std::uint16_t,sides>,5> rings;
        const std::array section{std::pair{-h,r*.91f},std::pair{-h*.76f,r},
            std::pair{h*.76f,r},std::pair{h,r*.93f},std::pair{h*1.04f,r*.63f}};
        for(int j=0;j<5;++j)for(int i=0;i<sides;++i)rings[j][i]=point(section[j].first,section[j].second,i);
        constexpr std::array rubber{0x22272au,0x2a2d2eu,0x242729u,0x303335u};
        for(int j=0;j<4;++j)for(int i=0;i<sides;++i){
            const int k=(i+1)%sides;
            face(rings[j][i],rings[j][k],rings[j+1][k],rubber[j]);
            face(rings[j][i],rings[j+1][k],rings[j+1][i],rubber[j]);
        }
        const auto center=point(h*1.17f,0,0),inside=point(-h,0,0);
        const bool steel=donor==7||donor==8||donor==9||donor==12;
        std::array<std::uint16_t,sides> hub;
        for(int i=0;i<sides;++i)hub[i]=point(h*1.15f,r*.25f,i);
        for(int i=0;i<sides;++i){
            const int k=(i+1)%sides;
            const unsigned spoke=(i%2)?(steel?0x4a5151:0x677278):(steel?0x87908c:0xc2cbca);
            face(hub[i],rings[4][i],rings[4][k],spoke);
            face(hub[i],rings[4][k],hub[k],spoke);
            face(center,hub[i],hub[k],steel?0xb1b5a8:0xc6ceca);
            face(inside,rings[0][k],rings[0][i],0x25282b);
        }
    }
}
void TrafficFleet::Body::lamps(const TrafficSpec& spec,int donor){
    const size_t panels=faces.size();
    // Fit each lens to the actual nose or tail in the simplified mesh. Its
    // barycentric damage offsets then follow the adjacent panel when struck.
    auto panel=[&](float x,float y,int facing,const Point* anchor){
        Point result{};float nearest=-1e9f;
        for(size_t i=0;i<panels;++i){
            const auto idx=faces[i].vertices;
            auto& a=points[idx[0]];auto& b=points[idx[1]];auto& c=points[idx[2]];
            float ax=a.mm[0],ay=a.mm[1],bx=b.mm[0],by=b.mm[1],cx=c.mm[0],cy=c.mm[1];
            float den=(by-cy)*(ax-cx)+(cx-bx)*(ay-cy);
            if(std::abs(den)<.01f)continue;
            float u=((by-cy)*(1000*x-cx)+(cx-bx)*(1000*y-cy))/den;
            float v=((cy-ay)*(1000*x-cx)+(ax-cx)*(1000*y-cy))/den,w=1-u-v;
            if(std::min({u,v,w})<-.001f)continue;
            float z=u*a.mm[2]+v*b.mm[2]+w*c.mm[2];
            if(facing*z<=nearest)continue;
            nearest=facing*z;
            for(int j=0;j<4;++j)for(int k=0;k<3;++k)
                result.dents[j][k]=std::lround(u*a.dents[j][k]+v*b.dents[j][k]+w*c.dents[j][k]);
        }
        if(nearest==-1e9f && anchor){result=*anchor;nearest=facing*anchor->mm[2];}
        result.mm={std::int16_t(std::lround(x*1000)),std::int16_t(std::lround(y*1000)),
                   std::int16_t(nearest==-1e9f?0:std::lround(facing*nearest))};
        return result;
    };
    constexpr std::array<float,13> frontY{.35f,.34f,.37f,.37f,.35f,.36f,.38f,.51f,.35f,.39f,.39f,.35f,.40f};
    const bool rounded=donor==7||donor==10;
    for(int dir:{-1,1})for(int side:{-1,1}){
        float w=dir<0?.125f:rounded?.081f:.115f,h=dir<0?.065f:rounded?.11f:.052f;
        float x=spec.width*(dir>0?.30f:.32f)*side;
        const float y=spec.height*(dir>0?frontY[donor]:.425f);
        Point center=panel(x,y,dir,nullptr);
        for(int i=0;i<5 && dir*center.mm[2]<spec.length*300;++i){
            x-=side*.045f*spec.width;
            center=panel(x,y,dir,nullptr);
        }
        // The vintage saloon carries round lamps on brackets outside its
        // narrow radiator. Its fenders and running boards remain visible.
        if(donor==7&&dir>0)x=side*spec.width*.245f;
        std::array<std::uint16_t,8> bezel,lens;
        const std::array<std::array<float,2>,8> contour{{{-.78f,-1},{.78f,-1},{1,-.60f},{1,.60f},
                                                        {.78f,1},{-.78f,1},{-1,.60f},{-1,-.60f}}};
        if(dir*center.mm[2]<spec.length*260)center.mm[2]=std::lround(dir*spec.length*415);
        float depth=dir*center.mm[2];
        for(auto c:contour){
            const auto corner=panel(x+c[0]*w*spec.width,y+c[1]*h,dir,&center);
            depth=std::max(depth,dir*float(corner.mm[2]));
        }
        // Span grille/wing panel gaps with a rigid lens. Projecting each rim
        // vertex independently would stretch a lamp back into an empty arch.
        auto put=[&](float dx,float dy,int offset){
            auto p=center;
            p.mm={std::int16_t(std::lround((x+dx)*1000)),std::int16_t(std::lround((y+dy)*1000)),
                  std::int16_t(std::lround(dir*(depth+offset)))};
            points.push_back(p);return std::uint16_t(points.size()-1);
        };
        for(int i=0;i<8;++i){
            float dx=contour[i][0]*w*spec.width,dy=contour[i][1]*h;
            if(rounded&&dir>0){dx=w*std::cos(i*iron::pi/4);dy=h*std::sin(i*iron::pi/4);}
            bezel[i]=put(dx,dy,5);lens[i]=put(dx*.85f,dy*.78f,12);
        }
        const auto bulb=put(0,0,15);
        for(int i=0;i<8;++i){
            int k=(i+1)%8;
            auto tri=[&](std::uint16_t a,std::uint16_t b,std::uint16_t c,unsigned col){
                if(dir<0)std::swap(b,c);
                faces.push_back({{a,b,c},col});
            };
            tri(bezel[i],bezel[k],lens[k],0x31383c);tri(bezel[i],lens[k],lens[i],0x31383c);
            const bool marker=side*contour[i][0]>.7f;
            tri(bulb,lens[i],lens[k],dir>0?(marker?0xd39b57:0xe9e9cf):(marker?0xe17944:0xe54739));
        }
    }
}
void TrafficFleet::Body::fit(const TrafficSpec& s){
    std::array<int,3> lo{32767,32767,32767},hi{-32768,-32768,-32768};
    for(auto& p:points)for(int k=0;k<3;++k){lo[k]=std::min(lo[k],int(p.mm[k]));hi[k]=std::max(hi[k],int(p.mm[k]));}
    const std::array scales{s.width*1000.f/(hi[0]-lo[0]),s.height*1000.f/(hi[1]-lo[1]),s.length*1000.f/(hi[2]-lo[2])};
    for(auto& p:points)for(int k=0;k<3;++k){
        float center=k==1?float(lo[k]):.5f*(lo[k]+hi[k]);
        p.mm[k]=std::lround((p.mm[k]-center)*scales[k]);
        for(auto& d:p.dents)d[k]=std::clamp(std::lround(d[k]*scales[k]),-127L,127L);
    }
}
void TrafficFleet::build(const ActorModels& donors){
    for(int body=0;body<trafficBodies;++body){
        const auto& s=sizes[body];
        auto native=[&](Vec3 paint,Damage damage){
            iron::WorldMesh mesh;
            donors.appendCar(mesh,modelForCar(body),{},0,0,0,paint,s.setup,damage);
            return mesh;
        };
        auto white=native({1,1,1},{}),black=native({0,0,0},{});
        std::array<iron::WorldMesh,4> damaged{native({1,1,1},{.front=3}),native({1,1,1},{.rear=3}),
            native({1,1,1},{.left=3}),native({1,1,1},{.right=3})};
        iron::WorldMesh rotated;
        donors.appendCar(rotated,modelForCar(body),{},0,0,0,{1,1,1},s.setup,{},0,.37f);
        std::vector<bool> wheelFace(white.size()/3);
        std::array<Samples,4> wheelCenters{};
        std::array<Vec3,4> wheelLo,wheelHi;
        wheelLo.fill({999,999,999});wheelHi.fill({-999,-999,-999});
        for(size_t i=0;i<white.size();i+=3){
            for(int j=0;j<3;++j)if(iron::length(rotated[i+j].position-white[i+j].position)>.0001f)wheelFace[i/3]=true;
            if(!wheelFace[i/3])continue;
            for(int j=0;j<3;++j){
                const auto p=white[i+j].position;
                int corner=(p.x>0?1:0)+(p.z>0?0:2);auto& a=wheelCenters[corner];
                ++a.n;for(int z=0;z<4;++z)a.delta[z]=a.delta[z]+damaged[z][i+j].position-p;
                auto& lo=wheelLo[corner];auto& hi=wheelHi[corner];
                lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
                hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
            }
        }
        Body& out=bodies[body];
        // Cluster donor vertices in metric space. Averaging the same position
        // for every incident material preserves panel/glass and lamp boundaries.
        for(float cell=.085f;;cell+=.015f){
            out={};
            std::map<std::array<int,3>,unsigned> keys;
            std::vector<Samples> samples;
            std::vector<unsigned> indices;
            indices.reserve(white.size());
            for(size_t i=0;i<white.size();++i){
                if(wheelFace[i/3]){indices.push_back(0);continue;}
                auto p=white[i].position;
                std::array key{int(std::lround(p.x/cell)),int(std::lround(p.y/cell)),int(std::lround(p.z/cell))};
                auto [it,newPoint]=keys.try_emplace(key,unsigned(samples.size()));
                if(newPoint)samples.emplace_back();
                auto& a=samples[it->second];a.p=a.p+p;++a.n;
                for(int j=0;j<4;++j)a.delta[j]=a.delta[j]+damaged[j][i].position-p;
                indices.push_back(it->second);
            }
            std::set<std::array<unsigned,3>> faces;
            std::vector<unsigned> remap(samples.size(),~0u),active;
            for(size_t i=0;i<indices.size();i+=3){
                if(wheelFace[i/3])continue;
                std::array tri{indices[i],indices[i+1],indices[i+2]};
                if(tri[0]==tri[1]||tri[1]==tri[2]||tri[0]==tri[2])continue;
                auto first=std::min_element(tri.begin(),tri.end());std::rotate(tri.begin(),first,tri.end());
                if(!faces.insert(tri).second)continue;
                Face face{};
                for(int j=0;j<3;++j){
                    if(remap[tri[j]]==~0u){remap[tri[j]]=unsigned(active.size());active.push_back(tri[j]);}
                    face.vertices[j]=static_cast<std::uint16_t>(remap[tri[j]]);
                }
                Vec3 c=(white[i].color+white[i+1].color+white[i+2].color)*(1.f/3);
                face.color=bytes(c)|(bytes(black[i].color)!=bytes(white[i].color)?1u<<24:0u);
                out.faces.push_back(face);
            }
            if(out.faces.size()>trafficTriangleLimit-672)continue;
            if(out.faces.empty())throw std::runtime_error("Empty traffic donor");
            Vec3 lo{1e6f,1e6f,1e6f},hi{-1e6f,-1e6f,-1e6f};
            for(auto ix:active){
                auto& a=samples[ix];a.p=a.p*(1.f/a.n);
                lo={std::min(lo.x,a.p.x),std::min(lo.y,a.p.y),std::min(lo.z,a.p.z)};
                hi={std::max(hi.x,a.p.x),std::max(hi.y,a.p.y),std::max(hi.z,a.p.z)};
            }
            const Vec3 scale{s.width/(hi.x-lo.x),s.height/(hi.y-lo.y),s.length/(hi.z-lo.z)};
            for(auto ix:active){
                const auto& a=samples[ix];
                const Vec3 p=a.p-Vec3{(hi.x+lo.x)*.5f,lo.y,(hi.z+lo.z)*.5f};
                Point q{{std::int16_t(std::lround(p.x*scale.x*1000)),std::int16_t(std::lround(p.y*scale.y*1000)),
                         std::int16_t(std::lround(p.z*scale.z*1000))},{}};
                for(int j=0;j<4;++j){
                    const auto v=a.delta[j]*(100.f/a.n);
                    auto cm=[](float x){return static_cast<std::int8_t>(std::clamp(std::lround(x),-127L,127L));};
                    q.dents[j]={cm(v.x*scale.x),cm(v.y*scale.y),cm(v.z*scale.z)};
                }
                out.points.push_back(q);
            }
            std::array<Wheel,4> wheels{};
            for(int i=0;i<4;++i){
                auto& wheel=wheels[i];
                const auto a=wheelLo[i],b=wheelHi[i],mid=(a+b)*.5f;
                wheel.radius=.5f*std::min((b.y-a.y)*scale.y,(b.z-a.z)*scale.z);
                wheel.center={(mid.x-(hi.x+lo.x)*.5f)*scale.x,(mid.y-lo.y)*scale.y,(mid.z-(hi.z+lo.z)*.5f)*scale.z};
                wheel.halfWidth=(b.x-a.x)*scale.x*.5f;
                if(!wheelCenters[i].n||wheel.radius<.13f)throw std::runtime_error("Missing donor traffic wheel");
                for(int z=0;z<4;++z){
                    auto v=wheelCenters[i].delta[z]*(100.f/wheelCenters[i].n);
                    wheel.hub.dents[z]={std::int8_t(std::clamp(std::lround(v.x*scale.x),-127L,127L)),
                        std::int8_t(std::clamp(std::lround(v.y*scale.y),-127L,127L)),
                        std::int8_t(std::clamp(std::lround(v.z*scale.z),-127L,127L))};
                }
            }
            out.lamps(s,body);out.wheels(wheels,body);out.fit(s);
            if(out.faces.size()>trafficTriangleLimit)throw std::runtime_error("Traffic LOD triangle budget exceeded");
            break;
        }
    }
}
void TrafficFleet::write(const std::filesystem::path& path) const{
    Data d;pack(d,signature,4);
    for(const auto& b:bodies){
        pack(d,b.points.size(),2);pack(d,b.faces.size(),2);
        for(const auto& p:b.points){
            for(auto v:p.mm)pack(d,std::bit_cast<std::uint16_t>(v),2);
            for(auto zone:p.dents)for(auto v:zone)pack(d,std::bit_cast<std::uint8_t>(v),1);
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
        for(auto& b:bodies){
            unsigned nv=get(d,pos,2),nf=get(d,pos,2);
            if(!nv||!nf||nf>trafficTriangleLimit||nv>nf*3)return false;
            b.points.resize(nv);b.faces.resize(nf);
            for(auto& p:b.points){
                for(auto& v:p.mm)v=std::bit_cast<std::int16_t>(std::uint16_t(get(d,pos,2)));
                for(auto& zone:p.dents)for(auto& v:zone)v=std::bit_cast<std::int8_t>(std::uint8_t(get(d,pos,1)));
            }
            for(auto& f:b.faces){
                for(auto& v:f.vertices){v=get(d,pos,2);if(v>=nv)return false;}
                f.color=get(d,pos,4);
            }
        }
        return pos==d.size();
    }catch(const std::out_of_range&){return false;}
}
void TrafficFleet::bake(const std::filesystem::path& root,const std::filesystem::path& output){
    TrafficFleet fleet;ActorModels models(root);fleet.build(models);fleet.write(output);
}
void TrafficFleet::append(iron::WorldMesh& out,int variant,Vec3 origin,float yaw,float pitch,float roll,const Damage& damage) const {
    const auto& look=trafficLook(variant);const auto& b=bodies[look.body];auto paint=rgb(look.paint);
    const auto pose=actorModelMatrix(origin,yaw,pitch,roll);
    const std::array levels{damage.front,damage.rear,damage.left,damage.right};
    std::vector<Vec3> positions;positions.reserve(b.points.size());
    for(const auto& v:b.points){
        std::array<float,3> p{v.mm[0]*.001f,v.mm[1]*.001f,v.mm[2]*.001f};
        for(int i=0;i<4;++i)if(levels[i])for(int j=0;j<3;++j)p[j]+=v.dents[i][j]*std::clamp(levels[i],0,3)/300.f;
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
