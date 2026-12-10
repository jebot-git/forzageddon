#include "region_map.hpp"
#include "cockpit.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace fz {
using iron::Vec3;
namespace {
constexpr Vec3 ink{.064f,.078f,.087f}, panel{.09f,.106f,.116f}, rail{.25f,.28f,.29f};
constexpr Vec3 white{.96f,.95f,.89f}, muted{.7f,.73f,.71f}, orange{1,.36f,.085f}, yellow{1,.8f,.34f};
std::string timeLabel(float t) {
    char value[32]; int cs=std::max(0,int(t*100));
    std::snprintf(value,sizeof(value),"%02d:%02d.%02d",cs/6000,cs/100%60,cs%100);
    return value;
}
}
Dashboard::Face Dashboard::load(const std::filesystem::path& path) {
    std::ifstream in(path,std::ios::binary);
    char magic[4]{};
    if (!in.read(magic,4) || std::string(magic,4)!="FZT1") throw std::runtime_error("Can't read "+path.string());
    auto word=[&]() { std::array<unsigned char,2> bytes{};
        if (!in.read(reinterpret_cast<char*>(bytes.data()),2)) throw std::runtime_error("Short glyph mesh: "+path.string());
        return unsigned(bytes[0])+256u*bytes[1];
    };
    Face result{};
    for (auto& g:result) {
        g.advance=float(word()); size_t count=word();
        g.points.resize(count);
        for (auto& p:g.points) for (auto& a:p) a=float(static_cast<int16_t>(word()));
    }
    return result;
}
Dashboard::Dashboard(const std::filesystem::path& dir):normal(load(dir/"instrument.fzm")),display(load(dir/"display.fzm")){}

void Dashboard::appendInstruments(iron::WorldMesh& mesh,const Camera& cam,const Game& g) const {
    const auto reading=cockpitReadings(g.car);
    // A solid, backlit trip computer bolted to the dashboard. Coordinates are
    // chassis-relative metres, including depth separation for glass and print.
    auto at=[&](float x,float y,float z){return cam.eye+cam.right*x+cam.up*y+cam.forward*z;};
    auto box=[&](float x,float y,float w,float h,float z,Vec3 color) {
        for(auto p:std::array<Point,6>{{{0,0},{w,0},{w,h},{0,0},{w,h},{0,h}}})
            mesh.push_back({at(x+p.x,y+p.y,z),color});
    };
    auto text=[&](float x,float y,std::string_view value,float height,Vec3 col) {
        const float k=height/700.f;
        for(unsigned char ch:value) {
            const auto& glyph=display[ch>=32 && ch<127?ch-32:0];
            for(auto p:glyph.points) mesh.push_back({at(x+p[0]*k,y+p[1]*k,.681f),col});
            x+=glyph.advance*k+.0005f;
        }
    };
    constexpr Vec3 amber{1,.72f,.28f},silver{.60f,.70f,.68f};
    box(.267f,-.330f,.295f,.161f,.696f,{.10f,.12f,.12f});
    box(.273f,-.284f,.282f,.108f,.687f,{.018f,.026f,.027f});
    text(.282f,-.209f,"KM/H",.014f,silver);
    text(.282f,-.258f,std::to_string(reading.speedKmh),.039f,amber);
    text(.390f,-.209f,"GEAR",.014f,silver);
    text(.394f,-.257f,reading.gear,.039f,amber);
    text(.465f,-.209f,"RPM",.014f,silver);
    text(.462f,-.246f,std::to_string(reading.rpm),.020f,amber);
    text(.463f,-.268f,isManual(g.car.tune)?"MAN":"AUTO",.010f,silver);
    text(.282f,-.310f,"N2O",.012f,silver);
    box(.332f,-.309f,.204f,.008f,.687f,{.19f,.22f,.21f});
    if(g.nitro.charge>0) box(.332f,-.308f,.204f*std::clamp(g.nitro.charge,0.f,1.f),.006f,.683f,
                              g.nitro.active?Vec3{.23f,.69f,1.f}:amber);
}
void Dashboard::append(iron::WorldMesh& mesh,const Camera& cam,const Game& g,HudOptions opt) const {
    Canvas c(mesh,cam);
    auto label=[&](float x,float baseline,std::string_view text,float height,Vec3 col,bool bold=false,float spacing=.45f) {
        const auto& face=bold?display:normal;
        float scale=height/700.f;
        for (unsigned char ch:text) {
            const auto& glyph=face[ch>=32 && ch<127?ch-32:0];
            for (auto p:glyph.points) c.vertex({x+p[0]*scale,baseline-p[1]*scale},col,.64f);
            x+=glyph.advance*scale+spacing;
        }
        return x;
    };
    c.stereo=opt.vr;
    if (g.eventPanelOpen()) {
        const int id=g.offeredRace()>=0?g.offeredRace():g.activeRaceSite();
        const auto& site=raceSites().at(id);
        const auto kind=mapPins().at(id).kind;
        const Vec3 accent=cartography::color(kind);
        const float width=std::min(c.w-32.f,460.f),x=(c.w-width)*.5f,y=222.f;
        c.box(x,y,width,228,ink);
        c.box(x,y,width,5,accent,.85f);
        label(x+20,y+35,g.finished?"EVENT COMPLETE":g.confirmingLeave()?"LEAVE EVENT?":pinLabel(kind),14,accent,true);
        label(x+20,y+78,site.name,std::min(29.f,(width-44)/(site.name.size()*.84f)),white,true);
        std::string detail;
        if (g.finished) detail=g.racing()?("Finish time  "+timeLabel(g.elapsed)):std::to_string(g.resultScore)+" points";
        else if (g.confirmingLeave()) detail="Current event progress will be lost.";
        else if (site.mode==Mode::Junction) detail="45 seconds   /   Score attack";
        else {
            const auto& gates=site.regionIndex>=0?regionRoutes()[site.regionIndex].gates:
                              site.mode==Mode::Circuit?asphaltGates():gravelGates();
            detail=std::to_string(gates.size())+" checkpoints";
            if (site.regionIndex>=0) detail=mapDistance(regionRoutes()[site.regionIndex].length)+"   /   "+detail;
        }
        label(x+20,y+111,detail,16,white);
        label(x+20,y+140,g.bodyName(),13,muted,true);
        c.box(x+17,y+160,width-34,2,rail,.84f);
        const std::string key=opt.touch?"R CLICK":"ENTER";
        label(x+20,y+191,key+"   "+(g.finished || g.confirmingLeave()?"RETURN TO FREE DRIVE":"START SOLO"),14,accent,true);
        if (!g.finished) label(x+20,y+214,opt.touch?"X   BACK":"ESC   BACK",11,muted);
        return;
    }
    if (opt.vr && !opt.help) return;
    guidance.update({g.car.x,g.car.z},selectedPin(g));
    const std::string gear=std::string(isManual(g.car.tune)?"M ":"A ")+
        (g.car.gear<0?"R":g.car.gear==0?"N":std::to_string(g.car.gear));
    const std::string nitroText=g.nitro.chain?"BURNOUT  X"+std::to_string(g.nitro.chain):
                                (g.nitro.noticeTime>0 && g.nitro.notice?g.nitro.notice:"");
    int minutes=int(g.environment.hour*60)%1440;
    char conditions[40];
    std::snprintf(conditions,sizeof(conditions),"%02d:%02d   %s",minutes/60,minutes%60,weatherName(g.environment.weather));
    const int rpm=50*int(std::round(g.car.rpm/50.f));
    const std::string tach=std::to_string(rpm)+" RPM";
    const std::string jump=g.car.airborne?"AIRBORNE":("JUMP  "+std::to_string(int(std::round(g.jumpDistance)))+" M");
    auto chainGauge=[&](float x,float y) {
        if (!g.nitro.chaining()) return;
        c.box(x,y,176,21,ink);
        label(x+7,y+15,"CHAIN",10,yellow,true);
        for (int i=0;i<8;++i)
            c.box(x+54+i*14,y+8,11,5,g.nitro.chainProgress()*8>i+.25f?yellow:rail,.8f);
    };
    if (opt.help && g.garagePage==Game::GaragePage::Map) {
        drawRegionMap(c,g,guidance,opt.touch,label);
        return;
    }
    if (opt.help) {
        auto [x,y,w,split]=ServiceLayout::forAspect(cam.aspect);
        float right=x+split+17;
        c.layer=.86f;
        c.box(x,y,w,436,ink);
        c.box(x,y,w,5,orange,.85f);
        c.box(x+12,y+62,split-14,150,panel,.86f);
        label(x+16,y+43,"SERVICE PARK",29,white,true);
        const auto& spec=carSpec(g.catalog);
        const bool locked=g.browsingLocked();
        const auto carLabel=(opt.touch?std::string("X  CAR  "):std::string("1 / 4  CAR  "))+
                            std::to_string(g.catalog+1)+" / "+std::to_string(carCount);
        label(x+16,y+229,carLabel,10,orange,true);
        label(x+16,y+254,spec.name,20,white,true);
        label(x+16,y+275,spec.category,12,muted);
        const VehicleTune previewTune=locked?VehicleTune{}:g.car.tune;
        const auto previewSetup=locked?RallySetup::Tarmac:g.car.setup;
        label(x+16,y+296,std::to_string(int(std::round(ratedPowerKw(previewTune,g.catalog))))+" KW   "+
              std::to_string(int(vehicleMass(previewSetup,g.catalog)))+" KG   "+
              driveName(driveLayout(previewTune,g.catalog)),12,white,true);
        if (locked) {
            label(x+16,y+336,"LOCKED",16,orange,true);
            label(x+16,y+364,g.career.carProgress(g.catalog),15,white,true);
            label(x+16,y+390,"DRIVING  "+std::string(carSpec(g.car.modelIndex).name),11,muted);
        } else {
            label(x+16,y+322,opt.touch?"Y   SETUP":"2   SETUP",10,orange,true);
            label(x+110,y+322,g.setupName(),14,white,true);
            label(x+16,y+348,opt.touch?"R CLICK   PAINT":"3   PAINT",10,orange,true);
            c.box(x+111,y+336,12,12,g.paintColor(),.74f);
            label(x+131,y+348,g.paintName(),13,white,true);
            const auto part=g.partLock();
            label(x+16,y+380,part.empty()?"CAREER SCORE":"PART LOCKED",11,part.empty()?muted:orange,true);
            label(x+16,y+400,part.empty()?std::to_string(g.career.points):part,14,white,true);
        }
        const float settingsWidth=w-split-32;
        const bool roster=g.garagePage==Game::GaragePage::Career || (locked && g.garagePage!=Game::GaragePage::Guide);
        if (g.garagePage==Game::GaragePage::Guide) {
            label(right,y+43,"DRIVER GUIDE",25,white,true);
            auto guide=[&](int row,const char* key,const char* action) {
                label(right,y+80+row*30,key,11,orange,true);
                label(right+97,y+80+row*30,action,12,white);
            };
            guide(0,opt.touch?"LEFT STICK":"WASD","Steer and drive");
            guide(1,opt.touch?"TRIGGERS":"W / S","Throttle / brake");
            guide(2,opt.touch?"A / B":"SPACE / SHIFT","Handbrake / nitro");
            guide(3,opt.touch?"GRIPS":"Q / E","Shift down / up");
            guide(4,opt.touch?"X / Y":"1 / 2 / 3 / F",opt.touch?"Pin event or leave / recover":"Pin event / leave event");
            guide(5,opt.touch?"RIGHT CLICK":"R / ENTER",opt.touch?"Enter nearby site":"Recover / enter nearby site");
            guide(6,opt.touch?"LEFT CLICK":"V / TAB",opt.touch?"Recenter while driving":"Cockpit / score breakdown");
            guide(7,opt.touch?"GRIPS":"Q / E","Set time / weather in guide");
            label(right,y+324,conditions,17,yellow,true);
            label(right,y+350,"Rain and snow change tire grip.",12,muted);
        } else if (roster) {
            label(right,y+40,"ROSTER",24,white,true);
            label(right+126,y+39,std::to_string(g.unlockedCars())+" / 16 OWNED",12,yellow,true);
            for (int i=0;i<carCount;++i) {
                const float px=right+(i/8)*settingsWidth*.51f, py=y+63+(i%8)*23;
                if (i==g.catalog) c.box(px-3,py-13,settingsWidth*.49f,20,panel,.80f);
                label(px+3,py+1,carSpec(i).name,11,i==g.catalog?yellow:g.career.carUnlocked(i)?white:muted,i==g.catalog);
            }
            label(right,y+259,"ACHIEVEMENTS",14,white,true);
            for (int i=0;i<Career::achievementCount;++i) {
                const float py=y+280+i*20;
                label(right,py,g.career.achievementName(i),10,muted,true);
                label(right+117,py,g.career.achievementEarned(i)?"EARNED":g.career.achievementProgress(i),10,
                      g.career.achievementEarned(i)?yellow:white);
            }
            label(right,y+390,"CIRCUITS "+std::to_string(g.career.circuits)+"    RALLIES "+std::to_string(g.career.rallies),
                  11,muted);
        } else {
            label(right,y+43,"WORKSHOP",25,white,true);
            for (int i=0;i<Game::optionCount;++i) {
                const float top=y+57+i*25;
                const bool selected=i==g.tuneRow;
                if (selected) {
                    c.box(right-4,top,settingsWidth,23,panel,.82f);
                    c.box(right-4,top,3,23,orange,.79f);
                }
                label(right+5,top+16,g.optionName(i),11,selected?yellow:muted,true);
                label(right+102,top+16,g.optionValue(i),12,white,selected);
            }
            label(right,y+331,opt.touch?"A / B  Select part":"UP / DOWN  Select part",12,muted);
            label(right,y+351,opt.touch?"LEFT / RIGHT GRIP  Fit part":"LEFT / RIGHT  Fit part",12,white);
        }
        if (!roster) {
            const auto& d=g.car.damage;
            if(d.integrity<1.f)
                label(right,y+369,d.flooded?"FLOODED":d.totalled?"TOTAL LOSS":"BODY INTEGRITY   "+std::to_string(int(std::ceil(d.integrity*100)))+"%",11,orange,true);
            float col=0;
            for (auto [name,level]:std::array<std::pair<const char*,int>,4>{{{"FRONT",d.front},{"REAR",d.rear},{"LEFT",d.left},{"RIGHT",d.right}}}) {
                float px=right+col++*settingsWidth*.25f;
                label(px,y+386,name,10,muted);
                for (int b=0;b<3;++b) c.box(px+b*13,y+395,10,4,b<level?orange:rail,.78f);
            }
        }
        label(x+16,y+423,opt.touch?"MENU  RESUME":"G / ESC  RESUME",12,yellow,true);
        label(right,y+423,(opt.touch?std::string("LEFT CLICK  "):std::string("TAB  "))+
                            (g.garagePage==Game::GaragePage::Guide?"REGION MAP":g.garagePage==Game::GaragePage::Career?"DRIVER GUIDE":"CAREER"),11,muted);
        return;
    }
    if (g.careerNoticeTime>0) {
        const float x=c.w*.5f-125,y=38.f;
        c.box(x,y,250,26,ink);
        label(x+9,y+19,g.careerNotice,14,yellow,true);
    }
    const auto prompt=g.sitePrompt();

    const float left=22, top=20, right=c.w-22;
    c.box(left,top,221,42,ink);
    c.box(left,top,6,42,orange,.85f);
    label(left+17,top+30,"FORZAGEDDON",24,white,true,.3f);
    c.box(left,top+44,221,29,panel);
    const auto location=locationName({g.car.x,g.car.z});
    label(left+12,top+64,location,std::min(13.f,127.f/location.size()),muted,true,.2f);
    label(left+114,top+64,conditions,11,orange);
    if (g.mode!=Mode::Roam) {
        c.box(left,top+76,221,62,ink);
        label(left+12,top+96,g.eventName(),15,white,true);
        const std::string detail=g.racing()?("GATE "+std::to_string(std::min(g.checkpoint+1,int(g.gates().size())))+" / "+std::to_string(g.gates().size())):"TIME LEFT";
        label(left+12,top+126,detail,12,muted);
        label(left+100,top+126,timeLabel(g.mode==Mode::Junction?Game::junctionDuration-g.elapsed:g.elapsed),18,yellow,true);
    }
    c.box(right-157,top,157,58,ink);
    c.box(right-157,top,4,58,orange,.85f);
    label(right-142,top+17,"MAYHEM SCORE",10,muted,false,1.4f);
    char score[24]; std::snprintf(score,sizeof(score),"%06d",g.mayhem.score.total());
    label(right-143,top+47,score,24,white,true,1.4f);
    if (g.mayhem.score.chain>1) {
        c.box(right-157,top+92,157,24,ink);
        label(right-145,top+109,"CRASH CHAIN  X"+std::to_string(g.mayhem.score.chain),12,orange,true);
    }
    if (g.mayhem.noticeTime>0 && !g.mayhem.latest.empty()) {
        float width=std::max(157.f,20.f+float(g.mayhem.latest.size())*8);
        c.box(right-width,top+61,width,28,panel);
        label(right-width+9,top+80,g.mayhem.latest,13,yellow,true);
    }
    float speed=std::hypot(g.car.vx,g.car.vz);
    c.box(left,584,190,115,ink);
    c.box(left,584,190,4,orange,.84f);
    const auto surface=surfaceAt(g.car.x,g.car.z);
    const char* surfaceName=surface==Surface::Asphalt?"ASPHALT":(surface==Surface::Gravel?"GRAVEL":"GRASS");
    label(left+12,607,surfaceName,12,muted,false,1.2f);
    label(left+127,607,gear,14,yellow,true);
    label(left+105,630,tach,11,muted);
    chainGauge(left,489);
    if (!nitroText.empty()) {
        c.box(left,516,190,28,panel);
        label(left+12,535,nitroText,14,yellow,true);
    }
    if (g.landingNotice>0 || g.car.airborne) {
        c.box(left,552,190,28,panel);
        label(left+12,572,jump,14,yellow,true);
    }
    char kmh[12];std::snprintf(kmh,sizeof(kmh),"%03d",int(std::round(speed*3.6f)));
    label(left+10,655,kmh,44,white,true);
    label(left+113,653,"KM/H",14,muted);
    label(left+12,681,"NITRO",10,g.nitro.active?yellow:muted,false,.75f);
    for (int i=0;i<14;++i)
        c.box(left+54+i*8.6f,673,6.6f,8,i+.5f<g.nitro.charge*14?orange:rail,.8f);
    drawDrivingMap(c,g,guidance,right-159,532,label);

    if (c.w>650) {
        const auto bx=left+199;
        c.box(bx,673,128,26,ink);
        label(bx+8,691,"G",13,orange,true);
        label(bx+25,691,"SERVICE PARK",11,white,false,.75f);
    }
    if (opt.showScores) {
        c.layer=.88f;
        float x=right-180,y=top+95;
        c.box(x,y,180,111,ink);
        const auto& scorecard=g.mayhem.score;
        const std::array<std::pair<const char*,int>,4> rows={{{"KILL",scorecard.killPoints},{"CRASH",scorecard.crashPoints},{"BURNOUT",scorecard.burnoutPoints},{"GORE",scorecard.gorePoints}}};
        for (size_t i=0;i<rows.size();++i) {
            label(x+12,y+23+i*23,rows[i].first,12,muted);
            label(x+105,y+23+i*23,std::to_string(rows[i].second),15,white,true);
        }
        c.layer=1;
    }
    if (g.car.damage.totalled) {
        float x=c.w/2-106;
        c.box(x,585,212,56,ink);
        c.box(x,585,4,56,orange,.85f);
        label(x+14,611,g.submerged?"ENGINE FLOODED":"CAR TOTALLED",19,orange,true);
        label(x+14,631,g.submerged?"RECOVERY IN "+std::to_string(int(std::ceil(g.waterRecoveryTime)))+" S":"R   RECOVER CAR",12,white,true);
    } else if (!prompt.empty()) {
        const float width=std::min(c.w-32,322.f),x=(c.w-width)*.5f;
        c.box(x,642,width,40,ink);
        label(x+12,667,"ENTER",13,orange,true);
        label(x+70,667,prompt,13,white,true);
    } else if (g.mode==Mode::Roam && g.worldTime<10 && c.w>830) {
        float x=c.w/2-150;
        c.box(x,642,300,57,ink);
        label(x+12,664,"WASD",14,orange,true);
        label(x+59,664,"DRIVE",12,white);
        label(x+124,664,"SPACE",14,orange,true);
        label(x+177,664,"HANDBRAKE",12,white);
        label(x+12,687,"PIN EVENT    1 CIRCUIT    2 RALLY    3 CRASH",12,muted);
    }
}
}
