#include "cockpit.hpp"
#include "arms.hpp"
#include <algorithm>
#include <cmath>

namespace fz {
using iron::Vec3;
namespace {
void quad(iron::WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Vec3 col) {
    for(auto p:{a,b,c,a,c,d}) m.push_back({p,col});
}
}
const Cabin& cabinForCar(int modelIndex) {
    // Front stations follow longitudinal sections through the shipped MD3s:
    // around the glass/bonnet break and just below the glass/roof break.
    // The prototype has a centred seat; the Tundra has a free-standing screen.
    using enum CabinTrim;
    static constexpr std::array<Cabin,carCount> cabins{{
        {.84f,.64f,.99f,1.51f,.88f,.30f,-.89f,-.30f,1.32f,-.11f,1.09f,Rally}, // Cinder
        {.88f,.61f,.90f,1.39f,.84f,.21f,-.91f,-.29f,1.20f,-.16f,1.05f,Touring}, // Vela
        {.95f,.80f,1.13f,1.88f,.95f,.39f,-1.34f,-.33f,1.58f,-.01f,1.25f,Touring}, // Larch
        {.96f,.80f,1.09f,1.83f,.94f,.22f,-1.14f,-.33f,1.56f,-.16f,1.28f,Vintage}, // Meridian
        {.91f,.69f,1.15f,1.93f,.94f,.36f,-.61f,-.29f,1.65f,-.02f,1.35f,Rally}, // Pika
        {.98f,.84f,1.24f,1.99f,1.35f,.64f,-1.12f,-.34f,1.75f,.15f,1.38f,Touring}, // Kestrel
        {.96f,.75f,1.12f,1.70f,.75f,.18f,-1.02f,-.33f,1.47f,-.20f,1.24f,Utility}, // Union
        {.78f,.76f,1.25f,2.38f,.46f,.34f,-.97f,-.27f,1.97f,-.36f,1.64f,Vintage}, // Brass
        {1.01f,.94f,1.34f,2.57f,1.48f,1.13f,-.37f,-.34f,2.05f,.59f,1.57f,Utility}, // Parcel
        {1.06f,.89f,1.25f,2.02f,2.14f,1.67f,-.77f,-.36f,1.79f,1.11f,1.46f,Utility}, // Nomad
        {.89f,.72f,1.29f,2.10f,.61f,.30f,-.71f,-.33f,1.75f,-.20f,1.46f,Utility,true}, // Tundra
        {.91f,.52f,.79f,1.27f,.99f,.21f,-.80f,-.30f,1.11f,-.16f,.93f,Touring}, // Solstice
        {.93f,.79f,1.05f,1.74f,.99f,.30f,-.64f,-.34f,1.49f,-.05f,1.06f,Utility}, // Breakwater
        {.90f,.69f,.96f,1.43f,.88f,.29f,-.93f,-.31f,1.20f,-.14f,1.03f,Rally}, // Switchback
        {.93f,.79f,1.24f,1.93f,.99f,.30f,-.64f,-.34f,1.68f,-.05f,1.25f,Rally}, // Outrider
        {.61f,.39f,.66f,1.21f,.89f,.11f,-.70f,.00f,1.02f,-.30f,.71f,Prototype}, // Vector
    }};
    return cabins[modelIndex>=0 && modelIndex<carCount?modelIndex:0];
}

iron::Vec3 Cabin::windscreen(float horizontal,float height) const {
    const float v=std::clamp(height,0.f,1.f);
    const float h=.88f*v;
    const float width=std::lerp(halfWidth-.075f,roofHalfWidth-.038f,v);
    return local(std::clamp(horizontal,-1.f,1.f)*width,std::lerp(cowlY,roof,h),
                 std::lerp(scuttle,header,h));
}

const CabinFinish& cabinFinish(CabinTrim trim) {
    static constexpr std::array<CabinFinish,5> finishes{{
        {{.115f,.135f,.14f},{.16f,.19f,.21f},{.84f,.43f,.11f},.167f,.017f,.32f,3},
        {{.17f,.18f,.19f},{.27f,.26f,.24f},{.55f,.52f,.43f},.178f,.017f,.44f,3},
        {{.16f,.18f,.16f},{.24f,.27f,.22f},{.49f,.52f,.44f},.19f,.016f,.60f,2},
        {{.26f,.145f,.080f},{.32f,.22f,.13f},{.72f,.55f,.30f},.188f,.012f,.51f,4},
        {{.095f,.115f,.145f},{.14f,.19f,.24f},{.20f,.68f,.78f},.149f,.019f,.22f,3}
    }};
    return finishes[static_cast<size_t>(trim)];
}

Material fasciaMaterial(CabinTrim trim) {
    if(trim==CabinTrim::Vintage) return Material::Walnut;
    if(trim==CabinTrim::Prototype || trim==CabinTrim::Rally) return Material::BrushedAlloy;
    return Material::Vinyl;
}

GearLever gearLever(const Cabin& cabin,int gear,bool manual) {
    // Tall utility dashboards carry a column selector. A tunnel-mounted lever
    // stays ahead of the passenger cushion, including the prototype's tandem controls.
    const bool column=cabin.trim==CabinTrim::Utility && !manual;
    if(column) {
        const Vec3 pivot{.063f,-.409f,.573f};
        const float range=gear<0?.045f:gear==0?.019f:-.012f;
        return {pivot,pivot+Vec3{.137f,.061f+range,-.041f},true};
    }
    const float x=cabin.trim==CabinTrim::Prototype?.216f:std::clamp(-cabin.seatX,.235f,.32f);
    const Vec3 pivot{x,-.585f,.437f};
    const int gate=std::clamp(gear-1,0,6);
    const float across=manual?(gear<0?.043f:gear==0?0.f:.025f*(gate/2-1)):0.f;
    const float reach=manual?(gear<0?-.044f:gear==0?0.f:gear%2?.043f:-.043f):
                             (gear<0?.045f:gear==0?.014f:-.022f);
    return {pivot,pivot+Vec3{across,cabin.trim==CabinTrim::Vintage?.215f:.171f,reach},false};
}

Camera seatCamera(const Game& g) {
    const auto& cabin=cabinForCar(g.car.modelIndex);
    const auto& car=g.car;
    const auto pose=actorModelMatrix({car.x,car.y,car.z},car.yaw,car.pitch,car.roll);
    const float height=cabin.seatY+bodyLift(car.setup,car.tune);
    const auto eye=avp::point(pose,{cabin.seatX,height,cabin.seatZ});
    return {{eye[0],eye[1],eye[2]}, {pose[0],pose[1],pose[2]},
            {pose[4],pose[5],pose[6]}, {pose[8],pose[9],pose[10]}, 1.56f,.58f};
}

Camera desktopDriverView(const Camera& seat) {
    // A monitor crops the driver's peripheral view. Pitch the optical axis
    // independently of the physical seat so the approach road and wheel share the frame.
    constexpr float pitch=.175f;
    Camera view=seat;
    view.forward=seat.forward*std::cos(pitch)-seat.up*std::sin(pitch);
    view.up=seat.up*std::cos(pitch)+seat.forward*std::sin(pitch);
    view.slope=.73f;
    return view;
}

Vec3 rearMirrorMount(const Cabin& cabin) {
    // Fit the mounting pad to the upper glass while keeping the mirror in the
    // driver's upward sightline, including tall truck and vintage windscreens.
    constexpr float slope=.35f;
    const float h=(cabin.seatY+slope*(cabin.scuttle-cabin.seatZ)-cabin.cowlY)/
                  (cabin.roof-cabin.cowlY+slope*(cabin.scuttle-cabin.header));
    const auto center=cabin.windscreen(0,std::clamp(h/.88f,.58f,.96f));
    return center+Vec3{cabin.trim==CabinTrim::Prototype?.16f:0.f,0,0};
}

std::array<InstrumentSocket,4> instrumentSockets(const Cabin& cabin) {
    const float boost=std::min(.248f,cabin.halfWidth-cabin.seatX-.20f);
    return {{{-.09f,-.229f,.076f},{.09f,-.229f,.071f},
             {boost,-.245f,.049f},{boost+.121f,-.245f,.051f}}};
}

void appendInstrumentDeck(iron::WorldMesh& mesh,const Camera& cam,const Cabin& cabin) {
    const size_t start=mesh.size();
    const auto sockets=instrumentSockets(cabin);
    const std::array<float,5> edges{
        sockets.front().x-.107f,0.f,(sockets[1].x+sockets[2].x)*.5f,
        (sockets[2].x+sockets[3].x)*.5f,sockets.back().x+.070f};
    const std::array<float,5> tops{-.140f,-.138f,-.151f,-.173f,-.181f};
    const auto front=cabinFinish(cabin.trim).dash;
    const auto crown=front*1.14f;
    auto at=[&](float x,float y,float inset=0.f) {
        return Vec3{x,y,instrumentDepth(y)+inset};
    };
    auto back=[&](float x,float y) { return at(x,y-.051f,.115f); };
    auto shoulder=[&](float x,float y,float width) {
        const auto top=at(x,y),heel=at(x,dashTop),tip=at(x+width,dashTop);
        const auto rear=back(x,y),rearHeel=at(x,dashTop-.055f,.12f);
        const auto rearTip=at(x+width,dashTop-.055f,.12f);
        for(auto p:{top,heel,tip}) mesh.push_back({p,front});
        quad(mesh,top,tip,rearTip,rear,crown);
        for(auto p:{rear,rearTip,rearHeel}) mesh.push_back({p,front*.71f});
    };
    shoulder(edges.front(),tops.front(),-.073f);
    shoulder(edges.back(),tops.back(),.059f);
    for(size_t cell=0;cell<sockets.size();++cell) {
        const auto socket=sockets[cell];
        const float left=edges[cell],right=edges[cell+1],topL=tops[cell],topR=tops[cell+1];
        const float slope=(topR-topL)/(right-left);
        const std::array<Vec3,4> corners{
            at(right,topR),at(right,dashTop),at(left,dashTop),at(left,topL)};
        const auto topA=corners[3],topB=corners[0];
        const auto backA=back(left,topL),backB=back(right,topR);
        quad(mesh,topA,topB,backB,backA,crown);
        quad(mesh,backA,backB,at(right,dashTop-.055f,.12f),at(left,dashTop-.055f,.12f),front*.71f);

        struct Rim {Vec3 hole,boundary; int edge;};
        auto rim=[&](int section) {
            const float angle=2*iron::pi*section/socket.segments();
            const float dx=std::sin(angle),dy=std::cos(angle);
            float reach=2.f;
            int edge=0;
            auto hit=[&](float numerator,float denominator,int side) {
                if(denominator<=1e-5f) return;
                const float t=numerator/denominator;
                if(t<reach) {reach=t;edge=side;}
            };
            hit(topL+slope*(socket.x-left)-socket.y,dy-slope*dx,0);
            hit(right-socket.x,dx,1);
            hit(socket.y-dashTop,-dy,2);
            hit(socket.x-left,-dx,3);
            return Rim{at(socket.x+dx*socket.radius,socket.y+dy*socket.radius),
                       at(socket.x+dx*reach,socket.y+dy*reach),edge};
        };
        auto prev=rim(0);
        for(int section=1;section<=socket.segments();++section) {
            const auto next=rim(section);
            quad(mesh,prev.hole,prev.boundary,next.boundary,next.hole,front);
            if(prev.edge!=next.edge)
                for(auto p:{prev.boundary,corners[prev.edge],next.boundary}) mesh.push_back({p,front});
            prev=next;
        }
    }
    // Generate UVs before placing the binnacle in world coordinates. Material
    // grain stays fixed on a panel through chassis pitch and stereo head motion.
    for(size_t i=start;i<mesh.size();++i) {
        auto& vertex=mesh[i];
        const Vec3 p=vertex.position;
        vertex.u=p.x/.45f; vertex.v=(p.y+.8f*p.z)/.31f;
        vertex.textured=3; vertex.oneSided=float(fasciaMaterial(cabin.trim));
        vertex.position=cam.eye+cam.right*p.x+cam.up*p.y+cam.forward*p.z;
    }
}

std::array<Mirror,3> cockpitMirrors(const Camera& cam,int modelIndex) {
    const auto& cabin=cabinForCar(modelIndex);
    auto point=[&](Vec3 p){return cam.eye+cam.right*p.x+cam.up*p.y+cam.forward*p.z;};
    auto make=[&](Vec3 local,Vec3 attachment,Vec3 aim,float w,float h,float widen,int x,int y,int px,int py) {
        const auto center=point(local);
        // The surface normal bisects the rays to the driver and the rearward subject.
        const auto rearward=cam.right*aim.x+cam.up*aim.y+cam.forward*aim.z;
        const auto n=iron::unit(iron::unit(rearward)+iron::unit(cam.eye-center));
        const auto right=iron::unit(iron::cross(n,cam.up));
        return Mirror{center,right,iron::unit(iron::cross(right,n)),n,point(attachment),w*.5f,h*.5f,widen,x,y,px,py};
    };
    const auto rearMount=rearMirrorMount(cabin);
    auto side=[&](float sign,int atlasX) {
        const auto mount=cabin.local(sign*cabin.halfWidth,cabin.cowlY,cabin.scuttle);
        return make(mount+Vec3{sign*.159f,.117f,.052f},mount,{sign*.38f,-.085f,-1},
                    .245f,.125f,1.75f,atlasX,128,235,126);
    };
    const float rearWidth=std::clamp(.39f*rearMount.z,.205f,.275f);
    return {make(rearMount+Vec3{0,-.053f,-.076f},rearMount,{0,-.045f,-1},rearWidth,.27f*rearWidth,1,1,1,414,122),
            side(-1,1),side(1,241)};
}
Vec3 projectionEye(const avp::Matrix& m,Vec3 fallback) {
    // At a perspective eye the clip-space x, y and w planes intersect at zero.
    const std::array<double,3> a{m[0],m[4],m[8]},b{m[1],m[5],m[9]},c{m[3],m[7],m[11]};
    auto cross=[](auto u,auto v){return std::array{u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};};
    const auto bc=cross(b,c),ca=cross(c,a),ab=cross(a,b);
    const double det=a[0]*bc[0]+a[1]*bc[1]+a[2]*bc[2];
    if(std::abs(det)<1e-10) return fallback;
    auto component=[&](int i){return float((-m[12]*bc[i]-m[13]*ca[i]-m[15]*ab[i])/det);};
    return {component(0),component(1),component(2)};
}
avp::Matrix mirrorProjection(const Mirror& m,Vec3 eye) {
    const float distance=std::max(.035f,iron::dot(eye-m.center,m.normal));
    const auto reflected=eye-m.normal*(2.f*distance);
    const auto center=m.center-reflected;
    const auto r=m.right,u=m.up,f=m.normal;
    const avp::Matrix view{r.x,u.x,f.x,0,r.y,u.y,f.y,0,r.z,u.z,f.z,0,
                          -iron::dot(r,reflected),-iron::dot(u,reflected),-iron::dot(f,reflected),1};
    // Off-axis frustum through the glass. Its horizontal basis follows the driver's
    // right, giving the handedness of a mirror. Exterior convex glass widens the view.
    const float w=m.halfWidth*m.magnification,h=m.halfHeight*m.magnification;
    const float near=distance+.005f,far=1500.f;
    avp::Matrix p{};
    p[0]=distance/w; p[5]=distance/h; p[8]=-iron::dot(center,r)/w; p[9]=-iron::dot(center,u)/h;
    p[10]=(far+near)/(far-near); p[14]=-2*near*far/(far-near); p[11]=1;
    return avp::multiply(p,view);
}
void appendMirrorGeometry(iron::WorldMesh& frames,iron::WorldMesh& glass,const std::array<Mirror,3>& rig) {
    const Vec3 shell{.075f,.083f,.085f},edge{.18f,.19f,.19f};
    for(size_t i=0;i<rig.size();++i) {
        const auto& m=rig[i];
        const float u0=(m.x+.5f)/mirrorAtlasWidth,u1=(m.x+m.width-.5f)/mirrorAtlasWidth;
        const float v0=(m.y+.5f)/mirrorAtlasHeight,v1=(m.y+m.height-.5f)/mirrorAtlasHeight;
        std::array<iron::WorldVertex,4> panel{{{m.point(-1,-1),{1,1,1},u0,v0,1},{m.point(1,-1),{1,1,1},u1,v0,1},
                                               {m.point(1,1),{1,1,1},u1,v1,1},{m.point(-1,1),{1,1,1},u0,v1,1}}};
        for(int j:{0,1,2,0,2,3}) glass.push_back(panel[j]);
        const float wr=1+.009f/m.halfWidth,hr=1+.009f/m.halfHeight;
        std::array<Vec3,4> rim;
        for(int j=0;j<4;++j) {
            const auto d=panel[j].position-m.center;
            rim[j]=m.center+m.right*(iron::dot(d,m.right)*wr)+m.up*(iron::dot(d,m.up)*hr);
        }
        const auto back=m.normal*(-.031f);
        for(int j=0;j<4;++j) {
            const auto k=(j+1)%4;
            quad(frames,panel[j].position,panel[k].position,rim[k],rim[j],edge);
            quad(frames,rim[j],rim[k],rim[k]+back,rim[j]+back,shell);
        }
        quad(frames,rim[0]+back,rim[1]+back,rim[2]+back,rim[3]+back,shell);
        const auto anchor=(i==0?m.point(0,1):m.point(i==1?1:-1,-.28f))+back*.60f;
        const auto axis=iron::unit(m.mount-anchor);
        const auto across=iron::unit(iron::cross(axis,m.normal))*.016f;
        const auto thick=iron::unit(iron::cross(axis,across))*.014f;
        const auto end=m.mount+axis*.023f;
        const std::array<Vec3,4> section{across+thick,across*(-1.f)+thick,across*(-1.f)-thick,across-thick};
        for(size_t j=0;j<section.size();++j) {
            const auto a=section[j],b=section[(j+1)%section.size()];
            quad(frames,anchor+a,anchor+b,end+b,end+a,shell);
        }
    }
}
Instruments cockpitReadings(const Car& car) {
    return {int(std::lround(3.6f*std::hypot(car.vx,car.vz))),int(std::lround(car.rpm)),
            car.gear<0?"R":car.gear==0?"N":std::to_string(car.gear)};
}
}
