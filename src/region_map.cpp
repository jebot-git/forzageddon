#include "region_map.hpp"

namespace fz::cartography {
Vec3 color(PinKind kind) {
    switch (kind) {
    case PinKind::Urban: return {.98f,.54f,.22f};
    case PinKind::Drift: return {.85f,.44f,.98f};
    case PinKind::Circuit: return circuit;
    case PinKind::Rally: return rally;
    case PinKind::Junction: return {.98f,.38f,.46f};
    case PinKind::Garage: return service;
    case PinKind::Drag: return {.98f,.84f,.36f};
    case PinKind::TimeAttack: return {.72f,.59f,1.f};
    case PinKind::Stunt: return {.42f,.89f,.81f};
    }
    return paper;
}
View overview(float x,float y,float w,float h) {
    const auto& b=regionBounds();
    return {x,y,w,h,(b.minX+b.maxX)*.5f,(b.minZ+b.maxZ)*.5f,
            std::min((w-18)/(b.maxX-b.minX),(h-18)/(b.maxZ-b.minZ))};
}
void View::stroke(Canvas& canvas,RoadPoint a,RoadPoint b,float width,Vec3 color,float d) const {
    // Clip the segment parametrically before emitting its two triangles.
    const auto start=project(a),end=project(b);
    const float dx=end.x-start.x,dy=end.y-start.y;
    float first=0,last=1;
    auto clip=[&](float p,float q) {
        if (p==0) return q>=0;
        if (p<0) first=std::max(first,q/p);
        else last=std::min(last,q/p);
        return first<=last;
    };
    if (clip(-dx,start.x-x) && clip(dx,x+w-start.x) && clip(-dy,start.y-y) && clip(dy,y+h-start.y))
        canvas.line({start.x+dx*first,start.y+dy*first},{start.x+dx*last,start.y+dy*last},width,color,d);
}
void relief(Canvas& c,const View& view) {
    struct Tile { RoadPoint nw,se; Vec3 color; };
    static const std::vector<Tile> tiles=[] {
        std::vector<Tile> out;
        const auto bounds=regionBounds();
        constexpr int count=52;
        const float dx=(bounds.maxX-bounds.minX)/count,dz=(bounds.maxZ-bounds.minZ)/count;
        for (int j=0;j<count;++j) for (int i=0;i<count;++i) {
            const float x=bounds.minX+(i+.5f)*dx,z=bounds.minZ+(j+.5f)*dz;
            float elev=regionLandscapeHeight(x,z);
            float slope=(regionLandscapeHeight(x-dx/2,z+dz/2)-regionLandscapeHeight(x+dx/2,z-dz/2))/std::hypot(dx,dz);
            float shade=std::clamp(.65f+.08f*std::floor(elev/55)+slope*.67f,.54f,1.55f);
            out.push_back({{x-dx/2,z+dz/2},{x+dx/2,z-dz/2},land*shade});
        }
        return out;
    }();
    for (const auto& t:tiles) {
        auto a=view.project(t.nw),b=view.project(t.se);
        c.box(a.x,a.y,b.x-a.x,b.y-a.y,t.color,.85f);
    }
}
void symbol(Canvas& c,Point p,PinKind kind,float size,float d) {
    Vec3 tint=color(kind);
    if (kind==PinKind::Garage) c.box(p.x-size,p.y-size,size*2,size*2,tint,d);
    else if (kind==PinKind::Junction) {
        c.line({p.x-size,p.y-size},{p.x+size,p.y+size},size*.85f,tint,d);
        c.line({p.x-size,p.y+size},{p.x+size,p.y-size},size*.85f,tint,d);
    }
    else if (kind==PinKind::Drag) {
        for (float dx:{-.55f,.55f}) c.line({p.x+(dx-.4f)*size,p.y+size},{p.x+(dx+.4f)*size,p.y-size},size*.52f,tint,d);
    }
    else if (kind==PinKind::TimeAttack) {
        c.box(p.x-size,p.y-size,size*2,size*2,tint,d);
        c.box(p.x-size*.40f,p.y-size*.40f,size*.80f,size*.80f,ink,d-.006f);
    }
    else if (kind==PinKind::Stunt) c.tri({p.x-size,p.y+size},{p.x+size,p.y-size},{p.x+size,p.y+size},tint,d);
    else if (kind==PinKind::Rally) c.tri({p.x,p.y-size-1},{p.x-size-1,p.y+size},{p.x+size+1,p.y+size},tint,d);
    else {
        c.tri({p.x,p.y-size-1},{p.x-size-1,p.y},{p.x,p.y+size+1},tint,d);
        c.tri({p.x,p.y-size-1},{p.x+size+1,p.y},{p.x,p.y+size+1},tint,d);
    }
}
void carArrow(Canvas& c,Point p,float yaw,float size) {
    float s=std::sin(yaw),co=std::cos(yaw);
    auto corner=[&](float x,float y){return Point{p.x+x*co+y*s,p.y+x*s-y*co};};
    c.tri(corner(0,size*1.35f),corner(-size,-size),corner(size,-size),ink,.68f);
    c.tri(corner(0,size),corner(-size*.67f,-size*.66f),corner(size*.67f,-size*.66f),paper,.66f);
}
void drawPolyline(Canvas& c,const View& v,std::span<const RoadPoint> points,float width,Vec3 col,float d) {
    for (size_t i=1;i<points.size();++i) v.stroke(c,points[i-1],points[i],width,col,d);
}
}
