#include "showroom.hpp"
#include "workshop_layout.hpp"
#include <algorithm>
#include <cmath>

namespace fz {
namespace {
using iron::Vec3;
using iron::WorldMesh;

void quad(WorldMesh& mesh,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Vec3 color) {
    for(auto p:{a,b,c,a,c,d}) mesh.push_back({p,color});
}

void block(WorldMesh& mesh,Vec3 low,Vec3 high,Vec3 paint) {
    const auto [x,y,z]=low;
    const auto [r,t,f]=high;
    quad(mesh,{x,y,z},{r,y,z},{r,t,z},{x,t,z},paint);
    quad(mesh,{r,y,f},{x,y,f},{x,t,f},{r,t,f},paint*.70f);
    quad(mesh,{x,y,f},{x,y,z},{x,t,z},{x,t,f},paint*.82f);
    quad(mesh,{r,y,z},{r,y,f},{r,t,f},{r,t,z},paint*.90f);
    quad(mesh,{x,t,z},{r,t,z},{r,t,f},{x,t,f},paint*1.12f);
    quad(mesh,{x,y,f},{r,y,f},{r,y,z},{x,y,z},paint*.60f);
}


constexpr Vec3 platformColor{.34f,.38f,.39f};

Vec3 circle(float radius,float y,int step) {
    const float a=step*(2.f*iron::pi/64.f);
    return {radius*std::cos(a),y,radius*std::sin(a)};
}
}

iron::WorldMesh showroomInterior() {
    WorldMesh mesh;
    constexpr Vec3 concrete{.29f,.33f,.34f},steel{.12f,.16f,.18f},lamp{.94f,1.f,.98f};
    // Cast the pools from the overhead strips into the floor's vertex colours.
    for(int z=-14;z<12;++z) for(int x=-14;x<14;++x) {
        for(auto [dx,dz]:{std::pair{0,0},{1,0},{1,1},{0,0},{1,1},{0,1}}) {
            const float X=float(x+dx),Z=float(z+dz);
            const float lum=.61f+.56f*std::exp(-.027f*(X*X+Z*Z));
            mesh.push_back({{X,-.02f,Z},concrete*lum});
        }
    }
    // A continuous service-bay wall, clerestory and exposed roof beams surround
    // the seat, so looking away from the car in OpenXR still reveals the garage.
    for(float side:{-1.f,1.f}) {
        const float wall=side*12.f;
        block(mesh,{-14.f,-.03f,wall-.08f},{14.f,6.8f,wall+.08f},{.32f,.38f,.40f});
        for(int i=-3;i<4;++i) {
            const float x=i*4.f;
            block(mesh,{x-1.94f,3.8f,wall-.12f},{x+1.94f,5.75f,wall+.12f},{.56f,.67f,.69f});
            block(mesh,{x-.05f,0,wall-.19f},{x+.05f,6.8f,wall+.19f},steel);
        }
        block(mesh,{-14.f,3.76f,wall-.14f},{14.f,3.84f,wall+.14f},steel);
        block(mesh,{-14.f,1.08f,wall-.11f},{14.f,1.14f,wall+.11f},{.76f,.40f,.13f});
        block(mesh,{side*14.f-.08f,-.02f,-12.f},{side*14.f+.08f,6.8f,12.f},steel);
    }
    block(mesh,{-14,6.8f,-12},{14,6.92f,12},{.21f,.25f,.27f});
    for(int i=-2;i<=2;++i) {
        const float x=i*5.f;
        block(mesh,{x-.10f,6.42f,-12},{x+.10f,6.8f,12},steel);
        for(float z:{-6.f,0.f,6.f})
            block(mesh,{x-.08f,6.36f,z-1.9f},{x+.08f,6.43f,z+1.9f},lamp);
    }
    // The roller door and tool cabinets give the turntable a local workshop setting.
    block(mesh,{-4,0,11.50f},{4,3.68f,11.90f},{.18f,.23f,.25f});
    for(int i=1;i<=12;++i) {
        const float y=.28f*i;
        block(mesh,{-3.90f,y,11.47f},{3.90f,y+.028f,11.52f},{.31f,.37f,.38f});
    }
    for(float x:{-6.f,6.f}) {
        block(mesh,{x-.9f,0,10.5f},{x+.9f,1.12f,11.4f},{.57f,.21f,.10f});
        block(mesh,{x-.95f,1.12f,10.46f},{x+.95f,1.20f,11.46f},steel);
        for(int drawer=0;drawer<3;++drawer)
            block(mesh,{x-.72f,.30f+drawer*.3f,10.47f},{x+.72f,.34f+drawer*.3f,10.50f},{.58f,.64f,.65f});
    }
    for(int i=0;i<64;++i) {
        const auto a=circle(3.43f,showroomPlatformHeight,i),b=circle(3.43f,showroomPlatformHeight,i+1);
        for(auto p:{Vec3{0,showroomPlatformHeight,0},a,b}) mesh.push_back({p,platformColor});
        quad(mesh,a,b,circle(3.43f,-.018f,i+1),circle(3.43f,-.018f,i),steel);
        quad(mesh,circle(3.32f,showroomPlatformHeight+.001f,i),circle(3.36f,showroomPlatformHeight+.001f,i),
             circle(3.36f,showroomPlatformHeight+.001f,i+1),circle(3.32f,showroomPlatformHeight+.001f,i+1),
             i%16<2?Vec3{.93f,.58f,.22f}:Vec3{.52f,.59f,.60f});
    }
    return mesh;
}

void addShowroomShadow(WorldMesh& mesh,Vec3 low,Vec3 high) {
    const float cx=(low.x+high.x)*.5f,cz=(low.z+high.z)*.5f;
    const float rx=(high.x-low.x)*.61f,rz=(high.z-low.z)*.57f;
    for(int i=0;i<40;++i) {
        auto vertex=[&](int step,float radius,float shade) {
            const float a=step*(2.f*iron::pi/40.f);
            mesh.push_back({{cx+rx*radius*std::cos(a),.002f,cz+rz*radius*std::sin(a)},platformColor*shade});
        };
        vertex(i,0,.24f);vertex(i,.7f,.33f);vertex(i+1,.7f,.33f);
        vertex(i,.7f,.33f);vertex(i,1,1);vertex(i+1,1,1);
        vertex(i,.7f,.33f);vertex(i+1,1,1);vertex(i+1,.7f,.33f);
    }
}

avp::Matrix showroomPose(const Camera& cam,Vec3 low,Vec3 high) {
    const auto aperture=WorkshopLayout::forAspect(cam.aspect).preview;
    const float sx=(aperture.x+.5f*aperture.w-360.f*cam.aspect)*cam.slope/360.f;
    const float sy=(360.f-aperture.y-.52f*aperture.h)*cam.slope/360.f;
    const float radius=std::hypot(std::max(-low.x,high.x),std::max(-low.z,high.z));
    const float height=high.y-low.y;
    const float yaw=std::atan(sx),pitch=-.19f;
    const auto basis=avp::rotation(yaw,pitch);
    // Keep the frame stable while orbiting. Fit a cylinder enclosing the model
    // to the clear UI aperture, accounting for its perspective overhang.
    float distance=2.f;
    for(int i=0;i<32;++i) for(float y:{-.5f*height,.5f*height}) {
        const float a=i*iron::pi/16.f;
        const auto p=avp::point(basis,{radius*std::cos(a),y,radius*std::sin(a)});
        const float fitX=std::abs(p[0]-sx*p[2])*360.f/(.47f*aperture.w*cam.slope);
        const float fitY=std::abs(p[1]-sy*p[2])*360.f/(.47f*aperture.h*cam.slope);
        distance=std::max(distance,std::max(fitX,fitY)-p[2]);
    }
    const auto center=avp::translation(0,-(showroomPlatformHeight+low.y+.5f*height),0);
    return avp::multiply(avp::translation(sx*distance,sy*distance,distance),avp::multiply(basis,center));
}
}
