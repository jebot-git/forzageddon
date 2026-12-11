#include "online_session.hpp"
#include "net/session.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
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
    RawDriver(const OnlineServer& server,Json greeting):peer(net.connect(endpoint(server))),greeting(std::move(greeting)) {}
    void pump() {
        for (auto& e:net.poll()) {
            if (e.type==Event::Connected) {net.send(peer,greeting);net.flush();}
            if (e.type!=Event::Message || e.channel!=0) continue;
            if (e.message.value("t","")=="reject") rejection=e.message.at("reason");
            if (e.message.value("t","")=="welcome") {room=e.message.at("room");id=e.message.at("id");}
        }
    }
    void send(Json m,int channel) {m["room"]=room;net.send(peer,m,channel);net.flush();}
};
void admissions() {
    OnlineServer server("127.0.0.1",0);
    RawDriver version(server,hello(onlineProtocolVersion+1,onlineContentId()));
    RawDriver content(server,hello(onlineProtocolVersion,"different map"));
    until([&]{server.poll();version.pump();content.pump();},[&]{return !version.rejection.empty()&&!content.rejection.empty();},
          "Did not reject incompatible content/version over reliable control");
    require(server.memberCount()==0,"Incompatible peers consumed slots");
    std::array<OnlineClient,4> clients;
    for (auto& c:clients)c.connect(endpoint(server));
    until([&]{server.poll();},[&]{for (auto& c:clients)if (c.state()!=OnlineState::Online||c.memberCount()!=4)return false;return true;},
          "Four clients did not receive the same membership");
    OnlineClient extra;extra.connect(endpoint(server));
    until([&]{server.poll();},[&]{return extra.state()==OnlineState::Rejected;},"Overflow admission failed");
    require(extra.status()=="Session full"&&server.memberCount()==4,"Incorrect room-full status");
    clients[1].disconnect();
    until([&]{server.poll();},[&]{return clients[0].memberCount()==3 && server.memberCount()==3;},"Leaving did not release a slot");
    extra.connect(endpoint(server));
    until([&]{server.poll();},[&]{return extra.memberCount()==4 && clients[0].memberCount()==4;},"Room refused newly available slot");
    require(clients[1].state()==OnlineState::Offline && clients[1].drivers().empty(),"Disconnected guest retained room state");
    OnlineClient invalid;invalid.connect("host:99999");require(invalid.state()==OnlineState::Rejected,"Invalid endpoint accepted");
}
void posesAndExpiry() {
    OnlineServer server("127.0.0.1",0);OnlineClient viewer;viewer.connect(endpoint(server));
    RawDriver sender(server,hello(onlineProtocolVersion,onlineContentId()));
    auto pump=[&]{server.poll();sender.pump();};
    until(pump,[&]{return sender.id && viewer.memberCount()==2;},"Ghost reader did not join");
    auto pose=[](int x){return Json::array({x,100,1580,12000,500,-1000,15,3,2,2});};
    auto send=[&](int sequence,const Json& p,int channel=2){sender.send({{"t","pose"},{"n",sequence},{"p",p},{"id",9999}},channel);};
    send(1,pose(250));
    until(pump,[&]{return viewer.drivers().size()==1;},"Valid pose missing");
    auto car=viewer.drivers().front();
    require(car.id==sender.id && car.id!=9999 && car.pose.body==15 && car.pose.paint==3 && car.pose.kit==2 &&
            car.pose.setup==2 && std::abs(car.pose.x-2.5f)<.011f && std::abs(car.pose.roll+.1f)<.0002f,"Pose field/peer binding mismatch");
    send(1,pose(8900)); // replay of the same sequence
    auto bad=pose(600);bad[6]=16;send(190,bad);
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
void restart() {
    auto server=std::make_unique<OnlineServer>("127.0.0.1",0);
    const auto port=server->port();const auto address=endpoint(*server);
    OnlineClient a,b;a.connect(address);b.connect(address);
    OnlinePose pose{5,2,8,.4f,0,0,4,1,1,0};
    auto pump=[&]{server->poll();a.update(pose);};
    until(pump,[&]{return a.memberCount()==2&&b.drivers().size()==1;},"Client pose publishing failed");
    require(a.drivers().empty(),"Client received itself as a remote ghost");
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
int main() {
    try {admissions();posesAndExpiry();restart();}
    catch (const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"Four-driver admission, compatible content, pose validation, visibility, expiry and reconnect passed.\n";
}
