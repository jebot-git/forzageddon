#include "world.hpp"
#include "region.hpp"
#include "mayhem.hpp"
#include "gouraud.hpp"
#include "md3.hpp"
#include "materials.hpp"
#include "road_mesh.hpp"
#include "regional_buildings.hpp"
#include "region_props.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>
#include <string_view>

namespace fz {
using iron::Vec3;
using iron::WorldMesh;
using iron::pi;
namespace {
constexpr float tau = 2*pi;
using Point = RoadPoint;

float clamp01(float a) { return std::clamp(a,0.f,1.f); }
float mix(float a,float b,float t) { return a+(b-a)*t; }
Vec3 mix(Vec3 a,Vec3 b,float t) { return a+(b-a)*t; }
Vec3 rgb(unsigned c) { return {float((c>>16)&255)/255,float((c>>8)&255)/255,float(c&255)/255}; }

void tri(WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 color) {
    m.insert(m.end(),{{a,color},{b,color},{c,color}});
}
void quad(WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Vec3 color) {
    tri(m,a,b,c,color);
    tri(m,a,c,d,color);
}
// Project repeating materials in metres, preserving scale on long walls and banks.
void tile(WorldMesh& m,size_t start,Material material,float span) {
    for(size_t i=start;i+2<m.size();i+=3) {
        const auto n=iron::cross(m[i+1].position-m[i].position,m[i+2].position-m[i].position);
        const bool horizontal=std::abs(n.y)>=std::max(std::abs(n.z),std::abs(n.x));
        for(size_t j=i;j<i+3;++j) {
            auto& v=m[j]; const auto p=v.position;
            v.u=(horizontal||std::abs(n.z)>std::abs(n.x)?p.x:p.z)/span;
            v.v=(horizontal?p.z:p.y)/span;
            v.textured=3; v.oneSided=float(material);
        }
    }
}
void panel(WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Material material,Vec3 color={1,1,1},bool reverse=false) {
    const auto vertex=[&](Vec3 p,float u,float v) {return iron::WorldVertex{p,color,u,v,3,float(material)};};
    auto A=vertex(a,.001f,.001f),B=vertex(b,.999f,.001f),C=vertex(c,.999f,.999f),D=vertex(d,.001f,.999f);
    if(reverse)m.insert(m.end(),{A,C,B,A,D,C});
    else m.insert(m.end(),{A,B,C,A,C,D});
}
// Clockwise around the ground plane viewed from above; outward-facing sides.
void box(WorldMesh& m,float x,float y,float z,float w,float h,float d,Vec3 color) {
    const float l=x-w/2,r=x+w/2,n=z-d/2,f=z+d/2,top=y+h;
    quad(m,{l,y,n},{l,top,n},{r,top,n},{r,y,n},color);
    quad(m,{r,y,n},{r,top,n},{r,top,f},{r,y,f},color);
    quad(m,{r,y,f},{r,top,f},{l,top,f},{l,y,f},color);
    quad(m,{l,y,f},{l,top,f},{l,top,n},{l,y,n},color);
    quad(m,{l,top,n},{l,top,f},{r,top,f},{r,top,n},color);
}
void drum(WorldMesh& m,Vec3 p,float h,float r,float top,Vec3 color,int sides=12) {
    size_t first=m.size();
    const auto ring=[&](int i,float radius,float dy) {
        float a=tau*i/sides;
        return p+Vec3{radius*std::sin(a),dy,radius*std::cos(a)};
    };
    for(int i=0;i<sides;++i) {
        Vec3 a=ring(i,r,0),b=ring(i+1,r,0),c=ring(i+1,top,h),d=ring(i,top,h);
        quad(m,a,b,c,d,color);
        if(top>.01f) tri(m,p+Vec3{0,h,0},d,c,color);
    }
    if(sides>=10) tile(m,first,Material::Steel,3.f);
}
void beam(WorldMesh& m,Vec3 a,Vec3 b,float r,Vec3 color) {
    Vec3 along=b-a;
    Vec3 side=iron::cross(along,std::abs(along.y)>.95f*iron::length(along)?Vec3{1,0,0}:Vec3{0,1,0});
    side=side*(r/std::max(.0001f,iron::length(side)));
    Vec3 up=iron::cross(along,side);
    up=up*(r/std::max(.0001f,iron::length(up)));
    for(int i=0;i<4;i++) {
        Vec3 p=side+up,q=up-side;
        quad(m,a+p,b+p,b+q,a+q,color);
        Vec3 old=side;
        side=up;
        up=old*(-1.f);
    }
}

// Grid triangles and the physics sampler share their diagonal and corner heights.
constexpr float grid=foundryTerrainGrid;
float elevation(float x,float z) {
    float quarry=clamp01((x-92)/68);
    float moor=clamp01((std::max(std::abs(x),std::abs(z))-140)/70);
    return quarry*(5.2f+4.0f*std::sin(.041f*z+.012f*x)+3.6f*std::sin(.046f*x-.022f*z))
         + moor*(3.0f+2.6f*std::sin(.035f*x+.051f*z));
}
Vec3 terrainColor(float x,float z) {
    float heat=.50f+.24f*std::sin(.056f*x+.019f*z)+.23f*std::cos(.028f*z-.031f*x);
    auto grass=mix(rgb(0x68774e),rgb(0x92915c),heat);
    auto dirt=mix(rgb(0xaf7755),rgb(0xcf9d75),heat);
    return mix(grass,dirt,clamp01((x-75)/61));
}
float segmentDist(float x,float z,Point a,Point b) {
    float dx=b.x-a.x,dz=b.z-a.z;
    float t=clamp01(((x-a.x)*dx+(z-a.z)*dz)/(dx*dx+dz*dz));
    return std::hypot(x-a.x-t*dx,z-a.z-t*dz);
}

const std::vector<std::array<bool,2>>& roundRoadEnds() {
    // At a connecting road the asphalt ends on the transverse seam. Free
    // dead ends keep a round turning apron. The grip query uses the same caps.
    static const auto ends=[] {
        const auto& network=roads();
        std::vector<std::array<bool,2>> result(network.size(),{true,true});
        for(size_t i=0;i<network.size();++i) if(network[i].surface==Surface::Asphalt) {
            for(int end=0;end<2;++end) {
                auto p=end?network[i].points.back():network[i].points.front();
                for(size_t j=0;j<network.size();++j) if(i!=j) {
                    const auto& other=network[j];
                    for(size_t k=1;k<other.points.size();++k)
                        if(segmentDist(p.x,p.z,other.points[k-1],other.points[k])<=other.halfWidth+2.f)
                            result[i][end]=false;
                }
            }
        }
        return result;
    }();
    return ends;
}

using paving::Polygon;
using GroundPoint=paving::Point;
struct GroundFinish {
    Material material;
    Vec3 color;
    float scale;
};
enum class Layer { Yard,Joint,Shoulder,Gravel,Track,Asphalt,Repair,Seam,Lane,StartingGrid };
struct GroundPatch { Polygon polygon; paving::Bounds box; Layer layer; GroundFinish finish; };
struct RoadSegment {
    GroundPoint a,b;
    double width,length,dx,dz;
    size_t route;
    Surface surface;
    GroundPoint point(double along,double side) const {
        return {a.x+dx*along+dz*side,a.z+dz*along-dx*side};
    }
    Polygon band(double start,double end,double left,double right) const {
        return {point(start,left),point(start,right),point(end,right),point(end,left)};
    }
};
Polygon cap(GroundPoint center,double radius) {
    Polygon p;
    constexpr int sides=20;
    for(int k=0;k<sides;++k) {
        double angle=k*2*3.141592653589793/sides;
        p.push_back({center.x+radius*std::cos(angle),center.z+radius*std::sin(angle)});
    }
    return p;
}
std::vector<GroundPatch> roadPatches() {
    std::vector<GroundPatch> patches;
    auto add=[&](Polygon p,Layer layer,GroundFinish finish) {
        auto box=paving::bounds(p);
        patches.push_back({std::move(p),box,layer,finish});
    };
    auto paint=[](unsigned color){return GroundFinish{Material::Count,rgb(color),1};};
    const GroundFinish asphalt{Material::Asphalt,rgb(0xf8fbff),1.8f};
    const GroundFinish gravel{Material::Gravel,rgb(0xfff0d7),2};
    const GroundFinish tracks{Material::Gravel,rgb(0xdfccb6),2};
    // The yard paving and its joints belong to the same ground surface.
    for(float side:{-1.f,1.f}) for(auto range:{std::pair{-64.f,29.f},std::pair{47.f,100.f}}) {
        double edge=side*8.42;
        add(paving::rectangle(std::min(edge,side*35.),range.first,std::max(edge,side*35.),range.second),
            Layer::Yard,{Material::Concrete,rgb(0xb7af99),3.8f});
        for(double z=range.first+2;z<range.second;z+=4)
            add(paving::rectangle(std::min(edge,side*13.),z-.028,std::max(edge,side*13.),z+.028),
                Layer::Joint,paint(0x85867c));
    }

    std::vector<RoadSegment> segments;
    const auto& network=roads();
    for(size_t route=0;route<network.size();++route) {
        const auto& road=network[route];
        const bool sealed=road.surface==Surface::Asphalt;
        GroundFinish shoulder{Material::Gravel,rgb(sealed?0xa6a198:0x987558),1.8f};
        for(size_t j=1;j<road.points.size();++j) {
            auto a=road.points[j-1],b=road.points[j];
            double dx=b.x-a.x,dz=b.z-a.z,len=std::hypot(dx,dz),w=road.halfWidth;
            RoadSegment s{{a.x,a.z},{b.x,b.z},w,len,dx/len,dz/len,route,road.surface};
            segments.push_back(s);
            add(s.band(0,len,-w-.88,w+.88),Layer::Shoulder,shoulder);
            add(s.band(0,len,-w,w),sealed?Layer::Asphalt:Layer::Gravel,sealed?asphalt:gravel);
            if(!sealed)
                for(double offset:{-2.,2.}) add(s.band(0,len,offset-.28,offset+.28),Layer::Track,tracks);
        }
        // Rounded endpoints and bends match the distance-to-segment grip sampler.
        for(size_t k=0;k<road.points.size();++k) {
            if((k==0&&!roundRoadEnds()[route][0])||(k+1==road.points.size()&&!roundRoadEnds()[route][1])) continue;
            const auto point=road.points[k];
            add(cap({point.x,point.z},road.halfWidth+.88),Layer::Shoulder,shoulder);
            add(cap({point.x,point.z},road.halfWidth),sealed?Layer::Asphalt:Layer::Gravel,sealed?asphalt:gravel);
        }
    }
    for(const auto& s:segments) {
        if(s.surface!=Surface::Asphalt) continue;
        // Terminate paint at the full width of every crossing, including the
        // unsealed quarry entries. Adjacent aligned road paint shares one edge.
        std::vector<Polygon> obstructions;
        auto envelope=paving::bounds(s.band(0,s.length,-s.width,s.width));
        for(const auto& other:segments) if(s.route!=other.route) {
            double w=other.width+.55;
            auto corridor=other.band(-.55,other.length+.55,-w,w);
            if(paving::overlaps(envelope,paving::bounds(corridor))) obstructions.push_back(std::move(corridor));
        }
        auto stripe=[&](Polygon stripe,unsigned color) {
            std::vector<Polygon> pieces{std::move(stripe)};
            for(const auto& blocker:obstructions) {
                std::vector<Polygon> next;
                for(auto& piece:pieces) {
                    if(paving::overlaps(paving::bounds(piece),paving::bounds(blocker)))
                        paving::partition(piece,blocker,next);
                    else next.push_back(std::move(piece));
                }
                pieces=std::move(next);
            }
            for(auto& piece:pieces) add(std::move(piece),Layer::Lane,paint(color));
        };
        for(double side:{-1.,1.}) {
            double edge=side*(s.width-.38);
            stripe(s.band(0,s.length,edge-.075,edge+.075),0xc3bfb0);
        }
        for(double along=2;along<s.length-2;along+=8)
            stripe(s.band(along,std::min(s.length,along+3),-.1,.1),0xf1d296);
    }

    for(auto p:{Point{-4.5f,-11},Point{2.8f,15},Point{-3.1f,76}}) {
        add(paving::rectangle(p.x-1.10,p.z,p.x+1.32,p.z+4.4),Layer::Repair,{Material::Asphalt,rgb(0xd7d8da),2.4f});
        for(int i=0;i<4;i++) {
            double z=p.z+1+i*.23;
            add(paving::rectangle(p.x+.33,z,p.x+.97,z+.09),Layer::Seam,paint(0x545b60));
        }
    }
    const auto line=asphaltGates().back();
    for(int i=-6;i<6;i++) for(int row=0;row<2;row++)
        add(paving::rectangle(line.x+i,line.z-1+row,line.x+i+1,line.z+row),
            Layer::StartingGrid,paint((i+row)%2==0?0xe8e0cd:0x333746));
    for(double z:{line.z+9.,line.z+15.,line.z+24.}) for(double x:{line.x-3.1,line.x+3.1}) {
        add(paving::rectangle(x-1.10,z,x+1.10,z+.14),Layer::StartingGrid,paint(0xd0cec1));
        for(double side:{-1.,1.}) {
            double edge=x+side*1.04;
            add(paving::rectangle(edge-.065,z,edge+.065,z+1),Layer::StartingGrid,paint(0xd0cec1));
        }
    }
    std::stable_sort(patches.begin(),patches.end(),[](auto& a,auto& b){return a.layer<b.layer;});
    return patches;
}
struct FoundryGround {
    static constexpr int bins=21;
    const std::vector<GroundPatch> patches=roadPatches();
    std::array<std::vector<size_t>,bins*bins> layers;
    static int cell(double value) { return std::clamp(int(std::floor((value+252.)/24.)),0,bins-1); }
    FoundryGround() {
        for(size_t i=0;i<patches.size();++i) {
            const auto& box=patches[i].box;
            for(int z=cell(box.bottom);z<=cell(box.top);++z)
                for(int x=cell(box.left);x<=cell(box.right);++x) layers[z*bins+x].push_back(i);
        }
    }
    Surface surface(float x,float z) const {
        const auto& indices=layers[cell(z)*bins+cell(x)];
        // groundMesh applies paint in layer order. The last covering patch is visible.
        for(auto it=indices.rbegin();it!=indices.rend();++it) {
            const auto& patch=patches[*it];
            if(paving::contains(patch.polygon,patch.box,{x,z}))
                return patch.finish.material==Material::Gravel?Surface::Gravel:Surface::Asphalt;
        }
        return Surface::Grass;
    }
};
const FoundryGround& foundryGround() { static const FoundryGround ground; return ground; }

void groundMesh(WorldMesh& mesh) {
    const auto& patches=foundryGround().patches;
    const GroundFinish moor{Material::Moor,{},4};
    auto emit=[&](const Polygon& p,const GroundFinish& f) {
        if(p.size()<3) return;
        auto vertex=[&](GroundPoint q) {
            float x=float(q.x),z=float(q.z);
            Vec3 pos{x,groundHeight(x,z),z};
            if(f.material==Material::Count) return iron::WorldVertex{pos,f.color};
            auto c=f.material==Material::Moor?mix(terrainColor(x,z),{1,1,1},.33f):f.color;
            return iron::WorldVertex{pos,c,x/f.scale,z/f.scale,3,float(f.material)};
        };
        auto a=vertex(p[0]);
        for(size_t k=2;k<p.size();++k) {
            auto b=vertex(p[k]),c=vertex(p[k-1]);
            if(iron::cross(b.position-a.position,c.position-a.position).y>1e-6f)
                mesh.insert(mesh.end(),{a,b,c});
        }
    };
    // The foundry floor is exactly level over many physics cells. Tile those
    // areas together without carrying unused 12-metre diagonals through paint.
    constexpr int extent=42;
    std::array<std::array<bool,extent>,extent> consumed{};
    for(int iz=0;iz<extent;++iz) for(int ix=0;ix<extent;++ix) {
        if(consumed[iz][ix]) continue;
        double x=(ix-21)*grid,z=(iz-21)*grid;
        int span=1;
        for(int size:{8,4,2}) {
            if(ix+size>extent||iz+size>extent) continue;
            bool flat=true;
            for(int j=0;j<=size&&flat;++j) for(int i=0;i<=size;++i) {
                if(elevation(float(x+i*grid),float(z+j*grid))!=0.f ||
                   (i<size&&j<size&&consumed[iz+j][ix+i])) {flat=false;break;}
            }
            if(flat) {span=size;break;}
        }
        for(int j=0;j<span;++j) for(int i=0;i<span;++i) consumed[iz+j][ix+i]=true;
        double step=span*grid;
        paving::Bounds cell{x,x+step,z,z+step};
        std::vector<const GroundPatch*> visible;
        for(auto& patch:patches) if(paving::overlaps(cell,patch.box)) visible.push_back(&patch);
        GroundPoint a{x,z},b{x+step,z},c{x+step,z+step},d{x,z+step};
        // Clip each higher finish out of the existing lower surface. Paint
        // inside a lane never introduces cuts into the verge beyond it.
        for(auto triangle:{Polygon{a,b,c},Polygon{a,c,d}}) {
            struct Piece {Polygon polygon; const GroundFinish* finish;};
            std::vector<Piece> pieces{{triangle,&moor}};
            for(const auto* patch:visible) {
                std::vector<Polygon> offTerrain;
                auto top=paving::partition(triangle,patch->polygon,offTerrain);
                if(top.empty()) continue;
                top=paving::hull(std::move(top));
                auto box=paving::bounds(top);
                std::vector<Piece> next;
                for(auto& piece:pieces) {
                    if(!paving::overlaps(paving::bounds(piece.polygon),box)) {
                        next.push_back(std::move(piece));
                        continue;
                    }
                    std::vector<Polygon> rest;
                    paving::partition(piece.polygon,top,rest);
                    for(auto& part:rest) next.push_back({std::move(part),piece.finish});
                }
                next.push_back({std::move(top),&patch->finish});
                pieces=std::move(next);
            }
            // Road shoulders have the same finish on both sides of a
            // segment junction. Remove interior seams whenever their union is
            // convex. Area equality prevents closing a gap or filling a hole.
            for(size_t i=0;i<pieces.size();++i) {
                auto& lhs=pieces[i];
                for(size_t j=i+1;j<pieces.size();) {
                    auto& rhs=pieces[j];
                    const auto& x=*lhs.finish;const auto& y=*rhs.finish;
                    if(x.material!=y.material || x.scale!=y.scale ||
                       x.color.x!=y.color.x || x.color.y!=y.color.y || x.color.z!=y.color.z) {++j;continue;}
                    auto l=paving::bounds(lhs.polygon),r=paving::bounds(rhs.polygon);
                    if(l.left>r.right+1e-8||r.left>l.right+1e-8||l.bottom>r.top+1e-8||r.bottom>l.top+1e-8) {++j;continue;}
                    auto pts=lhs.polygon;
                    pts.insert(pts.end(),rhs.polygon.begin(),rhs.polygon.end());
                    auto merged=paving::hull(std::move(pts));
                    if(std::abs(paving::area(merged)-paving::area(lhs.polygon)-paving::area(rhs.polygon))>.0000001) {++j;continue;}
                    lhs.polygon=std::move(merged);
                    pieces.erase(pieces.begin()+j);
                    j=i+1;
                }
            }
            for(const auto& part:pieces) emit(part.polygon,*part.finish);
        }
    }
}

// Brick workshops flank the central boulevard. The eastern side opens into a quarry.
struct Building {float x,z,w,d,h; unsigned color;};
constexpr Building buildings[]={
    {-21,-38,18,29,6,0xb67e69},{21,-41,18,33,8,0x82918d},
    {-21,7,18,25,6.1f,0xdb9474},{24,13,22,25,7.5f,0x769a99},
    {-24,68,25,36,9,0xc18975},{21,75,18,40,6.5f,0xbf9779},
    {-56,-38,23,30,8,0xb3a99a},{-55,8,22,26,13,0x95a3a3},
    {-56,69,26,30,11,0xc8ad99},{59,-44,23,28,6.6f,0x97aaa4},
    {58,5,21,26,9,0xc78971},{60,72,23,27,6,0x849e98},
    {-110,6,22,32,8,0xae9b89},{-110,73,28,34,11,0x808f96},
    {-26,147,32,23,14,0x989d9a},{-75,156,30,33,9.5f,0xcb967c},
    {47,145,35,29,9,0xb8917a},{-38,-111,27,27,8,0xa1aaaa}
};
constexpr float workshopRoofThickness=.34f;
float workshopRoofBase(const Building& b) {return groundHeight(b.x,b.z)+b.h-.26f;}
void workshop(WorldMesh& m,Building b) {
    Vec3 c=rgb(b.color),navy=rgb(0x3e555d),sill=rgb(0xc6b5a2);
    float x=b.x,z=b.z,w=b.w,d=b.d,h=b.h,y=groundHeight(x,z)-.03f;
    const bool masonry=c.x>c.z+.09f;
    const auto wallMat=masonry?Material::Brick:Material::Siding;
    const float repeat=1.f/(masonry?2.45f:2.9f);
    const float left=x-w*.5f,right=x+w*.5f,front=z-d*.5f,back=z+d*.5f;
    const float foundation=buildingFoundation({left,front,right,back});
    const float top=workshopRoofBase(b);
    const auto bandMaterial=masonry?Material::Concrete:Material::Steel;
    const Vec3 band=masonry?rgb(0xc3aa94):rgb(0x758986);
    auto facade=[&](Vec3 start,Vec3 end,float length,std::vector<FacadePanel> panels) {
        start.y=end.y=foundation;
        panels.push_back({0,length,foundation,y+.47f,Material::Concrete,rgb(0xb2aba1),1.f/3.4f});
        panels.push_back({0,length,top-.58f,top-.11f,bandMaterial,band,1.f/2.2f});
        appendFacade(m,start,end,top,wallMat,c,repeat,repeat,panels);
    };
    facade({left,y,front},{right,y,front},w,{
        {w*.23f,w*.23f+4.55f,y,y+3.35f,Material::Shutter,sill},
        {w*.73f,w*.73f+1.35f,y,y+2.4f,Material::Door,{1,1,1}},
        {w*.18f,w*.39f,top-2.25f,top-.86f,Material::Glass,{.93f,.96f,.94f}},
        {w*.57f,w*.78f,top-2.25f,top-.86f,Material::Glass,{.93f,.96f,.94f}}});
    facade({right,y,back},{left,y,back},w,{});
    for(float side:{-1.f,1.f}) {
        const float face=x+side*w*.5f;
        const float startZ=side>0?front:back;
        std::vector<FacadePanel> panels;
        auto add=[&](float near,float far,float base,float head,Material material,Vec3 tint) {
            const float lo=side>0?near-front:back-far;
            panels.push_back({lo,lo+(far-near),base,head,material,tint});
        };
        int bay=0;
        for(float zz=front+1.6f;zz<back-3.1f;zz+=3.8f,++bay) {
            const float bottom=y+h*(masonry?.57f:.47f);
            const auto glass=(bay+int(w))%4==0?Material::LitGlass:Material::Glass;
            const float span=masonry?2.36f:2.9f;
            add(zz,zz+span,bottom,bottom+(masonry?1.41f:1.9f),glass,{.97f,.99f,1.f});
        }
        const float zz=z+d*.15f;
        add(zz,zz+3.4f,y,y+2.8f,Material::Shutter,sill);
        if(masonry) {
            add(front+2.1f,front+4.1f,y+.72f,y+2.10f,Material::Glass,rgb(0xbfc6bf));
            add(back-4.1f,back-2.1f,y+.72f,y+2.10f,Material::Glass,rgb(0xc4c6bc));
        }
        facade({face,y,startZ},{face,y,side>0?back:front},d,std::move(panels));
    }
    const auto roof=m.size();
    box(m,x,top,z,w+.45f,workshopRoofThickness,d+.45f,navy);
    tile(m,roof,Material::Tar,3.8f);
    const auto vent=m.size();
    box(m,x+w*.18f,y+h+.10f,z-d*.24f,3.8f,1.7f,3.f,rgb(0x9ca8a3));
    tile(m,vent,Material::Steel,1.5f);
    if(b.color==0xdb9474 || b.color==0x769a99 || b.color==0xc18975) {
        for(int i=0;i<4;i++) {
            float zz=z-d*.42f+i*d*.21f;
            float l=x-w*.39f,r=x+w*.39f,base=y+h+.11f,peak=base+1.15f;
            const auto skylight=m.size();
            quad(m,{l,base,zz},{l,peak,zz+1},{r,peak,zz+1},{r,base,zz},rgb(0xa6c0b9));
            tile(m,skylight,Material::Glass,2.1f);
            quad(m,{l,peak,zz+1},{l,base,zz+d*.18f},{r,base,zz+d*.18f},{r,peak,zz+1},navy);
            tri(m,{l,base,zz},{l,base,zz+d*.18f},{l,peak,zz+1},navy);
            tri(m,{r,base,zz},{r,peak,zz+1},{r,base,zz+d*.18f},navy);
        }
    }
    if(b.color==0xb67e69 || b.color==0xc18975 || b.color==0x82918d) {
        const float ox=x-w*.21f,oz=z-d*.26f,base=top+.32f;
        auto machine=m.size();
        box(m,ox,base,oz,5.1f,2.4f,3.8f,c*.91f);
        tile(m,machine,wallMat,2.5f);
        const auto cap=m.size();
        box(m,ox,base+2.38f,oz,5.5f,.27f,4.2f,navy);
        tile(m,cap,Material::Tar,2.0f);
        // The tall exhaust neck and elbow distinguish the foundry blocks from
        // the lower workshops without changing the usable road or yards.
        const Vec3 duct=rgb(0x777e75);
        auto stack=m.size();
        box(m,ox+1.22f,base+2.5f,oz+.4f,.78f,1.43f,.78f,duct);
        box(m,ox+1.48f,base+3.76f,oz+.4f,1.28f,.42f,.90f,duct*.88f);
        tile(m,stack,Material::Steel,1.5f);
    }
}
struct Trunk { float x,z,h,r; };
const std::vector<Trunk>& pines() {
    static const std::vector<Trunk> out=[] {
        std::vector<Trunk> trees;
        unsigned seed=471;
        auto sample=[&] {seed=1664525u*seed+1013904223u; return float(seed>>8)/16777216.f;};
        for(int i=0;i<190;++i) {
            float x=mix(-237,230,sample()),z=mix(-237,235,sample());
            if((x>-124 && x<100 && z>-125 && z<176) || surfaceAt(x,z)!=Surface::Grass) continue;
            bool roadside=false;
            for(const auto& road:roads()) for(size_t j=1;j<road.points.size();++j)
                if(segmentDist(x,z,road.points[j-1],road.points[j])<road.halfWidth+3.f) roadside=true;
            if(roadside) continue;
            trees.push_back({x,z,mix(4.5f,11.f,sample()),mix(1.3f,2.4f,sample())});
        }
        return trees;
    }();
    return out;
}
void chimney(WorldMesh& m,float x,float z,float h) {
    Vec3 p{x,groundHeight(x,z),z};
    for(int i=0;i<8;i++) {
        float a=float(i)/8,b=float(i+1)/8;
        drum(m,p+Vec3{0,h*a,0},h/8,mix(2.6f,1.35f,a),mix(2.6f,1.35f,b),
             rgb(i<3||i%2==1?0xae6653:0xe6d6bc));
    }
    drum(m,p+Vec3{0,h-.3f,0},.52f,1.58f,1.58f,rgb(0x696267));
}
constexpr float lampXs[]{-9.2f,9.2f};
constexpr float lampZs[]{-57,-24,24,55,91};
// Enamel wayfinding plates use a three-column industrial stencil.
void sign(WorldMesh& m,float x,float y,float z,std::string_view word,Vec3 bg,float unit) {
    constexpr std::string_view chars="CINDERQUAY>";
    constexpr unsigned glyphs[]{
        0b111'100'100'100'111, 0b111'010'010'010'111, 0b101'111'111'101'101,
        0b110'101'101'101'110, 0b111'100'110'100'111, 0b110'101'110'101'101,
        0b111'101'101'111'001, 0b101'101'101'101'111, 0b010'101'111'101'101,
        0b101'101'010'010'010, 0b100'010'001'010'100
    };
    const float width=unit*(4*word.size()+1),height=7*unit;
    box(m,x,y,z,width,height,.12f,bg);
    float pen=x-width/2+unit;
    for(char ch:word) {
        auto slot=chars.find(ch);
        if(slot!=std::string_view::npos) {
            for(int row=0;row<5;row++) for(int col=0;col<3;col++) {
                if(!(glyphs[slot] & (1u << (14-row*3-col)))) continue;
                float px=pen+col*unit,py=y+(5-row)*unit;
                quad(m,{px,py,z-.066f},{px,py+unit,z-.066f},
                     {px+unit,py+unit,z-.066f},{px+unit,py,z-.066f},rgb(0xffe6bc));
            }
        }
        pen+=4*unit;
    }
}
void quarryFurniture(WorldMesh& m) {
    auto& trail=roads().back().points;
    // Rock piles just outside the course make each crest readable at speed.
    for(int k=0;k<52;k++) {
        float a=k*2.39f, r=19.f+std::fmod(k*17.f,79.f);
        float x=173+std::cos(a)*r,z=-39+std::sin(a)*r;
        if(surfaceAt(x,z)!=Surface::Grass) continue;
        float w=1.1f+.7f*std::sin(k*3.1f);
        if(std::any_of(trail.begin(),trail.end(),[&](Point p){return std::hypot(x-p.x,z-p.z)<10;})) continue;
        Vec3 base{x,groundHeight(x,z)-.1f,z};
        const float tone=.5f+.5f*std::sin(k*1.69f);
        appendShale(m,base,w,a,tone);
    }

}
void fixtures(WorldMesh& m) {
    for(const auto& b:buildings) workshop(m,b);
    quarryFurniture(m);
    chimney(m,-27,146,44); chimney(m,-17,153,37);
    for(float x:{16.f,28.f}) {
        drum(m,{x,0,158},12,5,5,rgb(0xb7bbb4));
        for(float h:{1.f,6.f,11.3f}) drum(m,{x,h,158},.24f,5.08f,5.08f,rgb(0x778783));
        drum(m,{x,12,158},2.4f,5,.9f,rgb(0x839692));
    }
    // A tall water tank stands on four splayed legs, visible above the workshops.
    const Vec3 steel=rgb(0x557178);
    const float tx=40,tz=100;
    for(float sx:{-1.f,1.f}) for(float sz:{-1.f,1.f}) {
        beam(m,{tx+sx*3.1f,0,tz+sz*3.1f},{tx+sx*2.15f,13,tz+sz*2.15f},.17f,steel);
        beam(m,{tx+sx*2.9f,3,tz+sz*2.9f},{tx-sx*2.4f,10,tz+sz*2.4f},.085f,steel);
    }
    drum(m,{tx,12,tz},2.6f,1,4.7f,rgb(0x859e9d));
    drum(m,{tx,14.6f,tz},5.7f,4.7f,4.7f,rgb(0xb3bab1));
    drum(m,{tx,16.9f,tz},.46f,4.74f,4.74f,rgb(0x4c8385));
    drum(m,{tx,20.3f,tz},2.4f,5,.45f,rgb(0x587880));

    // Quarry conveyor and its triangular truss frame.
    for(float x:{153.f,164.f,175.f,186.f}) {
        float y=groundHeight(x,-91),top=14.f+.21f*(x-153);
        for(float z:{-93.f,-89.f}) {
            beam(m,{x,y,z},{x,top,z},.14f,steel);
            if(x<185) beam(m,{x,y+1,z},{x+11,top+2.3f,z},.10f,steel);
        }
    }
    for(float z:{-93.f,-89.f}) beam(m,{151,13.6f,z},{188,21.4f,z},.24f,rgb(0xc38356));
    for(auto tree:pines()) {
        const float yaw=tree.x*.27f+tree.z*.54f,variation=.5f+.5f*std::sin(yaw*1.33f);
        appendTree(m,{tree.x,groundHeight(tree.x,tree.z)-.24f,tree.z},tree.h,tree.r,yaw,variation,
                   tree.x<92.f && variation>.65f);
    }
}
void launchDecks(WorldMesh& mesh) {
    for (const Ramp& r:ramps()) {
        auto deck=[&](float x,float t,float lift=0.f) {
            float px=r.x+x,pz=r.z+t*r.length;
            return Vec3{px,groundHeight(px,pz)+.065f+r.rise*t+lift,pz};
        };
        Vec3 steel=rgb(0x415965),edge=rgb(0xf6b44d),dark=rgb(0x303d47);
        for (int i=0;i<8;++i) {
            float a=i/8.f,b=(i+1)/8.f;
            auto start=mesh.size();
            quad(mesh,deck(-r.halfWidth,a),deck(-r.halfWidth,b),deck(r.halfWidth,b),deck(r.halfWidth,a),
                 i%2?steel:rgb(0x506671));
            tile(mesh,start,Material::Plate,.80f);
            if (i%2==1) {
                for (float side:{-1.f,1.f}) {
                    float tip=side*.09f,wing=side*r.halfWidth*.67f;
                    quad(mesh,deck(wing,a,.02f),deck(tip,a+.058f,.02f),
                         deck(tip,a+.092f,.02f),deck(wing,a+.034f,.02f),edge);
                }
            }
        }
        for (float side:{-1.f,1.f}) {
            float x=side*r.halfWidth;
            quad(mesh,deck(x,0),deck(x,1),deck(x,1,-r.rise),deck(x,0,-.045f),dark);
            quad(mesh,deck(x,0,.022f),deck(x,1,.022f),deck(x-side*.16f,1,.022f),deck(x-side*.16f,0,.022f),edge);
            for (float t:{.33f,.66f,1.f}) {
                Vec3 end=deck(x,t);
                beam(mesh,end,end-Vec3{0,r.rise*t,0},.06f,steel);
            }
        }
        quad(mesh,deck(-r.halfWidth,1,-r.rise),deck(r.halfWidth,1,-r.rise),
             deck(r.halfWidth,1),deck(-r.halfWidth,1),dark);
    }
}

void light(WorldMesh& mesh) {
    vesper::vr::GouraudNormals smoothing;
    const auto& normals=smoothing.build(mesh,true);
    const Vec3 sun{-.50f,.77f,.39f};
    for(size_t i=0;i<mesh.size();++i) {
        const auto n=normals[i];
        float diffuse=std::max(0.f,iron::dot(n,sun)/std::max(.0001f,iron::length(n)));
        auto& c=mesh[i].color;
        c={c.x*(.72f+.29f*diffuse),c.y*(.74f+.24f*diffuse),c.z*(.80f+.16f*diffuse)};
    }
}
Vec3 paint(std::string_view name) {
    constexpr std::pair<std::string_view,unsigned> palette[]{
        {"coat",0x557c7e},{"slate",0x45495b},{"scarf",0xdb6f47},{"umber",0x935e48},{"lips",0x935e48},{"tights",0x45495b},
        {"wound",0x922d39},{"paint",0xffffff},{"accent",0xf35838},{"bronze",0xb88953},{"flap",0x75392e},
        {"tread",0x3e4548},{"enamel",0xf5794e},{"graphite",0x36434a},{"glass",0x629098},{"ivory",0xf1dfb8},
        {"rubber",0x272d36},{"alloy",0xadb3af},{"tail",0xff453c},{"lamp",0xffe4a3},
        {"plate",0xf4c472},{"denim",0x455b70},{"jacket",0xe4a95c},{"skin",0xb87e64},
        {"glassline",0x43656c},{"reflector",0xe4dfac},{"timber",0xc89055},{"band",0x65594f}
    };
    for(auto [key,color]:palette) if(key==name) return rgb(color);
    return {1,1,1};
}
} // namespace

const std::vector<Road>& roads() {
    const float stuntX=stuntRamp().x;
    static const std::vector<Road> network{
        {{{0,-101},{0,125}},Surface::Asphalt,7.5f},
        {{{-80,-75},{-80,110}},Surface::Asphalt,6.5f},
        {{{85,-75},{85,110}},Surface::Asphalt,6.5f},
        {{{-88,-75},{90,-75}},Surface::Asphalt,6.5f},
        {{{-89,38},{91,38}},Surface::Asphalt,7.f},
        {{{-88,110},{92,110}},Surface::Asphalt,7.f},
        {{{92,110},{144,111},{198,134},{234,140},{252,140}},Surface::Asphalt,5.5f},
        {{{stuntX,-145},{stuntX,38}},Surface::Asphalt,5.5f},
        {{{stuntX,38},{-89,38}},Surface::Asphalt,5.5f},
        {{{90,38},{122,38},{157,56},{186,85},{209,81},{220,54},{207,30},
           {175,10},{149,-12},{147,-31},{165,-46},{195,-58},{211,-81},
           {206,-111},{179,-136},{146,-147},{119,-135},{105,-104},{90,-75}},
         Surface::Gravel,5.5f}
    };
    return network;
}
float groundHeight(float x,float z) {
    if(std::abs(x)>252.f||std::abs(z)>252.f){
        auto water=regionWater(x,z);
        return water.depth>0?water.surfaceY-water.depth:regionHeight(x,z);
    }
    float x0=std::floor(x/grid)*grid,z0=std::floor(z/grid)*grid;
    float dx=(x-x0)/grid,dz=(z-z0)/grid;
    float a=elevation(x0,z0),b=elevation(x0,z0+grid);
    float c=elevation(x0+grid,z0+grid),d=elevation(x0+grid,z0);
    return dz>dx?a+(b-a)*dz+(c-b)*dx:a+(d-a)*dx+(c-d)*dz;
}
Surface surfaceAt(float x,float z) {
    if(std::abs(x)>252.f||std::abs(z)>252.f)return regionSurface(x,z);
    return foundryGround().surface(x,z);
}
const std::array<Ramp,3>& ramps() {
    static const std::array<Ramp,3> decks{{
        {-6.1f, 14.f, 2.15f, 16.f, 3.25f},
        {89.6f, -55.f, 2.4f, 20.f, 4.65f},
        {-192.f,-74.f,3.8f,20.f,4.2f}
    }};
    return decks;
}
const Ramp& stuntRamp() { return ramps().back(); }
namespace {
const Ramp* deckAt(float x,float z) {
    for (const auto& r:ramps())
        if (std::abs(x-r.x)<=r.halfWidth && z>=r.z && z<=r.z+r.length) return &r;
    return nullptr;
}
}
float driveHeight(float x,float z) {
    float base=groundHeight(x,z);
    if (const auto* r=deckAt(x,z)) return base+.065f+(z-r->z)*r->rise/r->length;
    return base;
}
Surface driveSurface(float x,float z) {
    return deckAt(x,z)?Surface::Asphalt:surfaceAt(x,z);
}
const std::vector<Gate>& asphaltGates() {
    static const std::vector<Gate> gates{{-80,-56,pi},{-23,-75,pi/2},{0,24,0},
        {0,94,0},{-58,110,-pi/2},{-80,51,pi},{-80,-6,pi}};
    return gates;
}
const std::vector<Gate>& gravelGates() {
    static const std::vector<Gate> gates=[] {
        std::vector<Gate> markers;
        const auto& path=roads().back().points;
        for(int end:{1,3,5,7,9,11,13,15,17,18}) {
            auto a=path[end-1],b=path[end];
            // Keep the stage on the quarry road clear of Foundry Boulevard.
            float t=end==1?.82f:end==18?.20f:.65f;
            markers.push_back({mix(a.x,b.x,t),mix(a.z,b.z,t),std::atan2(b.x-a.x,b.z-a.z)});
        }
        return markers;
    }();
    return gates;
}
void populateRoadside(Mayhem& m) {
    for(float x:lampXs) for(float z:lampZs) m.add(ActorKind::Lamp,x,z,x,z,0);
    auto board=[&](SignStyle style,float x,float z,float height,float mass) {
        Actor& a=m.add(ActorKind::Sign,x,z,x,z,0);
        a.sign=style; a.mass=mass; a.poleHeight=a.height=height;
        if (style==SignStyle::Cinder || style==SignStyle::Quarry) a.halfWidth=a.baseWidth=.19f;
    };
    for(float z:{9.f,14.f,19.f}) board(SignStyle::Chevron,-8.7f,z,1.34f,18.f);
    board(SignStyle::Cinder,-10.7f,16.3f,4.99f,89.f);
    board(SignStyle::Quarry,10.6f,29.8f,3.08f,52.f);
    const auto& trail=roads().back().points;
    for (size_t i=1;i<trail.size();++i) {
        auto a=trail[i-1],b=trail[i];
        float dx=b.x-a.x,dz=b.z-a.z,len=std::hypot(dx,dz);
        for(float side:{-1.f,1.f}) {
            float x=mix(a.x,b.x,.48f)+side*6.4f*dz/len;
            float z=mix(a.z,b.z,.48f)-side*6.4f*dx/len;
            board(SignStyle::Marker,x,z,1.14f,9.5f);
        }
    }
}

void appendRoadside(WorldMesh& out,const Actor& a) {
    // All poses share their local scaffold, plate stencils and lamp fittings.
    static const std::array<WorldMesh,6> shapes=[] {
        std::array<WorldMesh,6> shapes;
        const Vec3 steel=rgb(0x557178);
        for (int i=0;i<2;++i) {
            WorldMesh& m=shapes[i];
            float toward=i==0?1.f:-1.f;
            box(m,0,0,0,.21f,5.9f,.21f,steel);
            beam(m,{0,5.8f,0},{toward*1.65f,6.45f,0},.095f,steel);
            tile(m,0,Material::Steel,1.4f);
            float bulb=toward*1.70f;
            box(m,bulb,6.32f,0,.92f,.16f,.48f,rgb(0x859091));
            panel(m,{bulb-.45f,6.32f,-.235f},{bulb+.45f,6.32f,-.235f},
                  {bulb+.45f,6.32f,.235f},{bulb-.45f,6.32f,.235f},Material::Lamp);
        }
        auto& chevron=shapes[2];
        box(chevron,0,0,0,.16f,1.17f,.18f,steel);
        box(chevron,0,.73f,0,1.18f,.61f,.14f,rgb(0xf5c996));
        quad(chevron,{-.50f,.75f,-.08f},{-.06f,.75f,-.08f},
                     {.31f,1.31f,-.08f},{-.13f,1.31f,-.08f},rgb(0xd25f40));
        for (int i=3;i<5;++i) {
            auto& m=shapes[i];
            bool cinder=i==3;
            float y=cinder?3.8f:2.1f;
            box(m,0,0,.10f,.25f,y+.72f,.22f,steel);
            beam(m,{-1.35f,y+.60f,.10f},{1.35f,y+.60f,.10f},.07f,steel);
            sign(m,0,y,0,cinder?"CINDER":"QUARRY >",rgb(cinder?0xae543f:0x355d5e),cinder?.17f:.14f);
        }
        box(shapes[5],0,0,0,.18f,1.14f,.18f,rgb(0xe4d5ba));
        box(shapes[5],0,.82f,0,.19f,.20f,.19f,rgb(0xc15d43));
        return shapes;
    }();
    const int idx=a.kind==ActorKind::Lamp?int(a.startX>=0):2+int(a.sign);
    const float ground=groundHeight(a.x,a.z),cy=std::cos(a.yaw),sy=std::sin(a.yaw);
    const float dx=std::sin(a.bendYaw),dz=std::cos(a.bendYaw);
    const float offset=a.loose?.5f*a.poleHeight*std::sin(a.bend):0.f;
    for (auto v:shapes[idx]) {
        if (a.loose && v.textured==3 && v.oneSided==float(Material::Lamp))
            v.oneSided=float(Material::Concrete);
        Vec3 p=v.position;
        if (a.bend) {
            const float hinge=a.loose?0.f:.30f;
            const float angle=a.bend*(a.loose?1.f:clamp01((p.y-hinge)/.55f));
            const float cs=std::cos(angle),sn=std::sin(angle);
            const float along=p.x*dx+p.z*dz,up=p.y-hinge;
            const float shift=along*(cs-1.f)+up*sn-offset;
            p={p.x+dx*shift,std::max(.025f,hinge+up*cs-along*sn),p.z+dz*shift};
        }
        v.position={a.x+cy*p.x+sy*p.z,ground+p.y,a.z-sy*p.x+cy*p.z};
        out.push_back(v);
    }
}

const std::vector<WorldBox>& colliders() {
    static const auto list=[] {
        std::vector<WorldBox> boxes;
        auto add=[&](float x,float z,float rx,float rz) {
            boxes.push_back({x-rx,z-rz,x+rx,z+rz});
        };
        for(const auto& b:buildings) {
            add(b.x,b.z,b.w/2,b.d/2);
            boxes.back().topY=workshopRoofBase(b)+workshopRoofThickness;
        }
        for(float x:{16.f,28.f}) add(x,158,4.5f,4.5f);
        for(float sx:{-3.1f,3.1f}) for(float sz:{-3.1f,3.1f}) add(40+sx,100+sz,.23f,.23f);
        for(float x:{153.f,164.f,175.f,186.f}) for(float z:{-93.f,-89.f}) add(x,z,.17f,.17f);
        for(auto tree:pines()) add(tree.x,tree.z,.24f,.24f);
        return boxes;
    }();
    return list;
}
void paving::appendGround(WorldMesh& mesh) { groundMesh(mesh); }
WorldMesh staticWorld() {
    WorldMesh mesh;
    mesh.reserve(95000);
    paving::appendGround(mesh);
    fixtures(mesh);
    launchDecks(mesh);
    return mesh;
}
namespace {
struct ActorPose {
    Vec3 origin;
    float cy, sy, cp, sp, cr, sr;
    ActorPose(Vec3 pos,float yaw,float pitch,float roll):origin(pos),
        cy(std::cos(yaw)),sy(std::sin(yaw)),cp(std::cos(pitch)),sp(std::sin(pitch)),
        cr(std::cos(roll)),sr(std::sin(roll)) {}
    Vec3 rotate(Vec3 local) const {
        float x=cr*local.x-sr*local.y, y=sr*local.x+cr*local.y;
        float z=cp*local.z-sp*y;
        return {cy*x+sy*z,cp*y+sp*local.z,-sy*x+cy*z};
    }
    Vec3 world(Vec3 local) const {return origin+rotate(local);}
};
Vec3 colored(Vec3 a,Vec3 b) { return {a.x*b.x,a.y*b.y,a.z*b.z}; }
}
avp::Matrix actorModelMatrix(Vec3 origin,float yaw,float pitch,float roll) {
    const ActorPose pose(origin,yaw,pitch,roll);
    const auto x=pose.rotate({1,0,0}),y=pose.rotate({0,1,0}),z=pose.rotate({0,0,1});
    return {x.x,x.y,x.z,0,y.x,y.y,y.z,0,z.x,z.y,z.z,0,origin.x,origin.y,origin.z,1};
}
TrafficGroundPose trafficGroundPose(float x,float z,float yaw,float (*height)(float,float),float halfTrack,float halfBase) {
    if(!height) return {};
    const float sn=std::sin(yaw),cs=std::cos(yaw);
    auto sample=[&](float across,float along) {
        return height(x+cs*across+sn*along,z-sn*across+cs*along);
    };
    const float frontLeft=sample(-halfTrack,halfBase),frontRight=sample(halfTrack,halfBase);
    const float rearLeft=sample(-halfTrack,-halfBase),rearRight=sample(halfTrack,-halfBase);
    const float front=(frontLeft+frontRight)*.5f,rear=(rearLeft+rearRight)*.5f;
    const float grade=(front-rear)/(2*halfBase);
    const float camber=((frontRight-frontLeft)+(rearRight-rearLeft))/(4*halfTrack);
    const float pitch=std::atan(grade),roll=std::atan(camber*std::cos(pitch));
    // On a twisted surface the rigid body rests on the raised diagonal. The
    // other pair can lift slightly, while the supported tyres stay above grade.
    const float lift=.25f*std::abs((frontLeft-frontRight)-(rearLeft-rearRight));
    return {(front+rear)*.5f+lift,pitch,roll};
}
namespace {
constexpr std::array cars{ModelKind::Car,ModelKind::Coupe,ModelKind::Larch,ModelKind::Meridian,
    ModelKind::Pika,ModelKind::Kestrel,ModelKind::Union,ModelKind::Brass,ModelKind::Parcel,ModelKind::Nomad,
    ModelKind::Tundra,ModelKind::Solstice,ModelKind::Breakwater,ModelKind::Switchback,ModelKind::Outrider,ModelKind::Vector};
bool isCar(ModelKind kind) {return std::find(cars.begin(),cars.end(),kind)!=cars.end();}
}
ModelKind modelForCar(int rosterIndex) {return rosterIndex>=0&&size_t(rosterIndex)<cars.size()?cars[size_t(rosterIndex)]:cars.front();}
const char* modelAssetName(ModelKind kind) {
    constexpr std::array names{"rally.md3","marshal.md3","cargo.md3","coupe.md3","gib_head.md3",
        "gib_torso.md3","gib_arm.md3","gib_leg.md3","spectator.md3","larch.md3","meridian.md3",
        "pika.md3","kestrel.md3","union.md3","brass.md3","parcel.md3","nomad.md3","tundra.md3",
        "solstice.md3","breakwater.md3","switchback.md3","outrider.md3","vector.md3",
        "gib_right_arm.md3","gib_right_leg.md3","spectator_gib_head.md3","spectator_gib_torso.md3",
        "spectator_gib_arm.md3","spectator_gib_right_arm.md3","spectator_gib_leg.md3","spectator_gib_right_leg.md3","rally_dog.md3"};
    static_assert(names.size()==size_t(ModelKind::Count));
    return names.at(size_t(kind));
}
ActorModels::ActorModels(const std::filesystem::path& dir):directory_(dir) {}
const std::vector<ActorModels::Part>& ActorModels::partsFor(ModelKind kind) const {
    const size_t k=size_t(kind);
    lastUse_.at(k)=++useCounter_;
    if(!models_[k].empty()) return models_[k];
    // Traffic reuses the two starter bodies. Cache three other chassis for the
    // driven car, lap ghost and catalog preview, including their crush poses.
    if(kind>=ModelKind::Larch && kind<=ModelKind::Vector) {
        size_t active=0,oldest=k;
        for(size_t i=size_t(ModelKind::Larch);i<=size_t(ModelKind::Vector);++i) if(!models_[i].empty()) {
            ++active;
            if(lastUse_[i]<lastUse_[oldest]) oldest=i;
        }
        if(active>=3) std::vector<Part>{}.swap(models_[oldest]);
    }
    std::vector<Part> parts;
    const char* filename=modelAssetName(kind);
    vesper::md3::Model model(directory_/filename);
    const bool car=isCar(kind);
    if(car&&model.frameCount()!=13)
        throw std::runtime_error(std::string(filename)+" must contain intact and 12 damage frames");
    for(size_t si=0;si<model.surfaces().size();++si) {
        const auto& surface=model.surfaces()[si];
        Part part;
        std::string_view material=surface.name;
        material=material.substr(0,material.find('#'));
        if(car) {
            auto split=material.find('.');
            const auto group=material.substr(0,split);
            if(group=="tarmac") part.setup=int(RallySetup::Tarmac);
            else if(group=="gravel") part.setup=int(RallySetup::Gravel);
            else if(group=="raid") part.setup=int(RallySetup::Raid);
            else if(group=="club") part.bodyKit=0;
            else if(group=="sport") part.bodyKit=1;
            else if(group=="works") part.bodyKit=2;
            if(split==material.npos) throw std::runtime_error("Unnamed car setup or material");
            material.remove_prefix(split+1);
            part.wheel=material.ends_with(".wheel");
            if(part.wheel) material.remove_suffix(6);
            part.paint=material=="paint"||material=="bakedpaint";
        }
        if(!car && kind!=ModelKind::RallyDog && kind!=ModelKind::Crate) {
            if(material=="jacket")part.garment=Part::Garment::Jacket;
            else if(material=="coat")part.garment=Part::Garment::Coat;
            else if(material=="denim")part.garment=Part::Garment::Denim;
            else if(material=="skin")part.pigment=Part::Pigment::Skin;
            else if(material=="slate")part.pigment=Part::Pigment::SlateHair;
            else if(material=="umber")part.pigment=Part::Pigment::UmberHair;
        }
        const auto color=part.garment==Part::Garment::None && part.pigment==Part::Pigment::Fixed?paint(material):Vec3{1,1,1};
        const bool baked=material=="bakedpaint"||material=="bakedfinish";
        for(size_t f=0;f<model.frameCount();++f) {
            auto sampled=model.sample(si,float(f));
            if(f) part.deltas.emplace_back().reserve(part.base.size());
            size_t corner=0;
            for(const auto& tri:surface.triangles) for(auto index:tri) {
                auto p=sampled.positions[index];
                Vec3 v{p[0],p[1],p[2]};
                if(f) part.deltas.back().push_back(v-part.base[corner++].position);
                else if(baked) {
                    auto uv=surface.uv[index];
                    auto word=(int(uv[1]*256.f)<<8)|int(uv[0]*256.f);
                    Vec3 albedo{((word>>11)&31)/31.f,((word>>5)&63)/63.f,(word&31)/31.f};
                    part.base.push_back({v,albedo});
                } else if(part.garment!=Part::Garment::None) {
                    const auto uv=surface.uv[index];
                    part.base.push_back({v,color,uv[0],uv[1],3,float(Material::Twill)});
                } else part.base.push_back({v,color});
            }
        }
        light(part.base);
        parts.push_back(std::move(part));
    }
    models_[k]=std::move(parts);
    return models_[k];
}
float bodyLift(RallySetup setup,const VehicleTune& tune) {
    const int springs=tuneIndex(tune,TuneItem::Suspension);
    const float setupLift=setup==RallySetup::Raid?.135f:(setup==RallySetup::Gravel?.052f:0.f);
    return setupLift+tireRadius(tireSetupFor(setup,tune))-tireRadius(setup)
           +(springs==1?.103f:springs==2?-.065f:0.f);
}
void ActorModels::appendCar(WorldMesh& out,ModelKind body,Vec3 pos,float yaw,float pitch,
                            float roll,Vec3 livery,RallySetup setup,const Damage& damage,
                            float wheelSteer,float wheelSpin) const {
    appendCar(out,body,pos,yaw,pitch,roll,livery,setup,damage,wheelSteer,{wheelSpin,wheelSpin,wheelSpin,wheelSpin});
}
void ActorModels::appendCar(WorldMesh& out,ModelKind body,Vec3 pos,float yaw,float pitch,
                            float roll,Vec3 livery,RallySetup setup,const Damage& damage,
                            float wheelSteer,const std::array<float,4>& wheelAngles,
                            const VehicleTune& tune,int bodyKit,const std::array<float,4>& wheelTravel) const {
    if(!isCar(body)) throw std::invalid_argument("Expected a car model");
    const ActorPose pose(pos,yaw,pitch,roll);
    const auto tireSetup=tireSetupFor(setup,tune);
    const float axleHeight=tireRadius(tireSetup),lift=bodyLift(setup,tune);
    // The MD3 wheel tubs crest at 0.87 m before the selected body lift.
    // Leave room for tyre shoulders and the faceted lip at steering lock.
    const float archClearance=std::max(0.f,.85f+lift-2.f*axleHeight);
    std::array<float,4> cosSpin, sinSpin;
    for(size_t i=0;i<wheelAngles.size();++i) {
        cosSpin[i]=std::cos(wheelAngles[i]);
        sinSpin[i]=std::sin(wheelAngles[i]);
    }
    const auto frontAngles=frontSteeringAngles(wheelSteer);
    const std::array cosSteer{std::cos(frontAngles[0]),std::cos(frontAngles[1])};
    const std::array sinSteer{std::sin(frontAngles[0]),std::sin(frontAngles[1])};
    const std::array<int,4> levels{damage.front,damage.rear,damage.left,damage.right};
    std::array<size_t,4> samples{};
    size_t count=0;
    for(size_t i=0;i<levels.size();++i)
        if(levels[i]>0) samples[count++]=i*3+size_t(std::min(levels[i],3)-1);
    for(const Part& part:partsFor(body)) {
        if(part.setup!=-1&&part.setup!=int(part.wheel?tireSetup:setup)) continue;
        if(part.bodyKit!=-1&&part.bodyKit!=bodyKit) continue;
        for(size_t i=0;i<part.base.size();++i) {
            const auto& vertex=part.base[i];
            auto p=vertex.position;
            if(part.wheel) {
                const size_t corner=(p.z>0 ? 0u : 2u)+(p.x>0 ? 1u : 0u);
                if(wheelAngles[corner]!=0 || (corner<2 && wheelSteer!=0)) {
                    const float cs=cosSpin[corner],ss=sinSpin[corner];
                    Vec3 axle{std::copysign(modelHalfTrack,p.x),axleHeight,std::copysign(modelHalfWheelbase,p.z)};
                    Vec3 hub=p-axle;
                    float z=ss*hub.y+cs*hub.z;
                    hub.y=cs*hub.y-ss*hub.z;
                    hub.z=z;
                    if(corner<2) {
                        const float ct=cosSteer[corner],st=sinSteer[corner];
                        hub={ct*hub.x+st*z,hub.y,-st*hub.x+ct*z};
                    }
                    p=axle+hub;
                }
                p.y+=std::min(wheelTravel[corner],archClearance);
            }
            for(size_t j=0;j<count;++j) p=p+part.deltas[samples[j]][i];
            if(!part.wheel) p.y+=lift;
            Vec3 color=part.paint?colored(vertex.color,livery):vertex.color;
            if(damage.totalled && !damage.flooded) {
                // Heat strips the paint on the upper body, leaving muted metal and sooted glass.
                const float luminance=.30f*color.x+.53f*color.y+.17f*color.z;
                const float ash=.065f+(.14f+.09f*std::clamp(p.y,0.f,1.f))*luminance;
                color=Vec3{ash,ash*.87f,ash*.78f}+color*.09f;
            }
            out.push_back({pose.world(p),color});
        }
    }
}
void ActorModels::appendGib(WorldMesh& out,const Gib& piece) const {
    // Columns follow GibKind. Right limbs are separate source cuts on both bodies.
    constexpr std::array marshal{ModelKind::GibHead,ModelKind::GibTorso,ModelKind::GibArm,ModelKind::GibLeg};
    constexpr std::array spectator{ModelKind::SpectatorHead,ModelKind::SpectatorTorso,ModelKind::SpectatorArm,ModelKind::SpectatorLeg};
    const bool female=piece.pedestrian==PedestrianStyle::Spectator;
    auto model=(female?spectator:marshal).at(size_t(piece.kind));
    if (piece.rightSide && piece.kind==GibKind::Arm)
        model=female?ModelKind::SpectatorRightArm:ModelKind::GibRightArm;
    if (piece.rightSide && piece.kind==GibKind::Leg)
        model=female?ModelKind::SpectatorRightLeg:ModelKind::GibRightLeg;
    append(out,model,{piece.x,piece.y,piece.z},piece.yaw,piece.pitch,piece.roll,{1,1,1},0,piece.outfit);
}

void ActorModels::append(WorldMesh& out,ModelKind kind,Vec3 pos,float yaw,float pitch,
                         float roll,Vec3 tint,float frame,unsigned outfit) const {
    if(isCar(kind)) {
        appendCar(out,kind,pos,yaw,pitch,roll,colored(rgb(0xf5794e),tint),RallySetup::Tarmac,{});
        return;
    }
    struct Outfit {unsigned jacket,coat,denim;Material weave;};
    constexpr std::array<Outfit,8> wardrobe{{
        {0xe4a95c,0x557c7e,0x455b70,Material::Twill},{0xe78342,0x945064,0x374855,Material::Plaid},
        {0xe2c954,0x597caa,0x5d6657,Material::Stripes},{0xdc7965,0x808150,0x3c465d,Material::Twill},
        {0xe4ac72,0xaf7251,0x495449,Material::Plaid},{0xcbc963,0x8c7196,0x50516a,Material::Stripes},
        {0xf79448,0x537968,0x635650,Material::Twill},{0xefb95d,0xc17b90,0x445661,Material::Plaid}
    }};
    const auto& look=wardrobe[outfit%wardrobe.size()];
    constexpr std::array<unsigned,5> complexions{0xb87e64,0xd9a488,0xa16d52,0x815b49,0xbd9576};
    constexpr std::array<unsigned,6> hairColors{0,0x594338,0xa1998b,0x985e43,0xb99a69,0x393435};
    const unsigned hairIndex=(outfit/wardrobe.size())%hairColors.size();
    const unsigned skinIndex=(outfit/(wardrobe.size()*hairColors.size()))%complexions.size();
    const ActorPose pose(pos,yaw,pitch,roll);
    for(const Part& part:partsFor(kind)) {
        const int count=int(part.deltas.size())+1;
        const bool sprint=count==8 && frame>=4;
        const float sample=sprint?4.f+std::fmod(frame-4.f,4.f):std::clamp(frame,0.f,float(count-1));
        const int a=int(sample),b=sprint && a==7?4:std::min(a+1,count-1);
        const float blend=sample-a;
        Vec3 dye=tint;Material weave=Material::Twill;
        if(part.garment!=Part::Garment::None) {
            unsigned color=look.denim;
            if(part.garment!=Part::Garment::Denim) {
                color=part.garment==Part::Garment::Jacket?look.jacket:look.coat;
                weave=look.weave;
            }
            dye=colored(dye,rgb(color));
        } else if(part.pigment!=Part::Pigment::Fixed) {
            unsigned color=complexions[skinIndex];
            if(part.pigment!=Part::Pigment::Skin)
                color=hairIndex?hairColors[hairIndex]:(part.pigment==Part::Pigment::SlateHair?0x45495b:0x935e48);
            dye=colored(dye,rgb(color));
        }
        for(size_t i=0;i<part.base.size();++i) {
            auto v=part.base[i];
            auto p=v.position;
            if(a) p=p+part.deltas[a-1][i]*(1.f-blend);
            if(b && blend>0) p=p+part.deltas[b-1][i]*blend;
            v.position=pose.world(p);v.color=colored(v.color,dye);
            if(part.garment!=Part::Garment::None)v.oneSided=float(weave);
            out.push_back(v);
        }
    }
}
} // namespace fz
