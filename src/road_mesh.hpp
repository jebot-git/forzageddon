#pragma once

// Convex planar pieces for partitioning the shared road/terrain mesh.
#include "mesh.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace fz::paving {
void appendGround(iron::WorldMesh&);
struct Point { double x,z; };
using Polygon = std::vector<Point>;
struct Bounds { double left,right,bottom,top; };
inline double cross(Point a,Point b,Point p) {
    return (b.x-a.x)*(p.z-a.z)-(b.z-a.z)*(p.x-a.x);
}
inline Bounds bounds(const Polygon& p) {
    Bounds b{p[0].x,p[0].x,p[0].z,p[0].z};
    for(auto v:p) {
        b.left=std::min(b.left,v.x); b.right=std::max(b.right,v.x);
        b.bottom=std::min(b.bottom,v.z); b.top=std::max(b.top,v.z);
    }
    return b;
}
inline bool contains(const Polygon& polygon,const Bounds& bounds,Point point) {
    if(point.x<bounds.left || point.x>bounds.right || point.z<bounds.bottom || point.z>bounds.top) return false;
    for(size_t i=0;i<polygon.size();++i)
        if(cross(polygon[i],polygon[(i+1)%polygon.size()],point)<-.000001) return false;
    return true;
}
inline bool overlaps(Bounds a,Bounds b) {
    return a.left<b.right&&b.left<a.right&&a.bottom<b.top&&b.bottom<a.top;
}
inline double area(const Polygon& p) {
    double twice=0;
    for(size_t i=2;i<p.size();++i) twice+=cross(p[0],p[i-1],p[i]);
    return twice*.5;
}
inline Polygon hull(Polygon pts) {
    std::sort(pts.begin(),pts.end(),[](Point a,Point b){return a.x==b.x?a.z<b.z:a.x<b.x;});
    Polygon out;
    auto append=[&](Point p,size_t base) {
        while(out.size()>=base+2&&cross(out[out.size()-2],out.back(),p)<=1e-9) out.pop_back();
        out.push_back(p);
    };
    for(auto p:pts) append(p,0);
    size_t base=out.size()-1;
    for(size_t i=pts.size()-1;i>0;--i) append(pts[i-1],base);
    out.pop_back();
    return out;
}
inline bool hasArea(const Polygon& p) {
    double area=0;
    for(size_t i=2;i<p.size();++i) area+=cross(p[0],p[i-1],p[i]);
    return area>1e-8;
}
inline Polygon rectangle(double x0,double z0,double x1,double z1) {
    return {{x0,z0},{x1,z0},{x1,z1},{x0,z1}};
}
// One intersection point feeds both children so neighbours share their cut.
inline void split(const Polygon& p,Point a,Point b,Polygon& inside,Polygon& outside) {
    auto last=p.back();
    double previous=cross(a,b,last);
    for(auto v:p) {
        double current=cross(a,b,v);
        if((previous<0 && current>0)||(previous>0 && current<0)) {
            double t=previous/(previous-current);
            Point hit{last.x+(v.x-last.x)*t,last.z+(v.z-last.z)*t};
            inside.push_back(hit); outside.push_back(hit);
        }
        if(current>=0) inside.push_back(v);
        if(current<=0) outside.push_back(v);
        last=v; previous=current;
    }
}
// Return the convex intersection. The pieces appended to the remainder are
// disjoint and fill precisely the portion of the subject outside the cutter.
inline Polygon partition(const Polygon& subject,const Polygon& cutter,std::vector<Polygon>& remainder) {
    for(size_t i=0;i<cutter.size();++i) {
        auto a=cutter[i],b=cutter[(i+1)%cutter.size()];
        if(std::none_of(subject.begin(),subject.end(),[&](Point p){return cross(a,b,p)>1e-10;})) {
            remainder.push_back(subject);
            return {};
        }
    }
    Polygon inner=subject;
    std::vector<Polygon> fragments;
    for(size_t i=0;i<cutter.size()&&!inner.empty();++i) {
        Polygon keep,cut;
        split(inner,cutter[i],cutter[(i+1)%cutter.size()],keep,cut);
        if(hasArea(cut)) fragments.push_back(std::move(cut));
        inner=std::move(keep);
    }
    if(!hasArea(inner)) {
        remainder.push_back(subject);
        return {};
    }
    for(auto& f:fragments) remainder.push_back(std::move(f));
    return inner;
}
}
