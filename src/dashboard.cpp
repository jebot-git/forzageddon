#include "region_map.hpp"
#include "cockpit.hpp"
#include "radio_region.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <span>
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
    const auto sockets=instrumentSockets(cabinForCar(g.car.modelIndex));
    constexpr Vec3 bezel{.16f,.18f,.17f},rimWall{.063f,.075f,.076f},dialFace{.023f,.031f,.034f};
    constexpr Vec3 print{.84f,.86f,.77f},hand{1.f,.31f,.10f},warning{1.f,.28f,.12f};
    constexpr float sweep=2.26f;
    auto triangle=[&](Vec3 a,Vec3 b,Vec3 c,Vec3 color) {
        for(auto p:{a,b,c}) mesh.push_back({p,color});
    };
    auto quad=[&](Vec3 a,Vec3 b,Vec3 c,Vec3 d,Vec3 color) {
        triangle(a,b,c,color); triangle(a,c,d,color);
    };

    auto gauge=[&](InstrumentSocket socket,float value,std::string_view unit,std::string_view counter,
                   std::span<const std::string_view> numbers,float redline=1.f,bool lit=false) {
        const auto [x,y,radius]=socket;
        auto at=[&](float dx,float dy,float depth) {
            return cam.eye+cam.right*(x+dx)+cam.up*(y+dy)+cam.forward*(instrumentDepth(y+dy)+depth);
        };
        auto polar=[&](float angle,float r,float depth) {
            return at(r*std::sin(angle),r*std::cos(angle),depth);
        };
        auto legend=[&](float xCenter,float baseline,std::string_view word,float height,Vec3 color) {
            const float scale=height/700.f,spacing=height*.035f;
            float width=0;
            for(unsigned char ch:word)
                width+=display[ch>=32 && ch<127?ch-32:0].advance*scale+spacing;
            float tx=xCenter-width*.5f;
            for(unsigned char ch:word) {
                const auto& glyph=display[ch>=32 && ch<127?ch-32:0];
                for(auto p:glyph.points) mesh.push_back({at(tx+p[0]*scale,baseline+p[1]*scale,.011f),color});
                tx+=glyph.advance*scale+spacing;
            }
        };
        const int steps=socket.segments();
        for(int i=0;i<steps;++i) {
            const float a=2*iron::pi*i/steps,b=2*iron::pi*(i+1)/steps;
            const auto edgeA=polar(a,radius,0),edgeB=polar(b,radius,0);
            const auto lipA=polar(a,radius*.94f,.004f),lipB=polar(b,radius*.94f,.004f);
            const auto faceA=polar(a,radius*.90f,.017f),faceB=polar(b,radius*.90f,.017f);
            quad(edgeA,edgeB,lipB,lipA,i<steps/4?bezel*1.25f:bezel);
            quad(lipA,lipB,faceB,faceA,rimWall);
            triangle(at(0,0,.017f),faceA,faceB,dialFace);
        }
        const int ticks=2*int(numbers.size()-1);
        for(int i=0;i<=ticks;++i) {
            const float a=-sweep+2*sweep*i/ticks;
            const bool longTick=i%2==0;
            const float w=longTick?.020f:.014f,inner=longTick?.73f:.79f;
            const Vec3 tickColor=float(i)/ticks>redline?warning:print;
            quad(polar(a-w,radius*inner,.014f),polar(a+w,radius*inner,.014f),
                 polar(a+w,radius*.83f,.014f),polar(a-w,radius*.83f,.014f),tickColor);
        }
        for(size_t i=0;i<numbers.size();++i) {
            const float a=-sweep+2*sweep*i/(numbers.size()-1);
            legend(.60f*radius*std::sin(a),radius*(.60f*std::cos(a)-.059f),
                   numbers[i],radius*.155f,print);
        }
        legend(0,radius*.18f,unit,radius*.17f,print);
        if(!counter.empty())
            legend(0,-radius*.48f,counter,radius*.205f,lit?warning:print);
        const float angle=-sweep+2*sweep*std::clamp(value,0.f,1.f);
        const Vec3 needle=lit?warning:hand;
        triangle(polar(angle-1.6f,radius*.044f,.008f),polar(angle+1.6f,radius*.044f,.008f),
                 polar(angle,radius*.71f,.008f),needle);
        // The hub and counterweighted needle stay above the face geometry.
        for(int i=0;i<10;++i) {
            const float a=2*iron::pi*i/10,b=2*iron::pi*(i+1)/10;
            triangle(at(0,0,.004f),polar(a,radius*.10f,.004f),polar(b,radius*.10f,.004f),bezel*1.46f);
        }
    };

    static constexpr std::array<std::string_view,7> speedTicks{"0","50","100","150","200","250","300"};
    static constexpr std::array<std::string_view,6> rpmTicks{"0","2","4","6","8","10"};
    static constexpr std::array<std::string_view,3> boostTicks{"0","1/2","1"};
    static constexpr std::array<std::string_view,3> clockTicks{"0","30","60"};
    static constexpr std::array<std::string_view,3> damageTicks{"0","50","100"};
    constexpr float maxRpm=10000.f;
    const std::string points=g.racing()?"":std::to_string(g.mayhem.score.total())+" PT";
    gauge(sockets[0],reading.speedKmh/300.f,"KM/H",points,speedTicks);
    const std::string gear=g.car.damage.totalled?(g.submerged?"FLOOD":"STOP"):
                           (isManual(g.car.tune)?"M ":"A ")+reading.gear;
    gauge(sockets[1],reading.rpm/maxRpm,"RPM X1000",gear,rpmTicks,
          engineRedlineRpm(g.car.tune,g.car.modelIndex)/maxRpm,g.car.damage.totalled);

    gauge(sockets[2],g.nitro.charge,"N2O",g.nitro.active?"ON":"",boostTicks,1.f,g.nitro.active);
    if(g.mode==Mode::Roam) {
        gauge(sockets[3],g.car.damage.integrity,"COND","",damageTicks,1.f,g.car.damage.totalled);
    } else {
        const float seconds=g.mode==Mode::Junction?std::max(0.f,Game::junctionDuration-g.elapsed):g.elapsed;
        const int minutes=int(seconds)/60;
        const std::string label=minutes>0?std::to_string(minutes)+"M + SEC":"SEC";
        std::string progress=g.racing()?std::to_string(g.checkpoint)+"/"+std::to_string(g.gates().size()):"";
        if(g.racing() && g.racePenalty) progress+=" +"+std::to_string(g.racePenalty)+"S";
        gauge(sockets[3],std::fmod(seconds,60.f)/60.f,label,progress,clockTicks);
    }
}
void Dashboard::append(iron::WorldMesh& mesh,const Camera& cam,const Game& g,HudOptions opt,const Camera* notificationView) const {
    Canvas c(mesh,notificationView && !opt.menu && !opt.help && !g.eventPanelOpen()?*notificationView:cam);
    auto label=[&](float x,float baseline,std::string_view text,float height,Vec3 col,bool bold=false,float spacing=.45f,float depth=.64f) {
        const auto& face=bold?display:normal;
        float scale=height/700.f;
        for (unsigned char ch:text) {
            const auto& glyph=face[ch>=32 && ch<127?ch-32:0];
            for (auto p:glyph.points) c.vertex({x+p[0]*scale,baseline-p[1]*scale},col,depth);
            x+=glyph.advance*scale+spacing;
        }
        return x;
    };
    c.stereo=opt.vr;
    if(opt.menu){
        const auto& menu=*opt.menu;
        const float x=menu.left(c.w),w=menu.width(c.w);
        const float bottom=MainMenu::firstRow+menu.rows()*MainMenu::stride+38;
        c.box(x,199,w,bottom-199,ink);
        c.box(x,199,w,5,yellow,.84f);
        label(x+20,269,"FORZAGEDDON",std::min(40.f,w*.098f),white,true);
        for(int i=0;i<menu.rows();++i){
            const auto action=menu.item(i);
            const float top=MainMenu::firstRow+i*MainMenu::stride;
            const bool focus=i==menu.selected();
            c.box(x+16,top,w-32,MainMenu::buttonHeight,focus?yellow:rail,.82f);
            if(action==MenuAction::Radio) {
                label(x+29,top+19,g.radioEnabled?"RADIO   /   ON":"RADIO   /   OFF",15.f,focus?ink:white,true);
                std::string station(radioStationName(radioRegionAt(g.car.x,g.car.z)));
                if(g.radioEnabled && !menu.radioTitle.empty()){
                    station+="  /  ";
                    station+=menu.radioTitle;
                }
                label(x+29,top+36,station,std::min(12.f,(w-54)/(station.size()*.78f)),focus?ink:muted);
                continue;
            }
            const char* text=action==MenuAction::Drive?"DRIVE":action==MenuAction::Workshop?"WORKSHOP":
                action==MenuAction::Quit?"QUIT GAME":menu.trackedWheel?"STEERING   /   TRACKED WHEEL":"STEERING   /   THUMBSTICK";
            label(x+29,top+29,text,action==MenuAction::Steering?15.f:19.f,focus?ink:white,true);
        }
        label(x+20,bottom-15,!menu.saved?"Steering changed for this session":
              opt.touch?"X / Y   Select      R stick click   Choose":"Arrows / D-pad   Select      Enter / A   Choose",12,muted);
        return;
    }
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
        if (g.finished) {
            if(g.racing()) {
                detail="Finish time  "+timeLabel(g.elapsed);
                if(g.racePenalty) detail+="  /  +"+std::to_string(g.racePenalty)+"s penalty";
            } else detail=std::to_string(g.resultScore)+" points";
        } else if (g.confirmingLeave()) detail="Current event progress will be lost.";
        else if (site.mode==Mode::Junction) detail="45 seconds   /   Score attack";
        else if (site.mode==Mode::Drag) detail="Time a straight sprint";
        else if (site.mode==Mode::TimeAttack) detail="Timed point-to-point run";
        else if (site.mode==Mode::Stunt) detail="Land an 8 m jump from the ramp, then finish";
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
    if (opt.vr && !opt.help) {
        auto notification=[&](std::string_view text,float y,Vec3 color) {
            if(text.empty()) return;
            constexpr float height=19.f,spacing=.65f;
            float width=0;
            for(unsigned char ch:text)
                width+=display[ch>=32 && ch<127?ch-32:0].advance*(height/700.f)+spacing;
            const float x=std::max(c.w*.53f,c.w*.82f-width);
            label(x+1.6f,y+2.f,text,height,ink,true,spacing,.72f);
            label(x,y,text,height,color,true,spacing);
        };
        if(g.racing() && g.penaltyNoticeTime>0) notification(g.penaltyNotice,192.f,yellow);
        else if(!g.racing() && g.mayhem.noticeTime>0) notification(g.mayhem.latest,192.f,yellow);
        if(g.careerNoticeTime>0) notification(g.careerNotice,224.f,white);
        return;
    }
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
            guide(0,opt.touch?(opt.virtualWheel?"BOTH GRIPS":"LEFT STICK"):"WASD",
                  opt.virtualWheel?"Hold and turn as a wheel":"Steer and drive");
            guide(1,opt.touch?"TRIGGERS":"W / S","Throttle / brake");
            guide(2,opt.touch?"A / B":"SPACE / SHIFT","Handbrake / nitro");
            guide(3,opt.touch?(opt.virtualWheel?"LEFT STICK Y":"GRIPS"):"Q / E",
                  opt.virtualWheel?"Shift up / down":"Shift down / up");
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
                const float top=y+54+i*22;
                const bool selected=i==g.tuneRow;
                if (selected) {
                    c.box(right-4,top,settingsWidth,21,panel,.82f);
                    c.box(right-4,top,3,21,orange,.79f);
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
    if(g.racing()) {
        c.box(right-157,top,157,58,ink);
        c.box(right-157,top,4,58,orange,.85f);
        label(right-142,top+17,"TIME PENALTY",10,muted,false,1.4f);
        label(right-143,top+47,"+"+std::to_string(g.racePenalty)+"S",24,white,true,1.4f);
        if(g.penaltyNoticeTime>0) {
            const float width=std::max(157.f,20.f+float(g.penaltyNotice.size())*8);
            c.box(right-width,top+61,width,28,panel);
            label(right-width+9,top+80,g.penaltyNotice,13,yellow,true);
        }
    } else {
        c.box(right-157,top,157,58,ink);
        c.box(right-157,top,4,58,orange,.85f);
        label(right-142,top+17,"MAYHEM SCORE",10,muted,false,1.4f);
        char score[24]; std::snprintf(score,sizeof(score),"%06d",g.mayhem.score.total());
        label(right-143,top+47,score,24,white,true,1.4f);
        if(g.mayhem.score.chain>1) {
            c.box(right-157,top+92,157,24,ink);
            label(right-145,top+109,"CRASH CHAIN  X"+std::to_string(g.mayhem.score.chain),12,orange,true);
        }
        if(g.mayhem.noticeTime>0 && !g.mayhem.latest.empty()) {
            const float width=std::max(157.f,20.f+float(g.mayhem.latest.size())*8);
            c.box(right-width,top+61,width,28,panel);
            label(right-width+9,top+80,g.mayhem.latest,13,yellow,true);
        }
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
    if (opt.showScores && !g.racing()) {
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
