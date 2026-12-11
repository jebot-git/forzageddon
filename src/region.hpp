#pragma once

#include "world.hpp"
#include <string>

namespace fz {
inline constexpr int regionChunkSize=256;
enum class RegionEvent { Circuit, Rally, Drag, TimeAttack, Stunt, Urban, Drift };
struct RegionRoute {
    std::string name;
    RegionEvent kind;
    Gate start;
    std::vector<Gate> gates;
    std::vector<RoadPoint> path;
    float length;
};
struct RegionScoreSite {std::string name; Gate start;};
struct RegionGarage {std::string name; Gate spawn;};
struct RegionSettlement {std::string name; RoadPoint center;};
struct RegionBuilding {WorldBox footprint; float baseY,wallHeight;bool urban{};};
const char* rallyVenueAt(RoadPoint p);
size_t starterRallyRoute();
const std::vector<RegionRoute>& regionRoutes();
const std::vector<RegionScoreSite>& regionScoreSites();
const std::vector<RegionGarage>& regionGarages();
const std::vector<RegionSettlement>& regionSettlements();
const std::vector<Road>& regionRoads();
const WorldBox& regionBounds();
const std::vector<RegionBuilding>& regionBuildings(int cx,int cz);
const std::vector<WorldBox>& regionColliders(int cx,int cz);
bool regionPedestrianVerge(float x,float z);
bool regionSidewalk(float x,float z);
Surface regionSurface(float x,float z);
struct RegionWater { float depth{}, surfaceY{}, flowX{}, flowZ{}; };
// Dry ground and bridge decks return depth zero. Heights use world metres.
RegionWater regionWater(float x,float z);
float regionHeight(float x,float z);
float regionLandscapeHeight(float x,float z);
// Exact driving surface before road/material clipping, used by the offline terrain baker.
std::vector<std::array<iron::Vec3,3>> regionTerrainFacets(int cx,int cz);
iron::WorldMesh regionGeometry(int cx,int cz);
iron::WorldMesh regionGeometry(int cx,int cz,size_t& terrainVertices);
}
