#include "world_renderer.hpp"
#include "materials.hpp"
#include "gouraud.hpp"
#include <algorithm>
#include <cmath>

namespace fz {
WorldRenderer::WorldRenderer(const iron::WorldMesh& scenery) : litScenery(scenery) {
    vesper::vr::GouraudNormals smoothing;
    normals=smoothing.build(scenery,true);
    for(auto& n:normals) n=n*(1.f/std::max(.0001f,iron::length(n)));
    glGenTextures(1,&atlas);
    glBindTexture(GL_TEXTURE_2D,atlas);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    // Each tile is 32 square with two texels of padding. Limit minification so
    // adjacent atlas materials cannot bleed into a distant strip of road.
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,2);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,256,256,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
}
WorldRenderer::~WorldRenderer() {
    renderer.release(terrain); renderer.release(actors);
    renderer.release(sky); renderer.release(overlay);
    glDeleteTextures(1,&atlas);
}
void WorldRenderer::stream(iron::MeshRenderer::GpuMesh& target,const iron::WorldMesh& source) {
    if(source.empty()) {target.count=0; return;}
    if(!target.vao) {target=renderer.upload(source); return;}
    glBindBuffer(GL_ARRAY_BUFFER,target.vbo);
    glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(source.size()*sizeof(iron::WorldVertex)),source.data(),GL_STREAM_DRAW);
    target.count=static_cast<GLsizei>(source.size());
}
void WorldRenderer::updateAtlas(RoadCondition road) {
    constexpr float steps=8.f;
    const int wet=static_cast<int>(std::lround(steps*road.wetness));
    const int snow=static_cast<int>(std::lround(steps*road.snowCover));
    if(wet==wetStep && snow==snowStep) return;
    const auto pixels=materialAtlas(wet/steps,snow/steps);
    glBindTexture(GL_TEXTURE_2D,atlas);
    glTexSubImage2D(GL_TEXTURE_2D,0,0,0,256,256,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    wetStep=wet; snowStep=snow;
}
void WorldRenderer::updateSun(const iron::WorldMesh& base,const Environment& env) {
    // Relight shared corner normals every ten solar minutes, once for both eyes.
    const int time=int(env.hour*6),cloud=int(env.cloud*8.f);
    if(time==sunStep && cloud==cloudStep) return;
    sunStep=time; cloudStep=cloud;
    const iron::Vec3 sun{env.sunX,env.sunY,env.sunZ};
    const float direct=env.daylight*(1.f-.80f*env.cloud);
    for(size_t i=0;i<base.size();++i) {
        const auto n=normals[i],albedo=base[i].color;
        float diffuse=std::max(0.f,iron::dot(n,sun))*direct;
        float ambient=.74f+.10f*env.cloud+.055f*std::max(0.f,n.y);
        litScenery[i].color={albedo.x*(ambient+.32f*diffuse),albedo.y*(ambient+.29f*diffuse),
                             albedo.z*(ambient+.04f+.21f*diffuse)};
    }
    stream(terrain,litScenery);
}
void WorldRenderer::update(Scene& scene,const Camera& cam,const Game& game,HudOptions hud) {
    const auto& env=game.environment;
    updateAtlas(env.road);
    updateSun(scene.environment(),env);
    stream(actors,scene.build(cam,game,hud));
    stream(sky,scene.sky());
    stream(overlay,scene.overlay());
    const float night=1.f-env.daylight;
    const float sunset=(1.f-std::min(1.f,std::abs(env.sunY)*3.f))*(1.f-env.cloud);
    const float visibility=1.f/(1.f/1100.f+env.fog/65.f+env.rain/610.f+env.snow/330.f+night/210.f);
    worldFrame.fog=horizonColor(env);
    worldFrame.fogDensity=1.f/visibility;
    worldFrame.tint={1.f-.26f*night,.98f-.11f*night-.12f*sunset,1.f-.20f*sunset};
    worldFrame.gain=(.39f+.65f*env.daylight)*(1.f-.18f*env.cloud);
    headlightStrength=game.car.damage.totalled ? 0.f : std::clamp(.85f*night+.19f*env.fog+.12f*env.rain,0.f,1.f);
    const float pitch=game.car.pitch-.027f;
    worldFrame.lampAxis={std::sin(game.car.yaw)*std::cos(pitch),std::sin(pitch),std::cos(game.car.yaw)*std::cos(pitch)};
    const float height=.65f+carSpec(game.car.modelIndex).cgHeight-.49f;
    worldFrame.lampOrigin={game.car.x+2.35f*std::sin(game.car.yaw),game.car.y+height+2.35f*std::sin(game.car.pitch),
                           game.car.z+2.35f*std::cos(game.car.yaw)};
    if(headlightStrength>=.02f) headlights.prepare(worldFrame,terrain,actors);
    else headlightStrength=0.f;
    std::array<Headlights::Contact,Headlights::maxContacts> contacts{};
    int count=0;
    auto contact=[&](float x,float z,float yaw,float ground,float strength) {
        contacts[count++]={{x,ground,z,strength},{std::sin(yaw),std::cos(yaw)}};
    };
    float ground=driveHeight(game.car.x,game.car.z);
    if(ground>game.car.y+.65f) ground=groundHeight(game.car.x,game.car.z);
    const float heightAbove=std::max(0.f,game.car.y-ground);
    contact(game.car.x,game.car.z,game.car.yaw,ground,.58f*std::exp(-.85f*heightAbove*heightAbove));
    for(const auto& actor:game.mayhem.actors) {
        if(count==Headlights::maxContacts) break;
        if(actor.active && actor.kind==ActorKind::Traffic)
            contact(actor.x,actor.z,actor.yaw,groundHeight(actor.x,actor.z),.56f);
    }
    headlights.setContacts(contacts,count);
    worldFrame.psxAtlas=atlas;
}
void WorldRenderer::draw(const avp::Matrix& projection,int width,int height) {
    glViewport(0,0,width,height);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glClearColor(worldFrame.fog.x,worldFrame.fog.y,worldFrame.fog.z,1);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    iron::MeshFrame unlit;
    unlit.viewProjection=projection; unlit.psxAtlas=atlas;
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    renderer.draw(sky,unlit);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    worldFrame.viewProjection=projection;
    headlights.draw(worldFrame,headlightStrength,terrain,actors);
    // The geometric HUD and service preview retain their own internal depth.
    if(overlay.count) {
        glClear(GL_DEPTH_BUFFER_BIT);
        renderer.draw(overlay,unlit);
    }
}
}
