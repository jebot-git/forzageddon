#pragma once

#include "game.hpp"
#include <span>

namespace fz {
enum class PinKind { Circuit, Rally, Junction, Garage };
struct MapPin { std::string name; RoadPoint point; PinKind kind; int regionRoute; };
struct MapSegment { RoadPoint a,b; Surface surface; };
const std::vector<MapPin>& mapPins();
bool activateMapDestination(Game&);
std::string locationName(RoadPoint);
const MapPin* selectedPin(const Game&);
void selectMapDestination(Game&,int delta);
std::span<const MapSegment> overviewRoads();
const std::vector<MapSegment>& localRoads(float x,float z);
const char* pinLabel(PinKind);
std::string mapDistance(float metres);
}
