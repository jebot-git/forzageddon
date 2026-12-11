#include "online_session.hpp"
#include "net/session.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <thread>

namespace {
using namespace fz;
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
using iron::coop::Transport;
using iron::coop::Event;
using Json=nlohmann::json;

void require(bool ok,const char* why) {if (!ok) throw std::runtime_error(why);}
template<class Pump,class Done>
void until(Pump pump,Done done,const char* why,Clock::duration timeout=2s) {
    const auto deadline=Clock::now()+timeout;
    while (Clock::now()<deadline) {
        pump();
        if (done()) return;
        std::this_thread::sleep_for(2ms);
    }
    throw std::runtime_error(why);
}
std::string endpoint(const OnlineServer& server) {return "127.0.0.1:"+std::to_string(server.port());}
Json hello(unsigned version,std::string_view content) {
    return {{"t","hello"},{"v",version},{"map",std::string(content)}};
}
struct RawDriver {
    Transport net;
    ENetPeer* peer;
    Json greeting;
    unsigned room{},id{};
    std::string rejection;
    std::map<unsigned,unsigned> rows;
    unsigned keeps{},states{};
    RawDriver(const OnlineServer& server,Json greeting):peer(net.connect(endpoint(server))),greeting(std::move(greeting)) {}
    void pump() {
        for (auto& e:net.poll()) {
            if (e.type==Event::Connected) {net.send(peer,greeting);net.flush();}
            if (e.type!=Event::Message) continue;
            if (e.channel==1 && e.message.at("t")=="state") {
                ++states;
                for (const auto& row:e.message.at("cars")) {
                    require(row.at(1).size()==6,"Snapshot included non-transform data");
                    ++rows[row.at(0).get<unsigned>()];
                }
            }
            if (e.channel==1 && e.message.at("t")=="pulse") ++keeps;
            if (e.channel!=0) continue;
            if (e.message.value("t","")=="reject") rejection=e.message.at("reason");
            if (e.message.value("t","")=="welcome") {room=e.message.at("room");id=e.message.at("id");}
        }
    }
    void send(Json m,int channel) {m["room"]=room;net.send(peer,m,channel);net.flush();}
};
void admissions() {
    OnlineServer server("127.0.0.1",0);
    RawDriver version(server,hello(onlineProtocolVersion-1,onlineContentId()));
    RawDriver content(server,hello(onlineProtocolVersion,"different map"));
    until([&]{server.poll();version.pump();content.pump();},[&]{return !version.rejection.empty()&&!content.rejection.empty();},
          "Did not reject incompatible content/version over reliable control");
    require(server.memberCount()==0,"Incompatible peers consumed slots");
}

template<class Pump>
void fullRoom(const std::string& address,Pump pump) {
    constexpr std::size_t seats=8;
    std::array<OnlineClient,seats> clients;
    for (std::size_t i=0;i<seats;++i) {
        clients[i].setIdentity({"Driver "+std::to_string(i),int(i),"FZ"+std::to_string(i)});
        clients[i].connect(address);
    }
    until(pump,[&]{
        for (const auto& client:clients)
            if (client.state()!=OnlineState::Online || client.memberCount()!=seats) return false;
        return true;
    },"Eight clients did not receive the full roster");
    until([&]{
        pump();
        for (std::size_t i=0;i<seats;++i) {
            OnlinePose pose{};
            pose.body=static_cast<int>(i);
            clients[i].update(pose);
        }
    },[&]{
        for (std::size_t i=0;i<seats;++i) {
            std::array<bool,seats> seen{};
            seen[i]=true;
            const auto peers=clients[i].drivers();
            if (peers.size()!=seats-1) return false;
            for (const auto& peer:peers) {
                const auto body=static_cast<std::size_t>(peer.pose.body);
                if (body>=seats || seen[body] || peer.identity.registration!="FZ"+std::to_string(body)) return false;
                seen[body]=true;
            }
        }
        return true;
    },"Each driver should see the other seven distinct cars");
    const DriverIdentity revised{"Vale Pilot",2,"VALE-22"};
    clients[1].setIdentity(revised);
    until(pump,[&]{
        for (const auto& peer:clients[0].drivers())
            if (peer.pose.body==1 && peer.identity==revised) return true;
        return false;
    },"A parked driver's updated identity did not reach the other clients");
    OnlineClient extra;
    extra.connect(address);
    until(pump,[&]{return extra.state()==OnlineState::Rejected;},"Ninth admission did not fail");
    require(extra.status()=="Session full","Incorrect room-full status");
    clients[1].disconnect();
    until(pump,[&]{return clients[0].memberCount()==seats-1;},"Leaving did not release a slot");
    extra.connect(address);
    until(pump,[&]{return extra.memberCount()==seats && clients[0].memberCount()==seats;},"Room refused newly available slot");
    require(clients[1].state()==OnlineState::Offline && clients[1].drivers().empty(),"Disconnected guest retained room state");
    OnlineClient invalid;invalid.connect("host:99999");require(invalid.state()==OnlineState::Rejected,"Invalid endpoint accepted");
}
void posesAndExpiry() {
    OnlineServer server("127.0.0.1",0);OnlineClient viewer;viewer.connect(endpoint(server));
    RawDriver sender(server,hello(onlineProtocolVersion,onlineContentId()));
    auto pump=[&]{viewer.update(OnlinePose{});server.poll();sender.pump();};
    until(pump,[&]{return sender.id && viewer.memberCount()==2;},"Ghost reader did not join");
    sender.send({{"t","build"},{"value",{15,3,2,2}}},0);
    sender.send({{"t","profile"},{"value",{"Valley Driver",3,"FZ-018"}}},0);
    auto pose=[](int x){return Json::array({x,100,1580,12000,500,-1000});};
    auto send=[&](int sequence,const Json& p,int channel=2){sender.send({{"t","pose"},{"n",sequence},{"p",p},{"id",9999}},channel);};
    send(1,pose(250));
    until(pump,[&]{auto cars=viewer.drivers();return cars.size()==1 && cars[0].identity.name=="Valley Driver" && cars[0].pose.body==15;},"Valid pose missing");
    auto car=viewer.drivers().front();
    require(car.id==sender.id && car.id!=9999 && car.pose.body==15 && car.pose.paint==3 && car.pose.kit==2 &&
            car.pose.setup==2 && car.identity.registration=="FZ-018" && car.identity.icon==3 && std::abs(car.pose.x-2.5f)<.011f && std::abs(car.pose.roll+.1f)<.0002f,"Pose field/peer binding mismatch");
    send(1,pose(8900)); // replay of the same sequence
    auto bad=pose(600);bad.push_back(16);send(190,bad);
    bad=pose(10000001);send(191,bad);
    bad=pose(600);bad[2]="road";send(192,bad);
    send(193,pose(950),0); // reliable control cannot transfer car positions
    send(2,pose(550));
    until(pump,[&]{auto cars=viewer.drivers();return cars.size()==1&&std::abs(cars[0].pose.x-5.5f)<.02f;},
          "Invalid input/channel poisoned a later valid sequence");
    sender.send({{"t","hide"},{"n",4}},0);send(3,pose(700));
    until(pump,[&]{return viewer.drivers().empty();},"Reliable hide did not retire the ghost");
    send(5,pose(9400));
    until(pump,[&]{auto cars=viewer.drivers();return cars.size()==1&&cars[0].pose.x>93.9f;},"Ghost failed to return after hide");
    until(pump,[&]{return viewer.drivers().empty();},"Expired pose remained visible");
    require(viewer.memberCount()==2,"Pose expiry prematurely removed membership");
    until(pump,[&]{return viewer.memberCount()==1 && server.memberCount()==1;},"Inactive application peer retained a seat",5s);
}
void trafficPolicy() {
    OnlineServer server("127.0.0.1",0);
    RawDriver viewer(server,hello(onlineProtocolVersion,onlineContentId()));
    OnlineClient nearbyDriver,distantDriver;
    nearbyDriver.connect(endpoint(server));distantDriver.connect(endpoint(server));
    auto pump=[&]{server.poll();viewer.pump();};
    until(pump,[&]{return viewer.id && distantDriver.memberCount()==3 && nearbyDriver.memberCount()==3;},"Timing room did not form");
    const auto start=Clock::now();
    auto refresh=start;
    unsigned sequence=0;
    auto drive=[&](bool watching) {
        auto now=Clock::now();
        const float delta=std::chrono::duration<float>(now-start).count();
        nearbyDriver.update({10+delta,1,1});
        distantDriver.update({1000+delta,1,1});
        if (watching && now>=refresh) {
            viewer.send({{"t","pose"},{"n",++sequence},{"p",{0,0,0,0,0,0}}},2);
            refresh=now+250ms;
        }
        pump();
    };
    until([&]{drive(true);},[&]{return viewer.rows.size()==2;},"Both distance classes must be present");
    viewer.rows.clear();
    const auto end=Clock::now()+1500ms;
    until([&]{drive(true);},[&]{return Clock::now()>=end;},"Snapshot sampling timed out");
    require(!viewer.rows.contains(viewer.id) && viewer.rows.size()==2,"Snapshots must contain only other visible drivers");
    auto a=viewer.rows.begin()->second,b=viewer.rows.rbegin()->second;
    require(std::min(a,b)>=5 && std::min(a,b)<=7 && std::max(a,b)>=23 && std::max(a,b)<=32,
            "Near and distant moving cars did not respect their respective snapshot cadence");
    viewer.send({{"t","hide"},{"n",++sequence}},0);
    until([&]{drive(false);},[&]{return nearbyDriver.drivers().size()==1;},"Remaining drivers did not see the hide");
    const auto packets=viewer.states,keeps=viewer.keeps;
    until([&]{drive(false);},[&]{return viewer.keeps>keeps;},"Hidden viewer lost server liveness");
    require(viewer.states==packets,"Hidden viewer still received moving car snapshots");
}
template<class Poll>
void cardiffRaces(const std::string& address,Poll poll) {
    std::array<OnlineClient,onlineCapacity> clients;
    for(size_t i=0;i<clients.size();++i){
        clients[i].setIdentity({"Racer "+std::to_string(i),0,"R"+std::to_string(i)});
        clients[i].connect(address);
    }
    const auto epoch=Clock::now();
    bool driftPose=false;
    auto pump=[&]{
        const float z=12.f*std::chrono::duration<float>(Clock::now()-epoch).count();
        for(size_t i=0;i<clients.size();++i)clients[i].update({9510.f+float(i),3.f,z,driftPose?.5f:0.f,0,0,int(i)});
        poll();
    };
    until(pump,[&]{return std::all_of(clients.begin(),clients.end(),[](auto& c){return c.memberCount()==8;});},
          "Race room failed to connect");
    clients[0].joinRace(1);
    until(pump,[&]{return clients[0].race().phase==OnlineRacePhase::Lobby;},"Race host did not create lobby");
    clients[0].startRace();
    for(int i=1;i<8;++i)clients[i].joinRace(1);
    until(pump,[&]{for(auto& c:clients)if(c.race().drivers.size()!=8)return false;return true;},"Eight entrants missed shared grid");
    const auto state=clients[0].race();
    require(state.host==state.self && state.serial && state.drivers.front().id==state.host,"Host/grid mismatch");
    clients[1].startRace();
    for(auto& c:clients)require(c.race().phase==OnlineRacePhase::Lobby,"Non-host started race");
    clients[0].startRace();
    until(pump,[&]{for(auto& c:clients)if(c.race().phase!=OnlineRacePhase::Countdown)return false;return true;},"Missing shared countdown");
    for(auto& c:clients)require(c.race().countdownMs>2500,"Countdown was not three seconds");
    until(pump,[&]{for(auto& c:clients)if(c.race().phase!=OnlineRacePhase::Running || c.drivers().size()!=7)return false;return true;},
          "Eight drivers did not see each other on green",5s);
    const auto attacker=clients[0].race().self;
    clients[0].claimRaceRival(2,true);clients[1].claimRaceRival(2,true);
    clients[1].reportRaceWreck(attacker);
    auto playerHit=[&]{const auto r=clients[3].race();return r.drivers[0].playerTakedowns==1;};
    until(pump,playerHit,"Confirmed near moving player contact did not score");
    clients[1].reportRaceWreck(attacker);
    until(pump,[&]{return clients[7].race().wreckMask==4;},"Rival wreck not shared");
    auto total=[&]{int n=0;for(auto& d:clients[2].race().drivers)n+=d.score;return n;};
    require(total()==3000,"Drift scoring or duplicate wreck arbitration failed");
    clients[7].leaveRace();
    until(pump,[&]{return clients[7].race().phase==OnlineRacePhase::None && clients[0].drivers().size()==6;},
          "Withdrawing racer remained on the course");
    clients[7].joinRace(1);
    until(pump,[&]{return !clients[7].race().notice.empty();},"Running race accepted late entrant");
    const int gates=cardiffRaceGates[1];
    for(int gate=1;gate<=gates;++gate)
        for(size_t i=0;i<7;++i)clients[i].raceProgress(gate,int(i)*1000,gate==gates);
    until(pump,[&]{for(size_t i=0;i<7;++i)if(clients[i].race().phase!=OnlineRacePhase::Results)return false;return true;},
          "Eight-player race did not settle standings");
    const auto final=clients[0].race();
    std::uint32_t withdrew{};
    for(auto& d:final.drivers){
        if(d.dnf){require(!withdrew && !d.finished,"Incorrect DNF");withdrew=d.id;}
        else require(d.checkpoint==gates && d.finished && d.finishMs>0,"Incomplete finishing row");
    }
    require(withdrew && total()==3000 && playerHit(),"Duplicate player report or missing DNF");
    for(size_t i=0;i<7;++i)clients[i].leaveRace();
    until(pump,[&]{for(auto& c:clients)if(c.race().phase!=OnlineRacePhase::None)return false;return true;},"Results did not release racers");
    // All four courses can form independent heats at the same physical position.
    for(size_t i=0;i<8;++i)clients[i].joinRace(int(i/2));
    until(pump,[&]{
        for(auto& c:clients)if(c.race().drivers.size()!=2 || c.drivers().size()!=1)return false;
        return true;
    },"Cross-course traffic leaked between heats");
    for(size_t i=0;i<8;++i){
        auto r=clients[i].race();
        require(r.course==int(i/2) && r.phase==OnlineRacePhase::Lobby && r.serial!=state.serial,"New course reused old heat");
        require(clients[i].drivers()[0].id==clients[i^1].race().self,"Received wrong race peer");
        if(r.host==r.self)clients[i].startRace();
    }
    until(pump,[&]{for(auto& c:clients)if(c.race().phase!=OnlineRacePhase::Running)return false;return true;},
          "Parallel heats did not start",5s);
    driftPose=true;
    for(size_t i=0;i<8;i+=2)clients[i].claimRaceRival(0,true);
    until(pump,[&]{for(auto& c:clients)if(c.race().wreckMask!=1)return false;return true;},"Rival claims not isolated");
    for(size_t i=0;i<8;++i){
        auto r=clients[i].race();int score=0;for(auto& d:r.drivers)score+=d.score;
        require(score==(r.course%2?2000:1000),"Drift multiplier leaked to urban course");
    }
    until(pump,[&]{
        for(auto& c:clients){
            const auto peers=c.drivers();
            if(peers.size()!=1 || !peers[0].motionKnown || peers[0].pose.yaw<.48f)return false;
        }
        return true;
    },"Cardiff player drift pose was not replicated");
    for(size_t i=1;i<8;i+=2)clients[i].reportRaceWreck(clients[i-1].race().self);
    until(pump,[&]{
        for(auto& c:clients){
            auto r=c.race();int score=0,player=0;
            for(const auto& d:r.drivers){score+=d.score;player+=d.playerTakedowns;}
            if(score!=(r.course%2?4000:2000) || player!=1)return false;
        }
        return true;
    },"Server did not grade PvP drift from race-scoped poses");
}
void restart() {
    auto server=std::make_unique<OnlineServer>("127.0.0.1",0);
    const auto port=server->port();const auto address=endpoint(*server);
    OnlineClient a,b;a.connect(address);b.connect(address);
    OnlinePose pose{5,2,8,.4f,0,0,4,1,1,0};
    auto pump=[&]{server->poll();a.update(pose);b.update(OnlinePose{});};
    until(pump,[&]{return a.memberCount()==2&&b.drivers().size()==1;},"Client pose publishing failed");
    until(pump,[&]{auto cars=a.drivers();return cars.size()==1 && cars[0].pose.body==0;},
          "Client received itself as a remote ghost");
    a.hide();until([&]{server->poll();},[&]{return b.drivers().empty();},"Client hide failed");
    require(a.memberCount()==2,"Hide disconnected a client");
    until(pump,[&]{return b.drivers().size()==1;},"Client could not resume publishing");
    server.reset();
    until([]{},[&]{return a.state()==OnlineState::Disconnected && b.state()==OnlineState::Disconnected && b.drivers().empty();},
         "Server outage failed to clear client state",6s);
    server=std::make_unique<OnlineServer>("127.0.0.1",port);
    until(pump,[&]{return server->memberCount()==2&&b.memberCount()==2&&b.drivers().size()==1;},
          "Clients did not reconnect to replacement server",8s);
    b.disconnect();until([&]{server->poll();},[&]{return a.memberCount()==1;},"Reconnected slot leaked on leave");
}
}
int main(int argc,char** argv) {
    try {
        if(argc==3 && std::string_view(argv[1])=="--cardiff"){
            cardiffRaces(argv[2],[]{});
            std::cout<<"Eight-driver Cardiff race and four parallel heats passed.\n";
            return 0;
        }
        if (argc==2) {
            fullRoom(argv[1],[]{});
            return 0;
        }
        admissions();
        OnlineServer server("127.0.0.1",0);
        fullRoom(endpoint(server),[&]{server.poll();});
        posesAndExpiry();
        trafficPolicy();
        OnlineServer city("127.0.0.1",0);
        cardiffRaces(endpoint(city),[&]{city.poll();});
        restart();
    }
    catch (const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"Eight-driver admission, compatible content, pose validation, visibility, expiry and reconnect passed.\n";
}
