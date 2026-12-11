#pragma once

#include "mayhem.hpp"
#include "environment.hpp"
#include "nitro.hpp"
#include "replay.hpp"
#include "career.hpp"
#include "driver_identity.hpp"
#include "roster.hpp"
#include "circuit_guide.hpp"
#include "online_types.hpp"
#include <array>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace fz {
enum class Mode { Roam, Circuit, Rally, Junction, Drag, TimeAttack, Stunt, Urban, Drift, Count };
constexpr bool isTakedownRace(Mode mode) { return mode==Mode::Urban || mode==Mode::Drift; }
constexpr bool allowsNitro(Mode mode) { return mode!=Mode::Circuit && mode!=Mode::Rally; }
constexpr bool isTimedRace(Mode mode) { return mode!=Mode::Roam && mode!=Mode::Junction && mode!=Mode::Count && !isTakedownRace(mode); }
constexpr bool isScoreEvent(Mode mode) { return mode==Mode::Junction || isTakedownRace(mode); }
enum class SiteAction { None, Preview, Race, Garage, Continue };
struct RaceSite {
    Mode mode;
    int routeIndex, regionIndex;
    std::string name;
    Gate start;
};
const std::vector<RaceSite>& raceSites();
int cardiffCourseForSite(int site);
int cardiffSiteForCourse(int course);
struct GhostSample {
    float time, x, y, z, yaw, pitch, roll;
    ModelKind body{ModelKind::Car};
    RallySetup setup{RallySetup::Tarmac};
    Damage damage{};
    VehicleTune tune{};
    int bodyKit{};
};
struct Record { float time{}; std::vector<GhostSample> path; int score{}; };

struct DriverStats {
    double distanceMetres{}, drivingSeconds{}, topSpeedKph{};
    std::int64_t eventsFinished{};
};

class Game {
public:
    std::vector<OnlineDriver> onlineCars;
    std::string onlineStatus;
    bool onlineAvailable{};
    OnlineRaceState sharedRace;
    enum class RaceRequest { None, Start, Leave };
    RaceRequest raceRequest{};
    bool awaitingFinish{};
    unsigned claimedRivals{},driftRivals{};
    std::uint32_t wreckedBy{};
    void syncCardiff(const OnlineRaceState&);
    bool sharedRacePanel() const;
    Game();
    void start(Mode);
    void start(Mode,int routeIndex);
    void nextEvent();
    void pinEvent(Mode);
    void requestLeave() { if (mode!=Mode::Roam && !finished) leaving=true; }
    bool eventPanelOpen() const { return !replayPlaying() && (offered>=0 || leaving || finished || sharedRacePanel()); }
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
    const DriverIdentity& driverIdentity() const { return profiles.at(profileIndex); }
    const std::vector<DriverIdentity>& driverProfiles() const { return profiles; }
    int activeProfile() const { return profileIndex; }
    const DriverStats& driverStats() const { return stats; }
    bool createDriverProfile(const DriverIdentity&);
    bool updateDriverProfile(const DriverIdentity&);
    bool selectDriverProfile(int index);
    const std::string& serverEndpoint() const { return endpoint; }
    bool setServerEndpoint(std::string address);
    void flushProfileStatistics();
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
    bool panelOpen() const { return !replayPlaying() && inPanel; }
    bool workshopOpen() const { return panelOpen() && garagePage==GaragePage::Workshop; }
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
    std::vector<std::string> replayNames() const;
    bool saveReplay();
    bool hasCompletedReplay() const;
    bool saveCompletedReplay();
    bool playReplay(size_t index);
    bool deleteReplay(size_t index);
    bool replayPlaying() const { return replay.live.has_value(); }
    bool replayPaused() const { return replayPlaying() && replay.paused; }
    void toggleReplayPause() { if (replayPlaying()) replay.paused=!replay.paused; }
    void seekReplay(float deltaSeconds);
    std::string_view visibleRegistration() const;
    float replayPosition() const;
    float replayDuration() const;
    void stopReplay();
    bool crashShotActive() const;
    Gate crashShotAnchor() const;
    float crashShotHeight() const;
    void step(Controls input, float dt);
    const std::vector<Gate>& gates() const;
    const char* eventName() const;
    const Gate* target() const;
    std::optional<CircuitGuidance> circuitGuidance() const;
    bool ghostAt(float t, GhostSample&) const;
    bool racing() const { return isTimedRace(mode) || isTakedownRace(mode); }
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
    CircuitGuide circuitGuide;
    bool inPanel{},panelFromMenu{},backToWorkshop{},rowStickHeld{},carStickHeld{};
    unsigned runSequence{};
    struct Build { unsigned paint{}; RallySetup setup{}; VehicleTune tune{}; int kit{}; };
    std::array<Build,carCount> builds{};
    int inspectedPart{-1};
    void updateCareer(bool finishedEvent);
    void recordCourseFinish();
    void placeOnGrid(size_t slot);
    int onlineTakedowns{};
    std::optional<Environment> preRaceWeather;
    float contactEnableTime{};
    void contactRaceDrivers(float previousX,float previousZ,float dt);
    std::filesystem::path garagePath, profileBase;
    std::vector<DriverIdentity> profiles{DriverIdentity{}};
    int profileIndex{};
    std::string endpoint;
    DriverStats stats;
    double unsavedDrivingSeconds{};
    std::map<int,std::string> memoryGarages;
    std::map<int,std::vector<Record>> sessionRecords;
    bool writeProfiles(const std::vector<DriverIdentity>&, int selected, const std::string& address) const;
    bool activateDriver(int selected, const std::vector<DriverIdentity>& choices);
    void writeGarage(std::ostream&) const;
    bool readGarage(std::istream&);
    bool previousRow{},nextRow{},pendingDown{},pendingUp{},garageWasOpen{};
    void rememberBuild();
    void applyBuild();
    bool saveGarage();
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
    ReplayState replay;
    mutable std::optional<std::vector<std::filesystem::path>> replayListing;
    void captureReplay(float dt,bool crash);
    void completeReplay();
    bool writeReplay(const ReplayTape&) const;
    void updateReplay(float dt);
    void displayReplay();
    std::vector<std::filesystem::path> replayFiles() const;
    std::filesystem::path listedReplay(size_t index) const;
    std::vector<GhostSample> recording;
    float airborneTime{},airDistance{},driftWindow{};
    bool stuntLaunch{},jumpQualified{};
    GhostSample captureGhost() const;
    Gate startPose() const;
    void positionCar(Gate);
};
bool crossedGate(const Gate&, float width, float x0,float z0,float x1,float z1);
}
