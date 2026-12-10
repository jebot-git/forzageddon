#include "render.hpp"
#include "atmosphere.hpp"
#include "materials.hpp"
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
    auto surface=driveSurface(x,z);
    Material mat=surface==Surface::Asphalt?Material::Asphalt:surface==Surface::Gravel?Material::Gravel:Material::Moor;
    float span=surface==Surface::Asphalt?1.8f:surface==Surface::Gravel?2.f:4.f;
    auto vertex=[&](Vec3 offset,float shade) {
        float px=x+offset.x,pz=z+offset.z;
        return iron::WorldVertex{{px,driveHeight(px,pz)+.058f,pz},{shade,shade,shade},px/span,pz/span,3,float(mat)};
    };
    constexpr int sides=12;
    auto edge=[&](int i,float scale,float shade) {
        float a=i*2.f*iron::pi/sides;
        return vertex((r*std::cos(a)+f*std::sin(a))*scale,shade);
    };
    auto center=vertex({},.30f);
    for(int i=0;i<sides;++i) {
        auto a=edge(i,.78f,.36f),b=edge(i+1,.78f,.36f),c=edge(i+1,1.10f,.79f),d=edge(i,1.10f,.79f);
        m.insert(m.end(),{center,a,b,a,d,c,a,c,b});
    }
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
    return {eye,right,up,forward,aspect,.50f+std::min(speed*.0018f,.08f)+(g.nitro.active?.035f:0.f)};
}

Camera seatCamera(const Game& g) {
    const float s=std::sin(g.car.yaw),c=std::cos(g.car.yaw);
    Vec3 right{c,0,-s},forward{s,0,c};
    const float height=1.33f+1.15f*(carSpec(g.car.modelIndex).cgHeight-.49f);
    const float cabForward=g.car.modelIndex==8 || g.car.modelIndex==9?.48f:0.f;
    Vec3 origin=Vec3{g.car.x,g.car.y+height,g.car.z}+right*(-.30f)+forward*cabForward;
    return {origin,right,{0,1,0},forward,1.56f,.58f};
}

namespace {
void crashObstacle(iron::WorldMesh& m,const Actor& actor) {
    Vec3 origin{actor.x,groundHeight(actor.x,actor.z),actor.z};
    float s=std::sin(actor.yaw),c=std::cos(actor.yaw);
    auto point=[&](float x,float y,float z) { return origin+Vec3{x*c+z*s,y,z*c-x*s}; };
    if (actor.halfWidth<1) {
        const Vec3 rubber{.095f,.105f,.12f}, tread{.18f,.19f,.21f};
        for (int level=0;level<3;++level) {
            float y=actor.height*level/3,h=actor.height/3;
            auto tire=[&](int side,float radius,float height) {
                float a=side*iron::pi/6;
                return point(std::cos(a)*radius,height,std::sin(a)*radius);
            };
            for (int j=0;j<12;++j) {
                float r=actor.halfWidth;
                quad(m,tire(j,r*.94f,y),tire(j+1,r*.94f,y),tire(j+1,r,y+h*.34f),tire(j,r,y+h*.34f),rubber);
                quad(m,tire(j,r,y+h*.34f),tire(j+1,r,y+h*.34f),tire(j+1,r*.95f,y+h),tire(j,r*.95f,y+h),j%3?tread:rubber);
                quad(m,tire(j,r*.95f,y+h),tire(j+1,r*.95f,y+h),tire(j+1,r*.5f,y+h),tire(j,r*.5f,y+h),rubber);
            }
        }
        return;
    }
    const float h=actor.height,w=actor.halfWidth,l=actor.halfLength;
    Vec3 red{.79f,.19f,.082f},ivory{.90f,.83f,.62f};
    quad(m,point(-w,h,-l*.5f),point(w,h,-l*.5f),point(w,h,l*.5f),point(-w,h,l*.5f),ivory);
    for (float side:{-1.f,1.f}) {
        quad(m,point(side*w,0,-l),point(side*w,0,l),point(side*w,h,l*.5f),point(side*w,h,-l*.5f),red*.75f);
        quad(m,point(-w,0,l*side),point(w,0,l*side),point(w,h,l*side*.5f),point(-w,h,l*side*.5f),red);
        for (float t:{-.82f,-.21f,.40f}) {
            float z=l*side;
            quad(m,point(w*t,.16f,z*.93f),point(w*(t+.25f),.16f,z*.93f),
                 point(w*(t+.48f),h*.89f,z*.575f),point(w*(t+.23f),h*.89f,z*.575f),ivory);
        }
    }
}

void roadMarks(iron::WorldMesh& mesh,const Mayhem& mayhem) {
    for (const auto& t:mayhem.tracks) {
        float dx=t.x1-t.x0,dz=t.z1-t.z0,len=std::hypot(dx,dz);
        if (len<.001f) continue;
        float width=t.width*.5f*std::clamp(t.strength,.24f,1.f)*std::min(1.f,t.life);
        float nx=dz*width/len,nz=-dx*width/len;
        auto at=[](float x,float z) {return Vec3{x,driveHeight(x,z)+.078f,z};};
        const Vec3 blood{.22f+.16f*t.strength,.024f,.043f};
        quad(mesh,at(t.x0-nx,t.z0-nz),at(t.x0+nx,t.z0+nz),at(t.x1+nx,t.z1+nz),at(t.x1-nx,t.z1-nz),blood);
    }
}

void showGibs(iron::WorldMesh& mesh,const ActorModels& models,const Mayhem& mayhem) {
    for (const Gib& g:mayhem.gibs) {
        const bool spectator=g.pedestrian==PedestrianStyle::Spectator;
        ModelKind model=spectator?ModelKind::SpectatorTorso:ModelKind::GibTorso;
        switch (g.kind) {
        case GibKind::Head: model=spectator?ModelKind::SpectatorHead:ModelKind::GibHead; break;
        case GibKind::Arm: model=spectator?(g.rightSide?ModelKind::SpectatorRightArm:ModelKind::SpectatorArm)
                                          :(g.rightSide?ModelKind::GibRightArm:ModelKind::GibArm); break;
        case GibKind::Leg: model=spectator?(g.rightSide?ModelKind::SpectatorRightLeg:ModelKind::SpectatorLeg)
                                          :(g.rightSide?ModelKind::GibRightLeg:ModelKind::GibLeg); break;
        case GibKind::Torso: break;
        }
        models.append(mesh,model,{g.x,g.y,g.z},g.yaw,g.pitch,g.roll);
    }
}

void glassMarks(iron::WorldMesh& m,const Game& g) {
    const auto cam=seatCamera(g);
    auto pane=[&](float x,float y) {
        return cam.eye+cam.right*x+cam.up*y+cam.forward*(.76f-.48f*y);
    };
    for (const auto& stain:g.mayhem.windshield) {
        float x=.28f+.70f*stain.x,y=-.016f+.28f*stain.y;
        float r=.58f*stain.size*std::sqrt(stain.strength);
        const Vec3 burgundy{.36f*stain.strength+.085f,.018f,.033f};
        auto petal=[&](int i) {
            float a=i*iron::pi/5.f,scale=(i%3==0?1.27f:.76f);
            return pane(x+std::cos(a)*r*scale,y+std::sin(a)*r*scale*.72f);
        };
        for (int j=0;j<10;++j) triangle(m,pane(x,y),petal(j),petal((j+1)%10),burgundy);
        triangle(m,pane(x-r*.32f,y),pane(x+r*.26f,y),pane(x+r*.1f,y-r*1.95f),burgundy);
        triangle(m,pane(x+r*1.17f,y+r*.69f),pane(x+r*1.56f,y+r*.64f),pane(x+r*1.43f,y+r*1.01f),burgundy);
    }
}

void serviceModel(iron::WorldMesh& mesh,const ActorModels& models,const Camera& cam,const Game& g,bool vr) {
    auto [x,y,w,split]=ServiceLayout::forAspect(cam.aspect);
    size_t begin=mesh.size();
    const bool locked=g.browsingLocked();
    models.appendCar(mesh,g.previewBody(),{},2.22f,.13f,0,locked?Vec3{.57f,.62f,.70f}:g.paintColor(),
                     locked?RallySetup::Tarmac:g.car.setup,locked?Damage{}:g.car.damage,0,std::array<float,4>{},
                     locked?VehicleTune{}:g.car.tune,locked?0:g.bodyKit);
    const float px=x+split*.50f, py=y+167.f, scale=std::min(57.f,split*.15f);
    for (size_t i=begin;i<mesh.size();++i) {
        auto p=mesh[i].position;
        float sx=px+p.x*scale,sy=py-(p.y*.94f+p.z*.31f)*scale;
        float d=vr?1.98f+(p.z*.94f-p.y*.31f)*.065f:.67f+(p.z*.94f-p.y*.31f)*.016f;
        mesh[i].position=cam.eye+cam.forward*d+
            cam.right*((sx-cam.aspect*360)/360*cam.slope*d)+cam.up*((360-sy)/360*cam.slope*d);
    }
}
void exhaustFlame(iron::WorldMesh& mesh,const Game& g) {
    const auto& car=g.car;
    const float sn=std::sin(car.yaw),cs=std::cos(car.yaw);
    const Vec3 forward{sn,0,cs},right{cs,0,-sn};
    const int springs=tuneIndex(car.tune,TuneItem::Suspension);
    const float lift=(car.setup==RallySetup::Raid?.135f:car.setup==RallySetup::Gravel?.052f:0.f)
                     +(springs==1?.103f:springs==2?-.065f:0.f);
    const float tail=-2.055f+.14f*car.damage.rear;
    const Vec3 root=Vec3{car.x,car.y+.29f+lift+std::sin(car.pitch)*tail,car.z}+forward*tail;
    const float length=.74f+.22f*std::sin(g.worldTime*70.f);
    for (float side:{-.67f,-.47f}) {
        const Vec3 base=root+right*side;
        const Vec3 tip=base-forward*length;
        for (int i=0;i<6;++i) {
            auto ring=[&](int j) {
                const float a=j*iron::pi/3;
                return base+right*(.058f*std::cos(a))+Vec3{0,.055f*std::sin(a),0};
            };
            triangle(mesh,ring(i),ring(i+1),tip,i%2?Vec3{.11f,.40f,1.f}:Vec3{.24f,.77f,1.f});
        }
    }
}

void cockpit(iron::WorldMesh& mesh,const Game& g) {
    // All dimensions are metres in the seated driver's local frame.
    auto cam=seatCamera(g);
    auto point=[&](float x,float y,float z){return cam.eye+cam.right*x+cam.up*y+cam.forward*z;};
    const Vec3 enamel=g.paintColor(),cream{.92f,.85f,.68f},dash{.10f,.12f,.135f};
    quad(mesh,point(-.70f,-.32f,.66f),point(1.30f,-.32f,.66f),
         point(1.25f,-.41f,.88f),point(-.65f,-.41f,.88f),dash);
    quad(mesh,point(-.70f,-.59f,.61f),point(1.30f,-.59f,.61f),
         point(1.30f,-.32f,.66f),point(-.70f,-.32f,.66f),dash*.62f);
    // The scuttle closes the cut at the base of the windscreen. The wiper
    // trough and blades bridge the visible bonnet and the dashboard.
    quad(mesh,point(-.70f,-.322f,.67f),point(1.25f,-.322f,.67f),
         point(1.23f,-.236f,1.08f),point(-.68f,-.236f,1.08f),dash*.65f);
    quad(mesh,point(-.68f,-.238f,1.06f),point(1.23f,-.238f,1.06f),
         point(1.21f,-.277f,1.45f),point(-.66f,-.277f,1.45f),enamel*.74f);
    for (float x:{-.61f,.22f}) {
        quad(mesh,point(x,-.247f,.995f),point(x+.012f,-.247f,.995f),
             point(x+.49f,-.230f,1.073f),point(x+.49f,-.228f,1.058f),dash*.32f);
    }
    // The binnacle sits behind the steering wheel. Its dials remain attached to
    // the chassis when the driver leans towards them in stereo.
    auto dial=[&](float x,float radius,float value) {
        const float y=-.296f,z=.642f;
        auto at=[&](float angle,float r,float dz) {
            return point(x+r*std::sin(angle),y+r*std::cos(angle),z+dz);
        };
        for (int i=0;i<24;++i) {
            float a=i*iron::pi/12,b=(i+1)*iron::pi/12;
            quad(mesh,at(a,radius,0),at(b,radius,0),at(b,radius*.86f,-.004f),
                 at(a,radius*.86f,-.004f),i<12?dash*1.7f:dash);
            triangle(mesh,at(0,0,-.004f),at(a,radius*.86f,-.004f),at(b,radius*.86f,-.004f),dash*.29f);
        }
        for (int i=0;i<=10;++i) {
            const float a=-2.20f+i*.44f;
            quad(mesh,at(a-.027f,radius*.62f,-.007f),at(a+.027f,radius*.62f,-.007f),
                 at(a+.027f,radius*.80f,-.007f),at(a-.027f,radius*.80f,-.007f),
                 i>=9?Vec3{1.f,.23f,.09f}:cream);
        }
        const float a=-2.20f+4.40f*std::clamp(value,0.f,1.f);
        triangle(mesh,at(a-1.6f,.004f,-.009f),at(a+1.6f,.004f,-.009f),at(a,radius*.72f,-.009f),{1,.33f,.08f});
    };
    dial(-.069f,.068f,g.car.rpm/8500.f);
    dial(.068f,.061f,std::hypot(g.car.vx,g.car.vz)*3.6f/220.f);
    for (float x:{.39f,.55f,.91f}) {
        quad(mesh,point(x-.066f,-.378f,.656f),point(x+.066f,-.378f,.656f),
             point(x+.066f,-.329f,.662f),point(x-.066f,-.329f,.662f),dash*.27f);
        for (int i=0;i<3;++i) {
            float y=-.37f+i*.015f;
            quad(mesh,point(x-.06f,y,.651f),point(x+.06f,y,.651f),
                 point(x+.06f,y+.005f,.651f),point(x-.06f,y+.005f,.651f),dash*1.7f);
        }
    }
    for (float x:{-.65f,1.22f}) {
        const float inset=x<0?.12f:-.15f;
        quad(mesh,point(x,-.63f,.71f),point(x+.042f,-.63f,.71f),
             point(x+inset+.046f,.4f,.42f),point(x+inset,.4f,.42f),dash*.72f);
    }
    // Header, door cards and footwell connect the instrument panel to the cab
    // when a headset user leans sideways or looks down.
    quad(mesh,point(-.54f,.397f,.421f),point(1.13f,.397f,.421f),
         point(1.13f,.444f,.38f),point(-.54f,.444f,.38f),dash*.62f);
    for (float x:{-.67f,1.24f}) {
        quad(mesh,point(x,-.35f,.71f),point(x,-.35f,-.87f),
             point(x,-.83f,-.87f),point(x,-.83f,.71f),dash*.54f);
        quad(mesh,point(x,-.346f,.71f),point(x,-.346f,-.87f),
             point(x+.025f,-.33f,-.87f),point(x+.025f,-.33f,.71f),dash*1.12f);
    }
    quad(mesh,point(-.68f,-.78f,-.86f),point(1.25f,-.78f,-.86f),
         point(1.25f,-.64f,.68f),point(-.68f,-.64f,.68f),dash*.31f);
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
void Scene::appendBonnet(const Game& g) {
    const auto& d=g.car.damage;
    const BonnetKey key{g.body,g.car.setup,g.car.tune,g.paint,g.bodyKit,d.front,d.left,d.right,d.rear};
    if (!bonnetKey || *bonnetKey!=key) {
        iron::WorldMesh shell;
        models.appendCar(shell,g.body,{},0,0,0,g.paintColor(),g.car.setup,d,0,std::array<float,4>{},g.car.tune,g.bodyKit);
        bonnet.clear();
        // Keep the outside of the car ahead of the dashboard. Clip triangles at
        // the scuttle so a long bonnet panel cannot leave a hole at the near edge.
        const auto seat=seatCamera(g);
        const float scuttle=.78f+dot3(seat.eye-Vec3{g.car.x,g.car.y,g.car.z},seat.forward);
        const float glassHeight=seat.eye.y-g.car.y-.11f;
        for (size_t t=0;t<shell.size();t+=3) {
            if (std::max({shell[t].position.y,shell[t+1].position.y,shell[t+2].position.y})>glassHeight) continue;
            std::array<iron::WorldVertex,4> polygon;
            int n=0;
            for (int j=0;j<3;++j) {
                auto a=shell[t+j],b=shell[t+(j+1)%3];
                const bool keepA=a.position.z>=scuttle,keepB=b.position.z>=scuttle;
                if (keepA) polygon[n++]=a;
                if (keepA!=keepB) {
                    const float u=(scuttle-a.position.z)/(b.position.z-a.position.z);
                    polygon[n++]={a.position+(b.position-a.position)*u,a.color+(b.color-a.color)*u};
                }
            }
            for (int j=1;j+1<n;++j) {
                bonnet.push_back(polygon[0]); bonnet.push_back(polygon[j]); bonnet.push_back(polygon[j+1]);
            }
        }
        bonnetKey=key;
    }
    const auto cam=seatCamera(g);
    const Vec3 origin{g.car.x,g.car.y,g.car.z};
    for (auto v:bonnet) {
        const auto p=v.position;
        v.position=origin+cam.right*p.x+cam.up*p.y+cam.forward*p.z;
        vertices.push_back(v);
    }
}
const iron::WorldMesh& Scene::build(const Camera& cam,const Game& g,HudOptions options) {
    vertices.clear();
    overlayMesh.clear();
    buildSky(skyMesh,cam,g.environment);
    addPrecipitation(vertices,cam,g);
    roadMarks(vertices,g.mayhem);
    showGibs(vertices,models,g.mayhem);
    if (const auto* gate=g.target()) beacon(vertices,*gate,g.mode==Mode::Rally?5.5f:7.5f,g.worldTime);
    for (size_t i=0;i<g.mayhem.actors.size();++i) {
        const auto& actor=g.mayhem.actors[i];
        if (!actor.active) continue;
        const Vec3 p{actor.x,groundHeight(actor.x,actor.z),actor.z};
        if (actor.kind==ActorKind::Traffic) {
            static constexpr Vec3 colors[]={{.46f,.8f,1.f},{.96f,.86f,.42f},{.48f,1,.72f},{.63f,.68f,.9f}};
            shadow(vertices,p.x,p.z,actor.yaw,1.02f,2.1f);
            models.appendCar(vertices,i%2?ModelKind::Car:ModelKind::Coupe,p,actor.yaw,0,actor.wrecked?.08f:0.f,
                             colors[i%4],i%3?RallySetup::Tarmac:RallySetup::Gravel,actor.damage);
        } else if (actor.kind==ActorKind::Pedestrian) {
            const bool scared=actor.panicTime>0;
            const auto body=actor.pedestrian==PedestrianStyle::Spectator?ModelKind::Spectator:ModelKind::Pedestrian;
            models.append(vertices,body,p,actor.yaw,scared?-.12f:0.f,0,{1,1,1},
                          .5f+.5f*std::sin(g.worldTime*(scared?12.f:5.f)+i));
        } else if (isRoadside(actor.kind)) appendRoadside(vertices,actor);
        else if (actor.kind==ActorKind::Obstacle) crashObstacle(vertices,actor);
        else models.append(vertices,ModelKind::Crate,p,actor.yaw);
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
        models.appendCar(vertices,ghost.body,{ghost.x,ghost.y,ghost.z},ghost.yaw,ghost.pitch,ghost.roll,
                         {.32f,.84f,1},ghost.setup,ghost.damage,0,std::array<float,4>{},ghost.tune,ghost.bodyKit);
    shadow(vertices,g.car.x,g.car.z,g.car.yaw,1.04f,2.18f);
    if (options.vr) { appendBonnet(g); cockpit(vertices,g); }
    else models.appendCar(vertices,g.body,{g.car.x,g.car.y,g.car.z},g.car.yaw,g.car.pitch,g.car.roll,g.paintColor(),g.car.setup,g.car.damage,g.car.steeringAngle,
                          g.car.wheelAngles(),g.car.tune,g.bodyKit);
    if (!options.vr && g.nitro.active) exhaustFlame(vertices,g);
    if (options.vr) glassMarks(vertices,g);
    if (options.help) serviceModel(overlayMesh,models,cam,g,options.vr);
    hud.append(overlayMesh,cam,g,options);
    return vertices;
}
}
