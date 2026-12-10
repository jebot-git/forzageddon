#include "map_guidance.hpp"
#include "map_navigation.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <queue>

namespace fz {
namespace {
float length(RoadPoint a,RoadPoint b) { return std::hypot(a.x-b.x,a.z-b.z); }
RoadPoint mix(RoadPoint a,RoadPoint b,float t) { return {std::lerp(a.x,b.x,t),std::lerp(a.z,b.z,t)}; }
float project(RoadPoint p,RoadPoint a,RoadPoint b) {
    const float dx=b.x-a.x,dz=b.z-a.z;
    return std::clamp(((p.x-a.x)*dx+(p.z-a.z)*dz)/std::max(.0001f,dx*dx+dz*dz),0.f,1.f);
}
struct Edge { int a,b; };
struct Anchor { Edge edge; RoadPoint point; };
struct RoadGraph {
    std::vector<RoadPoint> nodes;
    std::vector<Edge> edges;
    std::vector<std::vector<std::pair<int,float>>> links;
    RoadGraph() {
        const auto segments=overviewRoads();
        std::vector<std::vector<float>> cuts(segments.size(),{0,1});
        size_t local=0;
        for (const auto& road:roads()) local+=road.points.size()-1;
        // The procedural district stores its streets as single spanning lines.
        // Cut them where they cross each other or meet the regional connector.
        for (size_t i=0;i<local;++i) for (size_t j=i+1;j<segments.size();++j) {
            const auto& a=segments[i]; const auto& b=segments[j];
            const float dx=a.b.x-a.a.x,dz=a.b.z-a.a.z,ex=b.b.x-b.a.x,ez=b.b.z-b.a.z;
            const float det=dx*ez-dz*ex;
            if (std::abs(det)>.001f) {
                const float ox=b.a.x-a.a.x,oz=b.a.z-a.a.z;
                const float t=(ox*ez-oz*ex)/det,u=(ox*dz-oz*dx)/det;
                if (t>=0 && t<=1 && u>=0 && u<=1) { cuts[i].push_back(t); cuts[j].push_back(u); }
            } else {
                for (RoadPoint p:{b.a,b.b}) {
                    float t=project(p,a.a,a.b);
                    if (length(mix(a.a,a.b,t),p)<.06f) cuts[i].push_back(t);
                }
                for (RoadPoint p:{a.a,a.b}) {
                    float t=project(p,b.a,b.b);
                    if (length(mix(b.a,b.b,t),p)<.06f) cuts[j].push_back(t);
                }
            }
        }
        std::map<std::pair<int,int>,int> indices;
        auto id=[&](RoadPoint p) {
            auto [it,inserted]=indices.try_emplace({int(std::lround(10*p.x)),int(std::lround(10*p.z))},int(nodes.size()));
            if (inserted) { nodes.push_back(p); links.emplace_back(); }
            return it->second;
        };
        for (size_t i=0;i<segments.size();++i) {
            auto& fractions=cuts[i];
            std::sort(fractions.begin(),fractions.end());
            int a=id(segments[i].a);
            for (float t:fractions) {
                int b=id(mix(segments[i].a,segments[i].b,t));
                if (a==b) continue;
                float dist=length(nodes[a],nodes[b]);
                edges.push_back({a,b}); links[a].push_back({b,dist}); links[b].push_back({a,dist});
                a=b;
            }
        }
    }
    Anchor snap(RoadPoint p) const {
        Anchor result{};
        float best=std::numeric_limits<float>::max();
        for (auto e:edges) {
            auto a=nodes[e.a],b=nodes[e.b];
            auto hit=mix(a,b,project(p,a,b));
            float dx=p.x-hit.x,dz=p.z-hit.z,d2=dx*dx+dz*dz;
            if (d2<best) { best=d2; result={e,hit}; }
        }
        return result;
    }
    std::vector<RoadPoint> path(RoadPoint from,RoadPoint to) const {
        if (edges.empty()) return {};
        const auto start=snap(from),finish=snap(to);
        if (start.edge.a==finish.edge.a && start.edge.b==finish.edge.b)
            return {from,start.point,finish.point,to};
        using Entry=std::pair<float,int>;
        std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> queue;
        std::vector<float> distance(nodes.size(),std::numeric_limits<float>::infinity());
        std::vector<int> next(nodes.size(),-1);
        for (int id:{finish.edge.a,finish.edge.b}) {
            distance[id]=length(nodes[id],finish.point);
            queue.emplace(distance[id],id);
        }
        while (!queue.empty()) {
            auto [cost,id]=queue.top(); queue.pop();
            if (cost!=distance[id]) continue;
            if (cost>std::max(distance[start.edge.a],distance[start.edge.b])) break;
            for (auto [neighbor,len]:links[id]) {
                if (cost+len>=distance[neighbor]) continue;
                distance[neighbor]=cost+len; next[neighbor]=id;
                queue.emplace(distance[neighbor],neighbor);
            }
        }
        const int a=start.edge.a,b=start.edge.b;
        int id=distance[a]+length(nodes[a],start.point)<distance[b]+length(nodes[b],start.point)?a:b;
        if (!std::isfinite(distance[id])) return {};
        std::vector<RoadPoint> points{from,start.point};
        for (;id>=0;id=next[id]) points.push_back(nodes[id]);
        points.push_back(finish.point); points.push_back(to);
        return points;
    }
};
}
RoadPoint MapGuidance::lookAhead(RoadPoint car,float metres) const {
    // Begin at the closest point on the upcoming road, even between guidance updates.
    if (path_.size()<2) return destination_?destination_->point:car;
    size_t index=0;
    float nearest=std::numeric_limits<float>::max(),searched=0;
    RoadPoint start=path_.front();
    for (size_t i=1;i<path_.size() && searched<45.f;++i) {
        auto a=path_[i-1],b=path_[i];
        auto projected=mix(a,b,project(car,a,b));
        float distance=length(projected,car);
        if (distance<nearest) { index=i; start=projected; nearest=distance; }
        searched+=length(a,b);
    }
    for (size_t i=index;i<path_.size();++i) {
        float gap=length(start,path_[i]);
        if (gap>metres) return mix(start,path_[i],metres/gap);
        metres-=gap; start=path_[i];
    }
    return path_.back();
}
void MapGuidance::update(RoadPoint car,const MapPin* destination) {
    if (destination_==destination && (!destination || length(lastPosition_,car)<18)) return;
    destination_=destination; lastPosition_=car; path_.clear(); metres_=0;
    if (!destination) return;
    static const RoadGraph graph;
    path_=graph.path(car,destination->point);
    for (size_t i=1;i<path_.size();++i) metres_+=length(path_[i-1],path_[i]);
}
}
