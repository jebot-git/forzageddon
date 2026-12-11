#include "map_navigation.hpp"
#include "region.hpp"
#include <algorithm>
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
    case PinKind::Junction: return "SCORE ATTACK";
    case PinKind::Drag: return "DRAG";
    case PinKind::TimeAttack: return "TIME ATTACK";
    case PinKind::Stunt: return "STUNT";
    case PinKind::Urban: return "URBAN TAKEDOWN";
    case PinKind::Drift: return "DRIFT TAKEDOWN";
    case PinKind::Garage: return "SERVICE GARAGE";
    }
    return "";
}
const std::vector<MapPin>& mapPins() {
    static const auto pins=[] {
        std::vector<MapPin> out;
        for (const auto& site:raceSites()) {
            PinKind kind;
            switch (site.mode) {
            case Mode::Urban: kind=PinKind::Urban; break;
            case Mode::Drift: kind=PinKind::Drift; break;
            case Mode::Circuit: kind=PinKind::Circuit; break;
            case Mode::Rally: kind=PinKind::Rally; break;
            case Mode::Junction: kind=PinKind::Junction; break;
            case Mode::Drag: kind=PinKind::Drag; break;
            case Mode::TimeAttack: kind=PinKind::TimeAttack; break;
            case Mode::Stunt: kind=PinKind::Stunt; break;
            default: throw std::logic_error("Unsupported map event");
            }
            out.push_back({site.name,{site.start.x,site.start.z},kind,site.regionIndex});
        }
        for (const auto& garage:regionGarages())
            out.push_back({garage.name,{garage.spawn.x,garage.spawn.z},PinKind::Garage,-1});
        return out;
    }();
    return pins;
}
bool visiblePin(const Game& g,int id) {
    return id>=0 && size_t(id)<mapPins().size() && (size_t(id)>=raceSites().size() || g.eventDiscovered(id));
}

std::vector<int> mapDestinations(const Game& g) {
    std::vector<int> result{-1}; // Clear waypoint.
    for (int id=0;id<int(mapPins().size());++id)
        if (visiblePin(g,id)) result.push_back(id);
    return result;
}

std::string locationName(RoadPoint p) {
    if (std::abs(p.x)<252 && std::abs(p.z)<252) return "Cinder Vale";
    if(const char* venue=rallyVenueAt(p)) return venue;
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
    return visiblePin(g,g.mapSelection)?&pins[g.mapSelection]:nullptr;
}
void selectMapDestination(Game& g,int delta) {
    const auto destinations=mapDestinations(g);
    const int count=int(destinations.size());
    const auto it=std::find(destinations.begin(),destinations.end(),g.mapSelection);
    const int selected=it==destinations.end()?0:int(it-destinations.begin());
    g.mapSelection=destinations[(selected+delta%count+count)%count];
}
std::string mapDistance(float metres) {
    if (metres<1000.f) return std::to_string(int(std::round(metres)))+" m";
    char value[24];
    std::snprintf(value,sizeof(value),"%.1f km",metres*.001f);
    return value;
}
}
