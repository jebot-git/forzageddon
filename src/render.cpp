#include "render.hpp"
#include "vehicle_contact.hpp"
#include "cockpit.hpp"
#include "arms.hpp"
#include "region.hpp"
#include "atmosphere.hpp"
#include "crash_effects.hpp"
#include "materials.hpp"
#include <algorithm>
#include <cmath>

namespace fz {
using iron::Vec3;
namespace {
float dot3(Vec3 a,Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
using iron::unit;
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

Camera replayCamera(const Game& g,float aspect) {
    if (!g.crashShotActive()) return chaseCamera(g,g.car.yaw,aspect);
    const auto anchor=g.crashShotAnchor();
    const Vec3 front{std::sin(anchor.yaw),0,std::cos(anchor.yaw)};
    const Vec3 side{front.z,0,-front.x};
    const Vec3 focus{anchor.x,g.crashShotHeight()+.85f,anchor.z};
    // Keep the entire impact shot fixed in world space. A headset supplies
    // both eye poses on top of this observer, including during slow motion.
    Vec3 eye=focus;
    float best=-1;
    for (float lateral : {-1.f,1.f}) for (float along : {1.f,-1.f}) {
        const Vec3 direction=side*(lateral*.8f)+front*(along*.6f);
        float distance=10.f;
        auto clip=[&](const WorldBox& box) {
            if (std::isfinite(box.topY) && box.topY<focus.y) return;
            float enter=0.f,exit=distance;
            auto slab=[&](float start,float delta,float lo,float hi) {
                if (std::abs(delta)<.00001f) return start>=lo && start<=hi;
                float a=(lo-start)/delta,b=(hi-start)/delta;
                if (a>b) std::swap(a,b);
                enter=std::max(enter,a); exit=std::min(exit,b);
                return enter<=exit;
            };
            if (slab(focus.x,direction.x,box.minX-.12f,box.maxX+.12f) &&
                slab(focus.z,direction.z,box.minZ-.12f,box.maxZ+.12f))
                distance=std::max(.3f,enter-.16f);
        };
        for (const auto& box:colliders()) clip(box);
        const auto cell=chunkAt(anchor.x,anchor.z);
        for(int z=cell.z-1;z<=cell.z+1;++z) for(int x=cell.x-1;x<=cell.x+1;++x)
            for(const auto& box:regionColliders(x,z)) clip(box);
        if (distance>best) {
            eye=focus+direction*distance+Vec3{0,1.5f+.09f*distance,0};
            eye.y=std::max(eye.y,groundHeight(eye.x,eye.z)+1.2f);
            best=distance;
        }
    }
    const auto forward=unit(focus-eye);
    const auto right=unit(Vec3{forward.z,0,-forward.x});
    Vec3 up{right.z*forward.y,forward.z*right.x-forward.x*right.z,-right.x*forward.y};
    return {eye,right,up,forward,aspect,.50f};
}

Camera chaseCamera(const Game& g,float yaw,float aspect) {
    if (g.crashShotActive()) return replayCamera(g,aspect);
    float speed=std::hypot(g.car.vx,g.car.vz);
    Vec3 heading{std::sin(yaw),0,std::cos(yaw)};
    const Vec3 focus{g.car.x,g.car.y+1.f,g.car.z};
    float distance=7.6f+std::min(speed*.045f,1.4f);
    // Keep the chase camera between the player and any intervening buildings.
    auto obstruct=[&](const WorldBox& box) {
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
    };
    for(const auto& box:colliders()) obstruct(box);
    // Geometry belongs to its center cell. A neighboring building can extend
    // across a cell edge directly into the short chase-camera arm.
    const auto near=chunkAt(focus.x,focus.z);
    for(int z=near.z-1;z<=near.z+1;++z) for(int x=near.x-1;x<=near.x+1;++x)
        for(const auto& box:regionColliders(x,z)) obstruct(box);
    Vec3 eye=focus-heading*distance+Vec3{0,2.1f+.09f*distance,0};
    eye.y=std::max(eye.y,groundHeight(eye.x,eye.z)+1.2f);
    eye.x+=std::sin(g.worldTime*70)*.11f*g.crashFlash;
    Vec3 forward=unit(focus+heading*4.f-eye);
    Vec3 right=unit({forward.z,0,-forward.x});
    Vec3 up{right.z*forward.y,forward.z*right.x-forward.x*right.z,-right.x*forward.y};
    return {eye,right,up,forward,aspect,.50f+std::min(speed*.0018f,.08f)+(g.nitro.active?.035f:0.f)};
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

void courseFurniture(iron::WorldMesh& mesh,const Actor& actor) {
    const float sn=std::sin(actor.yaw),cs=std::cos(actor.yaw);
    const float floor=groundHeight(actor.x,actor.z),w=actor.halfWidth,l=actor.halfLength,h=actor.height;
    auto point=[&](float x,float y,float z){return Vec3{actor.x+x*cs+z*sn,floor+y,actor.z-x*sn+z*cs};};
    const Vec3 orange{.91f,.28f,.064f},ivory{.90f,.88f,.76f},base{.095f,.10f,.105f};
    auto panel=[&](float x,float y,float z,float half,float height,float length,Vec3 color) {
        const auto a=point(x-half,y+height,z-length),b=point(x+half,y+height,z-length);
        const auto c=point(x+half,y+height,z+length),d=point(x-half,y+height,z+length);
        quad(mesh,a,b,c,d,color);
        quad(mesh,point(x-half,y,z-length),a,d,point(x-half,y,z+length),color*.8f);
        quad(mesh,b,point(x+half,y,z-length),point(x+half,y,z+length),c,color*.7f);
        quad(mesh,point(x-half,y,z-length),point(x+half,y,z-length),b,a,color*.85f);
        quad(mesh,d,c,point(x+half,y,z+length),point(x-half,y,z+length),color*.85f);
    };
    if(actor.courseProp==CourseProp::Cone) {
        panel(0,0,0,w,.055f,l,base);
        for(int i=0;i<8;++i) {
            auto ring=[&](int side,float radius,float height) {
                const float a=side*iron::pi*.25f;
                return point(std::cos(a)*radius,height,std::sin(a)*radius);
            };
            const float bottom=w*.72f,mid=w*.46f,top=w*.32f;
            quad(mesh,ring(i,bottom,.055f),ring(i+1,bottom,.055f),ring(i+1,mid,h*.42f),ring(i,mid,h*.42f),orange);
            quad(mesh,ring(i,mid,h*.42f),ring(i+1,mid,h*.42f),ring(i+1,top,h*.64f),ring(i,top,h*.64f),ivory);
            triangle(mesh,ring(i,top,h*.64f),ring(i+1,top,h*.64f),point(0,h,0),orange);
        }
        return;
    }
    if(actor.courseProp==CourseProp::Tape) {
        for(float side:{-1.f,1.f}) {
            panel(0,0,side*(l-.055f),.055f,h,.055f,base);
            panel(0,h-.23f,side*(l-.055f),.058f,.11f,.058f,ivory);
        }
        for(int i=0;i<8;++i) {
            const float z0=-l+2*l*i/8.f,z1=-l+2*l*(i+1)/8.f;
            quad(mesh,point(0,h-.20f,z0),point(0,h-.20f,z1),point(0,h-.09f,z1),point(0,h-.09f,z0),i%2?ivory:orange);
        }
        return;
    }
    const Vec3 concrete{.61f,.62f,.60f},stripe{.76f,.19f,.11f};
    for(float side:{-1.f,1.f}) {
        quad(mesh,point(side*w,0,-l),point(side*w,0,l),point(side*w,h*.22f,l),point(side*w,h*.22f,-l),concrete*.76f);
        for(int i=0;i<6;++i) {
            const float z0=-l+2.f*l*i/6.f,z1=-l+2.f*l*(i+1)/6.f;
            quad(mesh,point(side*w,h*.22f,z0),point(side*w,h*.22f,z1),
                 point(side*w*.54f,h,z1),point(side*w*.54f,h,z0),i%2?stripe:concrete);
        }
        quad(mesh,point(-w,0,side*l),point(w,0,side*l),point(w*.54f,h,side*l),point(-w*.54f,h,side*l),concrete*.84f);
    }
    quad(mesh,point(-w*.54f,h,-l),point(w*.54f,h,-l),point(w*.54f,h,l),point(-w*.54f,h,l),concrete*1.10f);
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

void glassMarks(iron::WorldMesh& m,const Game& g) {
    const auto cam=seatCamera(g);
    const auto& cabin=cabinForCar(g.car.modelIndex);
    auto pane=[&](float x,float y) {
        const auto p=cabin.windscreen(x,y);
        return cam.eye+cam.right*p.x+cam.up*p.y+cam.forward*(p.z-.004f);
    };
    for (const auto& stain:g.mayhem.windshield) {
        const float x=stain.x*.83f,y=.49f+.40f*stain.y;
        const float r=.58f*stain.size*std::sqrt(stain.strength);
        const float rx=r/cabin.halfWidth,ry=r/std::hypot(cabin.roof-cabin.cowlY,cabin.scuttle-cabin.header);
        const Vec3 burgundy{.36f*stain.strength+.085f,.018f,.033f};
        auto petal=[&](int i) {
            float a=i*iron::pi/5.f,scale=(i%3==0?1.27f:.76f);
            return pane(x+std::cos(a)*rx*scale,y+std::sin(a)*ry*scale*.72f);
        };
        for (int j=0;j<10;++j) triangle(m,pane(x,y),petal(j),petal((j+1)%10),burgundy);
        triangle(m,pane(x-rx*.32f,y),pane(x+rx*.26f,y),pane(x+rx*.1f,y-ry*1.95f),burgundy);
        triangle(m,pane(x+rx*1.17f,y+ry*.69f),pane(x+rx*1.56f,y+ry*.64f),pane(x+rx*1.43f,y+ry*1.01f),burgundy);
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

// Panel UVs are measured along its own edges in metres. They remain attached
// to the part when the chassis moves through distant world coordinates.
void trimPanel(iron::WorldMesh& mesh,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Vec3 color,
               Material material,float width,float height) {
    const float u=width/(material==Material::Walnut?.60f:.32f);
    const float v=height/(material==Material::Walnut?.25f:.31f);
    const float tile=float(material);
    const iron::WorldVertex face[]={{a,color,0,0,3,tile},{b,color,u,0,3,tile},
                                    {c,color,u,v,3,tile},{d,color,0,v,3,tile}};
    for(int corner:{0,1,2,0,2,3}) mesh.push_back(face[corner]);
}

void gearSelector(iron::WorldMesh& mesh,const Camera& cam,const Cabin& cabin,const Car& car) {
    const auto& finish=cabinFinish(cabin.trim);
    const auto lever=gearLever(cabin,car.gear,isManual(car.tune));
    auto world=[&](Vec3 p) {return cam.eye+cam.right*p.x+cam.up*p.y+cam.forward*p.z;};
    const auto base=lever.pivot,head=lever.knob;
    const Vec3 boot=finish.dash*.63f,metal=finish.accent*.85f;
    if(!lever.column) {
        const float floor=cabin.belt-.50f-cabin.seatY;
        auto rect=[&](int i,bool top) {
            const float dx=i==0 || i==3?-1:1, dz=i<2?-1:1;
            return world({base.x+dx*(top?.072f:.112f),top?base.y:floor,
                          base.z+dz*(top?.096f:.145f)});
        };
        for(int i=0;i<4;++i)
            trimPanel(mesh,rect(i,false),rect((i+1)%4,false),rect((i+1)%4,true),rect(i,true),
                      finish.upholstery*.77f,Material::Vinyl,.23f,base.y-floor);
        trimPanel(mesh,rect(0,true),rect(1,true),rect(2,true),rect(3,true),
                  metal,Material::BrushedAlloy,.144f,.192f);
    }
    const auto axis=unit(head-base);
    const auto x=unit(iron::cross(Vec3{0,0,1},axis)),z=unit(iron::cross(axis,x));
    auto ring=[&](Vec3 at,float radius,int k){
        const float a=2*iron::pi*k/12;
        return world(at+x*(radius*std::cos(a))+z*(radius*std::sin(a)));
    };
    for(int i=0;i<12;++i) {
        const float light=.82f+.15f*std::cos(i*iron::pi/6);
        for(int k=0;k<4;++k) {
            const float r=.041f-.0065f*k,next=r-.005f;
            quad(mesh,ring(base+axis*(.012f*k),r,i),ring(base+axis*(.012f*k),r,i+1),
                 ring(base+axis*(.012f*(k+1)),next,i+1),ring(base+axis*(.012f*(k+1)),next,i),boot*light);
        }
        quad(mesh,ring(base+axis*.047f,.012f,i),ring(base+axis*.047f,.012f,i+1),
             ring(head,.010f,i+1),ring(head,.010f,i),metal*light);
        const Vec3 knobColor=cabin.trim==CabinTrim::Vintage?finish.accent:finish.upholstery*1.35f;
        const Vec3 center=head+axis*.012f,top=center+axis*.027f;
        quad(mesh,ring(head-axis*.012f,.014f,i),ring(head-axis*.012f,.014f,i+1),
             ring(center,.030f,i+1),ring(center,.030f,i),knobColor*light);
        quad(mesh,ring(center,.030f,i),ring(center,.030f,i+1),
             ring(top,.021f,i+1),ring(top,.021f,i),knobColor*(light+.08f));
        triangle(mesh,world(top+axis*.002f),ring(top,.021f,i),ring(top,.021f,i+1),knobColor*1.08f);
    }
}

void cockpit(iron::WorldMesh& mesh,const Camera& cam,const Game& g) {
    const auto& cabin=cabinForCar(g.car.modelIndex);
    auto point=[&](float x,float y,float z){return cam.eye+cam.right*x+cam.up*y+cam.forward*z;};
    auto body=[&](float x,float y,float z) {
        const auto p=cabin.local(x,y,z);
        return point(p.x,p.y,p.z);
    };
    const auto& finish=cabinFinish(cabin.trim);
    const Vec3 dash=finish.dash;
    const float left=-cabin.halfWidth-cabin.seatX,right=cabin.halfWidth-cabin.seatX;
    const float doorFloor=cabin.belt-.50f;
    const float doorBack=std::min(cabin.rear,cabin.seatZ-.59f);
    const Vec3 headliner=dash*.85f,doorTrim=finish.upholstery*.82f;
    const auto cowlL=body(-cabin.halfWidth,cabin.cowlY,cabin.scuttle);
    const auto cowlR=body(cabin.halfWidth,cabin.cowlY,cabin.scuttle);
    const auto floorFrontL=body(-cabin.halfWidth,doorFloor,cabin.scuttle);
    const auto floorFrontR=body(cabin.halfWidth,doorFloor,cabin.scuttle);
    const auto floorRearL=body(-cabin.halfWidth,doorFloor,doorBack);
    const auto floorRearR=body(cabin.halfWidth,doorFloor,doorBack);
    const auto dashL=point(left,dashTop,instrumentDepth(dashTop)),dashR=point(right,dashTop,instrumentDepth(dashTop));
    const auto kneeL=point(left,-.53f,.59f),kneeR=point(right,-.53f,.59f);
    const auto fasciaSkin=fasciaMaterial(cabin.trim);
    const float dashDepth=std::hypot(cabin.cowlY-cabin.seatY-dashTop,cabin.scuttle-cabin.seatZ-instrumentDepth(dashTop));
    trimPanel(mesh,dashL,dashR,cowlR,cowlL,dash,Material::Vinyl,right-left,dashDepth);
    trimPanel(mesh,kneeL,kneeR,dashR,dashL,dash*.86f,fasciaSkin,right-left,.21f);
    quad(mesh,floorFrontL,floorFrontR,kneeR,kneeL,dash*.51f);
    // The firewall and bonnet meet at the cowl plane. The firewall closes the
    // opening below the model's clipped leading edge even with a crumpled hood.
    quad(mesh,cowlL,cowlR,floorFrontR,floorFrontL,dash*.43f);
    quad(mesh,floorRearL,floorRearR,floorFrontR,floorFrontL,dash*.39f);

    for (float x:{left+.12f,right-.12f}) {
        auto vent=[&](float dx,float y,float inset) {
            return point(x+dx,y,.63f+.04f*(y+.32f)/.21f-inset);
        };
        quad(mesh,vent(-.066f,-.378f,.006f),vent(.066f,-.378f,.006f),
             vent(.066f,-.329f,.006f),vent(-.066f,-.329f,.006f),dash*.27f);
        for (int i=0;i<3;++i) {
            const float y=-.37f+i*.015f;
            quad(mesh,vent(-.06f,y,.010f),vent(.06f,y,.010f),
                 vent(.06f,y+.005f,.010f),vent(-.06f,y+.005f,.010f),dash*1.7f);
        }
    }

    // Demister slots follow the upper dash from the instrument deck to the
    // windscreen. The dark recess and its dividers have distinct heights.
    for(float side:{-1.f,1.f}) {
        const float position=side*cabin.halfWidth*.53f-cabin.seatX;
        const float halfLength=cabin.halfWidth*.19f;
        auto slot=[&](float x,float t,float raise) {
            return point(position+x,std::lerp(dashTop,cabin.cowlY-cabin.seatY,t)+raise,
                         std::lerp(instrumentDepth(dashTop),cabin.scuttle-cabin.seatZ,t));
        };
        quad(mesh,slot(-halfLength,.65f,.002f),slot(halfLength,.65f,.002f),
             slot(halfLength,.80f,.002f),slot(-halfLength,.80f,.002f),dash*.35f);
        for(int rib=-2;rib<=2;++rib) {
            const float x=halfLength*.33f*rib;
            quad(mesh,slot(x-.004f,.65f,.003f),slot(x+.004f,.65f,.003f),
                 slot(x+.004f,.80f,.003f),slot(x-.004f,.80f,.003f),dash*1.16f);
        }
    }

    // The fascia slopes from the knee rail to the dash. Follow that face
    // with an inset door and a recessed latch; commercial cabs use a grab rail.
    auto fascia=[&](float x,float y,float depth) {
        return point(x,y,std::lerp(.59f,.63f,(y+.53f)/(.53f+dashTop))-depth);
    };
    const float bayL=instrumentSockets(cabin).back().x+.09f,bayR=right-.065f;
    if(bayR>bayL+.13f) {
        const float center=.5f*(bayL+bayR);
        quad(mesh,fascia(bayL,-.485f,.002f),fascia(bayR,-.485f,.002f),
             fascia(bayR,-.347f,.002f),fascia(bayL,-.347f,.002f),dash*.39f);
        trimPanel(mesh,fascia(bayL+.008f,-.476f,.004f),fascia(bayR-.008f,-.476f,.004f),
                  fascia(bayR-.008f,-.355f,.004f),fascia(bayL+.008f,-.355f,.004f),finish.upholstery,fasciaSkin,bayR-bayL,.12f);
        const bool utility=cabin.trim==CabinTrim::Utility;
        const float span=utility?.095f:.042f,depth=utility?.036f:.011f;
        for(float end:{center-span,center+span})
            quad(mesh,fascia(end,-.389f,.006f),fascia(end,-.370f,.006f),
                 fascia(end,-.370f,depth),fascia(end,-.389f,depth),dash*.75f);
        quad(mesh,fascia(center-span,-.389f,depth),fascia(center+span,-.389f,depth),
             fascia(center+span,-.370f,depth),fascia(center-span,-.370f,depth),finish.accent);
    }
    const float rw=cabin.roofHalfWidth,h=cabin.roof,front=cabin.header,rear=cabin.rear;
    const float headerY=std::lerp(h,cabin.cowlY,.12f);
    const float headerZ=std::lerp(front,cabin.scuttle,.12f);
    const auto headerL=body(-rw,h,front),headerR=body(rw,h,front);
    const auto roofRearL=body(-rw,h,rear),roofRearR=body(rw,h,rear);
    const auto glassL=body(-rw+.038f,headerY,headerZ);
    const auto glassR=body(rw-.038f,headerY,headerZ);
    const auto rearGlassL=body(-rw+.038f,h-.069f,rear+.047f);
    const auto rearGlassR=body(rw-.038f,h-.069f,rear+.047f);
    quad(mesh,headerL,headerR,glassR,glassL,headliner);
    if(!cabin.openTop) {
        const auto ridgeFront=body(0,h,front),ridgeRear=body(0,h+.035f,rear);
        trimPanel(mesh,headerL,roofRearL,ridgeRear,ridgeFront,headliner*1.08f,Material::Twill,front-rear,rw);
        trimPanel(mesh,ridgeFront,ridgeRear,roofRearR,headerR,headliner*.97f,Material::Twill,front-rear,rw);
        // Share both corners with the rearward rails. The join is an edge,
        // so the headliner does not run through the pillar trim.
        const auto rearLip=body(0,h-.069f,rear+.047f);
        quad(mesh,roofRearL,ridgeRear,rearLip,rearGlassL,headliner*.92f);
        quad(mesh,ridgeRear,roofRearR,rearGlassR,rearLip,headliner*.92f);
    } else {
        const auto hoopBack=cam.forward*(-.038f);
        quad(mesh,roofRearL,roofRearR,rearGlassR,rearGlassL,headliner*.92f);
        quad(mesh,roofRearL+hoopBack,roofRearR+hoopBack,rearGlassR+hoopBack,rearGlassL+hoopBack,headliner*.82f);
        quad(mesh,roofRearL,roofRearR,roofRearR+hoopBack,roofRearL+hoopBack,headliner);
        quad(mesh,rearGlassL,rearGlassR,rearGlassR+hoopBack,rearGlassL+hoopBack,headliner*.76f);
    }

    // Linkage and blade share the raked glass plane. The dry park position
    // stays at the bottom of the screen and precipitation brings the arm up.
    const float rain=std::max(g.environment.rain,g.environment.snow*.78f);
    const float sweep=.53f*(1.f-std::cos(g.worldTime*4.4f))*std::min(1.f,3.f*rain);
    const float length=std::min(.72f*cabin.halfWidth,.89f*std::hypot(h-cabin.cowlY,front-cabin.scuttle));
    const float paneRise=.88f*std::hypot(h-cabin.cowlY,front-cabin.scuttle);
    for(float pivot:{-.79f,.06f}) {
        if(pivot>0 && cabin.trim==CabinTrim::Prototype) break;
        const float angle=.10f+sweep,dx=std::cos(angle),dy=std::sin(angle);
        auto blade=[&](float reach,float edge,float inset) {
            const float y=.025f+(reach*dy+edge*dx)/paneRise;
            const float w=std::lerp(cabin.halfWidth-.075f,cabin.roofHalfWidth-.038f,y);
            const auto v=cabin.windscreen((pivot*(cabin.halfWidth-.075f)+reach*dx-edge*dy)/w,y);
            return point(v.x,v.y,v.z+inset);
        };
        quad(mesh,blade(0,-.004f,.003f),blade(.63f*length,-.004f,.003f),
             blade(.63f*length,.004f,.003f),blade(0,.004f,.003f),dash*.62f);
        quad(mesh,blade(.24f*length,-.008f,.002f),blade(length,-.008f,.002f),
             blade(length,.008f,.002f),blade(.24f*length,.008f,.002f),dash*.29f);
    }

    for (float sign:{-1.f,1.f}) {
        const bool leftSide=sign<0;
        const float side=sign*cabin.halfWidth,inset=side-sign*.031f;
        const auto cowl=leftSide?cowlL:cowlR;
        const auto rearSill=body(side,cabin.belt,doorBack);
        const auto floorFront=leftSide?floorFrontL:floorFrontR;
        const auto floorRear=leftSide?floorRearL:floorRearR;
        const auto header=leftSide?headerL:headerR;
        const auto glass=leftSide?glassL:glassR;
        const auto roofRear=leftSide?roofRearL:roofRearR;
        const auto rearGlass=leftSide?rearGlassL:rearGlassR;
        const auto frontTrim=body(inset,cabin.cowlY-.029f,cabin.scuttle);
        const auto rearTrim=body(inset,cabin.belt-.029f,doorBack);

        quad(mesh,cowl,rearSill,rearTrim,frontTrim,dash*1.2f);
        const float doorLength=cabin.scuttle-doorBack;
        trimPanel(mesh,frontTrim,rearTrim,floorRear,floorFront,doorTrim*1.18f,Material::Vinyl,doorLength,.50f);
        // Insert an upholstered rail below the window, following the rake of the sill.
        auto rail=[&](float t,float drop) {
            return body(inset-sign*.014f,std::lerp(cabin.belt,cabin.cowlY,t)-drop,
                        std::lerp(doorBack,cabin.scuttle,t));
        };
        const auto railSkin=cabin.trim==CabinTrim::Vintage?Material::Walnut:Material::Twill;
        trimPanel(mesh,rail(.11f,.19f),rail(.82f,.19f),rail(.85f,.088f),rail(.10f,.088f),
                  finish.upholstery*1.32f,railSkin,doorLength*.73f,.102f);
        quad(mesh,cowl,body(side-sign*.075f,cabin.cowlY,cabin.scuttle),glass,header,dash*1.12f);
        if(!cabin.openTop) {
            quad(mesh,header,roofRear,rearGlass,glass,headliner*.78f);
            quad(mesh,roofRear,rearGlass,body(inset,cabin.belt,doorBack+.12f),rearSill,doorTrim);
        } else {
            // The Tundra has a roll hoop and its side and rear window openings
            // remain exposed above the door line.
            quad(mesh,rearSill,body(inset,cabin.belt,doorBack+.12f),rearGlass,roofRear,doorTrim);
        }
        const float handle=std::lerp(doorBack,cabin.scuttle,.61f);
        const float grip=inset-sign*.024f;
        quad(mesh,body(grip,cabin.belt-.125f,handle-.081f),body(grip,cabin.belt-.125f,handle+.08f),
             body(grip,cabin.belt-.091f,handle+.06f),body(grip,cabin.belt-.091f,handle-.07f),dash*1.8f);
    }
    const auto rearSillL=body(-cabin.halfWidth,cabin.belt,doorBack);
    const auto rearSillR=body(cabin.halfWidth,cabin.belt,doorBack);
    quad(mesh,floorRearL,floorRearR,rearSillR,rearSillL,doorTrim*.83f);
    gearSelector(mesh,cam,cabin,g.car);
    // The rim, spokes and center cap sit on distinct surfaces.
    const float turn=g.car.steeringAngle*5.7f;
    auto wheel=[&](float a,float r,float depth) {
        const float rise=r*std::cos(a);
        return point(r*std::sin(a),finish.wheelHubY()+rise,.495f+rise*finish.wheelIncline+depth);
    };
    auto rim=[&](float a,int ring) {
        const float t=2*iron::pi*ring/8.f;
        return wheel(a,finish.rimRadius+finish.rimThickness*std::cos(t),finish.rimThickness*std::sin(t));
    };
    for (int i=0;i<48;++i) {
        const float a=turn+2*iron::pi*i/48,b=turn+2*iron::pi*(i+1)/48;
        for(int ring=0;ring<8;++ring) {
            const bool indexed=cabin.trim==CabinTrim::Rally || cabin.trim==CabinTrim::Prototype;
            const auto rubber=i<2 && indexed?finish.accent:dash*(.42f+.04f*std::min(ring,8-ring));
            quad(mesh,rim(a,ring),rim(b,ring),rim(b,ring+1),rim(a,ring+1),rubber);
        }
    }
    for (int spoke=0;spoke<finish.spokes;++spoke) {
        const float a=turn+iron::pi*((finish.spokes==3?1.f:.5f)+2.f*spoke/finish.spokes);
        quad(mesh,wheel(a-.12f,finish.rimRadius,.008f),wheel(a+.12f,finish.rimRadius,.008f),
             wheel(a+.68f,.033f,.008f),wheel(a-.68f,.033f,.008f),dash*1.3f);
    }
    // A flared column connects the steering hub to the knee rail. Raised
    // lips on the horn pad give it a readable outline under flat cabin light.
    for(int i=0;i<24;++i) {
        const float a=2*iron::pi*i/24,b=2*iron::pi*(i+1)/24;
        quad(mesh,wheel(a,.041f,.009f),wheel(b,.041f,.009f),
             wheel(b,.061f,.13f),wheel(a,.061f,.13f),dash*.54f);
        quad(mesh,wheel(a,.055f,.010f),wheel(b,.055f,.010f),
             wheel(b,.051f,-.017f),wheel(a,.051f,-.017f),finish.upholstery);
        quad(mesh,wheel(a,.051f,-.017f),wheel(b,.051f,-.017f),
             wheel(b,.044f,-.021f),wheel(a,.044f,-.021f),finish.accent*.70f);
        triangle(mesh,wheel(0,0,-.023f),wheel(a,.044f,-.021f),wheel(b,.044f,-.021f),dash*1.20f);
    }
}

void cabinSeats(iron::WorldMesh& mesh,const ActorModels& models,const Camera& cam,const Game& g) {
    const auto& cabin=cabinForCar(g.car.modelIndex);
    const auto& finish=cabinFinish(cabin.trim);
    const float passengerX=std::min(cabin.trim==CabinTrim::Prototype?.39f:.34f,cabin.halfWidth-.19f);
    const float cushionY=std::max(cabin.seatY-.60f,cabin.belt-.33f);
    const float seatZ=cabin.seatZ-.015f;
    auto at=[&](float x,float y,float z) {
        const auto p=cabin.local(x,cushionY+y,seatZ+z);
        return cam.eye+cam.right*p.x+cam.up*p.y+cam.forward*p.z;
    };
    const bool bucket=cabin.trim==CabinTrim::Rally || cabin.trim==CabinTrim::Prototype;
    for(const float x:{cabin.seatX,passengerX}) {
        // Keep the passenger bolster inside the prototype's narrow canopy.
        const float width=std::min({bucket?.205f:.22f,cabin.halfWidth-std::abs(x)-.025f,
                                    (passengerX-cabin.seatX)*.5f-.012f});
        const float rear=-.267f,front=.277f;
        const Vec3 cloth=finish.upholstery,edge=cloth*.66f;
        for(float side:{-1.f,1.f}) {
            const float xx=x+side*width,inner=x+side*(width-.043f);
            const float lift=bucket?.070f:.032f;
            quad(mesh,at(xx,lift,rear),at(xx,lift,front-.065f),at(inner,0,front),at(inner,0,rear),edge);
            quad(mesh,at(xx,-.07f,rear),at(xx,-.07f,front-.065f),at(xx,lift,front-.065f),at(xx,lift,rear),edge*.75f);
        }
        const float pad=width-.043f;
        quad(mesh,at(x-pad,0,rear),at(x+pad,0,rear),at(x+pad,0,front),at(x-pad,0,front),cloth);
        quad(mesh,at(x-pad,-.07f,front),at(x+pad,-.07f,front),at(x+pad,0,front),at(x-pad,0,front),edge);
        // A reclined shell with side bolsters. The shoulder and headrest sit
        // behind the eye so a tracked driver can turn and see the actual seat.
        const float shoulder=std::min(.40f,cabin.roof-cushionY-.17f);
        const float back=std::max(rear-.090f,cabin.rear-seatZ+.06f);
        const auto loL=at(x-pad,0,rear),loR=at(x+pad,0,rear);
        const auto hiL=at(x-pad*.88f,shoulder,back),hiR=at(x+pad*.88f,shoulder,back);
        quad(mesh,loL,loR,hiR,hiL,cloth);
        for(float side:{-1.f,1.f}) {
            const auto upper=side<0?hiL:hiR,lower=side<0?loL:loR;
            const auto lip=at(x+side*width,shoulder-.019f,back+.041f);
            quad(mesh,lower,at(x+side*width,.032f,rear+.042f),lip,upper,edge);
        }
        const float head=std::min(shoulder+.15f,cabin.roof-cushionY-.045f);
        quad(mesh,at(x-.086f,shoulder-.006f,back-.012f),at(x+.086f,shoulder-.006f,back-.012f),
             at(x+.079f,head,back-.024f),at(x-.079f,head,back-.024f),edge);
    }
    if(g.mode!=Mode::Rally) return;
    const size_t firstDogVertex=mesh.size();
    models.append(mesh,ModelKind::RallyDog,{},-.22f);
    for(size_t i=firstDogVertex;i<mesh.size();++i) {
        const auto local=mesh[i].position;
        mesh[i].position=at(passengerX+local.x,local.y-.001f,local.z);
    }
}

}
Scene::Scene(const std::filesystem::path& assets):models(assets),fleet(assets),hud(assets/"type") {
    vertices.reserve(48000);
}
void Scene::appendBonnet(const Game& g) {
    const auto& d=g.car.damage;
    const BonnetKey key{g.body,g.car.setup,g.car.tune,g.paint,g.bodyKit,d.front,d.left,d.right,d.rear,d.totalled,d.flooded};
    if (!bonnetKey || *bonnetKey!=key) {
        iron::WorldMesh shell;
        models.appendCar(shell,g.body,{},0,0,0,g.paintColor(),g.car.setup,d,0,std::array<float,4>{},g.car.tune,g.bodyKit);
        bonnet.clear();
        // Clip the exterior at the cowl seam and below the driver's eye line.
        // Limiting it to belt height would cut holes through several hoods.
        const auto& cabin=cabinForCar(g.car.modelIndex);
        const float scuttle=cabin.scuttle;
        const float lift=bodyLift(g.car.setup,g.car.tune);
        const float glassHeight=cabin.seatY+lift-.018f;
        const float sealBase=cabin.cowlY+lift;
        constexpr int seals=24;
        const float sealStep=2*cabin.halfWidth/seals;
        std::array<float,seals+1> sealTop;
        sealTop.fill(sealBase);
        auto followJoin=[&](Vec3 a,Vec3 b) {
            if(std::abs(a.z-scuttle)>.0002f || std::abs(b.z-scuttle)>.0002f) return;
            if(a.x>b.x) std::swap(a,b);
            if(b.x-a.x<.0002f) return;
            const int first=std::max(0,int(std::ceil((a.x+cabin.halfWidth)/sealStep)));
            const int last=std::min(seals,int(std::floor((b.x+cabin.halfWidth)/sealStep)));
            for(int i=first;i<=last;++i) {
                const float x=-cabin.halfWidth+sealStep*i;
                const float y=std::lerp(a.y,b.y,(x-a.x)/(b.x-a.x));
                sealTop[i]=std::max(sealTop[i],y+.003f);
            }
        };
        for (size_t t=0;t<shell.size();t+=3) {
            std::array<iron::WorldVertex,5> polygon{shell[t],shell[t+1],shell[t+2]};
            int n=3;
            auto clip=[&](auto distance) {
                std::array<iron::WorldVertex,5> clipped;
                int count=0;
                for(int j=0;j<n;++j) {
                    const auto& a=polygon[j];
                    const auto& b=polygon[(j+1)%n];
                    const float da=distance(a.position),db=distance(b.position);
                    if(da>=0) clipped[count++]=a;
                    if((da<0)!=(db<0)) {
                        const float u=da/(da-db);
                        clipped[count++]={a.position+(b.position-a.position)*u,a.color+(b.color-a.color)*u};
                    }
                }
                std::copy_n(clipped.begin(),count,polygon.begin());
                n=count;
            };
            if(std::max({shell[t].position.z,shell[t+1].position.z,shell[t+2].position.z})<=scuttle)
                continue;
            clip([&](Vec3 p){return p.z-scuttle;});
            clip([&](Vec3 p){return glassHeight-p.y;});
            for(int j=0;j<n;++j)
                followJoin(polygon[j].position,polygon[(j+1)%n].position);
            for(int j=1;j+1<n;++j)
                bonnet.insert(bonnet.end(),{polygon[0],polygon[j],polygon[j+1]});
        }
        // A flange follows the clipped body's cross-section. It hides the
        // inside of the nose between the firewall and model hood contours.
        const Vec3 sealColor{.076f,.086f,.091f};
        for(int i=0;i<seals;++i) {
            if(sealTop[i]==sealBase && sealTop[i+1]==sealBase) continue;
            const float x=-cabin.halfWidth+sealStep*i,z=scuttle-.002f;
            quad(bonnet,{x,sealBase,z},{x+sealStep,sealBase,z},
                 {x+sealStep,sealTop[i+1],z},{x,sealTop[i],z},sealColor);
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
void Dashboard::appendWorldLabel(iron::WorldMesh& mesh,Vec3 baseline,Vec3 right,Vec3 up,
                                 std::string_view text,float height,float maxWidth,Vec3 color) const {
    float advance=0.f;
    for(unsigned char c:text) advance+=display[c>=32 && c<127?c-32:0].advance;
    if(advance<=0.f) return;
    const float scale=std::min(height/700.f,maxWidth/advance);
    auto pen=baseline-right*(advance*.5f*scale);
    for(unsigned char c:text) {
        const auto& glyph=display[c>=32 && c<127?c-32:0];
        for(auto point:glyph.points)
            mesh.push_back({pen+right*(point[0]*scale)+up*(point[1]*scale),color});
        pen=pen+right*(glyph.advance*scale);
    }
}
void Scene::appendPlate(iron::WorldMesh& mesh,int model,std::string_view number,const avp::Matrix& transform,
                        float lift,int rearDamage) const {
    struct Mount { float height,depth; };
    static constexpr Mount mounts[carCount][4]{
#include "registration_mounts.inc"
    };
    const auto [height,depth]=mounts[std::clamp(model,0,carCount-1)][std::clamp(rearDamage,0,3)];
    auto at=[&](float x,float y,float dz) {
        const auto point=avp::point(transform,{x,height+lift+y,depth+dz});
        return Vec3{point[0],point[1],point[2]};
    };
    quad(mesh,at(-.247f,-.062f,0),at(.247f,-.062f,0),at(.247f,.062f,0),at(-.247f,.062f,0),{.95f,.71f,.18f});
    const Vec3 right{transform[0],transform[1],transform[2]},up{transform[4],transform[5],transform[6]};
    hud.appendWorldLabel(mesh,at(0,-.038f,-.002f),right,up,number,.076f,.46f,{.025f,.03f,.032f});
}

iron::WorldMesh Scene::showroomCar(const Game& g) const {
    iron::WorldMesh mesh;
    models.appendCar(mesh,g.previewBody(),{},0,0,0,g.previewPaint(),g.previewSetup(),{},
                     0,std::array<float,4>{},g.previewTune(),g.previewKit());
    appendPlate(mesh,g.catalog,g.driverIdentity().registration,avp::identity,bodyLift(g.previewSetup(),g.previewTune()),0);
    return mesh;
}
void Scene::appendTraffic(iron::WorldMesh& out,int variant,Vec3 origin,float yaw,float pitch,float roll,const Damage& damage) const {
    fleet.append(out,variant,origin,yaw,pitch,roll,damage);
}
iron::WorldMesh Scene::onlineCar(const OnlineDriver& driver) const {
    const auto& car=driver.pose;
    iron::WorldMesh result;
    models.appendCar(result,modelForCar(car.body),{},0,0,0,Game::paintColor(car.paint),
                     static_cast<RallySetup>(car.setup),{},0,std::array<float,4>{},{},car.kit);
    appendPlate(result,car.body,driver.identity.registration,avp::identity,bodyLift(static_cast<RallySetup>(car.setup),{}),0);
    return result;
}

const iron::WorldMesh& Scene::build(const Camera& cam,const Game& g,HudOptions options,const Camera* notificationView) {
    vertices.clear();
    movingRanges.clear();
    traffic.clear();
    size_t first=0;
    auto finishRange=[&] {
        if(first==vertices.size()) return;
        auto verts=std::span(vertices).subspan(first);
        movingRanges.push_back({int(first),int(verts.size()),drawBounds(verts)});
        first=vertices.size();
    };
    overlayMesh.clear(); mirrorGlass.clear(); instruments.clear();
    if(g.workshopOpen() && !options.menu) {
        skyMesh.clear();
        cockpitStart=0;
        hud.append(overlayMesh,cam.localView(),g,options);
        return vertices;
    }
    buildSky(skyMesh,cam,g.environment);
    addPrecipitation(vertices,cam,g);
    if (!g.replayPlaying()) hud.appendEventSigns(vertices,cam,g,options.touch);
    roadMarks(vertices,g.mayhem);
    if(!options.menu) if(const auto guide=g.circuitGuidance()) {
        for(size_t i=0;i<guide->count;++i) {
            const auto a=guide->arrows[i];
            const float s=std::sin(a.yaw),c=std::cos(a.yaw);
            auto mark=[&](float across,float along) {
                const float x=a.x+across*c+along*s,z=a.z-across*s+along*c;
                return Vec3{x,driveHeight(x,z)+.085f,z};
            };
            for(float side:{-1.f,1.f})
                quad(vertices,mark(0,.35f),mark(side*1.12f,-.65f),
                     mark(side*1.12f,-.20f),mark(0,.80f),{1.f,.72f,.13f});
        }
    }
    for(const auto& driver:g.onlineCars) {
        if (g.replayPlaying()) break;
        const auto& p=driver.pose;
        if(std::hypot(p.x-cam.eye.x,p.z-cam.eye.z)>270.f)continue;
        // The blue marker remains visible when two non-colliding cars share a spawn.
        const Vec3 center{p.x,p.y+playerRoofHeight(p.body)+.72f,p.z};
        const Vec3 right=cam.right*.24f,up{0,.20f,0},cyan{.22f,.86f,1.f};
        triangle(vertices,center-right,center+right,center-up,cyan);
        if(iron::length(center-cam.eye)<40.f) {
            hud.appendWorldLabel(vertices,center+cam.up*.14f,cam.right,cam.up,driver.identity.name,.18f,2.4f,cyan);
            const auto& badge=driverIconPixels[driver.identity.icon];
            const auto top=center+cam.up*.58f-cam.right*.10f;
            for(int y=0;y<8;++y) for(int x=0;x<8;++x) if(badge[y]&(0x80>>x)) {
                const auto p=top+cam.right*(x*.025f)-cam.up*(y*.025f);
                quad(vertices,p,p+cam.right*.025f,p+cam.right*.025f-cam.up*.025f,p-cam.up*.025f,cyan);
            }
        }
    }
    for (const Gib& piece:g.mayhem.gibs) models.appendGib(vertices,piece);
    if (const auto* gate=g.target()) beacon(vertices,*gate,g.mode==Mode::Rally?5.5f:7.5f,g.worldTime);
    finishRange();
    for (size_t i=0;i<g.mayhem.actors.size();++i) {
        const auto& actor=g.mayhem.actors[i];
        const float dx=actor.x-cam.eye.x,dz=actor.z-cam.eye.z;
        if (!actor.active || dx*dx+dz*dz>270.f*270.f) continue;
        if (actor.kind==ActorKind::Traffic) {
            const int variant=actor.trafficVariant;
            const auto pose=trafficPose(actor);
            const Vec3 origin{actor.x,pose.y,actor.z};
            const auto& damage=actor.damage;
            if(damage.front>0 || damage.rear>0 || damage.left>0 || damage.right>0 ||
               (damage.totalled && !damage.flooded)) {
                appendTraffic(vertices,variant,origin,actor.yaw,pose.pitch,pose.roll,damage);
                finishRange();
            } else {
                traffic.push_back({variant,actorModelMatrix(origin,actor.yaw,pose.pitch,pose.roll)});
            }
            continue;
        }
        const Vec3 p{actor.x,groundHeight(actor.x,actor.z),actor.z};
        if(actor.courseProp!=CourseProp::None) courseFurniture(vertices,actor);
        else if (actor.kind==ActorKind::Pedestrian) {
            const auto body=actor.pedestrian==PedestrianStyle::Spectator?ModelKind::Spectator:ModelKind::Pedestrian;
            models.append(vertices,body,p,actor.yaw,0,0,{1,1,1},pedestrianFrame(actor),actor.outfit);
        } else if (isRoadside(actor.kind)) appendRoadside(vertices,actor);
        else if (actor.kind==ActorKind::Obstacle) crashObstacle(vertices,actor);
        else models.append(vertices,ModelKind::Crate,p,actor.yaw);
        finishRange();
    }
    for(const auto& blast:g.mayhem.explosions) appendExplosion(vertices,blast,cam.eye);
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
    finishRange();
    cockpitStart=int(vertices.size());
    const bool cabin=options.vr && !g.replayPlaying() && !g.crashShotActive();
    if (cabin) {
        appendBonnet(g); cockpit(vertices,cam,g);
        appendInstrumentDeck(vertices,cam,cabinForCar(g.car.modelIndex));
        cabinSeats(vertices,models,cam,g);
        appendMirrorGeometry(vertices,mirrorGlass,cockpitMirrors(cam,g.car.modelIndex));
        hud.appendInstruments(instruments,cam,g);
    }
    else {
        models.appendCar(vertices,g.body,{g.car.x,g.car.y,g.car.z},g.car.yaw,g.car.pitch,g.car.roll,g.paintColor(),g.car.setup,g.car.damage,g.car.steeringAngle,
                          g.car.wheelAngles(),g.car.tune,g.bodyKit,g.car.wheelTravel());
        appendPlate(vertices,g.car.modelIndex,g.visibleRegistration(),
                    actorModelMatrix({g.car.x,g.car.y,g.car.z},g.car.yaw,g.car.pitch,g.car.roll),
                    bodyLift(g.car.setup,g.car.tune),g.car.damage.rear);
    }
    if (!cabin && g.nitro.active) exhaustFlame(vertices,g);
    if (cabin) glassMarks(vertices,g);
    finishRange();
    // Keep fine garage geometry near the origin, where its layers can be
    // represented independently even when the car is far out on a route.
    const bool garage=showGarage(options,g);
    const auto overlayCamera=(garage || options.menu)?cam.localView():cam;
    hud.append(overlayMesh,overlayCamera,g,options,notificationView);
    return vertices;
}
}
