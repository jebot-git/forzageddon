#include "render.hpp"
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
struct Point {float x,y;};
class Canvas {
    iron::WorldMesh& mesh;
    const Camera& cam;
public:
    float w,layer=1;
    bool stereo{};
    Canvas(iron::WorldMesh& m,const Camera& c):mesh(m),cam(c),w(720*c.aspect){}
    void vertex(Point p,Vec3 col,float depth) {
        float d=stereo ? 2.2f+.018f*depth*layer : depth*layer;
        mesh.push_back({cam.eye + cam.forward*d + cam.right*((p.x-w*.5f)/360*cam.slope*d)
                        + cam.up*((360-p.y)/360*cam.slope*d), col});
    }
    void tri(Point a,Point b,Point c,Vec3 col,float d=.76f) {
        vertex(a,col,d); vertex(b,col,d); vertex(c,col,d);
    }
    void box(float x,float y,float width,float height,Vec3 col,float d=.9f) {
        Point a{x,y},b{x+width,y},c{x+width,y+height},e{x,y+height};
        tri(a,b,c,col,d); tri(a,c,e,col,d);
    }
    void line(Point a,Point b,float width,Vec3 col,float d=.74f) {
        float dx=b.x-a.x,dy=b.y-a.y,len=std::hypot(dx,dy);
        if (len<.01f) return;
        dx*=width/(2*len);dy*=width/(2*len);
        const Point p{a.x-dy,a.y+dx},q{b.x-dy,b.y+dx},r{b.x+dy,b.y-dx},s{a.x+dy,a.y-dx};
        tri(p,q,r,col,d);tri(p,r,s,col,d);
    }
};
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
    const auto gear=g.car.vx*std::sin(g.car.yaw)+g.car.vz*std::cos(g.car.yaw)<-.5f
                    ?std::string("R"):"G"+std::to_string(g.car.gear);
    const std::string jump=g.car.airborne?"AIRBORNE":("JUMP  "+std::to_string(int(std::round(g.jumpDistance)))+" M");
    if (opt.help) {
        auto [x,y,w,split]=ServiceLayout::forAspect(cam.aspect);
        float right=x+split+17;
        c.layer=.86f;
        c.box(x,y,w,436,ink);
        c.box(x,y,w,5,orange,.85f);
        c.box(x+12,y+62,split-14,150,panel,.86f);
        label(x+16,y+43,"SERVICE PARK",29,white,true);
        label(x+16,y+234,opt.touch?"X   BODY":"1   BODY",11,orange);
        label(x+16,y+261,g.bodyName(),21,white,true);
        label(x+16,y+285,opt.touch?"Y   SETUP":"2   SETUP",11,orange);
        label(x+16,y+311,g.setupName(),20,white,true);
        label(x+16,y+331,g.car.setup==RallySetup::Raid?"Long travel / all-terrain tires":
              g.car.setup==RallySetup::Gravel?"Gravel tires / compliant springs":"Road tires / stiff springs",13,muted);
        label(x+16,y+360,opt.touch?"RIGHT STICK CLICK   PAINT":"3   PAINT",11,orange);
        c.box(x+17,y+373,17,17,g.paintColor(),.74f);
        label(x+42,y+388,g.paintName(),15,white,true);
        label(right,y+44,"DRIVER GUIDE",20,muted,true);
        auto row=[&](int i,const char* key,const char* text) {
            label(right,y+79+i*25,key,11,orange,true);
            label(right+95,y+79+i*25,text,12,white);
        };
        if (opt.touch) {
            row(0,"LEFT STICK","Steer / click to center seat");
            row(1,"TRIGGERS","Right gas / left brake and reverse");
            row(2,"A  /  B","Handbrake / boost");
            row(3,"X  /  Y","Cycle events / recover on track");
            row(4,"RIGHT CLICK","Restart event on track");
            row(5,"WHEEL","Event / recover / replay tune the car");
        } else {
            row(0,"WASD","Drive / steer / brake / reverse");
            row(1,"SPACE / SHIFT","Handbrake / boost");
            row(2,"1 / 2 / 3 / F","Circuit / rally / junction / free drive");
            row(3,"R / ENTER","Recover / restart");
            row(4,"V / TAB","Cockpit camera / score breakdown");
            row(5,"WHEEL","Event / recover / replay tune the car");
        }
        label(right,y+255,"BODY DAMAGE",15,white,true);
        const auto& d=g.car.damage;
        int idx=0;
        for (auto [name,level]:std::array<std::pair<const char*,int>,4>{{{"FRONT",d.front},{"REAR",d.rear},{"LEFT",d.left},{"RIGHT",d.right}}}) {
            float lineY=y+279+idx++*18;
            label(right,lineY,name,10,muted);
            for (int j=0;j<3;++j) c.box(right+70+j*20,lineY-7,16,6,j<level?orange:rail,.78f);
        }
        label(right,y+372,"KILL "+std::to_string(g.mayhem.score.killPoints)+"    CRASH "+std::to_string(g.mayhem.score.crashPoints),12,muted);
        label(right,y+392,"BURNOUT "+std::to_string(g.mayhem.score.burnoutPoints)+"    GORE "+std::to_string(g.mayhem.score.gorePoints),12,muted);
        label(x+16,y+423,opt.touch?"MENU  RESUME":"G / H / ESC  RESUME",12,yellow,true);
        return;
    }
    if (opt.vr) {
        const float x=c.w*.5f-218,y=430;
        c.box(x,y,436,64,ink);
        c.box(x,y,4,64,orange,.85f);
        char speed[12];std::snprintf(speed,sizeof(speed),"%03d",int(std::round(3.6f*std::hypot(g.car.vx,g.car.vz))));
        label(x+12,y+40,speed,29,white,true);
        label(x+75,y+39,"KM/H",12,muted);
        for (int i=0;i<10;++i) c.box(x+13+i*8.6f,y+49,6.6f,5,i+.5f<g.boost*10?orange:rail,.8f);
        label(x+116,y+25,g.eventName(),15,white,true);
        std::string info="X  SELECT EVENT";
        if (g.racing() && g.target()) {
            const Gate gate=*g.target();
            const Vec3 delta{gate.x-g.car.x,0,gate.z-g.car.z};
            const float across=delta.x*cam.right.x+delta.z*cam.right.z;
            const float ahead=delta.x*cam.forward.x+delta.z*cam.forward.z;
            const char* dir=ahead<0?"BACK":(across>6?"RIGHT":(across< -6?"LEFT":"AHEAD"));
            info="G"+std::to_string(g.checkpoint+1)+"/"+std::to_string(g.gates().size())+"  "+dir+" "+std::to_string(int(iron::length(delta)))+"M";
        } else if (g.mode==Mode::Junction) info=timeLabel(Game::junctionDuration-g.elapsed)+" LEFT";
        if (g.finished) info=g.racing()?("FINISH "+timeLabel(g.elapsed)):("FINISH "+std::to_string(g.resultScore)+" PTS");
        label(x+116,y+48,info,12,yellow);
        label(x+302,y+25,"MAYHEM",10,muted,false,1.3f);
        label(x+302,y+50,std::to_string(g.mayhem.score.total()),21,white,true);
        if (g.landingNotice>0 || g.car.airborne) {
            c.box(x,y-26,105,24,ink);
            label(x+8,y-8,jump,14,yellow,true);
        }
        if (g.racing() && !g.finished) {
            c.box(x+302,y-23,134,21,panel);
            label(x+309,y-7,timeLabel(g.elapsed),12,yellow,true);
        }
        if (g.mayhem.noticeTime>0) {
            c.box(x+110,y-27,188,25,ink);
            label(x+119,y-9,g.mayhem.latest,13,orange,true);
        }
        if (g.mode==Mode::Roam && g.worldTime < 10 && !opt.help) {
            c.box(x+110,y-56,214,25,panel);
            label(x+119,y-38,opt.touch?"MENU  SERVICE PARK":"G  SERVICE PARK",13,white);
        }
        return;
    }
    const float left=22, top=20, right=c.w-22;
    c.box(left,top,221,42,ink);
    c.box(left,top,6,42,orange,.85f);
    label(left+17,top+30,"FORZAGEDDON",24,white,true,.3f);
    c.box(left,top+44,221,29,panel);
    label(left+12,top+64,"CINDER VALE",13,muted,false,1.3f);
    label(left+136,top+64,g.mode==Mode::Roam?"OPEN WORLD":"EVENT LIVE",11,orange);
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
    if (g.landingNotice>0 || g.car.airborne) {
        c.box(left,552,190,28,panel);
        label(left+12,572,jump,14,yellow,true);
    }
    char kmh[12];std::snprintf(kmh,sizeof(kmh),"%03d",int(std::round(speed*3.6f)));
    label(left+10,655,kmh,44,white,true);
    label(left+113,653,"KM/H",14,muted);
    label(left+12,681,"BOOST",10,g.boosting?yellow:muted,false,.75f);
    for (int i=0;i<14;++i)
        c.box(left+54+i*8.6f,673,6.6f,8,i+.5f<g.boost*14?orange:rail,.8f);
    // North-up district map, drawn from the same road network as the terrain.
    float mw=159,mx=right-mw,my=539;
    c.box(mx,my,mw,160,ink);
    c.box(mx,my,mw,3,rail,.84f);
    label(mx+10,my+19,"ROUTE MAP",10,muted,false,1.2f);
    label(right-16,my+19,"N",10,white,true);
    auto map=[&](float x,float z) { return Point{mx+mw/2+x*.285f,my+90-z*.255f}; };
    for (const auto& road:roads())
        for (size_t i=1;i<road.points.size();++i) {
            auto a=road.points[i-1],b=road.points[i];
            c.line(map(a.x,a.z),map(b.x,b.z),road.surface==Surface::Asphalt?2.1f:1.55f,
                   road.surface==Surface::Asphalt?Vec3{.53f,.56f,.55f}:Vec3{.65f,.4f,.22f});
        }
    if (const auto* gate=g.target()) {
        Point t=map(gate->x,gate->z);
        c.box(t.x-3,t.y-3,6,6,yellow,.7f);
    }
    Point car=map(g.car.x,g.car.z);
    float s=std::sin(g.car.yaw),co=std::cos(g.car.yaw);
    auto arrow=[&](float x,float y) { return Point{car.x+x*co+y*s,car.y+x*s-y*co}; };
    c.tri(arrow(0,5.8f),arrow(-4,-3.5f),arrow(4,-3.5f),orange,.66f);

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
    if (g.finished) {
        c.layer=.67f;
        float x=c.w/2-147,y=112;
        c.box(x,y,294,102,ink);
        c.box(x,y,294,4,orange,.82f);
        label(x+16,y+29,g.eventName(),16,muted,true);
        label(x+16,y+62,g.racing()?timeLabel(g.elapsed):std::to_string(g.resultScore)+" PTS",28,white,true);
        label(x+16,y+86,"BEST "+(g.racing()?timeLabel(g.best()):std::to_string(int(g.best()))),11,yellow);
        label(x+186,y+86,"ENTER  REPLAY",11,white);
    } else if (g.mode==Mode::Roam && g.worldTime<10 && c.w>830) {
        float x=c.w/2-150;
        c.box(x,642,300,57,ink);
        label(x+12,664,"WASD",14,orange,true);
        label(x+59,664,"DRIVE",12,white);
        label(x+124,664,"SPACE",14,orange,true);
        label(x+177,664,"HANDBRAKE",12,white);
        label(x+12,687,"1  CIRCUIT     2  RALLY     3  CRASH JUNCTION",12,muted);
    }
}
}
