#pragma once
#include "hud_canvas.hpp"
#include "radio_region.hpp"
#include "map_navigation.hpp"
#include "region.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace fz {
namespace cartography {
using iron::Vec3;
constexpr Vec3 land{.13f,.19f,.17f},ink{.064f,.078f,.087f},paper{.94f,.94f,.85f},muted{.68f,.74f,.69f};
constexpr Vec3 gravel{.74f,.57f,.38f},asphalt{.76f,.79f,.72f},circuit{.36f,.81f,.93f};
constexpr Vec3 rally{.98f,.54f,.22f},service{.48f,.86f,.59f},pin{1.f,.84f,.3f};
Vec3 color(PinKind);
struct View {
    float x,y,w,h,centerX,centerZ,scale;
    Point project(RoadPoint p) const { return {x+w/2+(p.x-centerX)*scale,y+h/2-(p.z-centerZ)*scale}; }
    bool contains(Point p,float inset=0) const {
        return p.x>=x+inset && p.x<=x+w-inset && p.y>=y+inset && p.y<=y+h-inset;
    }
    void stroke(Canvas&,RoadPoint a,RoadPoint b,float width,Vec3 color,float d) const;
};
View overview(float x,float y,float w,float h);
void relief(Canvas&,const View&);
void symbol(Canvas&,Point,PinKind,float size,float d);
void carArrow(Canvas&,Point,float yaw,float size);
void drawPolyline(Canvas&,const View&,std::span<const RoadPoint>,float width,Vec3,float d);
}

template<class Label>
void drawRegionMap(Canvas& c,const Game& g,const MapGuidance& guidance,bool touch,const Label& label) {
    using namespace cartography;
    const float w=std::min(750.f,c.w-30),x=(c.w-w)*.5f,top=72,h=570;
    const float sidebar=std::clamp(w*.28f,160.f,244.f);
    c.box(x,top,w,h,ink);
    c.box(x,top,w,4,rally,.86f);
    label(x+17,top+38,"WELSH RALLY REGION",26,paper,true);
    label(x+w-95,top+31,"WALES  /  UK",11,muted,true);
    auto view=overview(x+14,top+51,w-sidebar-25,425);
    c.box(view.x,view.y,view.w,view.h,land,.87f);
    relief(c,view);
    for (const auto& road:overviewRoads()) {
        const bool paved=road.surface==Surface::Asphalt;
        view.stroke(c,road.a,road.b,paved?1.34f:.92f,paved?asphalt:gravel,.8f);
    }
    drawPolyline(c,view,guidance.path(),2.1f,service,.775f);
    auto selected=selectedPin(g);
    if (selected && selected->regionRoute>=0)
        drawPolyline(c,view,regionRoutes()[selected->regionRoute].path,2.4f,pin,.76f);
    const auto destinations=mapDestinations(g);
    const auto& pins=mapPins();
    for (int id:destinations) {
        if (id<0) continue;
        const auto& p=pins[id];
        symbol(c,view.project(p.point),p.kind,4.f,.74f);
    }
    // Offset settlement captions away from site symbols and suppress intersecting text.
    std::vector<std::array<float,4>> captions;
    for (const auto& town:regionSettlements()) {
        auto p=view.project(town.center);
        const float tw=town.name.size()*6.5f;
        std::array<float,4> box{std::clamp(p.x+7,view.x+2,std::max(view.x+2,view.x+view.w-tw-8)),
                                std::clamp(p.y-14,view.y+1,view.y+view.h-14),tw+5,13};
        bool overlaps=std::any_of(captions.begin(),captions.end(),[&](const auto& b) {
            return box[0]<b[0]+b[2] && b[0]<box[0]+box[2] && box[1]<b[1]+b[3] && b[1]<box[1]+box[3];
        });
        if (overlaps) continue;
        captions.push_back(box);
        c.box(box[0],box[1],box[2],13,ink,.72f);
        label(box[0]+2,box[1]+10,town.name,9,paper);
    }
    if (selected) {
        auto p=view.project(selected->point);
        c.box(p.x-5,p.y-5,10,10,pin,.70f);
        symbol(c,p,selected->kind,3.8f,.69f);
    }
    carArrow(c,view.project({g.car.x,g.car.z}),g.car.yaw,6.f);
    label(view.x+7,view.y+16,"N",11,paper,true);
    float bar=1000.f*view.scale;
    c.box(view.x+8,view.y+view.h-9,bar,2,paper,.7f);
    label(view.x+8,view.y+view.h-13,"1 km",9,paper);
    const float panelX=x+w-sidebar+4;
    label(panelX,top+68,"DESTINATIONS",15,paper,true);
    const auto it=std::find(destinations.begin(),destinations.end(),g.mapSelection);
    const int row=it==destinations.end()?0:int(it-destinations.begin());
    const int count=int(destinations.size());
    label(panelX,top+309,std::to_string(row+1)+" / "+std::to_string(count),10,muted);
    const int rowCount=std::min(9,count);
    const int begin=std::clamp(row-rowCount/2,0,count-rowCount);
    for (int i=0;i<rowCount;++i) {
        const int id=destinations[begin+i];
        const float y=top+94+i*23;
        if (id==g.mapSelection) c.box(panelX-4,y-15,sidebar-12,21,{.21f,.27f,.24f},.84f);
        if (id<0) label(panelX+1,y,"No waypoint",11,muted);
        else {
            const auto& site=pins[id];
            symbol(c,{panelX+5,y-4},site.kind,4.f,.74f);
            label(panelX+16,y,site.name,std::min(12.f,(sidebar-30)/(std::max(size_t(1),site.name.size())*.9f)),id==g.mapSelection?pin:paper,id==g.mapSelection);
        }
    }
    if (selected) {
        label(panelX,top+327,pinLabel(selected->kind),11,color(selected->kind),true);
        label(panelX,top+352,mapDistance(guidance.path().empty()?std::hypot(selected->point.x-g.car.x,selected->point.z-g.car.z):guidance.distance()),20,paper,true);
        label(panelX,top+371,guidance.path().empty()?"straight-line distance":"driving distance",10,muted);
        label(panelX,top+423,radioStationName(radioRegionAt(selected->point.x,selected->point.z)),11,muted);
        if (selected->regionRoute>=0)
            label(panelX,top+396,mapDistance(regionRoutes()[selected->regionRoute].length)+" race distance",11,paper);
    } else {
        label(panelX,top+330,"Select a destination",12,paper,true);
        label(panelX,top+350,"to pin it while driving.",11,muted);
        label(panelX,top+385,"Explore to find events.",11,muted);
    }
    float lx=x+18,ly=top+493;
    for (auto k:{PinKind::Circuit,PinKind::Rally,PinKind::Junction,PinKind::Garage,
                 PinKind::Drag,PinKind::TimeAttack,PinKind::Stunt}) {
        if (k==PinKind::Drag) { lx=x+18; ly+=18; }
        symbol(c,{lx+4,ly-4},k,4,.72f);
        lx=label(lx+15,ly,pinLabel(k),10,paper,true)+14;
    }
    if (selected) {
        const bool garage=selected->kind==PinKind::Garage;
        label(panelX,top+458,touch?"RIGHT CLICK":"ENTER",10,pin,true);
        label(panelX,top+479,garage?(g.mode==Mode::Roam?"Travel to garage":"Finish event to travel"):"Set waypoint",14,paper,true);
    }
    label(x+16,top+537,touch?"A / B  Waypoint     L CLICK  Garage     MENU  Back":"UP / DOWN  Waypoint     TAB  Garage     B / ESC  Back",12,paper,true);
    label(x+16,top+557,"(c) OpenStreetMap contributors  /  ODbL 1.0  /  openstreetmap.org/copyright",9,muted);
}

template<class Label>
void drawDrivingMap(Canvas& c,const Game& g,const MapGuidance& guidance,float x,float y,const Label& label) {
    using namespace cartography;
    c.box(x,y,159,167,ink);
    label(x+8,y+16,"B   REGION MAP",10,paper,true);
    label(x+143,y+16,"N",10,muted,true);
    View view{x+4,y+22,151,119,g.car.x,g.car.z,.24f};
    c.box(view.x,view.y,view.w,view.h,land,.86f);
    for (const auto& road:localRoads(g.car.x,g.car.z))
        view.stroke(c,road.a,road.b,road.surface==Surface::Asphalt?2.2f:1.55f,
                    road.surface==Surface::Asphalt?asphalt:gravel,.8f);
    if (!g.racing()) {
        auto path=std::span(guidance.path());
        drawPolyline(c,view,path.first(std::min(path.size(),size_t(220))),2.4f,service,.77f);
    }
    if (g.racing() && g.activeRaceSite()>=0) {
        const auto& site=raceSites()[g.activeRaceSite()];
        if (site.regionIndex>=0) {
            const auto& trace=regionRoutes()[site.regionIndex].path;
            drawPolyline(c,view,trace,1.4f,color(mapPins()[g.activeRaceSite()].kind),.78f);
        }
    }
    for (int id=0;id<int(mapPins().size());++id) {
        if (!visiblePin(g,id)) continue;
        const auto& p=mapPins()[id];
        auto at=view.project(p.point);
        if (view.contains(at,5)) symbol(c,at,p.kind,3.f,.74f);
    }
    auto center=view.project({g.car.x,g.car.z});
    auto dest=selectedPin(g);
    const auto* gate=g.target();
    if (gate || dest) {
        const auto target=gate?RoadPoint{gate->x,gate->z}:dest->point;
        const float dx=target.x-g.car.x,dz=target.z-g.car.z;
        const float factor=std::max({1.f,std::abs(dx*view.scale)/(view.w*.5f-5),std::abs(dz*view.scale)/(view.h*.5f-5)});
        c.box(center.x+dx*view.scale/factor-3,center.y-dz*view.scale/factor-3,6,6,pin,.70f);
        label(x+8,y+153,std::string(gate?"GATE  ":"PIN  ")+mapDistance(std::hypot(dx,dz)),10,pin,true);
    }
    carArrow(c,center,g.car.yaw,5.f);
    label(x+8,y+164,"(c) OpenStreetMap contributors",7,muted);
}
}
