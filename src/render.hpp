#pragma once
#include "game.hpp"
#include "traffic.hpp"
#include "main_menu.hpp"
#include "map_guidance.hpp"
#include "streaming.hpp"
#include "matrix.hpp"
#include "xr64.hpp"
#include <filesystem>
#include <optional>
#include <algorithm>

namespace fz {
struct Camera {
    iron::Vec3 eye, right, up, forward;
    float aspect{}, slope{};
    avp::Matrix projection() const;
    Camera localView() const { return {{},{1,0,0},{0,1,0},{0,0,1},aspect,slope}; }
};
Camera replayCamera(const Game&, float aspect);
Camera chaseCamera(const Game&, float yaw, float aspect);
Camera seatCamera(const Game&);
struct HudOptions { bool help{}; bool showScores{}; bool vr{}; bool touch{}; const MainMenu* menu{}; bool virtualWheel{}; };
inline bool showGarage(HudOptions options,const Game& game) {
    return options.help && !game.eventPanelOpen();
}
struct ServiceLayout {
    float x,y,width,split;
    static ServiceLayout forAspect(float aspect) {
        float width=std::min(736.f,720.f*aspect-32.f);
        return {(720.f*aspect-width)*.5f,139.f,width,width*.48f};
    }
};
class Dashboard {
    struct Glyph { float advance{}; std::vector<std::array<float,2>> points; };
    using Face = std::array<Glyph,95>;
    Face normal, display;
    mutable MapGuidance guidance;
    static Face load(const std::filesystem::path&);
public:
    explicit Dashboard(const std::filesystem::path&);
    void appendWorldLabel(iron::WorldMesh&,iron::Vec3 baseline,iron::Vec3 right,iron::Vec3 up,
                          std::string_view text,float height,float maxWidth,iron::Vec3 color) const;
    void appendEventSigns(iron::WorldMesh&,const Camera&,const Game&,bool touch) const;
    void append(iron::WorldMesh&,const Camera&,const Game&,HudOptions,const Camera* notificationView=nullptr) const;
    void appendInstruments(iron::WorldMesh&,const Camera&,const Game&) const;
};
struct TrafficInstance {
    int variant{};
    avp::Matrix model;
};


class Scene {
    iron::WorldMesh vertices;
    std::vector<DrawRange> movingRanges;
    std::vector<TrafficInstance> traffic;
    ActorModels models;
    TrafficFleet fleet;
    Dashboard hud;
    iron::WorldMesh skyMesh, overlayMesh, bonnet, mirrorGlass, instruments;
    int cockpitStart{};
    struct BonnetKey {
        ModelKind body;
        RallySetup setup;
        VehicleTune tune;
        unsigned paint;
        int kit,front,left,right,rear;
        bool totalled,flooded;
        bool operator==(const BonnetKey&) const = default;
    };
    std::optional<BonnetKey> bonnetKey;
    void appendPlate(iron::WorldMesh&,int model,std::string_view number,const avp::Matrix&,float lift,int rearDamage) const;
    void appendBonnet(const Game&);
public:
    explicit Scene(const std::filesystem::path&);
    iron::WorldMesh environment() const { return staticWorld(); }
    const iron::WorldMesh& build(const Camera&, const Game&, HudOptions,const Camera* notificationView=nullptr);
    iron::WorldMesh showroomCar(const Game&) const;
    iron::WorldMesh onlineCar(const OnlineDriver&) const;
    void appendTraffic(iron::WorldMesh&,int variant,iron::Vec3 origin={},float yaw=0,float pitch=0,float roll=0,
                       const Damage& damage={}) const;
    const std::vector<TrafficInstance>& trafficInstances() const { return traffic; }
    const std::vector<DrawRange>& actorRanges() const { return movingRanges; }
    int reflectedVertexCount() const { return cockpitStart; }
    const iron::WorldMesh& mirrors() const { return mirrorGlass; }
    const iron::WorldMesh& dashboardInstruments() const { return instruments; }
    const iron::WorldMesh& sky() const { return skyMesh; }
    const iron::WorldMesh& overlay() const { return overlayMesh; }
};
}
