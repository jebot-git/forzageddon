#include "world_renderer.hpp"
#include "showroom.hpp"
#include "materials.hpp"
#include "region.hpp"
#include <chrono>
#include <algorithm>
#include <cmath>

namespace fz {
namespace {
static_assert(chunkSize==regionChunkSize);
float distanceSquared(iron::Vec3 p,DrawBounds b) {
    auto axis=[](float v,float lo,float hi){return v-std::clamp(v,lo,hi);};
    const float x=axis(p.x,b.low.x,b.high.x),y=axis(p.y,b.low.y,b.high.y),z=axis(p.z,b.low.z,b.high.z);
    return x*x+y*y+z*z;
}
void joinAdjacent(std::vector<Headlights::Slice>& slices) {
    // Occlusion was evaluated front-to-back. Opaque surviving spans can now be
    // issued in VBO order, so each uninterrupted run uses one draw on either eye.
    std::sort(slices.begin(),slices.end(),[](auto a,auto b){return std::tie(a.vao,a.first)<std::tie(b.vao,b.first);});
    size_t count=0;
    for(const auto part:slices) {
        if(count && slices[count-1].vao==part.vao && slices[count-1].model==part.model &&
           slices[count-1].first+slices[count-1].count==part.first)
            slices[count-1].count+=part.count;
        else slices[count++]=part;
    }
    slices.resize(count);
}
DrawBounds instanceBounds(DrawBounds local,const avp::Matrix& model) {
    const auto center=(local.low+local.high)*.5f,half=(local.high-local.low)*.5f;
    const auto p=avp::point(model,{center.x,center.y,center.z});
    auto reach=[&](size_t row) {
        return std::abs(model[row])*half.x+std::abs(model[4+row])*half.y+std::abs(model[8+row])*half.z;
    };
    const iron::Vec3 world{p[0],p[1],p[2]},extent{reach(0),reach(1),reach(2)};
    return {world-extent,world+extent};
}
ChunkGeometry detail(ChunkKey key) {return prepareChunk(regionGeometry(key.x,key.z));}

}
WorldRenderer::WorldRenderer(const Scene& scene,const std::filesystem::path& assets)
    :landscape(assets/"terrain"/"dyfi.rtin") {
    const auto scenery=scene.environment();
    std::map<ChunkKey,iron::WorldMesh> cells;
    for(size_t i=0;i+2<scenery.size();i+=3) {
        const auto p=(scenery[i].position+scenery[i+1].position+scenery[i+2].position)*(1.f/3);
        auto& cell=cells[chunkAt(p.x,p.z)];
        cell.insert(cell.end(),scenery.begin()+i,scenery.begin()+i+3);
    }
    for(auto& [key,mesh]:cells) legacySource.emplace(key,prepareChunk(std::move(mesh)));
    // Traffic shares a small catalog of intact body, livery and setup variants.
    // Upload it once. Each pass applies the current actor pose to the same mesh.
    iron::WorldMesh traffic;
    for(int variant=0;variant<trafficVariants;++variant) {
        const auto first=traffic.size();
        scene.appendTraffic(traffic,variant);
        const auto vertices=std::span(traffic).subspan(first);
        trafficRanges[variant]={int(first),int(vertices.size()),drawBounds(vertices)};
    }
    trafficMesh=renderer.upload(traffic);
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
    for(auto& [key,cell]:resident) {release(cell.legacy); release(cell.regional);}
    renderer.release(serviceBay); renderer.release(displayCar);
    renderer.release(trafficMesh);
    for(auto& [id,car]:onlineDraws)renderer.release(car.mesh);
    renderer.release(actors); renderer.release(mirrorGlass); renderer.release(instruments);
    glDeleteFramebuffers(1,&mirrorFramebuffer); glDeleteTextures(1,&mirrorTexture);
    glDeleteRenderbuffers(1,&mirrorDepth);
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
void WorldRenderer::release(StaticMesh& mesh) {
    renderer.release(mesh.gpu);
    glDeleteBuffers(1,&mesh.normalBuffer);
    mesh={};
}
void WorldRenderer::upload(StaticMesh& mesh,const ChunkGeometry& src) {
    release(mesh);
    if(src.triangles.empty()) return;
    mesh.gpu=renderer.upload(src.triangles);
    mesh.ranges=src.ranges;
    glBindVertexArray(mesh.gpu.vao);
    glGenBuffers(1,&mesh.normalBuffer);
    glBindBuffer(GL_ARRAY_BUFFER,mesh.normalBuffer);
    glBufferData(GL_ARRAY_BUFFER,src.normals.size()*sizeof(iron::Vec3),src.normals.data(),GL_STATIC_DRAW);
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5,3,GL_FLOAT,GL_FALSE,sizeof(iron::Vec3),nullptr);
}
void WorldRenderer::residentAt(const Camera& cam) {
    cameraEye=cam.eye;
    const auto here=chunkAt(cam.eye.x,cam.eye.z);
    totals.uploaded=0;
    const bool moved=!center || *center!=here;
    if(moved) {
        const auto order=chunkWindow(cam.eye.x,cam.eye.z);
        const bool arrived=!center || std::abs(center->x-here.x)>chunkRadius || std::abs(center->z-here.z)>chunkRadius;
        center=here;
        for(auto it=resident.begin();it!=resident.end();) {
            if(std::abs(it->first.x-here.x)<=distantRadius && std::abs(it->first.z-here.z)<=distantRadius) {++it; continue;}
            release(it->second.legacy); release(it->second.regional); it=resident.erase(it);
        }
        auto provision=[&](ChunkKey key,bool distant,bool immediate) {
            auto [entry,fresh]=resident.try_emplace(key);
            auto& cell=entry->second;
            if(fresh) {
                auto legacy=legacySource.find(key);
                if(legacy!=legacySource.end()) upload(cell.legacy,legacy->second);
            } else if(cell.distant==distant) return;
            cell.distant=distant;
            cell.detailed=false;
            if(distant) {
                upload(cell.regional,landscape.tile(key));
            } else if(immediate) {
                upload(cell.regional,detail(key)); cell.detailed=true; ++totals.uploaded;
            } else upload(cell.regional,streamedLandscape(key));
        };
        // At spawn/fast travel, give the driver four fully detailed cells immediately.
        for(size_t i=0;i<order.size();++i) provision(order[i],false,arrived && i<4);
        for(const auto key:distantWindow(here)) provision(key,true,false);
    }
    if(pending.result.valid() && pending.result.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        auto prepared=pending.result.get();
        auto it=resident.find(pending.key);
        if(it!=resident.end() && !it->second.distant && !it->second.detailed) {
            upload(it->second.regional,prepared); it->second.detailed=true; ++totals.uploaded;
        }
    }
    if(!pending.result.valid()) {
        const auto order=chunkWindow(cam.eye.x,cam.eye.z);
        for(auto key:order) if(!resident.at(key).detailed) {
            pending.key=key;
            pending.result=std::async(std::launch::async,[key]{return detail(key);});
            break;
        }
    }
    if(moved || totals.uploaded) {
        totals.cells=totals.distantTiles=totals.bakedDistantTiles=totals.gpuVertices=0;
        for(const auto& [key,cell]:resident) {
            totals.cells+=!cell.distant;
            if(cell.distant && cell.regional.gpu.count>0) {
                ++totals.distantTiles;
                const auto kind=landscape.kind(key);
                totals.bakedDistantTiles+=kind==DistantTileKind::RTIN || kind==DistantTileKind::Exact;
            }
            totals.gpuVertices+=cell.legacy.gpu.count+cell.regional.gpu.count;
        }
    }
}
void WorldRenderer::casters(std::vector<Headlights::Slice>& terrain,std::vector<Headlights::Slice>& moving) const {
    // A circular bound also covers both edges of the dipped beam and the shadow-camera frustum.
    constexpr float reach2=80.f*80.f;
    auto add=[&](auto& list,GLuint vao,const DrawRange& part,const avp::Matrix* model=nullptr) {
        if(distanceSquared(worldFrame.lampOrigin,part.bounds)<=reach2) list.push_back({vao,part.first,part.count,model});
    };
    for(const auto& [key,cell]:resident) for(const auto* mesh:{&cell.legacy,&cell.regional})
        for(const auto& part:mesh->ranges) add(terrain,mesh->gpu.vao,part.draw);
    for(const auto& part:movingRanges) add(moving,actors.vao,part);
    for(const auto& part:trafficDraws) add(moving,trafficMesh.vao,part.range,&part.model);
    for(const auto& [id,car]:onlineDraws)add(moving,car.mesh.vao,car.world,&car.pose);
    joinAdjacent(terrain); joinAdjacent(moving);
}
void WorldRenderer::visible(const avp::Matrix& projection,std::vector<Headlights::Slice>& terrain,std::vector<Headlights::Slice>& moving) {
    Visibility visibility(projection);
    for(const auto& solid:nearbyBuildings)
        if(visibility.inFrustum(solid)) visibility.addSolid(solid);
    candidates.clear();
    totals.batches=totals.frustumCulled=totals.occluded=totals.drawn=0;
    for(const auto& [key,cell]:resident) for(const auto* mesh:{&cell.legacy,&cell.regional})
        for(const auto& part:mesh->ranges) {
            ++totals.batches;
            Visibility::ProjectedBounds bounds;
            if(!visibility.projectBounds(part.draw.bounds,bounds)) {++totals.frustumCulled; continue;}
            candidates.push_back({&part,mesh->gpu.vao,distanceSquared(cameraEye,part.draw.bounds),bounds});
        }
    std::sort(candidates.begin(),candidates.end(),[](auto& a,auto& b){return a.distance<b.distance;});
    for(const auto& c:candidates) {
        const auto& part=c.part->draw;
        if(visibility.hidden(c.bounds)) {++totals.occluded; continue;}
        terrain.push_back({c.vao,part.first,part.count});
        if(c.distance<220.f*220.f) for(auto& t:c.part->occluders) visibility.add(t);
    }
    auto addMoving=[&](DrawBounds bounds,Headlights::Slice slice) {
        ++totals.batches;
        Visibility::ProjectedBounds area;
        if(!visibility.projectBounds(bounds,area)) {++totals.frustumCulled; return;}
        if(visibility.hidden(area)) {++totals.occluded; return;}
        moving.push_back(slice);
    };
    for(const auto& part:movingRanges) addMoving(part.bounds,{actors.vao,part.first,part.count});
    for(const auto& part:trafficDraws)
        addMoving(part.range.bounds,{trafficMesh.vao,part.range.first,part.range.count,&part.model});
    const auto before=moving.size();
    for(const auto& [id,car]:onlineDraws)
        addMoving(car.world.bounds,{car.mesh.vao,0,car.mesh.count,&car.pose});
    totals.onlineDrawn=int(moving.size()-before);
    totals.drawn=int(terrain.size()+moving.size());
    joinAdjacent(terrain); joinAdjacent(moving);
    totals.drawCalls=int(terrain.size()+moving.size());
}
void WorldRenderer::updateOnlineCars(Scene& scene,const Camera& cam,const Game& g) {
    totals.onlineDrawn=0;
    for(auto& [id,car]:onlineDraws)car.present=false;
    for(const auto& driver:g.onlineCars) {
        const auto& p=driver.pose;
        const iron::Vec3 pos{p.x,p.y,p.z};
        if(iron::length(pos-cam.eye)>270.f ||
           iron::length(pos-iron::Vec3{g.car.x,g.car.y,g.car.z})<2.f)continue;
        auto& car=onlineDraws[driver.id];
        const std::array build{p.body,p.paint,p.setup,p.kit};
        if(car.appearance!=build || car.registration!=driver.identity.registration) {
            const auto body=scene.onlineCar(driver);
            car.local=drawBounds(body);
            renderer.release(car.mesh);car.mesh=renderer.upload(body);
            car.appearance=build; car.registration=driver.identity.registration;
        }
        car.pose=actorModelMatrix(pos,p.yaw,p.pitch,p.roll);
        car.world={0,car.mesh.count,instanceBounds(car.local,car.pose)};
        car.present=true;
    }
    for(auto it=onlineDraws.begin();it!=onlineDraws.end();) {
        if(it->second.present){++it;continue;}
        renderer.release(it->second.mesh);it=onlineDraws.erase(it);
    }
}
void WorldRenderer::updateShowroom(Scene& scene,const Camera& cam,const Game& game,HudOptions hud) {
    if(!serviceBay.vao) serviceBay=renderer.upload(showroomInterior());
    const ShowroomBuild selection{game.catalog,game.previewKit(),game.browsingLocked()?4u:game.paint,
                                   game.previewSetup(),game.previewTune(),game.driverIdentity().registration};
    if(showroomBuild!=selection) {
        auto mesh=scene.showroomCar(game);
        displayBounds=drawBounds(mesh);
        addShowroomShadow(mesh,displayBounds.low,displayBounds.high);
        stream(displayCar,mesh);
        showroomBuild=selection;
    }
    bayPose=showroomPose(cam,displayBounds.low,displayBounds.high);
    const auto turntable=avp::multiply(avp::translation(0,showroomPlatformHeight,0),
                                        avp::rotation(-2.22f+game.showroomYaw));
    displayPose=avp::multiply(bayPose,turntable);
    garageProjection=cam.localView().projection();
    scene.build(cam,game,hud);
    stream(overlay,scene.overlay());
    totals.uploaded=totals.batches=totals.drawn=totals.drawCalls=totals.occluded=totals.frustumCulled=0;
}
void WorldRenderer::drawShowroom(const avp::Matrix& projection) {
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LEQUAL);
    glClearColor(.10f,.13f,.14f,1);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    iron::MeshFrame frame;
    frame.viewProjection=projection;
    frame.pose=bayPose;
    renderer.draw(serviceBay,frame);
    frame.pose=displayPose;
    renderer.draw(displayCar,frame);
    glClear(GL_DEPTH_BUFFER_BIT);
    frame.pose=avp::identity;
    renderer.draw(overlay,frame);
}
void WorldRenderer::update(Scene& scene,const Camera& cam,const Game& game,HudOptions hud,const Camera* notificationView) {
    updateOnlineCars(scene,cam,game);
    inShowroom=game.workshopOpen() && !hud.menu;
    if(inShowroom) {
        updateShowroom(scene,cam,game,hud);
        return;
    }
    const auto& env=game.environment;
    updateAtlas(env.road);
    residentAt(cam);
    nearbyBuildings.clear();
    for(const auto& [key,cell]:resident) if(cell.detailed) {
        for(const auto& building:regionBuildings(key.x,key.z)) {
            const auto b=building.footprint;
            const DrawBounds solid{{b.minX+.05f,building.baseY+.05f,b.minZ+.05f},
                                   {b.maxX-.05f,building.baseY+building.wallHeight-.05f,b.maxZ-.05f}};
            if(distanceSquared(cameraEye,solid)<220.f*220.f) nearbyBuildings.push_back(solid);
        }
    }
    headlights.setSun({env.sunX,env.sunY,env.sunZ},env.daylight*(1.f-.8f*env.cloud),.74f+.10f*env.cloud);
    stream(actors,scene.build(cam,game,hud,notificationView));
    movingRanges=scene.actorRanges();
    trafficDraws.clear();
    for(const auto& instance:scene.trafficInstances()) {
        const auto& range=trafficRanges[instance.variant];
        trafficDraws.push_back({{range.first,range.count,instanceBounds(range.bounds,instance.model)},instance.model});
    }
    reflectedVertices=scene.reflectedVertexCount();
    stream(mirrorGlass,scene.mirrors()); stream(instruments,scene.dashboardInstruments());
    if(mirrorGlass.count) {mirrorRig=cockpitMirrors(cam,game.car.modelIndex); if(!mirrorFramebuffer) openMirrors();}
    stream(sky,scene.sky());
    stream(overlay,scene.overlay());
    garageProjection.reset();
    if(showGarage(hud,game) || hud.menu) garageProjection=cam.localView().projection();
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
    if(headlightStrength>=.02f) {
        terrainSlices.clear(); movingSlices.clear();
        casters(terrainSlices,movingSlices);
        headlights.prepare(worldFrame,terrainSlices,movingSlices);
    }
    else headlightStrength=0.f;
    std::array<Headlights::Contact,Headlights::maxContacts> contacts{};
    int count=0;
    auto contact=[&](float x,float z,float yaw,float ground,float strength,float width,float length) {
        contacts[count++]={{x,ground,z,strength},{std::sin(yaw),std::cos(yaw)},{width,length}};
    };
    float ground=driveHeight(game.car.x,game.car.z);
    if(ground>game.car.y+.65f) ground=groundHeight(game.car.x,game.car.z);
    const float heightAbove=std::max(0.f,game.car.y-ground);
    contact(game.car.x,game.car.z,game.car.yaw,ground,.58f*std::exp(-.85f*heightAbove*heightAbove),1.12f,2.30f);
    std::vector<std::pair<float,const Actor*>> traffic;
    for(const auto& actor:game.mayhem.actors) {
        const float dx=actor.x-cameraEye.x,dz=actor.z-cameraEye.z;
        if(actor.active && actor.kind==ActorKind::Traffic && dx*dx+dz*dz<270.f*270.f)
            traffic.emplace_back(dx*dx+dz*dz,&actor);
    }
    const size_t nearby=std::min(traffic.size(),size_t(Headlights::maxContacts-count));
    std::partial_sort(traffic.begin(),traffic.begin()+nearby,traffic.end(),[](auto a,auto b){return a.first<b.first;});
    for(size_t i=0;i<nearby;++i) {
        const auto& a=*traffic[i].second;
        contact(a.x,a.z,a.yaw,trafficPose(a).y,.56f,a.halfWidth+.12f,a.halfLength+.16f);
    }
    headlights.setContacts(contacts,count);
    worldFrame.psxAtlas=atlas;
}
void WorldRenderer::openMirrors() {
    // All three mirror views share one small atlas and depth buffer. The
    // headset renders each plate from the current eye before sampling the glass.
    GLint previous{};
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&previous);
    glGenTextures(1,&mirrorTexture); glBindTexture(GL_TEXTURE_2D,mirrorTexture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,mirrorAtlasWidth,mirrorAtlasHeight,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glGenRenderbuffers(1,&mirrorDepth); glBindRenderbuffer(GL_RENDERBUFFER,mirrorDepth);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,mirrorAtlasWidth,mirrorAtlasHeight);
    glGenFramebuffers(1,&mirrorFramebuffer); glBindFramebuffer(GL_DRAW_FRAMEBUFFER,mirrorFramebuffer);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,mirrorTexture,0);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,mirrorDepth);
    const bool ready=glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,previous);
    if(!ready) throw std::runtime_error("Incomplete cockpit mirror framebuffer");
}
void WorldRenderer::drawMirrors(const avp::Matrix& projection) {
    GLint displayTarget{};
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&displayTarget);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,mirrorFramebuffer);
    glEnable(GL_SCISSOR_TEST);
    const auto eye=projectionEye(projection,cameraEye);
    Visibility view(projection);
    for(const auto& m:mirrorRig) {
        const auto across=m.right*m.halfWidth,up=m.up*m.halfHeight;
        const iron::Vec3 extent{std::abs(across.x)+std::abs(up.x),std::abs(across.y)+std::abs(up.y),
                                std::abs(across.z)+std::abs(up.z)};
        if(!view.inFrustum({m.center-extent,m.center+extent})) continue;
        glViewport(m.x,m.y,m.width,m.height); glScissor(m.x,m.y,m.width,m.height);
        drawWorld(mirrorProjection(m,eye),true);
    }
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,displayTarget);
}
void WorldRenderer::drawWorld(const avp::Matrix& projection,bool rearView) {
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
    terrainSlices.clear(); movingSlices.clear();
    visible(projection,terrainSlices,movingSlices);
    if(rearView) {
        // Reflection rays leave the body. The bonnet, dash and windshield belong
        // exclusively to the forward cabin, including when a mirror sees the driver.
        for(auto& batch:movingSlices) if(batch.vao==actors.vao)
            batch.count=std::min(batch.count,std::max(0,reflectedVertices-batch.first));
    }
    headlights.draw(worldFrame,headlightStrength,terrainSlices,movingSlices);
}
void WorldRenderer::draw(const avp::Matrix& projection,int width,int height,const avp::Matrix* seatProjection) {
    if(inShowroom) {
        glViewport(0,0,width,height);
        drawShowroom(seatProjection?*seatProjection:*garageProjection);
        return;
    }
    if(mirrorGlass.count) drawMirrors(projection);
    glViewport(0,0,width,height);
    drawWorld(projection,false);
    iron::MeshFrame unlit;
    unlit.viewProjection=projection; unlit.psxAtlas=atlas;
    if(mirrorGlass.count) {
        unlit.atlas=mirrorTexture;
        renderer.draw(mirrorGlass,unlit);
        unlit.atlas=0;
        renderer.draw(instruments,unlit);
    }
    // The geometric HUD and service preview retain their own internal depth.
    if(overlay.count) {
        glClear(GL_DEPTH_BUFFER_BIT);
        if(garageProjection) unlit.viewProjection=seatProjection?*seatProjection:*garageProjection;
        renderer.draw(overlay,unlit);
    }
}
}
