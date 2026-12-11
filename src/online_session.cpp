#include "online_session.hpp"
#include "net/session.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <numbers>
#include <optional>
#include <random>
#include <thread>

namespace fz {
namespace {
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using namespace std::chrono_literals;
using iron::coop::Transport;
using iron::coop::Event;
using Json = nlohmann::json;
constexpr auto cadence = 50ms;
constexpr auto poseLifetime = 750ms;
constexpr auto timeout = 4s;
constexpr std::int64_t largestSequence = std::numeric_limits<std::uint32_t>::max();

std::optional<std::int64_t> integer(const Json& value, std::int64_t lo, std::int64_t hi) {
    if (!value.is_number_integer()) return {};
    if (value.is_number_unsigned() && value.get<std::uint64_t>() > std::uint64_t(hi)) return {};
    const auto n = value.get<std::int64_t>();
    return n >= lo && n <= hi ? std::optional{n} : std::nullopt;
}
std::optional<std::int64_t> numberField(const Json& m, const char* key, std::int64_t lo = 1,
                                         std::int64_t hi = largestSequence) {
    auto it = m.find(key);
    return it == m.end() ? std::nullopt : integer(*it, lo, hi);
}
bool textIs(const Json& m, const char* field, std::string_view expected) {
    auto it = m.find(field);
    return it != m.end() && it->is_string() && it->get_ref<const std::string&>() == expected;
}
bool valid(const OnlinePose& p) {
    auto bounded = [](float x, float magnitude) { return std::isfinite(x) && std::abs(x) <= magnitude; };
    return bounded(p.x, 100000) && bounded(p.y, 10000) && bounded(p.z, 100000) &&
           bounded(p.yaw, 12.57f) && bounded(p.pitch, 12.57f) && bounded(p.roll, 12.57f) &&
           p.body >= 0 && p.body < 16 && p.paint >= 0 && p.paint < 4 &&
           p.setup >= 0 && p.setup < 3 && p.kit >= 0 && p.kit < 3;
}
using Transform=std::array<int,6>;
using Appearance=std::array<int,4>;

Transform transform(const OnlinePose& p) {
    return {int(std::lround(100*p.x)),int(std::lround(100*p.y)),int(std::lround(100*p.z)),
            int(std::lround(10000*p.yaw)),int(std::lround(10000*p.pitch)),int(std::lround(10000*p.roll))};
}
Appearance appearance(const OnlinePose& p) {return {p.body,p.paint,p.setup,p.kit};}
OnlinePose poseOf(const Transform& n,const Appearance& a) {
    return {n[0]*.01f,n[1]*.01f,n[2]*.01f,n[3]*.0001f,n[4]*.0001f,n[5]*.0001f,
            a[0],a[1],a[2],a[3]};
}
template<size_t N>
std::optional<std::array<int,N>> values(const Json& a,const std::array<int,N>& maxima,bool signedValues) {
    if (!a.is_array() || a.size()!=N) return {};
    std::array<int,N> result;
    for (size_t i=0;i<N;++i) {
        auto n=integer(a[i],signedValues?-maxima[i]:0,maxima[i]);
        if (!n) return {};
        result[i]=static_cast<int>(*n);
    }
    return result;
}
std::optional<Transform> readTransform(const Json& a) {
    return values(a,std::array{10000000,1000000,10000000,125700,125700,125700},true);
}
std::optional<Appearance> readAppearance(const Json& a) {
    return values(a,std::array{15,3,2,2},false);
}
Json encodeIdentity(const DriverIdentity& d) {return Json::array({d.name,d.icon,d.registration});}
std::optional<DriverIdentity> readIdentity(const Json& a) {
    if (!a.is_array() || a.size()!=3 || !a[0].is_string() || !a[2].is_string()) return {};
    const auto icon=integer(a[1],0,7);
    if (!icon) return {};
    DriverIdentity d;
    d.name=a[0].get<std::string>();d.icon=static_cast<int>(*icon);d.registration=a[2].get<std::string>();
    if (!validDriverIdentity(d)) return {};
    return d;
}
// Preserve phase under ordinary scheduling jitter; skip missed periods after a stall.
void advance(Time& due,Time now,Clock::duration period) {
    if (due==Time{}) due=now;
    due+=period*(1+(now-due)/period);
}
struct Member {
    Appearance build{};
    DriverIdentity identity;
    bool visible{};
};
std::uint32_t epoch() {
    std::random_device random;
    return std::max(std::uint32_t{1}, std::uint32_t(random()));
}
Json hello() {return {{"t","hello"},{"v",onlineProtocolVersion},{"map",std::string(onlineContentId())}};}
}

std::string_view onlineContentId() {
#ifdef FZ_ONLINE_CONTENT_ID
    return FZ_ONLINE_CONTENT_ID;
#else
    return "welsh-rally-ghost-1";
#endif
}

struct OnlineServer::Impl {
    struct Guest {
        std::uint32_t id{};
        std::int64_t sequence{};
        Time lastHeard{}, lastPose{}, window{}, nextKeepalive{};
        unsigned messagesInWindow{};
        std::optional<Transform> pose;
        Member member;
        std::int64_t lastChange{};
        std::map<std::uint32_t,std::int64_t> delivered;
        bool closing{};
        int course{-1},racePenalty{};
        unsigned pendingAttacker{};
        Time claimDeadline{},wreckCooldown{},lastSlide{},lastMotion{},previousAt{},contactAfter{};
        std::optional<Transform> previous;
    };
    struct Race {
        unsigned serial{},host{},wreckMask{};
        OnlineRacePhase phase{OnlineRacePhase::Lobby};
        Time green{},deadline{};
        std::vector<OnlineRaceDriver> drivers;
        bool dirty{};
    };
    std::array<Race,cardiffRaceGates.size()> races{};
    unsigned nextRace{1};
    Transport net;
    std::map<ENetPeer*,Guest> guests;
    const std::uint32_t room = epoch();
    std::uint32_t nextDriver{1};
    std::int64_t snapshot{};
    Time nextSnapshot{},nextBaseline{};
    bool rosterChanged{};
    Impl(const std::string& bind, std::uint16_t port):net(true,bind,port) {}
    size_t count() const {
        return std::count_if(guests.begin(),guests.end(),[](const auto& entry){return entry.second.id!=0;});
    }
    static int milliseconds(Time later,Time earlier) {
        return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(later-earlier).count());
    }
    void resetVisibility(Guest& g) {
        g.pose.reset();g.previous.reset();g.pendingAttacker=0;g.racePenalty=0;
        g.contactAfter=g.wreckCooldown=g.lastMotion=g.lastSlide={};g.delivered.clear();rosterChanged=true;
    }
    void depart(Guest& g) {
        if(g.course<0)return;
        auto& race=races[g.course];
        auto driver=std::find_if(race.drivers.begin(),race.drivers.end(),[&](const auto& d){return d.id==g.id;});
        if(driver!=race.drivers.end()){
            if(race.phase==OnlineRacePhase::Lobby)race.drivers.erase(driver);
            else if(!driver->finished)driver->dnf=true;
        }
        g.course=-1;
        resetVisibility(g);
        unsigned remaining=0,nextHost=0;
        for(const auto& [p,other]:guests)if(other.course>=0 && &races[other.course]==&race){
            ++remaining;
            if(!nextHost || other.id<nextHost)nextHost=other.id;
        }
        if(!remaining){race={};return;}
        if(race.host==g.id)race.host=nextHost;
        if(race.phase==OnlineRacePhase::Countdown && remaining<2){
            race.phase=OnlineRacePhase::Lobby;
            race.green={};race.deadline=Clock::now()+5min;
            std::erase_if(race.drivers,[](const auto& d){return d.dnf;});
        }
        race.dirty=true;
    }
    void raceCommand(ENetPeer* peer,Guest& g,const Json& m,Time now) {
        if(textIs(m,"action","join")){
            const auto course=numberField(m,"course",0,races.size()-1);
            if(!course || g.course>=0)return;
            auto& race=races[*course];
            if(race.phase!=OnlineRacePhase::Lobby){
                net.send(peer,{{"t","raceNotice"},{"room",room},{"message","Race in progress"}});
                return;
            }
            if(!race.serial){race.serial=nextRace++;race.host=g.id;}
            race.drivers.push_back({g.id,g.member.identity});
            race.deadline=now+5min;
            g.course=int(*course);resetVisibility(g);race.dirty=true;
            return;
        }
        if(g.course<0)return;
        auto& race=races[g.course];
        // An early cancel can precede receipt of the assigned serial, on the same ordered channel.
        if(textIs(m,"action","leave") && numberField(m,"serial",0)==0){
            depart(g);net.send(peer,{{"t","raceLeft"},{"room",room}});return;
        }
        if(numberField(m,"serial")!=race.serial)return;
        if(textIs(m,"action","leave")){
            depart(g);net.send(peer,{{"t","raceLeft"},{"room",room}});return;
        }
        if(textIs(m,"action","start") && race.phase==OnlineRacePhase::Lobby && g.id==race.host && race.drivers.size()>=2){
            race.phase=OnlineRacePhase::Countdown;race.green=now+3s;race.deadline=race.green+15min;race.dirty=true;return;
        }
        if(race.phase!=OnlineRacePhase::Running || now<race.green)return;
        auto d=std::find_if(race.drivers.begin(),race.drivers.end(),[&](const auto& entry){return entry.id==g.id;});
        if(d==race.drivers.end() || d->finished || d->dnf)return;
        if(textIs(m,"action","wreck")){
            const auto attacker=numberField(m,"attacker");
            if(attacker && *attacker!=g.id && now>=g.wreckCooldown && !g.pendingAttacker){
                g.pendingAttacker=*attacker;g.claimDeadline=now+250ms;
            }
        }else if(textIs(m,"action","claim")){
            const auto rival=numberField(m,"rival",0,5),drift=numberField(m,"drift",0,1);
            if(!rival || !drift || (race.wreckMask&(1u<<*rival)))return;
            race.wreckMask|=1u<<*rival;d->claimedMask|=1u<<*rival;
            d->score+=(*drift && g.course%2)?2000:1000;
            race.dirty=true;
        }else if(textIs(m,"action","progress")){
            const int gates=cardiffRaceGates[g.course];
            const auto cp=numberField(m,"gate",0,gates),penalty=numberField(m,"penalty",0,3600000);
            const auto finish=numberField(m,"finished",0,1);
            if(!cp || !penalty || !finish || *cp<d->checkpoint || *cp>d->checkpoint+1 || bool(*finish)!=(*cp==gates))return;
            g.racePenalty=std::max(g.racePenalty,int(*penalty));
            if(*finish){
                d->finished=true;d->finishMs=milliseconds(now,race.green)+g.racePenalty;
                race.deadline=std::min(race.deadline,now+90s);
            }
            race.dirty|=d->checkpoint!=*cp || d->finished;
            d->checkpoint=int(*cp);
        }
    }
    void verifyWrecks(Time now) {
        for(auto& [peer,victim]:guests){
            if(!victim.pendingAttacker || victim.course<0)continue;
            auto& race=races[victim.course];
            if(now>victim.claimDeadline || race.phase!=OnlineRacePhase::Running){victim.pendingAttacker=0;continue;}
            auto found=std::find_if(guests.begin(),guests.end(),[&](const auto& entry){
                return entry.second.id==victim.pendingAttacker && entry.second.course==victim.course;
            });
            if(found==guests.end()){victim.pendingAttacker=0;continue;}
            auto& attacker=found->second;
            if(now<attacker.contactAfter || now<victim.contactAfter || !attacker.pose || !victim.pose || now-attacker.lastPose>450ms || now-victim.lastPose>450ms ||
               now-std::max(attacker.lastMotion,victim.lastMotion)>600ms)continue;
            // Keep one preceding observation on either car to tolerate a late pose after impact.
            auto withinImpactRange=[](const Transform& a,const Transform& b){
                return std::abs(a[1]-b[1])<=300 && std::hypot(double(a[0]-b[0]),double(a[2]-b[2]))<=1000;
            };
            if(!withinImpactRange(*attacker.pose,*victim.pose) &&
               !(attacker.previous && now-attacker.previousAt<300ms && withinImpactRange(*attacker.previous,*victim.pose)) &&
               !(victim.previous && now-victim.previousAt<300ms && withinImpactRange(*attacker.pose,*victim.previous)))continue;
            for(auto& d:race.drivers)if(d.id==attacker.id && !d.finished && !d.dnf){
                ++d.playerTakedowns;
                d.score+=victim.course%2 && now-attacker.lastSlide<750ms?2000:1000;
                race.dirty=true;
            }
            victim.pendingAttacker=0;victim.wreckCooldown=now+4s;
        }
    }
    void publishRaces(Time now) {
        for(size_t i=0;i<races.size();++i){
            auto& race=races[i];
            if(!race.serial)continue;
            if(race.phase==OnlineRacePhase::Countdown && now>=race.green){
                race.phase=OnlineRacePhase::Running;race.dirty=true;
            }
            if(race.phase==OnlineRacePhase::Running){
                if(now>=race.deadline) for(auto& d:race.drivers)if(!d.finished)d.dnf=true;
                if(std::all_of(race.drivers.begin(),race.drivers.end(),[](const auto& d){return d.finished || d.dnf;})){
                    race.phase=OnlineRacePhase::Results;race.deadline=now+60s;race.dirty=true;
                }
            }
            if((race.phase==OnlineRacePhase::Results || race.phase==OnlineRacePhase::Lobby) && now>=race.deadline){
                for(auto& [peer,g]:guests)if(g.course==int(i)){
                    g.course=-1;resetVisibility(g);net.send(peer,{{"t","raceLeft"},{"room",room}});
                }
                race={};continue;
            }
            if(!race.dirty)continue;
            Json rows=Json::array();
            for(const auto& d:race.drivers)
                rows.push_back({d.id,encodeIdentity(d.identity),d.checkpoint,d.score,d.finishMs,d.finished,d.dnf,d.claimedMask,d.playerTakedowns});
            const int clock=race.phase==OnlineRacePhase::Lobby?0:milliseconds(now,race.green);
            const Json state={{"t","race"},{"room",room},{"serial",race.serial},{"course",i},{"phase",int(race.phase)},
                              {"host",race.host},{"clock",clock},{"wreck",race.wreckMask},{"drivers",rows}};
            std::vector<ENetPeer*> peers;
            for(const auto& [peer,g]:guests)if(g.course==int(i))peers.push_back(peer);
            net.broadcastEncoded(peers,Json::to_cbor(state));race.dirty=false;
        }
    }
    void remove(Guest& g) {
        depart(g);
        if (g.id) rosterChanged=true;
        g.id=0;
        g.pose.reset();
        g.closing=true;
    }
    void decline(ENetPeer* peer,Guest& g,const char* why) {
        net.send(peer,{{"t","reject"},{"reason",why}});
        net.flush();
        enet_peer_disconnect_later(peer,1);
        remove(g);
    }
    void message(const Event& e, Time now) {
        auto found=guests.find(e.peer);
        if (found==guests.end() || found->second.closing) return;
        auto& g=found->second;
        // Active clients send up to 20 samples per second. Bound
        // per-peer application work, with room for delayed packets to arrive together.
        if (now-g.window>=1s) {g.window=now;g.messagesInWindow=0;}
        if (++g.messagesInWindow>120) {
            enet_peer_disconnect_now(e.peer,0);
            remove(g);
            guests.erase(found);
            return;
        }
        const auto& m=e.message;
        if (!g.id) {
            if (e.channel || !textIs(m,"t","hello") || numberField(m,"v")!=onlineProtocolVersion ||
                !textIs(m,"map",onlineContentId())) {decline(e.peer,g,"version");return;}
            if (count()>=onlineCapacity) {decline(e.peer,g,"full");return;}
            if (!nextDriver) {decline(e.peer,g,"full");return;}
            g.id=nextDriver++;
            g.lastHeard=now;
            net.send(e.peer,{{"t","welcome"},{"v",onlineProtocolVersion},{"map",std::string(onlineContentId())},
                             {"room",room},{"id",g.id}});
            rosterChanged=true;
            return;
        }
        if (numberField(m,"room")!=room) return;
        if (!e.channel && textIs(m,"t","leave")) {
            remove(g);
            enet_peer_disconnect_now(e.peer,0);
            guests.erase(found);
            return;
        }
        if (!e.channel && textIs(m,"t","raceControl")) {raceCommand(e.peer,g,m,now);g.lastHeard=now;return;}
        if (!e.channel && textIs(m,"t","pulse")) {g.lastHeard=now;return;}
        if (!e.channel && (textIs(m,"t","build") || textIs(m,"t","profile"))) {
            const auto v=m.find("value");
            if (v==m.end()) return;
            if (textIs(m,"t","build")) {
                auto build=readAppearance(*v);
                if (!build) return;
                rosterChanged|=g.member.build!=*build;
                g.member.build=*build;
            } else {
                auto identity=readIdentity(*v);
                if (!identity) return;
                rosterChanged|=g.member.identity!=*identity;
                g.member.identity=*identity;
                if(g.course>=0){
                    auto& race=races[g.course];
                    for(auto& d:race.drivers)if(d.id==g.id){
                        race.dirty|=d.identity!=*identity;d.identity=*identity;
                    }
                }
            }
            g.lastHeard=now;
            return;
        }
        auto sequence=numberField(m,"n");
        if (!sequence || *sequence<=g.sequence) return;
        const auto scope=m.contains("race")?numberField(m,"race",0):std::optional<std::int64_t>{0};
        if(!scope || *scope!=(g.course<0?0:races[g.course].serial))return;
        if (!e.channel && textIs(m,"t","hide")) {
            if (g.pose) rosterChanged=true;
            g.pose.reset();g.delivered.clear();
        } else if (e.channel==2 && textIs(m,"t","pose")) {
            auto it=m.find("p");
            if (it==m.end()) return;
            auto pose=readTransform(*it);
            if (!pose) return;
            if (!g.pose) rosterChanged=true;
            if (g.pose!=pose) g.lastChange=*sequence;
            g.previous.reset();
            if(g.course>=0 && g.pose && now>g.lastPose && now-g.lastPose<=450ms){
                const float dt=std::chrono::duration<float>(now-g.lastPose).count();
                const float vx=.01f*((*pose)[0]-(*g.pose)[0])/dt,vz=.01f*((*pose)[2]-(*g.pose)[2])/dt;
                const float speed=std::hypot(vx,vz);
                if(speed<=110.f){
                    g.previous=g.pose;g.previousAt=g.lastPose;
                    if(speed>=5.f)g.lastMotion=now;
                    const float yaw=(*pose)[3]*.0001f;
                    const float forward=vx*std::sin(yaw)+vz*std::cos(yaw);
                    if(forward>7.f && std::abs(vx*std::cos(yaw)-vz*std::sin(yaw))>.27f*forward)g.lastSlide=now;
                }else if(std::hypot(float((*pose)[0]-(*g.pose)[0]),float((*pose)[2]-(*g.pose)[2]))>2500.f){
                    g.contactAfter=now+2s;
                }
            }
            g.pose=pose;
            g.lastPose=now;
        } else return;
        g.sequence=*sequence;
        g.lastHeard=now;
    }
    void poll() {
        auto now=Clock::now();
        for (auto& e:net.poll()) {
            if (e.type==Event::Connected) {
                guests[e.peer]=Guest{};
                guests[e.peer].lastHeard=now;
            } else if (e.type==Event::Disconnected) {
                if (auto it=guests.find(e.peer);it!=guests.end()) {
                    remove(it->second);
                    guests.erase(it);
                }
            } else message(e,now);
        }
        for (auto it=guests.begin();it!=guests.end();) {
            auto& g=it->second;
            if (now-g.lastHeard>timeout) {
                enet_peer_disconnect_now(it->first,0);
                remove(g);
                it=guests.erase(it);
                continue;
            }
            if (g.pose && now-g.lastPose>poseLifetime) {
                g.pose.reset();g.delivered.clear();rosterChanged=true;
            }
            ++it;
        }
        verifyWrecks(now);
        publishRaces(now);
        if (rosterChanged) publishRoster(now);
        if (now>=nextSnapshot) {
            advance(nextSnapshot,now,cadence);
            bool baseline=now>=nextBaseline;
            if (baseline) advance(nextBaseline,now,250ms);
            ++snapshot;
            for (auto& [peer,g]:guests) {
                if (!g.id) continue;
                if (g.pose) publishCars(peer,g,baseline,now);
                if (now>=g.nextKeepalive) {
                    net.send(peer,{{"t","pulse"},{"room",room}},1);
                    g.nextKeepalive=now+1s;
                }
            }
        }
        net.flush();
    }
    void publishRoster(Time now) {
        std::map<int,std::vector<ENetPeer*>> groups;
        for (auto& [peer,g]:guests) if(g.id){
            groups[g.course].push_back(peer);
            g.nextKeepalive=now+1s;g.delivered.clear();
        }
        for(const auto& [course,peers]:groups){
            Json roster=Json::array();
            for(const auto& [peer,g]:guests)if(g.id)
                roster.push_back({g.id,g.course==course && g.pose.has_value(),g.member.build,encodeIdentity(g.member.identity)});
            net.broadcastEncoded(peers,Json::to_cbor({{"t","members"},{"room",room},{"floor",snapshot},{"drivers",roster}}));
        }
        rosterChanged=false;
    }
    void publishCars(ENetPeer* peer,Guest& viewer,bool baseline,Time now) {
        Json cars=Json::array();
        for (const auto& [sourcePeer,g]:guests) {
            if (!g.pose || sourcePeer==peer || viewer.course!=g.course) continue;
            const auto dx=std::int64_t((*g.pose)[0])-(*viewer.pose)[0];
            const auto dz=std::int64_t((*g.pose)[2])-(*viewer.pose)[2];
            const bool withinView=dx*dx+dz*dz<=27000LL*27000LL;
            auto last=viewer.delivered.find(g.id);
            if (!baseline && last!=viewer.delivered.end() && (!withinView || last->second==g.lastChange)) continue;
            viewer.delivered[g.id]=g.lastChange;
            cars.push_back({g.id,*g.pose});
        }
        if (cars.empty()) return;
        net.send(peer,{{"t","state"},{"room",room},{"n",snapshot},{"cars",cars}},1);
        viewer.nextKeepalive=now+1s;
    }
};
OnlineServer::OnlineServer(const std::string& bind,std::uint16_t port):impl(std::make_unique<Impl>(bind,port)) {}
OnlineServer::~OnlineServer()=default;
void OnlineServer::poll(){impl->poll();}
std::uint16_t OnlineServer::port() const{return impl->net.port();}
std::size_t OnlineServer::memberCount() const{return impl->count();}

namespace {
struct Track {
    OnlinePose from,to;
    Time received;
    Clock::duration blend;
    DriverIdentity identity;
    float vx{},vz{};
    bool motionKnown{};
    Time contactAfter{};
    OnlinePose at(Time now) const {
        if (blend<=Clock::duration::zero() || now>=received+blend) return to;
        auto t=std::clamp(std::chrono::duration<float>(now-received)/std::chrono::duration<float>(blend),0.f,1.f);
        auto angle=[&](float a,float b){return a+t*std::remainder(b-a,2*std::numbers::pi_v<float>);};
        auto p=to;
        p.x=std::lerp(from.x,to.x,t);p.y=std::lerp(from.y,to.y,t);p.z=std::lerp(from.z,to.z,t);
        p.yaw=angle(from.yaw,to.yaw);p.pitch=angle(from.pitch,to.pitch);p.roll=angle(from.roll,to.roll);
        return p;
    }
};
struct PeerState {
    std::uint32_t id{},room{};
    std::map<std::uint32_t,Member> roster;
    std::int64_t lastSnapshot{};
    Time lastHeard=Clock::now();
};
}
struct OnlineClient::Impl {
    mutable std::mutex mutex;
    std::condition_variable cv;
    std::uint64_t revision{};
    std::string endpoint;
    OnlineState state=OnlineState::Offline;
    std::string status="Offline";
    size_t members{};
    std::map<std::uint32_t,Track> tracks;
    std::optional<OnlinePose> local;
    DriverIdentity identity;
    Time updated{};
    OnlineRaceState race;
    Time raceReceived{};
    std::deque<Json> raceCommands;
    int submittedGate{-1},submittedPenalty{-1};
    unsigned submittedClaims{};
    bool submittedFinish{},joining{},leaving{};
    void resetRace() {
        race={};raceCommands.clear();joining=leaving=false;
        submittedGate=submittedPenalty=-1;submittedClaims=0;submittedFinish=false;
    }
    bool command(Json m) {
        if(state!=OnlineState::Online || raceCommands.size()>=32)return false;
        m["t"]="raceControl";m["serial"]=race.serial;
        raceCommands.push_back(std::move(m));return true;
    }
    bool stopping{};
    std::thread worker;

    ~Impl() {
        {std::lock_guard lock(mutex);stopping=true;}
        cv.notify_all();
        if (worker.joinable()) worker.join();
    }
    void transition(OnlineState next,const std::string& label) {
        state=next;status=label;
        if (next!=OnlineState::Online) {members=0;tracks.clear();resetRace();}
    }
    bool superseded(std::uint64_t request) const {return stopping || revision!=request;}
    void setStatus(std::uint64_t request,OnlineState next,const char* label) {
        std::lock_guard lock(mutex);
        if (!superseded(request)) transition(next,label);
    }
    void receiveRace(const Json& m,PeerState& peer,std::uint64_t request,Time now,int latencyMs) {
        const auto serial=numberField(m,"serial"),course=numberField(m,"course",0,cardiffRaceGates.size()-1);
        const auto phase=numberField(m,"phase",1,int(OnlineRacePhase::Results)),host=numberField(m,"host");
        const auto clock=numberField(m,"clock",-3000,86400000),mask=numberField(m,"wreck",0,63);
        const auto list=m.find("drivers");
        if(!serial || !course || !phase || !host || !clock || !mask || list==m.end() ||
           !list->is_array() || list->empty() || list->size()>onlineCapacity)return;
        OnlineRaceState next;
        next.serial=*serial;next.self=peer.id;next.host=*host;next.course=int(*course);
        next.wreckMask=*mask;next.phase=OnlineRacePhase(*phase);
        const int time=int(*clock)+latencyMs;
        next.countdownMs=next.phase==OnlineRacePhase::Countdown?std::max(0,-time):0;
        next.elapsedMs=next.phase>=OnlineRacePhase::Running?std::max(0,time):0;
        bool self=false;
        for(const auto& row:*list){
            if(!row.is_array() || row.size()!=9 || !row[5].is_boolean() || !row[6].is_boolean())return;
            const auto id=integer(row[0],1,largestSequence),cp=integer(row[2],0,cardiffRaceGates[*course]);
            const auto identity=readIdentity(row[1]);
            const auto score=integer(row[3],0,4000000),finish=integer(row[4],0,86400000),claims=integer(row[7],0,63);
            const auto victims=integer(row[8],0,8192);
            if(!id || !cp || !identity || !score || !finish || !claims || !victims)return;
            next.drivers.push_back({std::uint32_t(*id),*identity,int(*cp),int(*score),int(*finish),
                                    row[5].get<bool>(),row[6].get<bool>(),unsigned(*claims),int(*victims)});
            self|=*id==peer.id;
        }
        if(!self)return;
        peer.lastHeard=now;
        std::lock_guard lock(mutex);
        if(superseded(request))return;
        if(next.serial!=race.serial){tracks.clear();submittedGate=submittedPenalty=-1;submittedClaims=0;submittedFinish=false;}
        joining=false;raceReceived=now;race=std::move(next);
    }
    void receiveRoster(const Json& m,PeerState& peer,std::uint64_t request) {
        const auto entries=m.find("drivers");
        const auto floor=numberField(m,"floor",0);
        if (!floor || entries==m.end() || !entries->is_array() || entries->empty() || entries->size()>onlineCapacity) return;
        std::map<std::uint32_t,Member> roster;
        for (const auto& row:*entries) {
            if (!row.is_array() || row.size()!=4 || !row[1].is_boolean()) return;
            const auto id=integer(row[0],1,largestSequence);
            const auto build=readAppearance(row[2]);
            const auto identity=readIdentity(row[3]);
            if (!id || !build || !identity || !roster.emplace(*id,Member{*build,*identity,row[1].get<bool>()}).second) return;
        }
        if (!roster.contains(peer.id)) return;
        peer.roster=std::move(roster);
        peer.lastSnapshot=std::max(peer.lastSnapshot,*floor);
        peer.lastHeard=Clock::now();
        std::lock_guard lock(mutex);
        if (superseded(request)) return;
        members=peer.roster.size();
        status="Online ("+std::to_string(members)+"/"+std::to_string(onlineCapacity)+")";
        for (auto it=tracks.begin();it!=tracks.end();) {
            auto member=peer.roster.find(it->first);
            if (member==peer.roster.end() || !member->second.visible) {it=tracks.erase(it);continue;}
            auto& track=it->second;
            const auto& a=member->second.build;
            track.to.body=a[0];track.to.paint=a[1];track.to.setup=a[2];track.to.kit=a[3];
            track.identity=member->second.identity;
            ++it;
        }
    }
    void receiveCars(const Json& m,PeerState& peer,std::uint64_t request,Time now) {
        auto sequence=numberField(m,"n");
        auto cars=m.find("cars");
        if (!sequence || *sequence<=peer.lastSnapshot || cars==m.end() || !cars->is_array() || cars->size()>onlineCapacity) return;
        std::map<std::uint32_t,OnlinePose> poses;
        for (const auto& row:*cars) {
            if (!row.is_array() || row.size()!=2) return;
            auto id=integer(row[0],1,largestSequence);auto position=readTransform(row[1]);
            if (!id || !position) return;
            auto member=peer.roster.find(*id);
            if (*id==peer.id || member==peer.roster.end() || !member->second.visible) continue;
            if (!poses.emplace(static_cast<std::uint32_t>(*id),poseOf(*position,member->second.build)).second) return;
        }
        peer.lastSnapshot=*sequence;
        peer.lastHeard=now;
        std::lock_guard lock(mutex);
        if (superseded(request)) return;
        if (!local) return;
        for (const auto& [id,p]:poses) {
            auto old=tracks.find(id);
            auto start=p;
            Clock::duration blend{};
            if (old!=tracks.end() && old->second.to.body==p.body) {
                auto prev=old->second.at(now);
                if (std::hypot(prev.x-p.x,prev.y-p.y,prev.z-p.z)<25.f) {
                    start=prev;blend=std::min<Clock::duration>(now-old->second.received,100ms);
                }
            }
            Track track{start,p,now,blend,peer.roster.at(id).identity};
            if(old!=tracks.end()){
                track.contactAfter=old->second.contactAfter;
                const float dt=std::chrono::duration<float>(now-old->second.received).count();
                const float dx=p.x-old->second.to.x,dz=p.z-old->second.to.z;
                const float distance=std::hypot(dx,dz);
                if(dt>0 && distance>25.f && distance>110.f*dt)track.contactAfter=now+2s;
                if(dt>0 && dt<=.55f && distance<=110.f*dt && now>=track.contactAfter){
                    track.vx=dx/dt;track.vz=dz/dt;track.motionKnown=true;
                }
            }
            tracks[id]=std::move(track);
        }
    }
    enum class Result {Lost,Rejected,Cancelled};
    Result attempt(const std::string& address,std::uint64_t request) {
        Transport net;
        auto* remote=net.connect(address);
        PeerState peer;
        Time nextPose{},nextPulse{},nextRefresh{};
        std::optional<Transform> lastPosition;
        std::optional<Appearance> lastBuild;
        std::optional<DriverIdentity> lastIdentity;
        std::int64_t sequence=0;
        unsigned lastScope=0;
        bool visible=false;
        for (;;) {
            auto now=Clock::now();
            std::optional<OnlinePose> pose;
            DriverIdentity profile;
            bool cancel;
            unsigned scope{};
            std::deque<Json> commands;
            {
                std::lock_guard lock(mutex);
                cancel=superseded(request);profile=identity;scope=race.serial;
                if(peer.id && !cancel) commands.swap(raceCommands);
                if (local && now-updated<poseLifetime) pose=local;
            }
            if (cancel) {
                if (peer.room) {net.send(remote,{{"t","leave"},{"room",peer.room}});net.flush();}
                enet_peer_disconnect_now(remote,0);
                return Result::Cancelled;
            }
            for (auto& e:net.poll()) {
                if (e.peer!=remote) continue;
                if (e.type==Event::Disconnected) return Result::Lost;
                if (e.type==Event::Connected) {net.send(remote,hello());net.flush();continue;}
                const auto& m=e.message;
                if (!e.channel && textIs(m,"t","reject")) {
                    setStatus(request,OnlineState::Rejected,textIs(m,"reason","full")?"Session full":"Incompatible session");
                    return Result::Rejected;
                }
                if (!peer.id) {
                    if (!e.channel && textIs(m,"t","welcome")) {
                        auto id=numberField(m,"id"),room=numberField(m,"room");
                        if (!id || !room || numberField(m,"v")!=onlineProtocolVersion || !textIs(m,"map",onlineContentId())) {
                            setStatus(request,OnlineState::Rejected,"Incompatible session");return Result::Rejected;
                        }
                        peer.id=*id;peer.room=*room;peer.lastHeard=now;
                        setStatus(request,OnlineState::Online,"Online");
                    }
                    continue;
                }
                if (numberField(m,"room")!=peer.room) continue;
                if(!e.channel && textIs(m,"t","race"))
                    receiveRace(m,peer,request,now,std::min<int>(100,remote->roundTripTime/2));
                if(!e.channel && (textIs(m,"t","raceLeft") || textIs(m,"t","raceNotice"))){
                    std::lock_guard lock(mutex);
                    if(!superseded(request)){
                        resetRace();tracks.clear();
                        if(textIs(m,"t","raceNotice"))race.notice="Race in progress";
                    }
                    peer.lastHeard=now;
                }
                if (!e.channel && textIs(m,"t","members")) receiveRoster(m,peer,request);
                if (e.channel==1 && textIs(m,"t","pulse")) peer.lastHeard=now;
                if (e.channel==1 && textIs(m,"t","state")) receiveCars(m,peer,request,now);
            }
            if (now-peer.lastHeard>timeout) {
                enet_peer_disconnect_now(remote,0);
                return Result::Lost;
            }
            if (peer.id) {
                if(scope!=lastScope){lastPosition.reset();nextPose={};lastScope=scope;}
                for(auto& m:commands){m["room"]=peer.room;net.send(remote,m);}
                if (lastIdentity!=profile) {
                    net.send(remote,{{"t","profile"},{"room",peer.room},{"value",encodeIdentity(profile)}});
                    lastIdentity=profile;nextPulse=now+1s;
                }
                const bool publish=pose.has_value() && peer.roster.size()>1;
                if (publish && now>=nextPose) {
                    const auto build=appearance(*pose);
                    const auto position=transform(*pose);
                    if (build!=lastBuild) {
                        net.send(remote,{{"t","build"},{"room",peer.room},{"value",build}});
                        lastBuild=build;
                    }
                    const bool audience=std::any_of(peer.roster.begin(),peer.roster.end(),[&](const auto& member){
                        return member.first!=peer.id && member.second.visible;
                    });
                    if (!lastPosition || (audience && position!=lastPosition) || now>=nextRefresh) {
                        Json m={{"t","pose"},{"room",peer.room},{"n",++sequence},{"p",position}};
                        if(scope)m["race"]=scope;
                        net.send(remote,m,2);
                        lastPosition=position;nextRefresh=now+250ms;nextPulse=now+1s;
                    }
                    advance(nextPose,now,cadence);visible=true;
                } else if (!publish && visible) {
                    Json m={{"t","hide"},{"room",peer.room},{"n",++sequence}};
                    if(scope)m["race"]=scope;
                    net.send(remote,m);
                    lastPosition.reset();nextPose={};nextPulse=now+1s;visible=false;
                }
                if (now>=nextPulse) {
                    net.send(remote,{{"t","pulse"},{"room",peer.room}});nextPulse=now+1s;
                }
            }
            net.flush();
            std::unique_lock lock(mutex);
            cv.wait_for(lock,5ms,[&]{return superseded(request);});
        }
    }
    void run() {
        std::unique_lock lock(mutex);
        std::uint64_t completed=0;
        while (!stopping) {
            cv.wait(lock,[&]{return stopping || (revision!=completed && !endpoint.empty());});
            if (stopping) break;
            const auto request=revision;
            const auto address=endpoint;
            auto delay=250ms;
            while (!superseded(request)) {
                lock.unlock();
                Result result;
                try {result=attempt(address,request);}
                catch (const std::exception&) {result=Result::Lost;}
                lock.lock();
                if (superseded(request) || result!=Result::Lost) break;
                transition(OnlineState::Disconnected,"Server unavailable. Retrying");
                cv.wait_for(lock,delay,[&]{return superseded(request);});
                delay=std::min(delay*2,4000ms);
            }
            completed=request;
        }
    }
};
OnlineClient::OnlineClient():impl(std::make_unique<Impl>()) {}
OnlineClient::~OnlineClient()=default;
void OnlineClient::connect(std::string endpoint) {
    auto& p=*impl;
    std::lock_guard lock(p.mutex);
    ++p.revision;p.local.reset();p.endpoint.clear();
    try {
        auto address=avp::net::parseEndpoint(endpoint,onlineDefaultPort);
        if (address.host.find_first_of(" \t\r\n:")!=std::string::npos) throw std::invalid_argument("Invalid IPv4 endpoint");
        p.endpoint=address.host+":"+std::to_string(address.port);
        p.transition(OnlineState::Connecting,"Connecting");
        if (!p.worker.joinable()) p.worker=std::thread([&p]{p.run();});
    } catch (const std::exception&) {p.transition(OnlineState::Rejected,"Invalid server address");}
    p.cv.notify_all();
}
void OnlineClient::disconnect() {
    auto& p=*impl;
    std::lock_guard lock(p.mutex);
    ++p.revision;p.endpoint.clear();p.local.reset();p.transition(OnlineState::Offline,"Offline");p.cv.notify_all();
}
void OnlineClient::update(const OnlinePose& pose) {
    std::lock_guard lock(impl->mutex);
    if (!impl->endpoint.empty() && valid(pose)) {impl->local=pose;impl->updated=Clock::now();}
    else impl->local.reset();
}
void OnlineClient::joinRace(int course) {
    auto& p=*impl;std::lock_guard lock(p.mutex);
    if(course<0 || size_t(course)>=cardiffRaceGates.size() || p.race.serial || p.joining || p.leaving)return;
    if(p.command({{"action","join"},{"course",course}})){p.race.notice.clear();p.joining=true;}
}
void OnlineClient::leaveRace() {
    auto& p=*impl;std::lock_guard lock(p.mutex);
    if((p.race.serial || p.joining) && !p.leaving && p.command({{"action","leave"}}))p.leaving=true;
}
void OnlineClient::startRace() {
    auto& p=*impl;std::lock_guard lock(p.mutex);
    if(!p.leaving && p.race.phase==OnlineRacePhase::Lobby && p.race.self==p.race.host && p.race.drivers.size()>=2)
        p.command({{"action","start"}});
}
void OnlineClient::raceProgress(int checkpoint,int penaltyMs,bool finished) {
    auto& p=*impl;std::lock_guard lock(p.mutex);
    if(p.race.phase!=OnlineRacePhase::Running || p.leaving || p.submittedFinish ||
       checkpoint<std::max(0,p.submittedGate) || checkpoint>std::max(0,p.submittedGate)+1 ||
       finished!=(checkpoint==cardiffRaceGates[p.race.course]) || penaltyMs<0 || penaltyMs>3600000 ||
       (p.submittedGate==checkpoint && p.submittedPenalty==penaltyMs && finished==p.submittedFinish))return;
    if(p.command({{"action","progress"},{"gate",checkpoint},{"penalty",penaltyMs},{"finished",int(finished)}})){
        p.submittedGate=checkpoint;p.submittedPenalty=penaltyMs;p.submittedFinish=finished;
    }
}
void OnlineClient::reportRaceWreck(std::uint32_t attacker) {
    auto& p=*impl;std::lock_guard lock(p.mutex);
    if(p.race.phase==OnlineRacePhase::Running && !p.leaving && !p.submittedFinish && attacker!=p.race.self && attacker)
        p.command({{"action","wreck"},{"attacker",attacker}});
}
void OnlineClient::claimRaceRival(int rival,bool drift) {
    auto& p=*impl;std::lock_guard lock(p.mutex);
    if(p.race.phase!=OnlineRacePhase::Running || p.leaving || p.submittedFinish || rival<0 || rival>=6)return;
    const unsigned bit=1u<<rival;
    if(!((p.race.wreckMask|p.submittedClaims)&bit) && p.command({{"action","claim"},{"rival",rival},{"drift",int(drift)}}))
        p.submittedClaims|=bit;
}
OnlineRaceState OnlineClient::race() const {
    auto& p=*impl;std::lock_guard lock(p.mutex);
    auto result=p.race;
    const auto age=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-p.raceReceived).count();
    if(result.phase==OnlineRacePhase::Countdown)result.countdownMs=std::max(0,result.countdownMs-int(age));
    if(result.phase==OnlineRacePhase::Running)result.elapsedMs+=int(age);
    return result;
}
void OnlineClient::setIdentity(const DriverIdentity& profile) {
    if (!validDriverIdentity(profile)) return;
    std::lock_guard lock(impl->mutex);
    impl->identity=profile;
}
void OnlineClient::hide() {std::lock_guard lock(impl->mutex);impl->local.reset();impl->tracks.clear();}
OnlineState OnlineClient::state() const {std::lock_guard lock(impl->mutex);return impl->state;}
std::string OnlineClient::status() const {std::lock_guard lock(impl->mutex);return impl->status;}
size_t OnlineClient::memberCount() const {std::lock_guard lock(impl->mutex);return impl->members;}
std::vector<OnlineDriver> OnlineClient::drivers() const {
    std::lock_guard lock(impl->mutex);
    std::vector<OnlineDriver> result;
    auto now=Clock::now();
    for (const auto& [id,t]:impl->tracks) if (now-t.received<poseLifetime) result.push_back({id,t.at(now),t.identity,t.vx,t.vz,
            std::chrono::duration<float>(now-t.received).count(),t.motionKnown});
    return result;
}
}
