#pragma once
#include "traffic.hpp"
#include "arms.hpp"
#include <algorithm>
#include <cmath>

namespace fz::coachwork {
using iron::Vec3;
struct Design {
    float radius,belt,nose,tail;                 // wheel radius in metres, other heights relative to roof
    float cabinRear,cabinFront,roofRear,roofFront; // longitudinal stations in half-lengths
    float cabinWidth,roofWidth;                  // half-width fractions
    float rearBumper,frontBumper;                // plan width at each end
    int panes;
};
// Wheelbase and track are common fractions of the physical envelope. Hood,
// deck, glazing, track clearance, end treatment and roof are body-specific.
inline constexpr std::array<Design,trafficBodies> designs{{
    {.300,.640,.510,.565, -.90,.47,-.72,.085, .91,.79,.87,.82,2}, // Cinder, two-door hatch
    {.315,.646,.430,.515, -.77,.43,-.35,.025, .88,.72,.81,.76,2}, // Vela, fastback coupe
    {.314,.616,.492,.548, -.95,.48,-.85,.115, .91,.79,.91,.85,3}, // Larch, long-roof estate
    {.289,.590,.486,.500, -.60,.42,-.45,.19,  .91,.79,.88,.84,2}, // Meridian, upright vintage saloon
    {.267,.608,.490,.562, -.93,.50,-.83,.14,  .92,.83,.90,.85,2}, // Pika, short city hatch
    {.344,.523,.416,.507, -.975,.75,-.91,.37, .93,.86,.92,.89,3}, // Kestrel, long passenger van
    {.334,.602,.482,.552, -.64,.47,-.38,.090, .91,.77,.88,.84,2}, // Union, three-box pursuit sedan
    {.340,.506,.420,.449, -.79,.22,-.71,.12,  .82,.73,.81,.70,2}, // Brass, separate bonnet and radiator
    {.392,.477,.393,.470, -.99,.93,-.975,.69,.97,.94,.96,.93,3}, // Parcel, tall box delivery van
    {.386,.565,.510,.530, -.97,.942,-.91,.750, .94,.81,.94,.90,3}, // Nomad, forward-control 4x4 van
    {.358,.513,.461,.468, -.91,.38,-.76,.17,  .92,.83,.91,.87,2}, // Tundra, open trail 4x4
    {.306,.686,.439,.510, -.58,.56,-.27,.065, .87,.64,.78,.70,2}, // Solstice, mid-engine sports coupe
    {.348,.585,.491,.563, -.17,.49,-.13,.185, .91,.78,.92,.88,2}, // Breakwater, single-cab pickup
}};
inline constexpr unsigned paint=0x1ffffff,bodyShade=0x1d7dcde,paintLip=0x1edefec;
inline constexpr unsigned rubber=0x2b3135,glass=0x344c58,glassBlue=0x526c78,steel=0x8e999b;
inline float mm(float f){return std::round(f*1000)*.001f;}
inline float widthAt(const Design& d,float z){
    float end=z<0?d.rearBumper:d.frontBumper;
    return std::lerp(1.f,end,std::clamp((std::abs(z)-.73f)/.27f,0.f,1.f));
}
inline std::vector<RoadPoint> outline(int body,const TrafficSpec& spec){
    const auto& d=designs[body];
    std::vector<RoadPoint> points;
    for(int side:{1,-1})for(float station:{-1.f,-.73f,.73f,1.f}){
        float z=station*side;
        points.push_back({mm(side*widthAt(d,z)*spec.width*.5f),mm(z*spec.length*.5f)});
    }
    return points;
}
struct Tri{std::array<Vec3,3> v;unsigned color;};
class Shell {
    int body;
    const Design& d;
    float W,L,H,axleZ,sill,belt,inner;
    float flank(float z)const{return W*widthAt(d,z/L);}
    float height(float z)const{
        float a=z/L;
        if(a>d.cabinFront)return H*std::lerp(d.belt,d.nose,(a-d.cabinFront)/(1-d.cabinFront));
        if(a<d.cabinRear)return H*std::lerp(d.belt,d.tail,(d.cabinRear-a)/(1+d.cabinRear));
        return belt;
    }
    float cabX(float z)const{
        const float k=std::clamp(z/L,d.cabinRear,d.cabinFront);
        // Both raked glass planes start on a straight sill line, including on
        // the square delivery van whose rear station lies within the taper.
        const float base=W*std::min({d.cabinWidth,widthAt(d,d.cabinRear)-.022f,widthAt(d,d.cabinFront)-.022f});
        return base*widthAt(d,z/L)/widthAt(d,k);
    }
    void triangle(Vec3 a,Vec3 b,Vec3 c,unsigned col,Vec3 out){
        auto n=iron::cross(b-a,c-a);
        if(iron::dot(n,n)<1.e-13f)return;
        if(iron::dot(n,out)<0)std::swap(b,c);
        triangles.push_back({{a,b,c},col});
    }
    void quad(Vec3 a,Vec3 b,Vec3 c,Vec3 e,unsigned col,Vec3 normal){
        triangle(a,b,c,col,normal);triangle(a,c,e,col,normal);
    }
    using Patch=std::array<Vec3,4>; // bottom left/right, upper right/left
    static Vec3 uv(const Patch& p,float u,float v){
        return (p[0]*(1-u)+p[1]*u)*(1-v)+(p[3]*(1-u)+p[2]*u)*v;
    }
    void panel(const Patch& p,unsigned col,Vec3 n){quad(p[0],p[1],p[2],p[3],col,n);}
    static Patch rect(const Patch& p,float l,float b,float r,float t){
        return {uv(p,l,b),uv(p,r,b),uv(p,r,t),uv(p,l,t)};
    }
    void frame(const Patch& outer,const Patch& inset,unsigned color,Vec3 n){
        for(int i=0;i<4;++i){int k=(i+1)%4;quad(outer[i],outer[k],inset[k],inset[i],color,n);}
    }
    void window(const Patch& p,Vec3 n,bool front=false){
        auto seal=rect(p,.042f,.096f,.958f,.955f);
        auto pane=rect(seal,.014f,.025f,.986f,.979f);
        frame(p,seal,paint,n);frame(seal,pane,rubber,n);
        // The tint changes gently across one horizontal band, aligned across
        // all the panes. The windshield is brighter than the rear glazing.
        panel(rect(pane,0,0,1,.70f),front?0x4c6874:glass,n);
        panel(rect(pane,0,.70f,1,1),front?0x5c7580:0x435f6b,n);
    }
    void recess(const Patch& p,Vec3 normal){
        auto crease=rect(p,.048f,.12f,.952f,.88f);
        frame(p,crease,paint,normal);
        auto rim=crease;
        for(auto& v:crease)v=v-normal*.011f;
        Vec3 center=uv(crease,.5f,.5f);
        for(int i=0;i<4;++i){
            int k=(i+1)%4;
            quad(rim[i],rim[k],crease[k],crease[i],bodyShade,center-(crease[i]+crease[k])*.5f);
        }
        panel(crease,paintLip,normal);
    }
    void deck(float a,float b,float dir){
        float za=a/L,zb=b/L;
        if(za>=d.cabinRear-.00001f && zb<=d.cabinFront+.00001f)return;
        if(body==12 && zb<=d.cabinRear+.00001f)return; // open pickup bed
        for(int side:{-1,1}){
            auto point=[&](float z,float u){
                float y=height(z);
                float rise=(body==7 && dir>0)?.19f:body==11?.031f:.018f;
                const float end=dir>0?d.cabinFront:d.cabinRear;
                const float t=std::min(1.f,std::abs(z/L-end)*8.f);
                // The inlet and deck meet the cowl and bumper on their common edge.
                rise*=t*(body==7&&dir>0?1.f:std::min(1.f,(1-std::abs(z/L))*9.f));
                float k=body==7&&dir>0?std::clamp((.69f-u)/.15f,0.f,1.f):1-u;
                return Vec3{side*cabX(z)*u,y+rise*k,z};
            };
            const std::array profile{0.f,.54f,.69f,1.f};
            if(body==7&&dir>0){
                for(int j=0;j<3;++j)quad(point(a,profile[j]),point(b,profile[j]),point(b,profile[j+1]),point(a,profile[j+1]),paint,{0,1,0});
            }else quad(point(a,0),point(b,0),point(b,1),point(a,1),paint,{0,1,0});
        }
    }
    struct Station {float z,edge;bool linerAfter;};
    void lowerBody(){
        const float arch=radius+.048f;
        std::vector<Station> stations;
        for(int dir:{-1,1}){
            const float hub=dir*axleZ;
            stations.push_back({hub-arch,sill,true});
            for(int i=0;i<=8;++i){
                float a=i*iron::pi/8;
                stations.push_back({hub-arch*std::cos(a),radius+arch*std::sin(a),true});
            }
            stations.push_back({hub+arch,sill,false});
        }
        // Sort cuts by Z, retaining ascending wheel-well vertical at entry
        // and descending vertical at exit. Clip extra design stations into it.
        stations.insert(stations.begin(),{-L,sill,false});stations.push_back({L,sill,false});
        for(float t:{-.73f,.73f,d.cabinRear,d.cabinFront,0.f}){
            const float z=t*L;
            auto it=std::lower_bound(stations.begin(),stations.end(),z,[](auto p,float z){return p.z<z;});
            if(it==stations.begin()||it==stations.end()||std::abs(it->z-z)<.001f||std::abs((it-1)->z-z)<.001f)continue;
            auto left=*(it-1);float u=(z-left.z)/(it->z-left.z);
            stations.insert(it,{z,std::lerp(left.edge,it->edge,u),left.linerAfter});
        }
        for(size_t i=1;i<stations.size();++i){
            auto a=stations[i-1],b=stations[i];
            for(int side:{-1,1}){
                auto row=[&](Station p,int k){
                    const float z=p.z,x=flank(z),top=height(z),shoulder=top-.035f;
                    if(k==0)return Vec3{side*(x-.024f),p.edge,z};
                    if(k==1)return Vec3{side*x,std::min(p.edge+.040f,shoulder-.012f),z};
                    if(k==2)return Vec3{side*x,shoulder,z};
                    return Vec3{side*cabX(z),top,z};
                };
                const Vec3 normal{float(side),0,0};
                for(int j=0;j<2;++j){
                    // Vertical arch jambs have no area above their lower lip;
                    // the adjoining face terminates on it as a T junction.
                    if(std::abs(a.z-b.z)<.00001f){
                        if(j==0)quad(row(a,0),row(b,0),row(b,1),row(a,1),bodyShade,{0,0,b.edge>a.edge?1.f:-1.f});
                        continue;
                    }
                    unsigned col=j==0?(body==9||body==10?rubber:bodyShade):j==2?paintLip:paint;
                    Patch surface{row(a,j),row(b,j),row(b,j+1),row(a,j+1)};
                    bool handled=false;
                    if(j==1 && a.z>=-.731f*L && b.z<=.731f*L && body!=10){
                        const float frontDoor=(body==8?.63f:body==9?.49f:body==12?-.04f:.07f)*L;
                        const float rearDoor=(body==2||body==3||body==5||body==6||body==9)?-.32f*L:-2*L;
                        for(float latch:{frontDoor,rearDoor}){
                            if(latch-.056f<=a.z || latch+.056f>=b.z)continue;
                            const float left=(latch-.055f-a.z)/(b.z-a.z),right=(latch+.055f-a.z)/(b.z-a.z);
                            auto handle=rect(surface,left,.79f,right,.88f);
                            frame(surface,handle,col,normal);
                            panel(handle,body==3||body==7?steel:0x353c3e,normal);handled=true;
                        }
                    }
                    if(!handled)panel(surface,col,normal);
                }
                const auto ia=Vec3{side*inner,a.edge,a.z},ib=Vec3{side*inner,b.edge,b.z};
                Vec3 towardWheel{0,-(b.z-a.z),b.edge-a.edge};
                quad(row(a,0),ia,ib,row(b,0),a.linerAfter?0x343b3c:0x454a49,towardWheel);
                if(a.linerAfter && b.z-a.z>.0001f)
                    quad(ia,ib,{side*inner,sill,b.z},{side*inner,sill,a.z},0x22292c,normal);
            }
        }
        quad({-inner,sill,-L},{inner,sill,-L},{inner,sill,L},{-inner,sill,L},0x33393b,{0,-1,0});
        std::array cuts{-L,-.73f*L,d.cabinRear*L,0.f,d.cabinFront*L,.73f*L,L};
        std::sort(cuts.begin(),cuts.end());
        for(size_t i=1;i<cuts.size();++i)for(int side:{-1,1}){
            auto a=cuts[i-1],b=cuts[i];
            quad({side*flank(a),height(a)-.035f,a},{side*flank(b),height(b)-.035f,b},
                 {side*cabX(b),height(b),b},{side*cabX(a),height(a),a},paintLip,{float(side),1,0});
        }
    }
    void lens(const Patch& p,Vec3 n,bool front){
        const bool round=front&&(body==3||body==7||body==10);
        const auto aperture=rect(p,.055f,.09f,.945f,.91f);
        frame(p,aperture,paint,n);
        // Cut the octagon out of the fascia itself. The small corner triangles
        // are the surrounding metal, so no complete face sits behind a lens.
        float cu=round?.26f:.11f,cv=round?.27f:.17f;
        std::array<Vec3,8> rim{uv(aperture,cu,0),uv(aperture,1-cu,0),uv(aperture,1,cv),uv(aperture,1,1-cv),
            uv(aperture,1-cu,1),uv(aperture,cu,1),uv(aperture,0,1-cv),uv(aperture,0,cv)};
        for(int i=0;i<4;++i)triangle(aperture[i],rim[(i*2+7)%8],rim[i*2],paint,n);
        auto mid=uv(aperture,.5f,.5f);
        std::array<Vec3,8> face{};
        for(int i=0;i<8;++i)face[i]=mid+(rim[i]-mid)*.86f-n*.008f;
        for(int i=0;i<8;++i){
            int k=(i+1)%8;
            quad(rim[i],rim[k],face[k],face[i],rubber,n);
            triangle(mid-n*.005f,face[i],face[k],front?(i==2?0xdfa658:0xe9e9cf):(i==2?0xd0794d:0xe54739),n);
        }
    }
    void end(int dir){
        float z=L*dir,top=height(z),x=flank(z),shoulder=top-.035f;
        float lampTop=shoulder-.034f;
        float lensH=body==7||body==10||body==3||body==9?.190f:body==8?.160f:body==11?.087f:.137f;
        const float lampBottom=lampTop-lensH;
        const float bumperTop=std::min(lampBottom-.014f,sill+.105f);
        for(int side:{-1,1}){
            auto at=[&](float u,float y){
                float w=x;
                if(y<sill+.04f)w=std::lerp(x-.024f,x,std::clamp((y-sill)/.04f,0.f,1.f));
                return Vec3{side*w*u,y,z};
            };
            const Vec3 n{0,0,float(dir)};
            float start=body==11?.48f:body==7?.54f:body==8?.69f:.53f;
            float finish=body==7?.82f:.96f;
            const std::array us{0.f,start,finish,1.f};
            const std::array ys{sill,sill+.040f,bumperTop,lampBottom,lampTop,shoulder};
            for(int j=0;j<5;++j)for(int k=0;k<3;++k){
                const bool split=j==3 || (j==2&&dir<0);
                if(!split&&k)continue;
                const float endU=split?us[k+1]:1.f;
                Patch p{at(us[k],ys[j]),at(endU,ys[j]),at(endU,ys[j+1]),at(us[k],ys[j+1])};
                if(j==3&&k==1){lens(p,n,dir>0);continue;}
                if(j==3&&k==0&&dir>0){
                    for(int slat=0;slat<3;++slat){
                        panel(rect(p,0,slat/3.f,1,(slat+.66f)/3.f),0x293034,n);
                        panel(rect(p,0,(slat+.66f)/3.f,1,(slat+1)/3.f),body==3||body==7?steel:0x41494b,n);
                    }
                }else {
                    unsigned color=j<2?(body==3||body==7?steel:rubber):j==2?bodyShade:paint;
                    if(k==0&&j==2&&dir<0){
                        auto lower=rect(p,0,.10f,.40f,.87f);
                        panel(lower,0xc0ad77,n);
                        panel(rect(p,0,0,.4f,.10f),color,n);panel(rect(p,0,.87f,.4f,1),color,n);
                        panel(rect(p,.4f,0,1,1),color,n);
                    }else panel(p,color,n);
                }
            }
            quad(at(0,shoulder),at(1,shoulder),{side*cabX(z),top,z},{0,top,z},paintLip,n);
            if(body==7&&dir>0){
                const float w=cabX(z),h=.19f;
                Patch grille{{{0,top,z},{side*w*.54f,top,z},{side*w*.54f,top+h,z},{0,top+h,z}}};
                for(int k=0;k<3;++k){
                    panel(rect(grille,k/3.f,0,(k+.76f)/3.f,1),0x424a48,n);
                    panel(rect(grille,(k+.76f)/3.f,0,(k+1)/3.f,1),steel,n);
                }
                triangle({side*w*.54f,top,z},{side*w*.69f,top,z},{side*w*.54f,top+h,z},paint,n);
            }
        }
    }
    void roof(){
        const float za=d.roofRear*L,zb=d.roofFront*L,wr=W*d.roofWidth;
        for(int side:{-1,1}){
            float rise=body==8?.022f:.036f;
            quad({side*wr,H-rise,za},{side*wr,H-rise,zb},{side*wr*.86f,H,zb},{side*wr*.86f,H,za},paintLip,{0,1,0});
            quad({0,H,za},{0,H,zb},{side*.86f*wr,H,zb},{side*.86f*wr,H,za},paint,{0,1,0});
        }
    }
    void cabin(){
        const float base=cabX(0),wr=W*d.roofWidth,rise=body==8?.022f:.036f;
        const float za=d.cabinRear*L,zb=d.cabinFront*L,ra=d.roofRear*L,rb=d.roofFront*L;
        for(int side:{-1,1}){
            const Vec3 n{float(side),0,0};
            Patch flank{{{side*base,belt,za},{side*base,belt,zb},{side*wr,H-rise,rb},{side*wr,H-rise,ra}}};
            const float division=body==1||body==11?.36f:body==12?.21f:body==4?.43f:.48f;
            std::array<float,4> stops{0,d.panes==3?.34f:division,d.panes==3?.64f:1,1};
            for(int i=0;i<d.panes;++i){
                auto p=rect(flank,stops[i],0,stops[i+1],1);
                if(body==8&&i<2)recess(p,n);
                else if(body==12&&i==0)panel(p,paint,n);
                else window(p,n);
            }
        }
        for(int dir:{-1,1}){
            float z=dir>0?zb:za,rz=dir>0?rb:ra;
            Vec3 n{0,.25f,float(dir)};
            Patch shell{{{-base,belt,z},{base,belt,z},{wr,H-rise,rz},{-wr,H-rise,rz}}};
            if(dir<0&&body==8){
                recess(rect(shell,0,0,.5f,1),{0,0,-1});recess(rect(shell,.5f,0,1,1),{0,0,-1});
            }else if(body==7&&dir<0){
                auto pane=rect(shell,.16f,.20f,.84f,.86f);frame(shell,pane,paint,n);window(pane,n);
            }else window(shell,n,dir>0);
            Patch lip{{{-wr,H-rise,rz},{wr,H-rise,rz},{wr*.86f,H,rz},{-wr*.86f,H,rz}}};
            panel(lip,paintLip,n);
        }
        roof();
    }
    void bed(float rear,float front,float depth){
        const float za=rear*L,zb=front*L;
        float y=std::min(height(za),height(zb))-depth;
        const float inset=body==12?.095f:.10f;
        for(int side:{-1,1}){
            auto outer=[&](float z){return Vec3{side*cabX(z),height(z),z};};
            auto rim=[&](float z){return Vec3{side*(cabX(z)-inset),height(z),z};};
            const float ra=za+inset,rb=zb-inset;
            const auto back=outer(za),nose=outer(zb),a=rim(ra),b=rim(rb);
            const auto ia=Vec3{a.x,y,ra},ib=Vec3{b.x,y,rb};
            // The pickup rail follows the same change in plan width as the
            // stamped rear quarter. The inner rail remains a straight channel.
            if(za<-.73f*L && -.73f*L<zb){
                float u=(-.73f*L-za)/(zb-za);auto mid=outer(-.73f*L),in=a*(1-u)+b*u;
                quad(back,mid,in,a,paintLip,{0,1,0});quad(mid,nose,b,in,paintLip,{0,1,0});
            }else quad(back,nose,b,a,paintLip,{0,1,0});
            quad(back,a,{0,a.y,ra},{0,back.y,za},paint,{0,1,0});
            quad(nose,b,{0,b.y,rb},{0,nose.y,zb},paint,{0,1,0});
            quad(a,b,ib,ia,rubber,{-float(side),0,0});
            quad(a,ia,{0,y,ra},{0,a.y,ra},rubber,{0,0,1});
            quad(b,ib,{0,y,rb},{0,b.y,rb},rubber,{0,0,-1});
            for(int i=0;i<3;++i){
                float u=i/3.f,v=(i+1)/3.f;
                quad({ia.x*u,y,ra},{ia.x*v,y,ra},{ib.x*v,y,rb},{ib.x*u,y,rb},i%2?0x4b5352:0x424a48,{0,1,0});
            }
        }
    }
    void rollHoop(float x,float z){
        // Miter the two bends with shared cross-sections. All three lengths
        // form one closed tube and the feet terminate inside the tub rail.
        constexpr int sides=8;constexpr float radius=.032f;
        const float top=H-radius,foot=belt-.019f;
        std::array<std::array<Vec3,sides>,4> rings{};
        for(int i=0;i<sides;++i){
            float dx=radius*std::cos(i*2*iron::pi/sides),dz=radius*std::sin(i*2*iron::pi/sides);
            rings[0][i]={-x+dx,foot,z+dz};rings[1][i]={-x+dx,top-dx,z+dz};
            rings[2][i]={x-dx,top-dx,z+dz};rings[3][i]={x-dx,foot,z+dz};
        }
        for(int i=0;i<sides;++i){int k=(i+1)%sides;
            for(int j=0;j<3;++j){
                const float a=(i+.5f)*2*iron::pi/sides;
                Vec3 n{(j==0?1.f:j==2?-1.f:0.f)*std::cos(a),j==1?-std::cos(a):0.f,std::sin(a)};
                quad(rings[j][i],rings[j][k],rings[j+1][k],rings[j+1][i],0x485354,n);
            }
            triangle({-x,foot,z},rings[0][i],rings[0][k],0x485354,{0,-1,0});
            triangle({x,foot,z},rings[3][i],rings[3][k],0x485354,{0,-1,0});
        }
    }
    void openCab(){
        // The visible interior is a sunken tub. Each seat has a seat cushion
        // and a sloping upright back; a single continuous U hoop sits behind.
        bed(d.cabinRear,d.cabinFront,.28f);
        const float x=W*d.roofWidth,za=d.cabinFront*L,zb=d.roofFront*L;
        const float zbar=-.34f*L;
        for(int side:{-1,1}){
            const float cx=side*.39f*W,half=.225f*W,back=-.24f*L,front=.066f*L;
            std::array<std::array<float,2>,6> section{{{front,belt-.24f},{front,belt-.09f},{back+.10f,belt-.08f},
                {back,belt+.19f},{back-.09f,belt+.19f},{back-.09f,belt-.24f}}};
            for(int j=0;j<6;++j){int k=(j+1)%6;auto a=section[j],b=section[k];
                quad({cx-half,a[1],a[0]},{cx+half,a[1],a[0]},{cx+half,b[1],b[0]},{cx-half,b[1],b[0]},j==2?0x536064:0x3f494a,{0,a[0]-b[0],b[1]-a[1]});
            }
            for(int hand:{-1,1})for(auto f:{std::array{0,1,2},std::array{0,2,5},std::array{2,3,4},std::array{2,4,5}}){
                auto vertex=[&](int i){return Vec3{cx+hand*half,section[i][1],section[i][0]};};
                triangle(vertex(f[0]),vertex(f[1]),vertex(f[2]),0x343b3c,{float(hand),0,0});
            }
        }
        rollHoop(x,zbar);
        // Windscreen has a closed back and edge so it also reads from behind.
        Patch front{{{-cabX(za),belt,za},{cabX(za),belt,za},{x,H-.055f,zb},{-x,H-.055f,zb}}};
        Patch back=front;for(auto& v:back)v.z-=.028f;
        window(front,{0,.2f,1},true);window(back,{0,-.2f,-1});
        for(int j=0;j<4;++j){int k=(j+1)%4;Vec3 n=j==0?Vec3{0,-1,0}:j==2?Vec3{0,1,0}:Vec3{j==1?1.f:-1.f,0,0};
            quad(front[j],front[k],back[k],back[j],rubber,n);}
    }
public:
    std::vector<Tri> triangles;
    float radius;
    Shell(int body,const TrafficSpec& spec):body(body),d(designs[body]),W(spec.width*.5f),L(spec.length*.5f),H(spec.height),axleZ(spec.halfWheelbase()),
        sill(d.radius*(body==9||body==10?.76f:.58f)),belt(H*d.belt),inner(W*.60f),radius(d.radius){}
    void build(){
        lowerBody();end(-1);end(1);
        for(int dir:{-1,1}){
            float end=dir>0?d.cabinFront:d.cabinRear;
            std::vector<float> z{end,float(dir)};
            for(float q:{.73f,.90f})if(q>dir*end+.001f)z.push_back(dir*q);
            std::sort(z.begin(),z.end());
            for(size_t j=1;j<z.size();++j)deck(L*z[j-1],L*z[j],dir);
        }
        if(body==10)openCab();else cabin();
        if(body==12)bed(-1,d.cabinRear,.27f);
    }
};
}
