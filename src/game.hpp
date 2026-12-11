#pragma once

#include "mayhem.hpp"
#include "environment.hpp"
#include "nitro.hpp"
#include "career.hpp"
#include "roster.hpp"
#include "world.hpp"
#include "online_types.hpp"
#include <array>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace fz {
enum class Mode { Roam, Circuit, Rally, Junction, Drag, TimeAttack, Stunt, Count };
constexpr bool isTimedRace(Mode mode) { return mode!=Mode::Roam && mode!=Mode::Junction && mode!=Mode::Count; }
constexpr bool isScoreEvent(Mode mode) { return mode==Mode::Junction; }
enum class SiteAction { None, Preview, Race, Garage, Continue };
struct RaceSite {
    Mode mode;
    int routeIndex, regionIndex;
    std::string name;
    Gate start;
};
const std::vector<RaceSite>& raceSites();
struct GhostSample {
    float time, x, y, z, yaw, pitch, roll;
    ModelKind body{ModelKind::Car};
    RallySetup setup{RallySetup::Tarmac};
    Damage damage{};
    VehicleTune tune{};
    int bodyKit{};
};
struct Record { float time{}; std::vector<GhostSample> path; int score{}; };

class Game {
public:
    std::vector<OnlineDriver> onlineCars;
    std::string onlineStatus;
    Game();
    void start(Mode);
    void start(Mode,int routeIndex);
    void nextEvent();
    void pinEvent(Mode);
    void requestLeave() { if (mode!=Mode::Roam && !finished) leaving=true; }
    bool eventPanelOpen() const { return offered>=0 || leaving || finished; }
    int offeredRace() const { return offered; }
    bool confirmingLeave() const { return leaving; }
    bool handleEventPanel(bool confirm, bool dismiss);
    unsigned runSerial() const { return runSequence; }
    int activeRaceSite() const { return raceSite; }
    int routeIndex() const;
    int nearbyRaceSite() const;
    int nearbyGarage() const;
    SiteAction interact();
    bool travelToGarage(int index);
    std::string sitePrompt() const;
    void recover();
    // In the paused service menu these are the event, recover and replay buttons.
    void service(bool body,bool setup,bool paint);
    bool radioEnabled{true};
    void toggleRadio();
    void useGarageFile(const std::filesystem::path&);
    void browseCar(int delta);
    void nextGaragePage();
    int unlockedCars() const;
    bool browsingLocked() const { return !career.carUnlocked(catalog); }
    ModelKind previewBody() const { return modelForCar(catalog); }
    std::string partLock() const;
    void selectTune(int delta);
    void selectTuneRow(int row);
    void adjustTune(int delta);
    void toggleShifting();
    void paddles(bool garage,bool down,bool up);
    void garageButtons(bool garage,bool previous,bool next);
    const char* optionName(int row) const;
    const char* optionValue(int row) const;
    static constexpr int optionCount=int(TuneItem::Count)+1;
    int tuneRow{},bodyKit{};
    enum class GaragePage { Workshop, Career, Guide, Map };
    GaragePage garagePage{GaragePage::Workshop};
    bool panelOpen() const { return inPanel; }
    bool workshopOpen() const { return inPanel && garagePage==GaragePage::Workshop; }
    void openPanel(GaragePage,bool fromMainMenu=false);
    bool closePanel(); // True when the panel was opened from the main menu.
    bool togglePanel(GaragePage);
    bool confirmMap();
    float showroomYaw{};
    void rotateShowroom(float radians);
    void workshopSticks(float rowAxis,float carAxis);
    VehicleTune previewTune() const;
    int previewKit() const;
    RallySetup previewSetup() const { return browsingLocked()?RallySetup::Tarmac:car.setup; }
    iron::Vec3 previewPaint() const;
    int mapSelection{-1};
    bool eventDiscovered(int index) const;
    Career career;
    int catalog{};
    std::string careerNotice;
    float careerNoticeTime{};
    const char* setupName() const;
    const char* bodyName() const;
    const char* paintName() const;
    iron::Vec3 paintColor() const;
    static iron::Vec3 paintColor(unsigned index);
    void step(Controls input, float dt);
    const std::vector<Gate>& gates() const;
    const char* eventName() const;
    const Gate* target() const;
    bool ghostAt(float t, GhostSample&) const;
    bool racing() const { return isTimedRace(mode); }
    bool canFinishCourse() const { return mode!=Mode::Stunt || jumpQualified; }
    float best() const;

    Environment environment;
    Car car;
    ModelKind body=ModelKind::Car;
    unsigned paint{};
    Mayhem mayhem;
    Mode mode = Mode::Roam;
    Nitro nitro;
    float elapsed{}, worldTime{}, crashFlash{};
    int racePenalty{};
    std::string penaltyNotice;
    float penaltyNoticeTime{};
    int checkpoint{}, resultScore{};
    float jumpDistance{},landingNotice{};
    bool finished{},submerged{};
    float waterImmersion{},waterRecoveryTime{};
    static constexpr float junctionDuration = 45.f;
    static constexpr float stuntJumpDistance = 8.f;

private:
    bool inPanel{},panelFromMenu{},backToWorkshop{},rowStickHeld{},carStickHeld{};
    unsigned runSequence{};
    struct Build { unsigned paint{}; RallySetup setup{}; VehicleTune tune{}; int kit{}; };
    std::array<Build,carCount> builds{};
    int inspectedPart{-1};
    void updateCareer(bool finishedEvent);
    std::filesystem::path garagePath;
    bool previousRow{},nextRow{},pendingDown{},pendingUp{},garageWasOpen{};
    void rememberBuild();
    void applyBuild();
    void saveGarage();
    void discoverNearbyEvents();
    void discoverEvent(int index);
    std::vector<bool> discoveries;
    int offered{-1};
    bool leaving{};
    void resumeRoam();
    int raceSite{-1}, servicedGarage{-1};
    std::array<int,size_t(Mode::Count)> preferredRoute{};
    std::vector<Record> records;
    std::optional<std::pair<int,int>> physicsCell;
    std::vector<WorldBox> localWalls,nearbyRoofs;
    std::vector<size_t> elevatedWalls;
    std::vector<Actor> courseProps;
    std::map<std::pair<int,int>,std::vector<size_t>> courseChunks;
    std::optional<std::pair<int,int>> courseCell;
    void prepareRaceCourse();
    void clearRaceCourse();
    void refreshRaceCourse();
    void addRacePenalty(int seconds,const char* reason);
    void refreshWalls();
    void driveWithWalls(const Controls&,float dt);
    float splashCooldown{};
    void updateWater(float oldX,float oldY,float oldZ,float fallSpeed,float dt);
    SiteAction nearbySite(int& index) const;
    std::vector<GhostSample> recording;
    float airborneTime{},airDistance{};
    bool stuntLaunch{},jumpQualified{};
    GhostSample captureGhost() const;
    Gate startPose() const;
    void positionCar(Gate);
};
bool crossedGate(const Gate&, float width, float x0,float z0,float x1,float z1);
}
