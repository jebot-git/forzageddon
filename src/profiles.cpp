#include "game.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <atomic>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fz {
namespace {
std::string_view discoverySaveName(const RaceSite& site) {
    // These rally slots predate the map-based stage names. Keep the existing
    // on-disk identifiers when loading and saving a player's discoveries.
    if (site.mode==Mode::Rally && site.routeIndex==0) return "SWITCHBACK RUN";
    if (site.mode==Mode::Rally && site.routeIndex==2) return "Glyn Forest Traverse";
    if (site.mode==Mode::Rally && site.routeIndex==3) return "Corris Slate Climb";
    if (site.mode==Mode::Rally && site.routeIndex==5) return "North Moor Rally";
    if (site.mode==Mode::Rally && site.routeIndex==6) return "Glyn East Rally";
    return site.name;
}
std::filesystem::path garageFor(const std::filesystem::path& base,int slot) {
    if (base.empty() || !slot) return base;
    return std::filesystem::path(base)+=(".driver-"+std::to_string(slot+1));
}

// Profile names and plates are editable labels. Only stable numeric slots form filenames.
struct ProfileList {
    std::vector<DriverIdentity> drivers{DriverIdentity{}};
    int active{};
    std::string endpoint;
};
bool readList(const std::filesystem::path& path,ProfileList& result) {
    std::ifstream in(path);
    if (!in) {
        std::error_code ec;
        return !std::filesystem::exists(path,ec) && !ec;
    }
    ProfileList read;
    std::string tag;
    if (!(in>>tag>>read.active>>std::quoted(read.endpoint)) || tag!="FZ_PROFILES1") return false;
    read.drivers.clear();
    while (in>>std::ws && in.peek()!=std::char_traits<char>::eof()) {
        DriverIdentity driver;
        if (!(in>>std::quoted(driver.name)>>driver.icon>>std::quoted(driver.registration)) || !validDriverIdentity(driver)) return false;
        read.drivers.push_back(std::move(driver));
    }
    if (read.active<0 || size_t(read.active)>=read.drivers.size()) return false;
    result=std::move(read);
    return true;
}
class ProfileLock {
public:
    explicit ProfileLock(const std::filesystem::path& path) {
#ifdef _WIN32
        file=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                         nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        OVERLAPPED range{};
        held=file!=INVALID_HANDLE_VALUE && LockFileEx(file,LOCKFILE_EXCLUSIVE_LOCK,0,1,0,&range);
#else
        file=open(path.c_str(),O_CREAT|O_RDWR|O_CLOEXEC,0600);
        held=file>=0 && flock(file,LOCK_EX)==0;
#endif
    }
    ProfileLock(const ProfileLock&)=delete;
    ProfileLock& operator=(const ProfileLock&)=delete;
    ~ProfileLock() {
#ifdef _WIN32
        if(file!=INVALID_HANDLE_VALUE) CloseHandle(file);
#else
        if(file>=0) close(file);
#endif
    }
    bool held{};
private:
#ifdef _WIN32
    HANDLE file{INVALID_HANDLE_VALUE};
#else
    int file{-1};
#endif
};

template<class Write>
bool atomicSave(const std::filesystem::path& path,Write write) {
#ifdef _WIN32
    static std::atomic_uint sequence{};
    std::filesystem::path temp;
    for(;;) {
        temp=path;
        temp+="."+std::to_string(GetCurrentProcessId())+"."+std::to_string(sequence++)+".tmp";
        const HANDLE file=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file!=INVALID_HANDLE_VALUE) { CloseHandle(file); break; }
        if(GetLastError()!=ERROR_FILE_EXISTS) return false;
    }
#else
    std::string temp=path.string()+".XXXXXX";
    const int fd=mkstemp(temp.data());
    if(fd<0) return false;
    close(fd);
#endif
    std::ofstream out(temp,std::ios::trunc);
    write(out);
    out.close();
    std::error_code ec;
    if(out) {
        std::filesystem::rename(temp,path,ec);
        if(!ec) return true;
    }
    std::filesystem::remove(temp,ec);
    return false;
}
}
bool Game::readGarage(std::istream& file) {
    std::string type; int selected;
    if (!(file>>type>>selected) || (type!="FZ1" && type!="FZ2" && type!="FZ3" && type!="FZ4")) return false;
    const int slots=type=="FZ1"?2:carCount;
    if (selected<0 || selected>=slots) return false;
    Career savedCareer;
    if (type!="FZ1" && !savedCareer.read(file)) return false;
    int tuneCount=int(TuneItem::Count);
    if(type=="FZ1" || type=="FZ2") tuneCount=int(TuneItem::Differential);
    if(type=="FZ3") tuneCount=int(TuneItem::AntiRoll);
    auto loaded=builds;
    for (int slot=0;slot<slots;++slot) {
        auto& build=loaded[slot];
        int base,color,kit;
        if (!(file>>base>>color>>kit) || base<0 || base>2 || color<0 || color>3 || kit<0 || kit>2) return false;
        build.setup=static_cast<RallySetup>(base); build.paint=color; build.kit=savedCareer.kitUnlocked(kit)?kit:0;
        build.tune={};
        for (int i=0;i<tuneCount;++i) {
            int value;
            if (!(file>>value)) return false;
            auto item=static_cast<TuneItem>(i);
            setTuneIndex(build.tune,item,value);
            if (tuneIndex(build.tune,item)!=value) return false;
            if (!savedCareer.partUnlocked(item,value)) setTuneIndex(build.tune,item,0);
        }
    }
    DriverStats savedStats;
    savedStats.eventsFinished=savedCareer.circuits;
    auto addFinishes=[&](std::int64_t n) {
        savedStats.eventsFinished+=std::min(n,std::numeric_limits<std::int64_t>::max()-savedStats.eventsFinished);
    };
    addFinishes(savedCareer.rallies);
    addFinishes(savedCareer.junctions);
    addFinishes(savedCareer.urbanRaces);
    addFinishes(savedCareer.driftRaces);
    // Older FZ2 saves end after the vehicle builds. Persist names independently
    // of catalog order so adding a course cannot transfer a discovery.
    bool savedRadio=true;
    std::string section;
    if (file>>section && section=="DISCOVERED") {
        std::string name;
        const auto& sites=raceSites();
        while (file>>std::quoted(name)) {
            if (name=="DRIVER_STATS1") {
                if (!(file>>savedStats.distanceMetres>>savedStats.drivingSeconds>>savedStats.topSpeedKph>>savedStats.eventsFinished) ||
                    !std::isfinite(savedStats.distanceMetres) || !std::isfinite(savedStats.drivingSeconds) ||
                    !std::isfinite(savedStats.topSpeedKph) || savedStats.distanceMetres<0 || savedStats.drivingSeconds<0 ||
                    savedStats.topSpeedKph<0 || savedStats.eventsFinished<0) return false;
                continue;
            }
            if (name=="PERSONAL_BEST1") {
                std::string route;
                float time;
                int score;
                if (!(file>>std::quoted(route)>>time>>score) || !std::isfinite(time) || time<0 || score<0) return false;
                const auto found=std::find_if(sites.begin(),sites.end(),[&](const RaceSite& s){return discoverySaveName(s)==route;});
                if (found!=sites.end()) {
                    auto& record=records[size_t(found-sites.begin())];
                    record.time=time;record.score=score;
                }
                continue;
            }
            if (name=="RADIO") {
                int value;
                if (file>>value && (value==0 || value==1)) savedRadio=value!=0;
                continue;
            }
            const auto found=std::find_if(sites.begin(),sites.end(),[&](const RaceSite& s){ return discoverySaveName(s)==name || s.name==name; });
            if (found!=sites.end()) discoveries[size_t(found-sites.begin())]=true;
        }
    }
    stats=savedStats;
    radioEnabled=savedRadio;
    career=savedCareer;
    car.modelIndex=career.carUnlocked(selected)?selected:0;
    catalog=car.modelIndex;
    builds=loaded; body=modelForCar(catalog); applyBuild();
    return true;
}

void Game::writeGarage(std::ostream& out) const {
    out<<"FZ4 "<<car.modelIndex<<'\n';
    career.write(out);
    for (const auto& build:builds) {
        out<<int(build.setup)<<' '<<build.paint<<' '<<build.kit;
        for (int i=0;i<int(TuneItem::Count);++i) out<<' '<<tuneIndex(build.tune,static_cast<TuneItem>(i));
        out<<'\n';
    }
    out<<"DISCOVERED\n";
    for (size_t i=0;i<discoveries.size();++i)
        if (discoveries[i]) out<<std::quoted(discoverySaveName(raceSites()[i]))<<'\n';
    out<<"RADIO "<<int(radioEnabled)<<'\n';
    out<<std::setprecision(std::numeric_limits<double>::max_digits10);
    out<<"DRIVER_STATS1 "<<stats.distanceMetres<<' '<<stats.drivingSeconds<<' '<<stats.topSpeedKph<<' '<<stats.eventsFinished<<'\n';
    for (size_t i=0;i<records.size();++i) {
        const auto& record=records[i];
        if (record.time || record.score)
            out<<"PERSONAL_BEST1 "<<std::quoted(discoverySaveName(raceSites()[i]))<<' '<<record.time<<' '<<record.score<<'\n';
    }
}

bool Game::saveGarage() {
    if (replayPlaying()) return false;
    rememberBuild();
    if (garagePath.empty()) { unsavedDrivingSeconds=0; return true; }
    if (!atomicSave(garagePath,[&](std::ostream& out){writeGarage(out);})) {
        std::cerr<<"Could not save garage to "<<garagePath<<'\n';
        return false;
    }
    unsavedDrivingSeconds=0;
    return true;
}
void Game::flushProfileStatistics() {
    if (unsavedDrivingSeconds>0 && !saveGarage()) unsavedDrivingSeconds=.001;
}

void Game::useGarageFile(const std::filesystem::path& path) {
    if (!profileBase.empty() && path!=profileBase) flushProfileStatistics();
    ProfileList list;
    if (!path.empty() && !readList(std::filesystem::path(path)+=".profiles",list)) {
        std::cerr<<"Could not read driver profile list for "<<path<<'\n';
        return;
    }
    Game loaded;
    const auto garage=garageFor(path,list.active);
    std::ifstream in(garage);
    std::error_code ec;
    if ((in.is_open() && !loaded.readGarage(in)) ||
        (!in.is_open() && !garage.empty() && (std::filesystem::exists(garage,ec) || ec))) {
        std::cerr<<"Could not read garage at "<<garage<<'\n';
        return;
    }
    loaded.profileBase=path;
    loaded.garagePath=garage;
    loaded.profiles=std::move(list.drivers);
    loaded.profileIndex=list.active;
    loaded.endpoint=std::move(list.endpoint);
    *this=std::move(loaded);
}

bool Game::writeProfiles(const std::vector<DriverIdentity>& drivers,int selected,const std::string& address) const {
    if (profileBase.empty()) return true;
    auto file=profileBase;
    file+=".profiles";
    ProfileLock lock(std::filesystem::path(file)+=".lock");
    ProfileList current;
    // Serialize catalogue changes and reject a stale edit from another running client.
    return lock.held && readList(file,current) && current.drivers==profiles &&
        current.active==profileIndex && current.endpoint==endpoint && atomicSave(file,[&](std::ostream& out){
            out<<"FZ_PROFILES1 "<<selected<<' '<<std::quoted(address)<<'\n';
            for (const auto& driver:drivers)
                out<<std::quoted(driver.name)<<' '<<driver.icon<<' '<<std::quoted(driver.registration)<<'\n';
        });
}
bool Game::updateDriverProfile(const DriverIdentity& driver) {
    if (!validDriverIdentity(driver)) return false;
    auto next=profiles;
    next[profileIndex]=driver;
    if (!writeProfiles(next,profileIndex,endpoint)) return false;
    profiles=std::move(next);
    return true;
}
bool Game::setServerEndpoint(std::string address) {
    if (address.size()>260 || address.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-:")!=std::string::npos)
        return false;
    if (!writeProfiles(profiles,profileIndex,address)) return false;
    endpoint=std::move(address);
    return true;
}
bool Game::createDriverProfile(const DriverIdentity& driver) {
    if (!validDriverIdentity(driver)) return false;
    auto choices=profiles;
    choices.push_back(driver);
    return activateDriver(int(choices.size()-1),choices);
}
bool Game::selectDriverProfile(int selected) {
    if (selected<0 || size_t(selected)>=profiles.size()) return false;
    return selected==profileIndex || activateDriver(selected,profiles);
}
bool Game::activateDriver(int selected,const std::vector<DriverIdentity>& choices) {
    if (!saveGarage()) return false;
    Game next;
    next.profileBase=profileBase;
    next.garagePath=garageFor(profileBase,selected);
    if (!next.garagePath.empty()) {
        std::ifstream in(next.garagePath);
        if (in && !next.readGarage(in)) return false;
        std::error_code ec;
        if (!in.is_open() && (std::filesystem::exists(next.garagePath,ec) || ec)) return false;
    } else {
        std::ostringstream stream;
        writeGarage(stream);
        memoryGarages[profileIndex]=stream.str();
        if (auto it=memoryGarages.find(selected);it!=memoryGarages.end()) {
            std::istringstream in(it->second);
            if (!next.readGarage(in)) return false;
        }
    }
    next.profiles=choices;
    next.profileIndex=selected;
    next.endpoint=endpoint;
    next.runSequence=runSequence+1;
    if (!writeProfiles(choices,selected,endpoint)) return false;
    // Keep in-session ghost recordings attached to their driver. Only record
    // times and scores are written to the lightweight career save.
    sessionRecords[profileIndex]=std::move(records);
    if (auto slot=sessionRecords.find(selected);slot!=sessionRecords.end()) {
        for (size_t i=0;i<next.records.size();++i)
            if (next.records[i].time==slot->second[i].time && next.records[i].score==slot->second[i].score)
                next.records[i].path=std::move(slot->second[i].path);
        sessionRecords.erase(slot);
    }
    next.sessionRecords=std::move(sessionRecords);
    next.memoryGarages=std::move(memoryGarages);
    *this=std::move(next);
    return true;
}
}
