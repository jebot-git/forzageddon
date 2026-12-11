#include "online_session.hpp"
#include "net/session.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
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
Json pack(const OnlinePose& p) {
    return Json::array({std::lround(100*p.x), std::lround(100*p.y), std::lround(100*p.z),
        std::lround(10000*p.yaw), std::lround(10000*p.pitch), std::lround(10000*p.roll),
        p.body,p.paint,p.setup,p.kit});
}
std::optional<OnlinePose> unpack(const Json& a) {
    if (!a.is_array() || a.size()!=10) return {};
    constexpr std::array max{10000000,1000000,10000000,125700,125700,125700,15,3,2,2};
    std::array<int,10> n{};
    for (size_t i=0;i<n.size();++i) {
        auto value=integer(a[i],i<6?-max[i]:0,max[i]);
        if (!value) return {};
        n[i]=static_cast<int>(*value);
    }
    return OnlinePose{n[0]*.01f,n[1]*.01f,n[2]*.01f,n[3]*.0001f,n[4]*.0001f,n[5]*.0001f,
                      n[6],n[7],n[8],n[9]};
}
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
        Time lastHeard{}, lastPose{}, window{};
        unsigned messagesInWindow{};
        std::optional<OnlinePose> pose;
        bool closing{};
    };
    Transport net;
    std::map<ENetPeer*,Guest> guests;
    const std::uint32_t room = epoch();
    std::uint32_t nextDriver{1};
    std::int64_t snapshot{};
    Time nextSnapshot{};
    bool rosterChanged{};
    Impl(const std::string& bind, std::uint16_t port):net(true,bind,port) {}
    size_t count() const {
        return std::count_if(guests.begin(),guests.end(),[](const auto& entry){return entry.second.id!=0;});
    }
    void remove(Guest& g) {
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
        // Healthy clients send 20 samples and one heartbeat per second. Bound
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
        if (!e.channel && textIs(m,"t","pulse")) {g.lastHeard=now;return;}
        auto sequence=numberField(m,"n");
        if (!sequence || *sequence<=g.sequence) return;
        if (!e.channel && textIs(m,"t","hide")) {
            g.pose.reset();
        } else if (e.channel==2 && textIs(m,"t","pose")) {
            auto it=m.find("p");
            if (it==m.end()) return;
            auto pose=unpack(*it);
            if (!pose) return;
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
        std::vector<ENetPeer*> peers;
        Json roster=Json::array();
        for (auto it=guests.begin();it!=guests.end();) {
            auto& g=it->second;
            if (now-g.lastHeard>timeout) {
                enet_peer_disconnect_now(it->first,0);
                remove(g);
                it=guests.erase(it);
                continue;
            }
            if (g.pose && now-g.lastPose>poseLifetime) g.pose.reset();
            if (g.id) {peers.push_back(it->first);roster.push_back(g.id);}
            ++it;
        }
        if (rosterChanged) {
            net.broadcastEncoded(peers,Json::to_cbor({{"t","members"},{"room",room},{"ids",roster}}));
            rosterChanged=false;
        }
        if (!peers.empty() && now>=nextSnapshot) {
            Json cars=Json::array();
            for (const auto& [peer,g]:guests) if (g.id && g.pose) cars.push_back({g.id,pack(*g.pose)});
            net.broadcastEncoded(peers,Json::to_cbor({{"t","state"},{"room",room},{"n",++snapshot},{"cars",cars}}),1);
            nextSnapshot=now+cadence;
        }
        net.flush();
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
    std::vector<std::uint32_t> roster;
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
    Time updated{};
    bool stopping{};
    std::thread worker;

    ~Impl() {
        {std::lock_guard lock(mutex);stopping=true;}
        cv.notify_all();
        if (worker.joinable()) worker.join();
    }
    void transition(OnlineState next,const std::string& label) {
        state=next;status=label;
        if (next!=OnlineState::Online) {members=0;tracks.clear();}
    }
    bool superseded(std::uint64_t request) const {return stopping || revision!=request;}
    void setStatus(std::uint64_t request,OnlineState next,const char* label) {
        std::lock_guard lock(mutex);
        if (!superseded(request)) transition(next,label);
    }
    void receiveRoster(const Json& m,PeerState& peer,std::uint64_t request) {
        auto ids=m.find("ids");
        if (ids==m.end() || !ids->is_array() || ids->empty() || ids->size()>onlineCapacity) return;
        std::vector<std::uint32_t> values;
        for (const auto& value:*ids) {
            auto id=integer(value,1,largestSequence);
            if (!id || std::find(values.begin(),values.end(),*id)!=values.end()) return;
            values.push_back(static_cast<std::uint32_t>(*id));
        }
        if (std::find(values.begin(),values.end(),peer.id)==values.end()) return;
        peer.roster=values;
        std::lock_guard lock(mutex);
        if (superseded(request)) return;
        members=values.size();
        status="Online ("+std::to_string(members)+"/"+std::to_string(onlineCapacity)+")";
        std::erase_if(tracks,[&](const auto& item){return std::find(values.begin(),values.end(),item.first)==values.end();});
    }
    void receiveCars(const Json& m,PeerState& peer,std::uint64_t request,Time now) {
        auto sequence=numberField(m,"n");
        auto cars=m.find("cars");
        if (!sequence || *sequence<=peer.lastSnapshot || cars==m.end() || !cars->is_array() || cars->size()>onlineCapacity) return;
        std::map<std::uint32_t,OnlinePose> poses;
        for (const auto& row:*cars) {
            if (!row.is_array() || row.size()!=2) return;
            auto id=integer(row[0],1,largestSequence);auto pose=unpack(row[1]);
            if (!id || !pose) return;
            if (*id==peer.id || std::find(peer.roster.begin(),peer.roster.end(),*id)==peer.roster.end()) continue;
            if (!poses.emplace(static_cast<std::uint32_t>(*id),*pose).second) return;
        }
        peer.lastSnapshot=*sequence;
        peer.lastHeard=now;
        std::lock_guard lock(mutex);
        if (superseded(request)) return;
        std::erase_if(tracks,[&](const auto& item){return !poses.contains(item.first);});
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
            tracks[id]=Track{start,p,now,blend};
        }
    }
    enum class Result {Lost,Rejected,Cancelled};
    Result attempt(const std::string& address,std::uint64_t request) {
        Transport net;
        auto* remote=net.connect(address);
        PeerState peer;
        Time nextPose{},nextPulse{};
        std::int64_t sequence=0;
        bool visible=false;
        for (;;) {
            auto now=Clock::now();
            std::optional<OnlinePose> pose;
            bool cancel;
            {
                std::lock_guard lock(mutex);
                cancel=superseded(request);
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
                if (!e.channel && textIs(m,"t","members")) receiveRoster(m,peer,request);
                if (e.channel==1 && textIs(m,"t","state")) receiveCars(m,peer,request,now);
            }
            if (now-peer.lastHeard>timeout) {
                enet_peer_disconnect_now(remote,0);
                return Result::Lost;
            }
            if (peer.id) {
                if (pose && now>=nextPose) {
                    net.send(remote,{{"t","pose"},{"room",peer.room},{"n",++sequence},{"p",pack(*pose)}},2);
                    nextPose=now+cadence;visible=true;
                } else if (!pose && visible) {
                    net.send(remote,{{"t","hide"},{"room",peer.room},{"n",++sequence}});visible=false;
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
void OnlineClient::hide() {std::lock_guard lock(impl->mutex);impl->local.reset();}
OnlineState OnlineClient::state() const {std::lock_guard lock(impl->mutex);return impl->state;}
std::string OnlineClient::status() const {std::lock_guard lock(impl->mutex);return impl->status;}
size_t OnlineClient::memberCount() const {std::lock_guard lock(impl->mutex);return impl->members;}
std::vector<OnlineDriver> OnlineClient::drivers() const {
    std::lock_guard lock(impl->mutex);
    std::vector<OnlineDriver> result;
    auto now=Clock::now();
    for (const auto& [id,t]:impl->tracks) if (now-t.received<poseLifetime) result.push_back({id,t.at(now)});
    return result;
}
}
