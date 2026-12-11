#include "render.hpp"
#include "cockpit.hpp"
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

void cockpit(iron::WorldMesh& mesh,const Camera& cam,const Game& g) {
    const auto& cabin=cabinForCar(g.car.modelIndex);
    auto point=[&](float x,float y,float z){return cam.eye+cam.right*x+cam.up*y+cam.forward*z;};
    auto body=[&](float x,float y,float z) {
        const auto p=cabin.local(x,y,z);
        return point(p.x,p.y,p.z);
    };
    const Vec3 enamel=g.paintColor(),cream{.92f,.85f,.68f},dash{.10f,.12f,.135f};
    const float left=-cabin.halfWidth-cabin.seatX,right=cabin.halfWidth-cabin.seatX;
    const float doorFloor=cabin.belt-.50f;
    const float doorBack=std::min(cabin.rear,cabin.seatZ-.59f);
    const Vec3 headliner=dash*.85f,doorTrim=dash*.72f;
    const auto cowlL=body(-cabin.halfWidth,cabin.belt,cabin.scuttle);
    const auto cowlR=body(cabin.halfWidth,cabin.belt,cabin.scuttle);
    const auto floorFrontL=body(-cabin.halfWidth,doorFloor,cabin.scuttle);
    const auto floorFrontR=body(cabin.halfWidth,doorFloor,cabin.scuttle);
    const auto floorRearL=body(-cabin.halfWidth,doorFloor,doorBack);
    const auto floorRearR=body(cabin.halfWidth,doorFloor,doorBack);
    const auto dashL=point(left,dashTop,instrumentDepth(dashTop)),dashR=point(right,dashTop,instrumentDepth(dashTop));
    const auto kneeL=point(left,-.53f,.59f),kneeR=point(right,-.53f,.59f);
    quad(mesh,dashL,dashR,cowlR,cowlL,dash);
    quad(mesh,kneeL,kneeR,dashR,dashL,dash*.68f);
    quad(mesh,floorFrontL,floorFrontR,kneeR,kneeL,dash*.51f);
    // The firewall and bonnet meet at the cowl plane. The firewall closes the
    // opening below the model's clipped leading edge even with a crumpled hood.
    quad(mesh,cowlL,cowlR,floorFrontR,floorFrontL,dash*.43f);
    if(cabin.bonnetStart>cabin.scuttle) {
        // The tall van noses keep their forward bonnet while the cabin keeps
        // its true windscreen line. A cowl covers the space between the two.
        const auto seamL=body(-cabin.halfWidth,cabin.bonnetJoint,cabin.bonnetStart);
        const auto seamR=body(cabin.halfWidth,cabin.bonnetJoint,cabin.bonnetStart);
        quad(mesh,cowlL,cowlR,seamR,seamL,enamel*.76f);
        quad(mesh,seamL,seamR,body(cabin.halfWidth,doorFloor,cabin.bonnetStart),
             body(-cabin.halfWidth,doorFloor,cabin.bonnetStart),dash*.43f);
    }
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

    const float rw=cabin.roofHalfWidth,h=cabin.roof,front=cabin.header,rear=cabin.rear;
    const float headerY=std::lerp(h,cabin.belt,.12f);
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
        quad(mesh,headerL,roofRearL,ridgeRear,ridgeFront,headliner);
        quad(mesh,ridgeFront,ridgeRear,roofRearR,headerR,headliner*.87f);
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
        const auto frontTrim=body(inset,cabin.belt-.029f,cabin.scuttle);
        const auto rearTrim=body(inset,cabin.belt-.029f,doorBack);

        quad(mesh,cowl,rearSill,rearTrim,frontTrim,dash*1.2f);
        quad(mesh,frontTrim,rearTrim,floorRear,floorFront,doorTrim);
        quad(mesh,cowl,body(side-sign*.075f,cabin.belt,cabin.scuttle),glass,header,dash*1.12f);
        if(!cabin.openTop) {
            quad(mesh,header,roofRear,rearGlass,glass,headliner*.78f);
            quad(mesh,roofRear,rearGlass,body(inset,cabin.belt,doorBack+.12f),rearSill,doorTrim);
        } else {
            // The Tundra has a roll hoop and its side and rear window openings
            // remain exposed above the door line.
            quad(mesh,rearSill,body(inset,cabin.belt,doorBack+.12f),rearGlass,roofRear,doorTrim);
        }
        const float handle=std::lerp(doorBack,cabin.scuttle,.61f);
        const float grip=inset-sign*.014f;
        quad(mesh,body(grip,cabin.belt-.125f,handle-.081f),body(grip,cabin.belt-.125f,handle+.08f),
             body(grip,cabin.belt-.091f,handle+.06f),body(grip,cabin.belt-.091f,handle-.07f),dash*1.8f);
    }
    const auto rearSillL=body(-cabin.halfWidth,cabin.belt,doorBack);
    const auto rearSillR=body(cabin.halfWidth,cabin.belt,doorBack);
    quad(mesh,floorRearL,floorRearR,rearSillR,rearSillL,doorTrim*.83f);
    // The rim is a tube; its spokes and center cap sit on distinct surfaces.
    const float turn=g.car.steeringAngle*5.7f;
    auto wheel=[&](float a,float r,float depth) {
        const float rise=r*std::cos(a);
        return point(r*std::sin(a),-.405f+rise,.445f+rise*.35f+depth);
    };
    auto rim=[&](float a,int ring) {
        const float t=2*iron::pi*ring/8.f;
        return wheel(a,.170f+.016f*std::cos(t),.016f*std::sin(t));
    };
    for (int i=0;i<48;++i) {
        const float a=turn+2*iron::pi*i/48,b=turn+2*iron::pi*(i+1)/48;
        for(int ring=0;ring<8;++ring) {
            const auto rubber=i<2?cream:dash*(.42f+.04f*std::min(ring,8-ring));
            quad(mesh,rim(a,ring),rim(b,ring),rim(b,ring+1),rim(a,ring+1),rubber);
        }
    }
    for (float a:{1.32f,3.1416f,4.96f}) {
        a+=turn;
        quad(mesh,wheel(a-.12f,.170f,.008f),wheel(a+.12f,.170f,.008f),
             wheel(a+.68f,.033f,.008f),wheel(a-.68f,.033f,.008f),dash*1.3f);
    }
    for (int i=0;i<16;++i)
        triangle(mesh,wheel(0,0,-.013f),wheel(i*iron::pi/8,.051f,-.013f),
                 wheel((i+1)*iron::pi/8,.051f,-.013f),enamel);
}

void rallyPassenger(iron::WorldMesh& mesh,const ActorModels& models,const Camera& cam,const Game& g) {
    const auto& cabin=cabinForCar(g.car.modelIndex);
    const float x=std::min(.34f,cabin.halfWidth-.19f);
    const float y=std::max(cabin.seatY-.60f,cabin.belt-.33f);
    const float z=cabin.seatZ-.015f;
    const auto seat=cabin.local(x,y,z);
    auto point=[&](float dx,float dy,float dz) {
        return cam.eye+cam.right*(seat.x+dx)+cam.up*(seat.y+dy)+cam.forward*(seat.z+dz);
    };
    constexpr float width=.151f,front=.264f,rear=-.287f;
    constexpr Vec3 cloth{.14f,.155f,.176f},trim{.085f,.096f,.108f};
    quad(mesh,point(-width,0,rear),point(width,0,rear),point(width,0,front),point(-width,0,front),cloth);
    quad(mesh,point(-width,-.071f,front),point(width,-.071f,front),point(width,0,front),point(-width,0,front),trim);
    for(float side:{-1.f,1.f})
        quad(mesh,point(side*width,0,rear),point(side*width,0,front),
             point(side*width,-.071f,front),point(side*width,-.071f,rear),trim);
    const auto bottomL=point(-width,0,rear),bottomR=point(width,0,rear);
    const auto topL=point(-.125f,.265f,rear-.056f),topR=point(.125f,.265f,rear-.056f);
    quad(mesh,bottomL,bottomR,topR,topL,cloth);
    const auto back=cam.forward*(-.047f);
    quad(mesh,bottomL+back,bottomR+back,topR+back,topL+back,trim);
    quad(mesh,topL,topR,topR+back,topL+back,trim);
    quad(mesh,bottomL,topL,topL+back,bottomL+back,trim);
    quad(mesh,bottomR,topR,topR+back,bottomR+back,trim);
    const size_t firstDogVertex=mesh.size();
    models.append(mesh,ModelKind::RallyDog,{},-.22f);
    for(size_t i=firstDogVertex;i<mesh.size();++i) {
        const auto local=mesh[i].position;
        mesh[i].position=point(local.x,local.y-.001f,local.z);
    }
}

}
Scene::Scene(const std::filesystem::path& assets):models(assets),hud(assets/"type") {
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
        const float scuttle=cabin.bonnetCut();
        const float lift=bodyLift(g.car.setup,g.car.tune);
        const float glassHeight=cabin.seatY+lift-.018f;
        const float sealBase=(cabin.bonnetStart>cabin.scuttle?cabin.bonnetJoint:cabin.belt)+lift;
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
void Scene::appendTraffic(iron::WorldMesh& out,int variant,Vec3 origin,float yaw,float pitch,float roll,const Damage& damage) const {
    static constexpr Vec3 colors[]={{.46f,.8f,1.f},{.96f,.86f,.42f},{.48f,1,.72f},{.63f,.68f,.9f}};
    models.appendCar(out,variant%2?ModelKind::Car:ModelKind::Coupe,origin,yaw,pitch,roll,colors[variant%4],
                     variant<4?RallySetup::Tarmac:RallySetup::Gravel,damage);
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
    buildSky(skyMesh,cam,g.environment);
    addPrecipitation(vertices,cam,g);
    hud.appendEventSigns(vertices,cam,g,options.touch);
    roadMarks(vertices,g.mayhem);
    for (const Gib& piece:g.mayhem.gibs) models.appendGib(vertices,piece);
    if (const auto* gate=g.target()) beacon(vertices,*gate,g.mode==Mode::Rally?5.5f:7.5f,g.worldTime);
    finishRange();
    for (size_t i=0;i<g.mayhem.actors.size();++i) {
        const auto& actor=g.mayhem.actors[i];
        const float dx=actor.x-cam.eye.x,dz=actor.z-cam.eye.z;
        if (!actor.active || dx*dx+dz*dz>270.f*270.f) continue;
        if (actor.kind==ActorKind::Traffic) {
            const int variant=int(i%4)+(i%3==0?4:0);
            const auto pose=trafficGroundPose(actor.x,actor.z,actor.yaw);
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
            const bool scared=actor.panicTime>0;
            const auto body=actor.pedestrian==PedestrianStyle::Spectator?ModelKind::Spectator:ModelKind::Pedestrian;
            models.append(vertices,body,p,actor.yaw,scared?-.12f:0.f,0,{1,1,1},
                          .5f+.5f*std::sin(g.worldTime*(scared?12.f:5.f)+i));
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
    if (options.vr) {
        appendBonnet(g); cockpit(vertices,cam,g);
        appendInstrumentDeck(vertices,cam,cabinForCar(g.car.modelIndex));
        if(g.mode==Mode::Rally) rallyPassenger(vertices,models,cam,g);
        appendMirrorGeometry(vertices,mirrorGlass,cockpitMirrors(cam,g.car.modelIndex));
        hud.appendInstruments(instruments,cam,g);
    }
    else models.appendCar(vertices,g.body,{g.car.x,g.car.y,g.car.z},g.car.yaw,g.car.pitch,g.car.roll,g.paintColor(),g.car.setup,g.car.damage,g.car.steeringAngle,
                          g.car.wheelAngles(),g.car.tune,g.bodyKit);
    if (!options.vr && g.nitro.active) exhaustFlame(vertices,g);
    if (options.vr) glassMarks(vertices,g);
    finishRange();
    // Keep fine garage geometry near the origin, where its layers can be
    // represented independently even when the car is far out on a route.
    const bool garage=showGarage(options,g);
    const auto overlayCamera=(garage || options.menu)?cam.localView():cam;
    if (garage && g.garagePage!=Game::GaragePage::Map) serviceModel(overlayMesh,models,overlayCamera,g,options.vr);
    hud.append(overlayMesh,overlayCamera,g,options,notificationView);
    return vertices;
}
}
