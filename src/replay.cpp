#include "game.hpp"
#include "traffic.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fz {
namespace fs=std::filesystem;
namespace {
constexpr unsigned maxFrames=18002, actorLimit=32;
constexpr float sampleInterval=.1f, shotDuration=2.2f;
constexpr std::array<char,8> signature{'F','Z','R','P','L','0','0','1'};
static_assert(std::endian::native==std::endian::little);
static_assert(sizeof(ReplayPose)==180 && sizeof(ReplayActor)==60 && sizeof(ReplayDriver)==56 && sizeof(ReplayBlast)==24);
int panels(const Damage& d) {
    return d.front|(d.rear<<2)|(d.left<<4)|(d.right<<6)|(int(d.totalled)<<8)|(int(d.flooded)<<9);
}
Damage unpack(int v) { return {v&3,(v>>2)&3,(v>>4)&3,(v>>6)&3,(v&256)?0.f:1.f,bool(v&256),bool(v&512)}; }
template<class T> void write(std::ostream& out,const T& v) {
    static_assert(std::is_trivially_copyable_v<T>);
    out.write(reinterpret_cast<const char*>(&v),sizeof v);
}
template<class T> bool read(std::istream& in,T& v) {
    static_assert(std::is_trivially_copyable_v<T>);
    return bool(in.read(reinterpret_cast<char*>(&v),sizeof v));
}
template<class T> void writeList(std::ostream& out,const std::vector<T>& list) {
    write(out,std::uint32_t(list.size()));
    for (const auto& v:list) write(out,v);
}
template<class T> bool readList(std::istream& in,std::vector<T>& list,unsigned limit) {
    std::uint32_t n;
    if (!read(in,n) || n>limit) return false;
    list.resize(n);
    for (auto& v:list) if (!read(in,v)) return false;
    return true;
}
bool sane(std::initializer_list<float> values) {
    return std::all_of(values.begin(),values.end(),[](float v){return std::isfinite(v) && std::abs(v)<1.e7f;});
}
bool valid(const ReplayPose& p) {
    return sane({p.time,p.x,p.y,p.z,p.yaw,p.pitch,p.roll,p.vx,p.vz,p.steer,p.rpm,p.hour,p.flash,
                 p.shotX,p.shotY,p.shotZ,p.shotYaw,p.shotLeft}) &&
           std::all_of(p.sky.begin(),p.sky.end(),[](float v){return v>=0.f && v<=1.f;}) &&
           std::all_of(p.wheel.begin(),p.wheel.end(),[](float v){return sane({v});}) &&
           std::all_of(p.travel.begin(),p.travel.end(),[](float v){return sane({v});}) &&
           p.model>=0 && p.model<carCount && p.paint>=0 && p.paint<4 && p.kit>=0 && p.kit<32 &&
           !p.plate.back() && p.setup>=0 && p.setup<=2 && p.weather>=0 && p.weather<=3 && p.damage>=0 && p.damage<=1023;
}
bool loadTape(const fs::path& file,ReplayTape& tape) {
    std::error_code ec;
    if (fs::file_size(file,ec)>64*1024*1024 || ec) return false;
    std::ifstream in(file,std::ios::binary);
    decltype(signature)::value_type header[8];
    std::uint32_t n;
    if (!read(in,header) || !std::equal(signature.begin(),signature.end(),header) || !read(in,n) || n<2 || n>maxFrames)
        return false;
    for (unsigned i=0;i<n;++i) {
        ReplayFrame f;
        if (!read(in,f.pose) || !valid(f.pose) || (i && f.pose.time<=tape.frames.back().pose.time) ||
            !readList(in,f.actors,actorLimit) || !readList(in,f.drivers,8) || !readList(in,f.explosions,4)) return false;
        for (auto& a:f.actors)
            if (a.kind<0 || a.kind>int(ActorKind::Sign) || a.variant<0 || a.variant>=trafficVariants ||
                a.damage<0 || a.damage>1023 || a.detail<0 || a.detail>3 ||
                !sane({a.x,a.z,a.yaw,a.width,a.height,a.length,a.stride,a.bend,a.bendYaw})) return false;
        for (auto& d:f.drivers)
            if (d.model<0 || d.model>=carCount || d.paint<0 || d.paint>=4 || d.setup<0 || d.setup>2 ||
                d.kit<0 || d.kit>31 || !sane({d.x,d.y,d.z,d.yaw,d.pitch,d.roll}) || d.plate.back()) return false;
        for (auto& e:f.explosions) if (!sane({e.x,e.y,e.z,e.age,e.radius})) return false;
        tape.frames.push_back(std::move(f));
    }
    return in.peek()==std::char_traits<char>::eof();
}
const ReplayFrame& frameAt(const ReplayState& r) {
    const auto& frames=r.playback.frames;
    auto after=std::upper_bound(frames.begin(),frames.end(),r.cursor,
        [](float t,const ReplayFrame& f){return t<f.pose.time;});
    return after==frames.begin()?frames.front():*std::prev(after);
}
float angle(float a,float b,float t) { return a+std::remainder(b-a,6.283185307f)*t; }
}
void Game::captureReplay(float dt,bool crash) {
    replay.clock+=dt;
    replay.shotLeft=std::max(0.f,replay.shotLeft-dt);
    if (crash) {
        replay.shotLeft=shotDuration;
        replay.anchor={car.x,car.z,car.yaw};
        replay.anchorY=car.y;
    }
    if (!crash && !replay.cut && replay.clock<replay.nextSample) return;
    replay.nextSample=replay.clock+sampleInterval-.0001f;
    if (replay.capture.frames.empty() || mode!=Mode::Roam) replay.capture.name=eventName();
    auto& frame=replay.capture.frames.emplace_back();
    auto& p=frame.pose;
    p.time=replay.clock; p.x=car.x; p.y=car.y; p.z=car.z;
    p.yaw=car.yaw; p.pitch=car.pitch; p.roll=car.roll; p.vx=car.vx; p.vz=car.vz;
    p.steer=car.steeringAngle; p.rpm=car.rpm; p.hour=environment.hour; p.weather=int(environment.weather);
    p.sky={environment.cloud,environment.fog,environment.rain,environment.snow};
    p.flash=crashFlash; p.shotX=replay.anchor.x; p.shotY=replay.anchorY; p.shotZ=replay.anchor.z;
    p.shotYaw=replay.anchor.yaw; p.shotLeft=replay.shotLeft;
    p.wheel=car.wheelAngles(); p.travel=car.wheelTravel(); p.model=car.modelIndex; p.paint=paint;
    p.kit=bodyKit; p.setup=int(car.setup); p.gear=car.gear; p.damage=panels(car.damage); p.boost=nitro.active;
    driverIdentity().registration.copy(p.plate.data(),8);
    p.cut=std::exchange(replay.cut,false);
    std::copy(car.tune.choices.begin(),car.tune.choices.end(),p.tune.begin());
    // Resolve the nearest visible actors before allocating their on-disk snapshots.
    std::vector<std::pair<float,unsigned>> near;
    for (unsigned i=0;i<mayhem.actors.size();++i) {
        const auto& a=mayhem.actors[i];
        const float dx=a.x-car.x,dz=a.z-car.z,dist=dx*dx+dz*dz;
        if (a.active && dist<100.f*100.f) near.emplace_back(dist,i);
    }
    auto count=std::min<size_t>(actorLimit,near.size());
    std::partial_sort(near.begin(),near.begin()+count,near.end());
    frame.actors.reserve(count);
    for (size_t j=0;j<count;++j) {
        const auto id=near[j].second;
        const auto& a=mayhem.actors[id];
        const int detail=a.kind==ActorKind::Pedestrian?int(a.pedestrian):
            a.kind==ActorKind::Sign?int(a.sign):int(a.courseProp);
        frame.actors.push_back({id,int(a.kind),a.trafficVariant,panels(a.damage),detail,int(a.outfit),
            a.x,a.z,a.yaw,a.halfWidth,a.halfLength,isRoadside(a.kind)?a.poleHeight:a.height,
            a.stridePhase,a.bend,a.bendYaw});
    }
    for (const auto& online:onlineCars) {
        if (frame.drivers.size()>=8) break;
        const auto& s=online.pose;
        ReplayDriver d{online.id,s.body,s.paint,s.kit,s.setup,s.x,s.y,s.z,s.yaw,s.pitch,s.roll,{}};
        online.identity.registration.copy(d.plate.data(),8);
        frame.drivers.push_back(d);
    }
    for (const auto& e:mayhem.explosions) {
        if (frame.explosions.size()>=4) break;
        frame.explosions.push_back({e.x,e.y,e.z,e.age,e.radius,unsigned(e.player)});
    }
    auto& samples=replay.capture.frames;
    const float limit=mode==Mode::Roam?120.f:1800.f;
    while (samples.size()>maxFrames || samples.front().pose.time<replay.clock-limit) samples.pop_front();
}
std::vector<fs::path> Game::replayFiles() const {
    std::vector<fs::path> files;
    if (garagePath.empty()) return files;
    std::error_code ec;
    for (fs::directory_iterator it(fs::path(garagePath)+=".replays",ec),end; !ec && it!=end; it.increment(ec))
        if (it->path().extension()==".fzr" && it->is_regular_file(ec)) files.push_back(it->path());
    std::sort(files.rbegin(),files.rend());
    return files;
}
std::vector<std::string> Game::replayNames() const {
    std::vector<std::string> names;
    replayListing=replayFiles();
    for (const auto& path:*replayListing) {
        auto stem=path.stem().string();
        auto split=stem.find('_');
        names.push_back(stem.substr(split==std::string::npos?0:split+1));
    }
    return names;
}
bool Game::saveReplay() { return writeReplay(replay.capture); }
bool Game::hasCompletedReplay() const {
    return (finished && replay.capture.frames.size()>=2) || replay.completed.frames.size()>=2;
}
bool Game::saveCompletedReplay() {
    return writeReplay(finished?replay.capture:replay.completed);
}
void Game::completeReplay() {
    if (replay.capture.frames.empty() || replay.capture.frames.back().pose.time<replay.clock) {
        replay.nextSample=replay.clock;
        captureReplay(0,false);
    }
}
bool Game::writeReplay(const ReplayTape& tape) const {
    if (replayPlaying() || garagePath.empty() || tape.frames.size()<2) return false;
    const fs::path folder=fs::path(garagePath)+=".replays";
    std::error_code ec;
    fs::create_directories(folder,ec);
    if (ec) return false;
    const auto now=std::chrono::system_clock::now();
    const auto stamp=std::chrono::system_clock::to_time_t(now);
    std::tm date{};
#ifdef _WIN32
    if(localtime_s(&date,&stamp)!=0) return false;
    const auto pid=_getpid();
#else
    if(!localtime_r(&stamp,&date)) return false;
    const auto pid=getpid();
#endif
    std::string event=tape.name;
    for (char& c:event) if (!std::isalnum(static_cast<unsigned char>(c)) && c!=' ' && c!='-') c='-';
    std::ostringstream name;
    name<<std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count()
        <<'_'<<event<<" "<<std::put_time(&date,"%Y-%m-%d %H-%M-%S")<<".fzr";
    const auto file=folder/name.str();
    auto temp=file;
    temp+="."+std::to_string(pid)+".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
    write(out,signature);
    write(out,std::uint32_t(tape.frames.size()));
    for (const auto& f:tape.frames) {
        write(out,f.pose); writeList(out,f.actors); writeList(out,f.drivers); writeList(out,f.explosions);
    }
    out.close();
    if (out) fs::rename(temp,file,ec);
    if (out && !ec) { replayListing.reset(); return true; }
    fs::remove(temp,ec);
    return false;
}
fs::path Game::listedReplay(size_t index) const {
    // Bind actions to the listing the user saw. Another game instance may save
    // a newer clip or remove this one while the confirmation screen is open.
    if (!replayListing) replayListing=replayFiles();
    return index<replayListing->size()?(*replayListing)[index]:fs::path{};
}
bool Game::deleteReplay(size_t index) {
    const auto file=listedReplay(index);
    std::error_code ec;
    if (file.empty() || !fs::remove(file,ec)) return false;
    replayListing.reset();
    return true;
}
bool Game::playReplay(size_t index) {
    const auto file=listedReplay(index);
    ReplayTape tape;
    if (file.empty() || !loadTape(file,tape)) return false;
    stopReplay();
    flushProfileStatistics();
    replay.playback=std::move(tape);
    replay.live.emplace(ReplayLive{car,std::move(mayhem),std::move(onlineCars),environment,std::move(nitro),
                                   body,paint,bodyKit,worldTime,crashFlash});
    mayhem={}; nitro={};
    replay.paused=false;
    replay.cursor=replay.playback.frames.front().pose.time;
    displayReplay();
    return true;
}
void Game::stopReplay() {
    if (!replayPlaying()) return;
    auto& live=*replay.live;
    car=live.car; mayhem=std::move(live.mayhem); onlineCars=std::move(live.drivers);
    environment=live.environment; nitro=std::move(live.nitro); body=live.body;
    paint=live.paint; bodyKit=live.kit; worldTime=live.worldTime; crashFlash=live.flash;
    replay.live.reset(); replay.playback={};
}
std::string_view Game::visibleRegistration() const {
    return replayPlaying()?std::string_view(frameAt(replay).pose.plate.data()):std::string_view(driverIdentity().registration);
}
float Game::replayPosition() const { return replayPlaying()?replay.cursor-replay.playback.frames.front().pose.time:0; }
float Game::replayDuration() const {
    return replayPlaying()?replay.playback.frames.back().pose.time-replay.playback.frames.front().pose.time:0;
}
bool Game::crashShotActive() const {
    return replayPlaying()?frameAt(replay).pose.shotLeft>0:replay.shotLeft>0;
}
Gate Game::crashShotAnchor() const {
    if (!replayPlaying()) return replay.anchor;
    const auto& p=frameAt(replay).pose;
    return {p.shotX,p.shotZ,p.shotYaw};
}
float Game::crashShotHeight() const { return replayPlaying()?frameAt(replay).pose.shotY:replay.anchorY; }
void Game::seekReplay(float delta) {
    if (!replayPlaying() || !std::isfinite(delta)) return;
    replay.cursor=std::clamp(replay.cursor+delta,replay.playback.frames.front().pose.time,replay.playback.frames.back().pose.time);
    displayReplay();
}
void Game::updateReplay(float dt) {
    if (replay.paused || !std::isfinite(dt) || dt<=0) return;
    if (replay.cursor>=replay.playback.frames.back().pose.time) { stopReplay(); return; }
    seekReplay(dt*(crashShotActive()?.38f:1.f));
}
void Game::displayReplay() {
    auto& frames=replay.playback.frames;
    auto upper=std::upper_bound(frames.begin(),frames.end(),replay.cursor,
        [](float t,const ReplayFrame& f){return t<f.pose.time;});
    const auto& first=upper==frames.begin()?frames.front():*std::prev(upper);
    const auto& second=upper==frames.end()?first:*upper;
    const auto& a=first.pose;
    const auto& b=second.pose;
    const float t=b.time>a.time && !b.cut?(replay.cursor-a.time)/(b.time-a.time):0.f;
    auto mix=[t](float x,float y){return std::lerp(x,y,t);};
    car.x=mix(a.x,b.x);car.y=mix(a.y,b.y);car.z=mix(a.z,b.z);
    car.yaw=angle(a.yaw,b.yaw,t);car.pitch=angle(a.pitch,b.pitch,t);car.roll=angle(a.roll,b.roll,t);
    car.vx=mix(a.vx,b.vx);car.vz=mix(a.vz,b.vz);car.steeringAngle=mix(a.steer,b.steer);
    car.rpm=mix(a.rpm,b.rpm);car.gear=a.gear;car.damage=unpack(a.damage);car.modelIndex=a.model;
    body=modelForCar(a.model);car.setup=RallySetup(a.setup);paint=a.paint;bodyKit=a.kit;
    std::copy_n(a.tune.begin(),car.tune.choices.size(),car.tune.choices.begin());
    for (size_t i=0;i<car.wheels.size();++i) {
        car.wheels[i].angle=angle(a.wheel[i],b.wheel[i],t); car.wheels[i].hubTravel=mix(a.travel[i],b.travel[i]);
    }
    nitro.active=a.boost; worldTime=replay.cursor; crashFlash=mix(a.flash,b.flash);
    environment.setHour(a.hour); environment.weather=Weather(a.weather);
    environment.cloud=mix(a.sky[0],b.sky[0]); environment.fog=mix(a.sky[1],b.sky[1]);
    environment.rain=mix(a.sky[2],b.sky[2]); environment.snow=mix(a.sky[3],b.sky[3]);
    mayhem.actors.clear();
    for (const auto& s:first.actors) {
        auto next=std::find_if(second.actors.begin(),second.actors.end(),[&](const auto& n){return n.id==s.id && n.kind==s.kind;});
        const auto& n=next==second.actors.end()?s:*next;
        auto& actor=mayhem.actors.emplace_back();
        actor.kind=ActorKind(s.kind); actor.x=mix(s.x,n.x); actor.z=mix(s.z,n.z); actor.yaw=angle(s.yaw,n.yaw,t);
        actor.trafficVariant=s.variant; actor.damage=unpack(s.damage); actor.wrecked=actor.damage.totalled;
        actor.halfWidth=s.width;actor.halfLength=s.length;actor.height=actor.poleHeight=s.height;
        actor.baseWidth=s.width;actor.bend=mix(s.bend,n.bend);actor.bendYaw=s.bendYaw;
        actor.stridePhase=mix(s.stride,n.stride);actor.outfit=s.outfit;
        if (actor.kind==ActorKind::Pedestrian) actor.pedestrian=PedestrianStyle(s.detail);
        else if (actor.kind==ActorKind::Sign) actor.sign=SignStyle(s.detail);
        else actor.courseProp=CourseProp(s.detail);
    }
    onlineCars.clear();
    for (const auto& d:first.drivers) {
        auto next=std::find_if(second.drivers.begin(),second.drivers.end(),[&](const auto& n){return n.id==d.id;});
        const auto& n=next==second.drivers.end()?d:*next;
        auto& driver=onlineCars.emplace_back();
        driver.id=d.id;driver.identity.registration=d.plate.data();
        driver.pose={mix(d.x,n.x),mix(d.y,n.y),mix(d.z,n.z),angle(d.yaw,n.yaw,t),
                     angle(d.pitch,n.pitch,t),angle(d.roll,n.roll,t),d.model,d.paint,d.setup,d.kit};
    }
    mayhem.explosions.clear();
    for (const auto& e:first.explosions) mayhem.explosions.push_back({e.x,e.y,e.z,e.age+t*(b.time-a.time),e.radius,bool(e.player)});
}
}
