#include "headlights.hpp"
#include "xr64.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>

namespace {
using iron::Vec3;
using iron::WorldMesh;
void quad(WorldMesh& mesh,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Vec3 color) {
    for(auto p:{a,b,c,a,c,d}) mesh.push_back({p,color});
}
constexpr int width=384,height=384;
unsigned sample(float x,float z) {
    const int px=int((x/10.f+1.f)*.5f*width),py=int(z/40.f*height);
    unsigned char rgba[4]{};
    glReadPixels(px,py,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
    return rgba[0];
}
}
int main() {
    xr64::Config cfg; cfg.present=xr64::Present::Offscreen; cfg.width=width; cfg.height=height;
    xr64::Engine engine(cfg);
    engine.pixel(0,0);
    iron::MeshRenderer meshRenderer; fz::Headlights lamps;
    WorldMesh road,obstacle;
    quad(road,{-10,0,0},{10,0,0},{10,0,40},{-10,0,40},{.5f,.5f,.5f});
    quad(road,{-5,.01f,4},{5,.01f,4},{5,.01f,5},{-5,.01f,5},{.95f,.95f,.95f});
    quad(obstacle,{-1.1f,0,9},{1.1f,0,9},{1.1f,2,9},{-1.1f,2,9},{.6f,.3f,.2f});
    // A small rise on one half of the carriageway, viewed under grazing light.
    quad(road,{-3,0,13},{-.3f,0,13},{-.3f,.16f,15},{-3,.16f,15},{.5f,.5f,.5f});
    quad(road,{-3,.16f,15},{-.3f,.16f,15},{-.3f,0,16},{-3,0,16},{.5f,.5f,.5f});
    for(int kind=1;kind<=3;++kind) {
        const auto start=road.size();
        const float x=-8.f+kind*3.f;
        quad(road,{x,.02f,24},{x+1,.02f,24},{x+1,.02f,25},{x,.02f,25},{.6f,.6f,.6f});
        for(size_t i=start;i<road.size();++i) {
            road[i].textured=float(kind); road[i].u=road[i].v=.5f;
        }
    }
    GLuint atlas{};
    const unsigned char texel[]{215,85,40,0};
    glGenTextures(1,&atlas); glBindTexture(GL_TEXTURE_2D,atlas);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,texel);
    auto ground=meshRenderer.upload(road), wall=meshRenderer.upload(obstacle);
    const fz::Headlights::Mesh empty{};
    iron::MeshFrame frame;
    frame.viewProjection={.1f,0,0,0, 0,0,-.1f,0, 0,.05f,0,0, 0,-1,0,1};
    frame.tint={1,1,1}; frame.gain=.28f; frame.fog={.01f,.01f,.01f};
    frame.psxAtlas=frame.atlas=atlas;
    frame.lampOrigin={0,.72f,0}; frame.lampAxis={0,0,1};
    std::array<fz::Headlights::Contact,fz::Headlights::maxContacts> contacts{};
    contacts[0]={{0,0,4.5f,.60f},{0,1}};
    auto render=[&](float strength,bool blocked,bool contact) {
        lamps.setContacts(contacts,contact?1:0);
        const auto& actors=blocked?wall:empty;
        if(strength>0) lamps.prepare(frame,ground,actors);
        glViewport(0,0,width,height); glDisable(GL_CULL_FACE); glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDepthFunc(GL_LEQUAL);
        glClearColor(0,0,0,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        lamps.draw(frame,strength,ground,actors);
    };
    int failures=0;
    auto check=[&](bool ok,const char* text) {if(!ok) {std::cerr<<text<<'\n'; ++failures;}};
    render(0,false,false);
    const auto dark=sample(0,18), outside=sample(8,10),stripe=sample(0,4.5f);
    check(sample(-4.5f,24.5f)==215 && std::abs(int(sample(-1.5f,24.5f))-36)<=1
          && std::abs(int(sample(1.5f,24.5f))-36)<=1,"gameplay, PSX and repeated material selectors retain their source albedo");
    const unsigned char emissive[]{215,85,40,220};
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D,atlas);
    glTexSubImage2D(GL_TEXTURE_2D,0,0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,emissive);
    render(0,false,false);
    check(sample(-1.5f,24.5f)>155 && sample(1.5f,24.5f)>155,
          "emissive textured world geometry remains bright when headlights are off");
    render(.9f,false,false);
    const auto lit=sample(0,18), shoulder=sample(4,18);
    check(sample(-1.5f,17)>.78f*sample(1.5f,17),"low ridge leaves readable light on the road behind it");
    check(lit>dark+35 && shoulder>dark+20,"beam lights the receiving surface");
    check(std::abs(int(sample(8,10))-int(outside))<2,"unlit shoulder retains its original material");
    render(.9f,true,false);
    check(sample(0,18)<dark+6 && sample(4,18)>shoulder-4,"foreground wall shadows road while its sides stay lit");
    WorldMesh localObstacle;
    quad(localObstacle,{-1.1f,0,0},{1.1f,0,0},{1.1f,2,0},{-1.1f,2,0},{.6f,.3f,.2f});
    quad(localObstacle,{-1.1f,1,1},{1.1f,1,1},{1.1f,1,3},{-1.1f,1,3},{1,0,0});
    auto cached=meshRenderer.upload(localObstacle);
    const auto model=avp::translation(0,0,9);
    const fz::Headlights::Slice floor{ground.vao,0,ground.count}, instance{cached.vao,0,cached.count,&model};
    lamps.prepare(frame,std::span(&floor,1),std::span(&instance,1));
    glViewport(0,0,width,height);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    lamps.draw(frame,.9f,std::span(&floor,1),std::span(&instance,1));
    check(sample(0,18)<dark+6 && sample(4,18)>shoulder-4,"cached mesh casts a shadow at its world pose");
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    lamps.draw(frame,0,std::span(&floor,1),std::span(&instance,1));
    check(sample(0,11)>dark+20 && std::abs(int(sample(0,2))-int(dark))<2,
          "cached mesh is drawn at its world pose in the color pass");
    meshRenderer.release(cached);
    render(0,false,true);
    const auto shadowedPaint=sample(0,4.5f),shadowedRoad=sample(0,3.8f);
    check(shadowedPaint<stripe-15 && shadowedPaint>shadowedRoad+9,"contact shadow preserves paint contrast beneath the car");
    frame.fogDensity=.55f;
    render(.9f,false,false);
    check(sample(0,18)<lit*.6f,"headlight and base color pass through the same eye-space fog");
    frame.fogDensity=0;
    frame.lampAxis={1,0,0};
    render(.9f,false,false);
    check(std::abs(int(sample(0,18))-int(dark))<2,"turning the car rotates the light mask");
    check(glGetError()==GL_NO_ERROR,"desktop GL render completed without errors");
    meshRenderer.release(ground); meshRenderer.release(wall); glDeleteTextures(1,&atlas);
    return failures?1:0;
}
