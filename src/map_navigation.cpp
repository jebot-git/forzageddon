#include "map_navigation.hpp"
#include "region.hpp"
#include <cmath>
#include <cstdio>
#include <map>

namespace fz {
namespace {
constexpr float cellSize=512.f;
int cell(float coordinate) { return int(std::floor(coordinate/cellSize)); }

struct RoadIndex {
    std::vector<MapSegment> overview;
    std::map<std::pair<int,int>,std::vector<MapSegment>> cells;
    void add(const Road& road) {
        for (size_t i=1;i<road.points.size();++i) {
            MapSegment segment{road.points[i-1],road.points[i],road.surface};
            overview.push_back(segment);
            auto [a,b,surface]=segment;
            // Each cell stores the streets visible within 350 m of any point in it.
            for (int z=cell(std::min(a.z,b.z)-350);z<=cell(std::max(a.z,b.z)+350);++z)
                for (int x=cell(std::min(a.x,b.x)-350);x<=cell(std::max(a.x,b.x)+350);++x)
                    cells[{x,z}].push_back(segment);
        }
    }
    RoadIndex() {
        for (const auto& road:roads()) add(road);
        for (const auto& road:regionRoads()) add(road);
    }
};
const RoadIndex& roadIndex() { static const RoadIndex index; return index; }
}
std::span<const MapSegment> overviewRoads() { return roadIndex().overview; }
const std::vector<MapSegment>& localRoads(float x,float z) {
    const auto& cells=roadIndex().cells;
    const auto it=cells.find({cell(x),cell(z)});
    static const std::vector<MapSegment> empty;
    return it==cells.end()?empty:it->second;
}
const char* pinLabel(PinKind kind) {
    switch (kind) {
    case PinKind::Circuit: return "CIRCUIT";
    case PinKind::Rally: return "RALLY STAGE";
    case PinKind::Junction: return "CRASH JUNCTION";
    case PinKind::Garage: return "SERVICE GARAGE";
    }
    return "";
}
const std::vector<MapPin>& mapPins() {
    static const auto pins=[] {
        std::vector<MapPin> out;
        for (const auto& site:raceSites())
            out.push_back({site.name,{site.start.x,site.start.z},site.mode==Mode::Junction?PinKind::Junction:site.mode==Mode::Circuit?PinKind::Circuit:PinKind::Rally,site.regionIndex});
        for (const auto& garage:regionGarages())
            out.push_back({garage.name,{garage.spawn.x,garage.spawn.z},PinKind::Garage,-1});
        return out;
    }();
    return pins;
}
std::string locationName(RoadPoint p) {
    if (std::abs(p.x)<252 && std::abs(p.z)<252) return "Cinder Vale";
    const std::string* name=nullptr;
    float nearest=580.f;
    for (const auto& town:regionSettlements()) {
        float distance=std::hypot(town.center.x-p.x,town.center.z-p.z);
        if (distance<nearest) { nearest=distance; name=&town.name; }
    }
    return name?*name:"Dyfi Forest";
}
bool activateMapDestination(Game& g) {
    if (!selectedPin(g)) return false;
    const auto& sites=raceSites();
    if (size_t(g.mapSelection)>=sites.size()) {
        if (g.mode!=Mode::Roam || !g.travelToGarage(g.mapSelection-int(sites.size()))) return false;
        g.mapSelection=-1;
    }
    return true;
}
const MapPin* selectedPin(const Game& g) {
    const auto& pins=mapPins();
    return g.mapSelection>=0 && size_t(g.mapSelection)<pins.size()?&pins[g.mapSelection]:nullptr;
}
void selectMapDestination(Game& g,int delta) {
    const int count=int(mapPins().size())+1; // Slot zero clears the waypoint.
    g.mapSelection=((g.mapSelection+1+delta%count+count)%count)-1;
}
std::string mapDistance(float metres) {
    if (metres<1000.f) return std::to_string(int(std::round(metres)))+" m";
    char value[24];
    std::snprintf(value,sizeof(value),"%.1f km",metres*.001f);
    return value;
}
}
