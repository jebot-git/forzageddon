#include "cockpit.hpp"
#include "arms.hpp"
#include "mesh_renderer.hpp"
#include "xr64.hpp"
#include "xr_view.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>

namespace {
using iron::Vec3;
using namespace fz;
constexpr int width=800,height=450;
avp::Matrix driverView(Vec3 eye) {
    constexpr float sx=1.05f,sy=.60f;
    return {1/sx,0,0,0, 0,1/sy,0,0, 0,0,1.001f,1, -eye.x/sx,-eye.y/sy,-eye.z*1.001f-.12f,-eye.z};
}
void panel(iron::WorldMesh& m,Vec3 p,Vec3 col) {
    for(Vec3 v:std::array<Vec3,6>{{{-.32f,-.5f,0},{.32f,-.5f,0},{.32f,.5f,0},{-.32f,-.5f,0},{.32f,.5f,0},{-.32f,.5f,0}}})
        m.push_back({p+v,col});
}
struct Spot {int count{}; double x{};};
std::array<Spot,4> read(int x,int y,int w,int h) {
    std::vector<unsigned char> data(size_t(w)*h*4);
    glReadPixels(x,y,w,h,GL_RGBA,GL_UNSIGNED_BYTE,data.data());
    std::array<Spot,4> spots{};
    for(int py=0;py<h;++py) for(int px=0;px<w;++px) {
        auto c=&data[4*(py*w+px)];
        int id=c[0]>180&&c[1]<40&&c[2]<40?0:c[2]>180&&c[0]<40?1:
               c[1]>180&&c[0]<40&&c[2]<40?2:c[0]>180&&c[1]>180&&c[2]<40?3:-1;
        if(id>=0){++spots[id].count;spots[id].x+=px;}
    }
    for(auto& spot:spots) if(spot.count) spot.x/=spot.count;
    return spots;
}
float shellHeight(const iron::WorldMesh& shell,float x,float z) {
    float top=-1.f;
    for(size_t i=0;i<shell.size();i+=3) {
        const auto a=shell[i].position,b=shell[i+1].position-a,c=shell[i+2].position-a;
        const float det=b.x*c.z-b.z*c.x;
        if(std::abs(det)<1e-8f) continue;
        const float u=((x-a.x)*c.z-(z-a.z)*c.x)/det;
        const float v=(b.x*(z-a.z)-b.z*(x-a.x))/det;
        if(u>=0 && v>=0 && u+v<=1) top=std::max(top,a.y+b.y*u+c.y*v);
    }
    return top;
}

}
int main(int argc,char** argv) {
    int failures=0;
    auto check=[&](bool ok,const char* s){if(!ok){std::cerr<<s<<'\n';++failures;}};
    xr64::Config cfg; cfg.present=xr64::Present::Offscreen; cfg.width=width; cfg.height=height;
    xr64::Engine engine(cfg); engine.pixel(0,0);
    GLint display{}; glGetIntegerv(GL_FRAMEBUFFER_BINDING,&display);
    GLuint atlas{},fbo{};
    glGenTextures(1,&atlas); glBindTexture(GL_TEXTURE_2D,atlas);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,mirrorAtlasWidth,mirrorAtlasHeight,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,atlas,0);
    check(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"mirror atlas framebuffer");
    iron::MeshRenderer draw;
    const Camera cam{{0,1.2f,0},{1,0,0},{0,1,0},{0,0,1},16.f/9,.60f};
    const auto mirrors=cockpitMirrors(cam);
    iron::WorldMesh targets;
    panel(targets,{-1.f,.9f,-12},{1,0,0});panel(targets,{1.f,.9f,-12},{0,0,1});
    panel(targets,{-5.05f,.75f,-11.2f},{0,1,0});panel(targets,{5.9f,.75f,-10.65f},{0,1,0});
    panel(targets,{0,.9f,8.f},{1,1,0});
    auto gpu=draw.upload(targets);
    glDisable(GL_CULL_FACE);glDisable(GL_DEPTH_TEST); glClearColor(0,0,0,1);
    auto render=[&](const Mirror& m,Vec3 eye) {
        glViewport(m.x,m.y,m.width,m.height); glScissor(m.x,m.y,m.width,m.height);
        glClear(GL_COLOR_BUFFER_BIT);
        iron::MeshFrame frame;frame.viewProjection=mirrorProjection(m,eye);draw.draw(gpu,frame);
        return read(m.x,m.y,m.width,m.height);
    };
    glEnable(GL_SCISSOR_TEST);
    const auto leftEye=cam.eye+Vec3{-.032f,0,0},rightEye=cam.eye+Vec3{.032f,0,0};
    for(Vec3 eye:{leftEye,rightEye}) {
        auto found=projectionEye(driverView(eye),{99,99,99});
        check(iron::length(found-eye)<.0001f,"extract actual eye center from its view-projection");
    }
    const auto& rear=mirrors[0];
    const auto l=render(rear,leftEye),r=render(rear,rightEye),flat=render(rear,cam.eye);
    check(flat[0].count>15 && flat[1].count>15 && flat[0].x<flat[1].x && !flat[3].count,
          "rearview sees rear targets; driver's left remains left and the forward target is outside");
    check(std::abs(l[0].x-r[0].x)>5.,"rearview responds independently to left and right eye positions");
    for(size_t i=1;i<mirrors.size();++i) {
        const auto side=render(mirrors[i],cam.eye);
        check(side[2].count>8 && !side[3].count,"door mirror sees a rear quarter target");
    }
    glDisable(GL_SCISSOR_TEST);glBindFramebuffer(GL_FRAMEBUFFER,display);glViewport(0,0,width,height);
    glClear(GL_COLOR_BUFFER_BIT);
    iron::WorldMesh frames,glass;appendMirrorGeometry(frames,glass,mirrors);
    auto panelGpu=draw.upload(glass);
    iron::MeshFrame view;view.viewProjection=driverView(cam.eye);view.atlas=atlas;draw.draw(panelGpu,view);
    const auto displayed=read(0,0,width,height);
    check(displayed[0].count>5 && displayed[1].count>5 && displayed[0].x<displayed[1].x && displayed[2].count>4,
          "the mirror surfaces display the rendered atlas with upright, correct-handed imagery");
    glBindFramebuffer(GL_FRAMEBUFFER,fbo);glEnable(GL_SCISSOR_TEST);
    targets.clear(); panel(targets,{1.9f,.9f,-12},{1,0,0}); draw.release(gpu);gpu=draw.upload(targets);
    const auto moved=render(rear,cam.eye);
    check(moved[0].count>8 && moved[0].x>flat[0].x+60. && !moved[1].count,"moving traffic and disappearing traffic change the live image");
    const Camera parked{{-3772.f,68.f,5238.f},{0,0,-1},{0,1,0},{1,0,0},cam.aspect,cam.slope};
    auto world=[&](Vec3 local) {
        return parked.eye+parked.right*local.x+parked.up*local.y+parked.forward*local.z;
    };
    ActorModels roster(argc>1?argv[1]:"assets");
    for(int model=0;model<carCount;++model) {
        const auto& cabin=cabinForCar(model);
        const auto rig=cockpitMirrors(parked,model);
        const std::array<Vec3,3> mounts{
            world(rearMirrorMount(cabin)),
            world(cabin.local(-cabin.halfWidth,cabin.cowlY,cabin.scuttle)),
            world(cabin.local(cabin.halfWidth,cabin.cowlY,cabin.scuttle))};
        iron::WorldMesh shell;
        roster.appendCar(shell,modelForCar(model),{},0,0,0,{1,1,1},RallySetup::Tarmac,{});
        const float top=shellHeight(shell,cabin.seatX,cabin.seatZ);
        check(cabin.openTop?top<cabin.seatY:top>cabin.seatY+.13f,"driver eye fits inside the MD3 roof/open tub");
        const float bonnet=shellHeight(shell,.10f,cabin.scuttle+.01f);
        if(std::abs(bonnet-cabin.cowlY)>=.05f) std::cerr<<carSpec(model).name<<" cowl "<<cabin.cowlY<<" body "<<bonnet<<'\n';
        check(std::abs(bonnet-cabin.cowlY)<.05f,"cowl meets the actual bonnet within five centimetres");
        const auto lower=cabin.windscreen(0,0),upper=cabin.windscreen(0,1);
        check(lower.z>upper.z && lower.y<0 && upper.y>0,"eye line crosses the fitted windscreen");
        const auto first=gearLever(cabin,1,true),second=gearLever(cabin,2,true),third=gearLever(cabin,3,true);
        const auto reverse=gearLever(cabin,-1,false),drive=gearLever(cabin,2,false);
        check(first.knob.z>second.knob.z+.04f && third.knob.x>first.knob.x+.015f &&
              iron::length(reverse.knob-drive.knob)>.035f,"selector tracks the H-gate and automatic range");
        check(std::abs(cabin.seatX+drive.knob.x)<cabin.halfWidth && cabin.seatZ+drive.knob.z<cabin.scuttle &&
              drive.knob.y<-.25f,"lever sits below the sightline and inside the fitted cabin");
        iron::WorldMesh localDeck,worldDeck;
        appendInstrumentDeck(localDeck,parked.localView(),cabin);
        appendInstrumentDeck(worldDeck,parked,cabin);
        bool registered=true;
        for(size_t j=0;j<localDeck.size();++j) {
            const auto& local=localDeck[j];const auto& moved=worldDeck[j];
            registered &= local.textured==3 && local.oneSided==float(fasciaMaterial(cabin.trim)) &&
                          local.u==moved.u && local.v==moved.v;
        }
        check(registered,"deck uses the fitted XR64 tile and carries fixed panel-local UVs through motion");
        const auto flatView=desktopDriverView(parked);
        auto visible=[&](Vec3 target) {
            const auto displacement=target-flatView.eye;
            const float depth=iron::dot(flatView.forward,displacement);
            return depth>.22f && std::abs(iron::dot(flatView.right,displacement))<depth*flatView.aspect*flatView.slope &&
                   std::abs(iron::dot(flatView.up,displacement))<depth*flatView.slope;
        };
        check(visible(rig[0].center) && visible(world({0,-.247f-cabinFinish(cabin.trim).rimRadius,.495f})),
              "desktop framing includes the rear mirror and steering hub");
        for(const auto& socket:instrumentSockets(cabin))
            check(visible(world({socket.x,socket.y,instrumentDepth(socket.y)})),"all four instruments fit in the driver's view");
        iron::WorldMesh housing,lenses;
        appendMirrorGeometry(housing,lenses,rig);
        check(lenses.size()==18,"every car has three reflection surfaces");
        for(size_t i=0;i<rig.size();++i) {
            check(iron::length(rig[i].mount-mounts[i])<.001f,"mirror stem shares a cabin attachment point");
            check(std::any_of(housing.begin(),housing.end(),[&](const auto& vertex) {
                return iron::length(vertex.position-mounts[i])<.036f;
            }),"mirror stem geometry reaches the cabin");
        }
    }
    Game movingCar;
    movingCar.car.x=92.f; movingCar.car.y=14.f; movingCar.car.z=-56.f;
    movingCar.car.yaw=.67f; movingCar.car.pitch=.23f; movingCar.car.roll=-.19f;
    const auto drivingSeat=seatCamera(movingCar);
    const auto drivingPose=actorModelMatrix({movingCar.car.x,movingCar.car.y,movingCar.car.z},
                                            movingCar.car.yaw,movingCar.car.pitch,movingCar.car.roll);
    const auto& cabin=cabinForCar(movingCar.car.modelIndex);
    const auto origin=avp::point(drivingPose,{cabin.seatX,cabin.seatY+bodyLift(movingCar.car.setup,movingCar.car.tune),cabin.seatZ});
    check(iron::length(drivingSeat.eye-Vec3{origin[0],origin[1],origin[2]})<.0001f &&
          std::abs(drivingSeat.right.y)>.05f && std::abs(drivingSeat.forward.y)>.10f,
          "cab and seat follow chassis pitch and roll");
    SeatedView tracking;
    XrPosef head{};
    head.orientation.w=1.f;
    tracking.recenter(head);
    head.position.x=.12f;
    head.position.y=.045f;
    const auto leaning=tracking.headCamera(drivingSeat,head);
    const auto lean=drivingSeat.right*.12f+drivingSeat.up*.045f;
    check(iron::length(leaning.eye-drivingSeat.eye-lean)<.00015f,
          "independent tracked lean stays relative to the tilted cabin");

    XrView workshopEye{XR_TYPE_VIEW};
    workshopEye.pose=head;
    workshopEye.pose.orientation={0,std::sin(.06f),0,std::cos(.06f)};
    workshopEye.fov={-.85f,.95f,.77f,-.79f};
    const Vec3 previewPoint{-.28f,.14f,1.98f};
    const Vec3 worldPreview=drivingSeat.eye+drivingSeat.right*previewPoint.x+
                            drivingSeat.up*previewPoint.y+drivingSeat.forward*previewPoint.z;
    std::array<float,2> previewX{};
    for(size_t i=0;i<previewX.size();++i) {
        workshopEye.pose.position.x=head.position.x+(i==0?-.032f:.032f);
        const auto localView=tracking.projectionForSeat(workshopEye);
        const auto a=avp::point(localView,{previewPoint.x,previewPoint.y,previewPoint.z});
        const auto b=avp::point(tracking.projection(drivingSeat,workshopEye),{worldPreview.x,worldPreview.y,worldPreview.z});
        check(std::equal(a.begin(),a.end(),b.begin(),[](float u,float v){return std::abs(u-v)<.00004f;}),
              "seat-local garage preview follows the tracked eye like cabin geometry");
        previewX[i]=a[0]/(localView[3]*previewPoint.x+localView[7]*previewPoint.y+
                         localView[11]*previewPoint.z+localView[15]);
    }
    check(previewX[0]>previewX[1]+.01f,"the service preview retains left/right eye parallax");

    const Camera deckCam{{0,0,0},{1,0,0},{0,1,0},{0,0,1},cam.aspect,cam.slope};
    iron::WorldMesh moldedDeck;
    appendInstrumentDeck(moldedDeck,deckCam,cabin);
    auto sideOf=[](Vec3 a,Vec3 b,Vec3 p) {return (b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x);};
    for(const auto& pocket:instrumentSockets(cabin)) {
        const Vec3 center{pocket.x,pocket.y,instrumentDepth(pocket.y)};
        bool centerCovered=false;
        for(size_t i=0;i<moldedDeck.size();i+=3) {
            const auto a=moldedDeck[i].position,b=moldedDeck[i+1].position,c=moldedDeck[i+2].position;
            auto atFace=[](Vec3 p){return std::abs(p.z-instrumentDepth(p.y))<1e-5f;};
            if(!atFace(a)||!atFace(b)||!atFace(c)) continue;
            const float aa=sideOf(a,b,center),bb=sideOf(b,c,center),cc=sideOf(c,a,center);
            centerCovered|=(aa>1e-6f&&bb>1e-6f&&cc>1e-6f)||(aa<-1e-6f&&bb<-1e-6f&&cc<-1e-6f);
        }
        check(!centerCovered,"instrument has a physical opening through the deck");
    }
    Car car;car.vx=12;car.vz=16;car.rpm=4271.2f;car.gear=3;
    auto values=cockpitReadings(car);
    check(values.speedKmh==72 && values.rpm==4271 && values.gear=="3","physical cluster uses resultant speed, engine RPM and actual gear");
    car.gear=-1;check(cockpitReadings(car).gear=="R","reverse display"); car.gear=0;check(cockpitReadings(car).gear=="N","neutral display");
    check(glGetError()==GL_NO_ERROR,"mirror render completed without GPU errors");
    draw.release(gpu);draw.release(panelGpu);glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER,display);glDeleteFramebuffers(1,&fbo);glDeleteTextures(1,&atlas);
    return failures?1:0;
}
