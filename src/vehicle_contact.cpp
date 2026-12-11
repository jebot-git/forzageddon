#include "vehicle_contact.hpp"
#include "roster.hpp"
#include "traffic.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace fz {
namespace {
#include "player_footprints.inc"
static_assert(std::size(playerHulls)==carCount && std::size(playerRoofs)==carCount);

using P=RoadPoint;
P add(P a,P b){return {a.x+b.x,a.z+b.z};}
P sub(P a,P b){return {a.x-b.x,a.z-b.z};}
P scale(P a,float f){return {a.x*f,a.z*f};}
float dot(P a,P b){return a.x*b.x+a.z*b.z;}

struct Projection {
    float low{std::numeric_limits<float>::max()},high{std::numeric_limits<float>::lowest()};
    void include(float f){low=std::min(low,f);high=std::max(high,f);}
};
Projection project(std::span<const P> points,P axis) {
    Projection p;
    for(P v:points)p.include(dot(v,axis));
    return p;
}
Projection supportEdge(std::span<const P> shape,P normal,float limit,P tangent) {
    Projection edge;
    // At a shallow bumper angle both corners engage within the first few
    // centimetres of compression. One corner alone produces excessive yaw.
    constexpr float compression=.030f;
    for(size_t i=0;i<shape.size();++i) {
        const P a=shape[i],b=shape[(i+1)%shape.size()];
        const float da=std::abs(dot(normal,a)-limit),db=std::abs(dot(normal,b)-limit);
        const float ta=dot(tangent,a);
        if(da<=compression)edge.include(ta);
        if((da<compression)!=(db<compression))
            edge.include(std::lerp(ta,dot(tangent,b),(compression-da)/(db-da)));
    }
    return edge;
}
}

std::span<const RoadPoint> playerOutline(int i){return playerHulls[i>=0&&i<carCount?i:0];}
float playerRoofHeight(int i){return playerRoofs[i>=0&&i<carCount?i:0];}

std::span<const RoadPoint> trafficContactOutline(int variant,const Damage& damage,TrafficContour& result){
    const auto intact=trafficOutline(variant);
    if(!(damage.front||damage.rear||damage.left||damage.right))return intact;
    TrafficContour samples;
    size_t count=0;
    for(size_t i=0;i<intact.size();++i) {
        const auto start=intact[i],delta=sub(intact[(i+1)%intact.size()],start);
        const int steps=std::max(1,int(std::ceil(std::hypot(delta.x,delta.z)/.32f)));
        for(int j=0;j<steps;++j)samples.at(count++)=trafficDentPoint(variant,damage,add(start,scale(delta,float(j)/steps)));
    }
    // Nonlinear crush can bend a straight shoulder. Retain the outer supports of its displaced samples.
    auto points=std::span<RoadPoint>(samples).first(count);
    std::sort(points.begin(),points.end(),[](P a,P b){return a.x==b.x?a.z<b.z:a.x<b.x;});
    size_t used=0;
    auto chain=[&](auto first,auto last) {
        const size_t base=used;
        for(;first!=last;++first) {
            while(used>=base+2) {
                const P u=sub(result[used-1],result[used-2]),v=sub(*first,result[used-1]);
                if(u.x*v.z-u.z*v.x>1e-7f)break;
                --used;
            }
            result.at(used++)=*first;
        }
        --used;
    };
    chain(points.begin(),points.end());chain(points.rbegin(),points.rend());
    return std::span<const P>(result).first(used);
}

VehicleContact sweepVehicles(const MovingOutline& a,const MovingOutline& b) {
    // All projections use body-local origins, avoiding cancellation when world coordinates reach kilometres.
    TrafficContour va,vb;
    auto orient=[](auto& buffer,const MovingOutline& body){
        if(body.points.size()>buffer.size())throw std::length_error("Vehicle collision contour exceeds capacity");
        auto vertices=std::span<P>(buffer).first(body.points.size());
        for(size_t i=0;i<vertices.size();++i) {
            const P p=body.points[i];
            vertices[i]={body.cosYaw*p.x+body.sinYaw*p.z,-body.sinYaw*p.x+body.cosYaw*p.z};
        }
        return vertices;
    };
    if(a.points.size()<3 || b.points.size()<3)return {};
    const auto av=orient(va,a),bv=orient(vb,b);
    const P start=sub(a.start,b.start),travel=sub(sub(a.finish,b.finish),start);
    float entry=-std::numeric_limits<float>::max(),exit=1.f,depth=std::numeric_limits<float>::max();
    P normal{},initialNormal{};
    auto axisTest=[&](P axis) {
        const auto ap=project(av,axis),bp=project(bv,axis);
        const float delta=dot(start,axis),v=dot(travel,axis);
        const float left=ap.low+delta-bp.high,right=bp.low-(ap.high+delta);
        const float separating=std::max(left,right);
        if(-separating<depth) {
            depth=-separating;initialNormal=scale(axis,left>=right?1.f:-1.f);
        }
        if(std::abs(v)<1e-7f)return separating<=0.f;
        const float first=v>0?right/v:-left/v,last=v>0?-left/v:right/v;
        if(first>entry){entry=first;normal=scale(axis,v>0?-1.f:1.f);}
        exit=std::min(exit,last);
        return entry<=exit;
    };
    // These world axes reject distant pairs before visiting either polygon's edges.
    if(!axisTest({1,0}) || !axisTest({0,1}))return {};
    for(std::span<const P> polygon:{std::span<const P>(av),std::span<const P>(bv)}) {
        for(size_t i=0;i<polygon.size();++i) {
            const P edge=sub(polygon[(i+1)%polygon.size()],polygon[i]);
            const float length=std::hypot(edge.x,edge.z);
            if(length>1e-5f && !axisTest({edge.z/length,-edge.x/length}))return {};
        }
    }
    if(exit<0 || entry>1.f)return {};
    const float t=depth>=0?0.f:std::max(0.f,entry);
    if(depth>=0)normal=initialNormal;
    const P tangent{normal.z,-normal.x};
    const P ca=add(start,scale(travel,t));
    const auto amin=project(av,normal).low,bmax=project(bv,normal).high;
    const auto ae=supportEdge(av,normal,amin,tangent),be=supportEdge(bv,normal,bmax,tangent);
    const float offset=dot(ca,tangent);
    const float s=.5f*(std::max(ae.low+offset,be.low)+std::min(ae.high+offset,be.high));
    const float n=.5f*(amin+dot(ca,normal)+bmax);
    const P origin=add(b.start,scale(sub(b.finish,b.start),t));
    return {t,normal.x,normal.z,std::max(depth,0.f),add(origin,add(scale(normal,n),scale(tangent,s)))};
}
} // namespace fz
