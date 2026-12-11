#include "map_guidance.hpp"
#include "map_navigation.hpp"
#include <iostream>
#include <stdexcept>
#include <cmath>

using namespace fz;
void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
int main() {
    Game game;
    const auto& pins=mapPins();
    require(pins.size()>6,"regional destinations missing");
    MapGuidance nav;
    const auto visible=mapDestinations(game);
    require(visible.size()>1 && visible.size()<pins.size()+1,"new map shows starters and leaves events to explore");
    for (auto id:visible) {
        if(id<0) continue;
        selectMapDestination(game,1);
        require(selectedPin(game)==&pins[id],"map cycles only discovered destinations");
    }
    game.mapSelection=-1;
    int hiddenId=0;
    while (hiddenId<int(raceSites().size()) && game.eventDiscovered(hiddenId)) ++hiddenId;
    require(hiddenId<int(raceSites().size()),"hidden event fixture");
    const auto& grid=raceSites()[hiddenId].start;
    game.mapSelection=hiddenId;
    require(!selectedPin(game) && !activateMapDestination(game),"stale waypoint cannot disclose a hidden event");
    game.car.x=grid.x; game.car.z=grid.z; game.car.y=driveHeight(game.car.x,game.car.z);
    game.step({},1.f/120.f);
    require(selectedPin(game)==&pins[hiddenId] && game.eventDiscovered(hiddenId),"exploring the grid reveals its event");
    game.mapSelection=int(pins.size())-1;
    for (const auto& pin:pins) {
        nav.update({0,0},&pin);
        if (nav.path().empty()) throw std::runtime_error("No driving route from Foundry Boulevard to "+pin.name);
        require(nav.path().back().x==pin.point.x && nav.path().back().z==pin.point.z,"route ends at destination");
        require(nav.distance()+.1f>=std::hypot(pin.point.x,pin.point.z),"route shorter than straight line");
        auto ahead=nav.lookAhead({0,0},32);
        require(std::hypot(ahead.x,ahead.z)<=32.1f,"lookahead follows the approaching road");
        require(!localRoads(pin.point.x,pin.point.z).empty(),"local map empty at site");
    }
    const auto& remote=pins.back();
    nav.update(remote.point,&remote);
    require(nav.distance()<100,"arrival must update distance");
    selectMapDestination(game,1);
    nav.update({0,0},selectedPin(game));
    require(!selectedPin(game) && nav.path().empty(),"clear waypoint");
    selectMapDestination(game,-1);
    require(selectedPin(game)==&remote,"reverse cycling");
    require(activateMapDestination(game) && game.mode==Mode::Roam && !selectedPin(game),"garage travel clears pin");
    require(std::hypot(game.car.x-remote.point.x,game.car.z-remote.point.z)<.1f,"travel reaches selected garage");
    selectMapDestination(game,1);
    require(activateMapDestination(game) && selectedPin(game)==&pins.front() && game.mode==Mode::Roam &&
            game.car.x==remote.point.x && game.car.z==remote.point.z,
            "Selecting a race sets navigation and leaves the driver at the local garage");
    std::cout << pins.size() << " destinations reachable by the navigation graph\n";
}
