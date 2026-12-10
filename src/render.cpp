#include "render.hpp"
#include <algorithm>
#include <cmath>

namespace fz {
using iron::Vec3;
namespace {
float dot3(Vec3 a,Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
Vec3 unit(Vec3 v) { return v * (1.f/iron::length(v)); }
void triangle(iron::WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 col) {
    m.push_back({a,col}); m.push_back({b,col}); m.push_back({c,col});
}
void quad(iron::WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Vec3 col) {
    triangle(m,a,b,c,col); triangle(m,a,c,d,col);
}
void beacon(iron::WorldMesh& m,const Gate& g,float width,float time) {
    const Vec3 right{std::cos(g.yaw),0,-std::sin(g.yaw)};
    const Vec3 forward{std::sin(g.yaw),0,std::cos(g.yaw)};
    const Vec3 orange{1,.38f,.06f}, cream{1,.92f,.65f};
    const Vec3 center{g.x,groundHeight(g.x,g.z),g.z};
    for (float side : {-1.f,1.f}) {
        auto bottom=center+right*(width*side);
        bottom.y=groundHeight(bottom.x,bottom.z);
        for (int i=0;i<5;++i) {
            Vec3 a=bottom+Vec3{0,i*.8f,0}, b=a+Vec3{0,.8f,0};
            quad(m,a-right*.13f,a+right*.13f,b+right*.13f,b-right*.13f,i%2 ? cream : orange);
            quad(m,a-forward*.13f,a+forward*.13f,b+forward*.13f,b-forward*.13f,i%2 ? cream : orange);
        }
        auto top=bottom+Vec3{0,3.8f,0};
        triangle(m,top,top+Vec3{0,-1.05f,0},top-right*side*.9f,orange);
    }
    Vec3 tip=center+Vec3{0,4.25f+std::sin(time*3)*.18f,0};
    triangle(m,tip,tip-right*.55f+Vec3{0,.75f,0},tip+right*.55f+Vec3{0,.75f,0},cream);
}
void shadow(iron::WorldMesh& m,float x,float z,float yaw,float w,float l) {
    const Vec3 r{std::cos(yaw)*w,0,-std::sin(yaw)*w}, f{std::sin(yaw)*l,0,std::cos(yaw)*l};
    auto p=[&](Vec3 off) {return Vec3{x+off.x,groundHeight(x+off.x,z+off.z)+.058f,z+off.z};};
    quad(m,p(r+f),p(f-r),p((r+f)*-1),p(r-f),{.085f,.075f,.079f});
}
}

avp::Matrix Camera::projection() const {
    // Chase view uses a +Z-forward world with +X on the driver's right.
    const avp::Matrix view{right.x,up.x,forward.x,0,right.y,up.y,forward.y,0,right.z,up.z,forward.z,0,
                          -dot3(right,eye),-dot3(up,eye),-dot3(forward,eye),1};
    constexpr float n=.22f,f=1700.f;
    avp::Matrix p{};
    p[0]=1/(aspect*slope); p[5]=1/slope; p[10]=(f+n)/(f-n); p[11]=1; p[14]=-2*f*n/(f-n);
    return avp::multiply(p,view);
}

Camera chaseCamera(const Game& g,float yaw,float aspect) {
    float speed=std::hypot(g.car.vx,g.car.vz);
    Vec3 heading{std::sin(yaw),0,std::cos(yaw)};
    const Vec3 focus{g.car.x,g.car.y+1.f,g.car.z};
    float distance=7.6f+std::min(speed*.045f,1.4f);
    // Keep the chase camera between the player and any intervening buildings.
    for (const auto& box : colliders()) {
        float entry=0,exit=distance;
        auto slab=[&](float p,float v,float lo,float hi) {
            if (std::abs(v)<.00001f) return p>=lo && p<=hi;
            float a=(lo-p)/v,b=(hi-p)/v;
            if (a>b) std::swap(a,b);
            entry=std::max(entry,a); exit=std::min(exit,b);
            return entry<=exit;
        };
        if (slab(focus.x,-heading.x,box.minX-.18f,box.maxX+.18f) &&
            slab(focus.z,-heading.z,box.minZ-.18f,box.maxZ+.18f))
            distance=std::max(.35f,std::min(distance,entry-.15f));
    }
    Vec3 eye=focus-heading*distance+Vec3{0,2.1f+.09f*distance,0};
    eye.y=std::max(eye.y,groundHeight(eye.x,eye.z)+1.2f);
    eye.x+=std::sin(g.worldTime*70)*.11f*g.crashFlash;
    Vec3 forward=unit(focus+heading*4.f-eye);
    Vec3 right=unit({forward.z,0,-forward.x});
    Vec3 up{right.z*forward.y,forward.z*right.x-forward.x*right.z,-right.x*forward.y};
    return {eye,right,up,forward,aspect,.50f+std::min(speed*.0018f,.08f)+(g.boosting?.035f:0.f)};
}

Camera seatCamera(const Game& g) {
    const float s=std::sin(g.car.yaw),c=std::cos(g.car.yaw);
    Vec3 right{c,0,-s},forward{s,0,c};
    Vec3 origin=Vec3{g.car.x,g.car.y+1.33f,g.car.z} + right*(-.30f);
    return {origin,right,{0,1,0},forward,1.56f,.58f};
}

namespace {
void cockpit(iron::WorldMesh& mesh,const Game& g) {
    // All dimensions are metres in the seated driver's local frame.
    auto cam=seatCamera(g);
    auto point=[&](float x,float y,float z){return cam.eye+cam.right*x+cam.up*y+cam.forward*z;};
    const Vec3 enamel{.87f,.30f,.12f},cream{.92f,.85f,.68f},dash{.10f,.12f,.135f};
    quad(mesh,point(-.61f,-.41f,.84f),point(1.23f,-.41f,.84f),
         point(1.12f,-.62f,2.05f),point(-.54f,-.62f,2.05f),enamel);
    quad(mesh,point(-.21f,-.40f,.85f),point(-.02f,-.40f,.85f),
         point(-.04f,-.61f,2.05f),point(-.20f,-.61f,2.05f),cream);
    quad(mesh,point(-.70f,-.32f,.66f),point(1.30f,-.32f,.66f),
         point(1.25f,-.41f,.88f),point(-.65f,-.41f,.88f),dash);
    quad(mesh,point(-.70f,-.59f,.61f),point(1.30f,-.59f,.61f),
         point(1.30f,-.32f,.66f),point(-.70f,-.32f,.66f),dash*.62f);
    const float turn=g.car.steeringAngle*5.7f;
    auto rim=[&](float a,float r) {
        float rise=r*std::cos(a);
        return point(r*std::sin(a),-.295f+rise,.49f+rise*.35f);
    };
    for (int i=0;i<32;++i) {
        float a=turn+2*iron::pi*i/32,b=turn+2*iron::pi*(i+1)/32;
        quad(mesh,rim(a,.184f),rim(b,.184f),rim(b,.16f),rim(a,.16f),i==0?cream:dash*.43f);
    }
    for (float a:{1.32f,3.1416f,4.96f}) {
        a+=turn;
        quad(mesh,rim(a-.14f,.177f),rim(a+.14f,.177f),rim(a+.86f,.037f),rim(a-.86f,.037f),dash);
    }
    for (int i=0;i<8;++i)
        triangle(mesh,rim(0,0),rim(i*iron::pi/4,.043f),rim((i+1)*iron::pi/4,.043f),enamel);
}
}
Scene::Scene(const std::filesystem::path& assets):scenery(staticWorld()),models(assets),hud(assets/"type") {
    vertices.reserve(48000);
}
const iron::WorldMesh& Scene::build(const Camera& cam,const Game& g,HudOptions options) {
    vertices.clear();
    if (const auto* gate=g.target()) beacon(vertices,*gate,g.mode==Mode::Rally?5.5f:7.5f,g.worldTime);
    for (size_t i=0;i<g.mayhem.actors.size();++i) {
        const auto& actor=g.mayhem.actors[i];
        if (!actor.active) continue;
        const Vec3 p{actor.x,groundHeight(actor.x,actor.z),actor.z};
        if (actor.kind==ActorKind::Traffic) {
            static constexpr Vec3 colors[]={{.46f,.8f,1.f},{.96f,.86f,.42f},{.48f,1,.72f},{.63f,.68f,.9f}};
            shadow(vertices,p.x,p.z,actor.yaw,1.02f,2.1f);
            models.append(vertices,ModelKind::Car,p,actor.yaw,0,actor.wrecked?.27f:0.f,
                          actor.wrecked?Vec3{.35f,.32f,.31f}:colors[i%4]);
        } else if (actor.kind==ActorKind::Pedestrian) {
            models.append(vertices,ModelKind::Pedestrian,p,actor.yaw,0,0,{1,1,1},.5f+.5f*std::sin(g.worldTime*5+i));
        } else models.append(vertices,ModelKind::Crate,p,actor.yaw);
    }
    for (const auto& e:g.mayhem.effects) {
        Vec3 p{e.x,groundHeight(e.x,e.z)+e.y+.065f,e.z}, col{e.r,e.g,e.b};
        float r=e.size;
        if (e.kind==EffectKind::Splat) {
            quad(vertices,p+Vec3{-r,0,0},p+Vec3{-.2f*r,0,r*.63f},p+Vec3{r,0,r*.1f},p+Vec3{.2f*r,0,-r*.68f},col);
        } else {
            auto h=cam.right*r, v=cam.up*r;
            triangle(vertices,p-h,p+v,p+h,col);
            triangle(vertices,p-h,p+h,p-v,col*.84f);
        }
    }
    GhostSample ghost;
    if (g.ghostAt(g.elapsed,ghost) && std::hypot(ghost.x-g.car.x,ghost.z-g.car.z)>2.7f)
        models.append(vertices,ModelKind::Car,{ghost.x,ghost.y,ghost.z},ghost.yaw,ghost.pitch,ghost.roll,{.32f,.84f,1});
    shadow(vertices,g.car.x,g.car.z,g.car.yaw,1.04f,2.18f);
    if (options.vr) cockpit(vertices,g);
    else models.append(vertices,ModelKind::Car,{g.car.x,g.car.y,g.car.z},g.car.yaw,g.car.pitch,g.car.roll);
    hud.append(vertices,cam,g,options);
    return vertices;
}
#ifndef __ANDROID__
void Scene::draw(xr64::Engine& engine,const Camera& cam,const Game& g,HudOptions options) {
    const auto& moving=build(cam,g,options);
    combined.assign(scenery.begin(),scenery.end());
    combined.insert(combined.end(),moving.begin(),moving.end());
    if (submitted) engine.release(submitted);
    submitted=engine.upload(combined);
    engine.show(submitted);
    engine.view(cam.projection());
}
#endif
}
