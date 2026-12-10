#include "cockpit.hpp"
#include "mesh_renderer.hpp"
#include "xr64.hpp"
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
}
int main() {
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
    Car car;car.vx=12;car.vz=16;car.rpm=4271.2f;car.gear=3;
    auto values=cockpitReadings(car);
    check(values.speedKmh==72 && values.rpm==4271 && values.gear=="3","physical cluster uses resultant speed, engine RPM and actual gear");
    car.gear=-1;check(cockpitReadings(car).gear=="R","reverse display"); car.gear=0;check(cockpitReadings(car).gear=="N","neutral display");
    check(glGetError()==GL_NO_ERROR,"mirror render completed without GPU errors");
    draw.release(gpu);draw.release(panelGpu);glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER,display);glDeleteFramebuffers(1,&fbo);glDeleteTextures(1,&atlas);
    return failures?1:0;
}
