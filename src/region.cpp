#include "region.hpp"
#include "radio_region.hpp"
#include "materials.hpp"
#include "arms.hpp"
#include "region_props.hpp"
#include "regional_buildings.hpp"
#include "road_mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <queue>
#include <utility>

namespace fz {
namespace {
using iron::Vec3;
using iron::WorldMesh;
using paving::Polygon;
using P=paving::Point;
struct RawPoint {int x,z;};
struct RawRoad {unsigned offset,count; int halfCm,gravel; std::uint64_t osmWay;bool levelDeck{};};
struct RawEvent {const char* name; RegionEvent kind;unsigned offset,count,trimStart,trimFinish;};
struct RawVenue {const char* name; WorldBox bounds; RadioRegion station;};
struct RawScoreSite {const char* name; unsigned road,segment;};
struct RawPlace {const char* name;RawPoint point;unsigned road,segment;};
struct RawBuilding {RawPoint point;int width,depth,height,style;};
struct RawSeaGrid {int left,top,width,rows,offset;};
struct RawWaterFace {RawPoint a,b,c;};
struct RawWaterEdge {RawPoint a,b;};
struct RawStream {unsigned offset,count;int widthDm;};
#include "region_data.inc"

constexpr float oldEdge=252.f;
const WorldBox boundaries{demLeft,demBottom,demRight,demTop};
float roadWidth(const RawRoad& raw){
    // Leave room for a rally car's outside wheels and an oncoming car on lanes.
    float source=raw.halfCm*.01f;
    return source+(raw.gravel?.70f:source<4.f?.45f:.20f);
}
RoadPoint decode(RawPoint p) {return {p.x*.1f,p.z*.1f};}
int chunkAt(float metres) {return int(std::floor(metres/regionChunkSize));}
float distance(RoadPoint a,RoadPoint b){return std::hypot(b.x-a.x,b.z-a.z);}
float heading(RoadPoint a,RoadPoint b){return std::atan2(b.x-a.x,b.z-a.z);}
float lerp(float a,float b,float t){return a+(b-a)*t;}
bool hit(const WorldBox& a,const WorldBox& b){return a.minX<b.maxX&&b.minX<a.maxX&&a.minZ<b.maxZ&&b.minZ<a.maxZ;}
Vec3 rgb(unsigned c){return {((c>>16)&255)/255.f,((c>>8)&255)/255.f,(c&255)/255.f};}

float srtm(float x,float z) {
    constexpr int width=(demRight-demLeft)/demStep+1,rows=(demTop-demBottom)/demStep+1;
    float gx=std::clamp((x-demLeft)/demStep,0.f,float(width-1)),gz=std::clamp((z-demBottom)/demStep,0.f,float(rows-1));
    int ix=std::min(int(gx),width-2),iz=std::min(int(gz),rows-2);
    const auto* row=dem+iz*width+ix;
    return .25f*lerp(lerp(row[0],row[1],gx-ix),lerp(row[width],row[width+1],gx-ix),gz-iz);
}
bool hasVenueCover(float x,float z) {
    return std::any_of(std::begin(raceCoverAreas),std::end(raceCoverAreas),[&](const WorldBox& b) {
        return x>=b.minX && x<b.maxX && z>=b.minZ && z<b.maxZ;
    });
}
bool woods(float x,float z){
    if(x<demLeft||z<demBottom||x>=demRight||z>=demTop)return false;
    int bit=(int(z-demBottom)/32)*((demRight-demLeft)/32)+int(x-demLeft)/32;
    return (woodland[bit/8]&(1<<(bit%8)))!=0;
}
float seaCover(float x,float z) {
    for(const auto& g:raceSeaGrids) {
        const float u=(x-g.left)/16.f-.5f,v=(g.top-z)/16.f-.5f;
        if(u<0.f || v<0.f || u>=g.width-1 || v>=g.rows-1)continue;
        const int col=int(u),row=int(v);
        auto wet=[&](int i,int j){
            const int bit=j*g.width+i;
            return float((raceSeaBits[g.offset+bit/8]>>(bit%8))&1);
        };
        return lerp(lerp(wet(col,row),wet(col+1,row),u-col),
                    lerp(wet(col,row+1),wet(col+1,row+1),u-col),v-row);
    }
    return 0.f;
}
// A mixed coastal mask changes elevation between the road/river refinements.
// Both sides of a shared edge must subdivide wherever this 16 m field varies.
bool coastalTransition(float left,float bottom,float right,float top) {
    for(const auto& g:raceSeaGrids){
        if(right<g.left-16 || left>g.left+(g.width+1)*16 ||
           bottom>g.top+16 || top<g.top-(g.rows+1)*16)continue;
        int x0=int(std::floor((left-g.left)/16.f-.5f));
        int x1=int(std::floor((right-g.left)/16.f-.5f))+1;
        int z0=int(std::floor((g.top-top)/16.f-.5f));
        int z1=int(std::floor((g.top-bottom)/16.f-.5f))+1;
        bool dry=false,wet=false;
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
            int bit=z*g.width+x;
            const bool water=x>=0 && x<g.width && z>=0 && z<g.rows &&
                ((raceSeaBits[g.offset+bit/8]>>(bit%8))&1);
            if(water)wet=true;else dry=true;
            if(wet&&dry)return true;
        }
    }
    return false;
}
float vertexHeight(float x,float z) {
    const float h=srtm(x,z)-srtm(336.7f,140.f)+8.f;
    float ox=std::clamp(x,-oldEdge,oldEdge),oz=std::clamp(z,-oldEdge,oldEdge);
    float t=std::min(1.f,std::hypot(x-ox,z-oz)/265.f);
    if(t==1.f)return h;
    return lerp(groundHeight(ox,oz),h,t*t*(3-2*t));
}
std::vector<float> gridAxis(int low,int high) {
    std::vector<float> v;
    for(int q=low;q<=high;q+=32)v.push_back(float(q));
    // Include every original edge sample on the seam, as well as both cut lines.
    for(int q=-252;q<=252;q+=12)v.push_back(float(q));
    std::sort(v.begin(),v.end());v.erase(std::unique(v.begin(),v.end()),v.end());
    return v;
}
struct Relief {
    const std::vector<float> xs=gridAxis(demLeft,demRight),zs=gridAxis(demBottom,demTop);
    std::vector<float> heights;
    Relief(){
        heights.reserve(xs.size()*zs.size());
        for(float z:zs) for(float x:xs) heights.push_back(vertexHeight(x,z));
    }
    static size_t cell(const std::vector<float>& a,float v){
        auto it=std::upper_bound(a.begin(),a.end(),v);
        return size_t(std::clamp<std::ptrdiff_t>(it-a.begin()-1,0,a.size()-2));
    }
    float height(float x,float z) const {
        size_t i=cell(xs,x),j=cell(zs,z);
        float u=std::clamp((x-xs[i])/(xs[i+1]-xs[i]),0.f,1.f),v=std::clamp((z-zs[j])/(zs[j+1]-zs[j]),0.f,1.f);
        auto a=heights.data()+j*xs.size()+i;
        float b=a[xs.size()],c=a[xs.size()+1],d=a[1];
        // Bilinear relief is linear along every axis-aligned cut, so an
        // ungraded 32 m cell can meet eight 4 m road neighbours without gaps.
        return lerp(lerp(a[0],d,u),lerp(b,c,u),v);
    }
};
const Relief& relief(){static const Relief value;return value;}

// Grade the network as one connected structure. A maximum rise per metre is
// imposed in both directions. The mean of the cut and fill envelopes preserves
// the valley profile while limiting sustained grades, including at junctions.
std::vector<RoadPoint> gradeSamples(const std::vector<RoadPoint>& points){
    std::vector<RoadPoint> out{points.front()};
    for(size_t i=1;i<points.size();++i){
        auto a=points[i-1],b=points[i];
        int n=std::max(1,int(std::ceil(distance(a,b)/16.f)));
        for(int j=1;j<n;++j)out.push_back({lerp(a.x,b.x,float(j)/n),lerp(a.z,b.z,float(j)/n)});
        out.push_back(b);
    }
    return out;
}
std::vector<RoadPoint> roundedRoad(const std::vector<RoadPoint>& line){
    std::vector<RoadPoint> out{line.front()};
    for(size_t i=1;i+1<line.size();++i){
        auto a=line[i-1],b=line[i],c=line[i+1];
        float ab=distance(a,b),bc=distance(b,c);
        if(ab<1.f||bc<1.f){out.push_back(b);continue;}
        float ux=(b.x-a.x)/ab,uz=(b.z-a.z)/ab,vx=(c.x-b.x)/bc,vz=(c.z-b.z)/bc;
        if(ux*vx+uz*vz>.981f){out.push_back(b);continue;}
        float trim=std::min({3.4f,ab*.22f,bc*.22f});
        RoadPoint enter{b.x-ux*trim,b.z-uz*trim},leave{b.x+vx*trim,b.z+vz*trim};
        out.push_back(enter);
        out.push_back({.25f*(enter.x+2*b.x+leave.x),.25f*(enter.z+2*b.z+leave.z)});
        out.push_back(leave);
    }
    out.push_back(line.back());return out;
}
struct GradeSegment {unsigned a,b;float width;};
struct RoadGrades {
    static constexpr int step=32,columns=(demRight-demLeft)/step,rows=(demTop-demBottom)/step;
    struct Node {RoadPoint p;float y;};
    std::vector<Node> nodes;
    std::vector<float> earthwork=std::vector<float>((columns+1)*(rows+1));
    std::vector<GradeSegment> segments;
    std::vector<std::vector<unsigned>> index=std::vector<std::vector<unsigned>>(columns*rows);
    static int col(float x){return std::clamp(int((x-demLeft)/step),0,columns-1);}
    static int row(float z){return std::clamp(int((z-demBottom)/step),0,rows-1);}
    RoadGrades(){
        std::map<std::pair<int,int>,unsigned> lookup;
        std::vector<std::vector<std::pair<unsigned,float>>> links;
        auto node=[&](RoadPoint p){
            auto [it,inserted]=lookup.emplace(std::make_pair(std::lround(100*p.x),std::lround(100*p.z)),unsigned(nodes.size()));
            if(inserted){nodes.push_back({p,relief().height(p.x,p.z)});links.emplace_back();}
            return it->second;
        };
        auto add=[&](const std::vector<RoadPoint>& line,float w,bool gravel,bool level=false){
            auto samples=gradeSamples(roundedRoad(line));unsigned a=node(samples[0]);
            for(size_t j=1;j<samples.size();++j){
                unsigned b=node(samples[j]);auto p=nodes[a].p,q=nodes[b].p;
                float rise=level?0.f:distance(p,q)*(gravel?.205f:.125f);
                links[a].push_back({b,rise});links[b].push_back({a,rise});
                unsigned seg=unsigned(segments.size());segments.push_back({a,b,w});
                float margin=w+9.f;
                for(int z=row(std::min(p.z,q.z)-margin);z<=row(std::max(p.z,q.z)+margin);++z)
                    for(int x=col(std::min(p.x,q.x)-margin);x<=col(std::max(p.x,q.x)+margin);++x)
                        index[z*columns+x].push_back(seg);
                a=b;
            }
        };
        for(auto raw:mapRoads){
            std::vector<RoadPoint> line;for(unsigned i=0;i<raw.count;++i)line.push_back(decode(mapPoints[raw.offset+i]));
            add(line,roadWidth(raw),raw.gravel,raw.levelDeck);
        }
        add({{252,140},{278,140},{302,149},decode(connectorEnd)},5.5f,false);
        // A hairpin or two parallel village lanes can lie only a few metres
        // apart. Couple their earthworks laterally, keeping the existing road
        // topology separate. This avoids banks between overlapping verges.
        std::vector<RoadPoint> tangents(nodes.size());
        for(auto seg:segments){
            auto a=nodes[seg.a].p,b=nodes[seg.b].p;
            float len=distance(a,b);if(len<.01f)continue;
            RoadPoint axis{(b.x-a.x)/len,(b.z-a.z)/len};
            for(auto id:{seg.a,seg.b}){
                auto& v=tangents[id];float sign=v.x*axis.x+v.z*axis.z<0?-1.f:1.f;
                v.x+=sign*axis.x;v.z+=sign*axis.z;
            }
        }
        for(auto& v:tangents){float n=std::max(.01f,std::hypot(v.x,v.z));v.x/=n;v.z/=n;}
        std::map<std::pair<int,int>,std::vector<unsigned>> near;
        for(unsigned i=0;i<nodes.size();++i){
            auto p=nodes[i].p;int cx=int(std::floor(p.x/24)),cz=int(std::floor(p.z/24));
            for(int z=cz-1;z<=cz+1;++z)for(int x=cx-1;x<=cx+1;++x){
                auto it=near.find({x,z});if(it==near.end())continue;
                for(unsigned j:it->second){
                    auto q=nodes[j].p;float dx=q.x-p.x,dz=q.z-p.z;
                    if(dx*dx+dz*dz>24*24)continue;
                    float station=std::max(std::abs(dx*tangents[i].x+dz*tangents[i].z),std::abs(dx*tangents[j].x+dz*tangents[j].z));
                    float rise=.105f*station+.024f*std::hypot(dx,dz);
                    links[i].push_back({j,rise});links[j].push_back({i,rise});
                }
            }
            near[{cx,cz}].push_back(i);
        }
        auto envelope=[&](float sign){
            using Candidate=std::pair<float,unsigned>;
            std::priority_queue<Candidate,std::vector<Candidate>,std::greater<Candidate>> queue;
            std::vector<float> result;
            for(unsigned i=0;i<nodes.size();++i){result.push_back(sign*nodes[i].y);queue.push({result[i],i});}
            while(!queue.empty()){
                auto [y,i]=queue.top();queue.pop();
                if(y!=result[i])continue;
                for(auto [j,rise]:links[i])if(y+rise<result[j]){result[j]=y+rise;queue.push({result[j],j});}
            }
            return result;
        };
        auto cuts=envelope(1),fills=envelope(-1);
        for(size_t i=0;i<nodes.size();++i)nodes[i].y=.5f*(cuts[i]-fills[i]);
        // A wide, continuous cut/fill field moves the surrounding hillside
        // toward the road datum before the narrow shoulder is levelled. This
        // keeps a heaped 8 m embankment from forming at the old 7 m transition.
        std::vector<float> weights(earthwork.size());
        for(const auto& n:nodes){
            float delta=n.y-relief().height(n.p.x,n.p.z);
            float reach=std::clamp(35.f+4.f*std::abs(delta),35.f,108.f);
            int i0=col(n.p.x-reach),i1=std::min(columns,col(n.p.x+reach)+1);
            int j0=row(n.p.z-reach),j1=std::min(rows,row(n.p.z+reach)+1);
            for(int j=j0;j<=j1;++j)for(int i=i0;i<=i1;++i){
                float x=demLeft+i*step-n.p.x,z=demBottom+j*step-n.p.z;
                float t=std::max(0.f,1.f-(x*x+z*z)/(reach*reach));
                float kernel=t*t*t;
                size_t id=size_t(j)*(columns+1)+i;
                earthwork[id]+=delta*kernel;weights[id]+=kernel;
            }
        }
        for(int j=0;j<=rows;++j)for(int i=0;i<=columns;++i){
            float outer=float(std::max(std::abs(demLeft+i*step),std::abs(demBottom+j*step)));
            float apron=std::clamp((outer-288.f)/160.f,0.f,1.f);
            size_t id=j*(columns+1)+i;
            earthwork[id]*=apron*apron*(3-2*apron)/(weights[id]+.65f);
        }
    }
    float surrounding(float x,float z)const{
        int i=col(x),j=row(z);
        float u=std::clamp((x-demLeft)/step-i,0.f,1.f),v=std::clamp((z-demBottom)/step-j,0.f,1.f);
        auto p=earthwork.data()+j*(columns+1)+i;
        return lerp(lerp(p[0],p[1],u),lerp(p[columns+1],p[columns+2],u),v);
    }
    bool affects(float l,float b,float r,float t)const{
        float x=(l+r)*.5f,z=(b+t)*.5f,reach=std::hypot(r-l,t-b)*.5f+9.1f;
        for(int j=row(b);j<=row(t);++j)for(int i=col(l);i<=col(r);++i)
            for(unsigned id:index[j*columns+i]){
                auto seg=segments[id];auto a=nodes[seg.a].p,q=nodes[seg.b].p;
                float dx=q.x-a.x,dz=q.z-a.z;
                float u=std::clamp(((x-a.x)*dx+(z-a.z)*dz)/std::max(.0001f,dx*dx+dz*dz),0.f,1.f);
                float ex=x-a.x-u*dx,ez=z-a.z-u*dz;
                if(ex*ex+ez*ez<(reach+seg.width)*(reach+seg.width))return true;
            }
        return false;
    }
    float height(float x,float z,float* roadCover=nullptr)const{
        if(roadCover)*roadCover=0;
        float terrain=relief().height(x,z);
        float seam=std::max(std::abs(x),std::abs(z))-oldEdge;
        if(seam<=0)return terrain;
        terrain+=surrounding(x,z);
        float sum=0,weights=0,coverage=0;
        for(auto id:index[row(z)*columns+col(x)]){
            auto seg=segments[id];auto a=nodes[seg.a],b=nodes[seg.b];
            float dx=b.p.x-a.p.x,dz=b.p.z-a.p.z;
            float sq=dx*dx+dz*dz;
            if(sq<.0001f)continue;
            float projection=((x-a.p.x)*dx+(z-a.p.z)*dz)/sq;
            float t=std::clamp(projection,0.f,1.f);
            float d=std::hypot(x-a.p.x-t*dx,z-a.p.z-t*dz);
            if(d>=seg.width+9)continue;
            float blend=std::clamp((seg.width+9-d)/7,0.f,1.f);
            coverage=std::max(coverage,blend*blend*(3-2*blend));
            float weight=std::max(0.f,1.f-d/(seg.width+9));
            weight=weight*weight*weight*weight;
            sum+=weight*lerp(a.y,b.y,std::clamp(projection,-.15f,1.15f));weights+=weight;
        }
        if(roadCover)*roadCover=coverage;
        if(weights<=1.e-10f)return terrain;
        return lerp(terrain,sum/weights,coverage*std::min(1.f,seam/24));
    }
};
const RoadGrades& grades(){static const RoadGrades value;return value;}

float channelWidth(const RawStream& w){return w.widthDm>10?8.2f:1.55f;}
float channelScale(RoadPoint p){
    return 1.f+.13f*std::sin(p.x*.028f+p.z*.013f)+.065f*std::cos(p.z*.075f-p.x*.033f);
}
float shingleWidth(RoadPoint p,float side){
    return 1.15f+.73f*std::sin(p.x*.047f+p.z*.051f+side*2.15f);
}
std::vector<RoadPoint> streamLine(RawStream stream){
    std::vector<RoadPoint> points;
    for(unsigned i=0;i<stream.count;++i)points.push_back(decode(waterPoints[stream.offset+i]));
    std::vector<RoadPoint> line{points.front()};
    for(size_t i=1;i+1<points.size();++i){
        auto a=points[i-1],b=points[i],c=points[i+1];
        float ab=distance(a,b),bc=distance(b,c);
        if(ab<.15f||bc<.15f)continue;
        float trim=std::min({stream.widthDm>10?17.f:5.f,ab*.37f,bc*.37f});
        RoadPoint enter{lerp(b.x,a.x,trim/ab),lerp(b.z,a.z,trim/ab)},leave{lerp(b.x,c.x,trim/bc),lerp(b.z,c.z,trim/bc)};
        for(int k=0;k<=4;++k){
            float v=k*.25f,u=1-v;
            line.push_back({u*u*enter.x+2*u*v*b.x+v*v*leave.x,u*u*enter.z+2*u*v*b.z+v*v*leave.z});
        }
    }
    line.push_back(points.back());return line;
}
struct HydroSample {
    float surface{},bank{};
};
struct Hydrology {
    static constexpr int step=64,columns=(demRight-demLeft)/step,rows=(demTop-demBottom)/step;
    struct Reach {RoadPoint a,b;float width,yA,yB,invLength;};
    std::vector<Reach> reaches;
    std::vector<std::vector<unsigned>> index=std::vector<std::vector<unsigned>>(columns*rows);
    static int col(float x){return std::clamp(int((x-demLeft)/step),0,columns-1);}
    static int row(float z){return std::clamp(int((z-demBottom)/step),0,rows-1);}
    Hydrology(){
        for(auto w:mapStreams){
            if(w.count<2)continue;
            auto pts=gradeSamples(streamLine(w));
            float width=channelWidth(w),bankWidth=width*1.2f+7;
            std::vector<float> y(pts.size());
            for(size_t n=0;n<pts.size();++n){
                auto a=pts[n?n-1:0],b=pts[std::min(n+1,pts.size()-1)];
                float len=std::max(.01f,distance(a,b));float nx=(b.z-a.z)/len,nz=(a.x-b.x)/len;
                // The lower bank is a more stable valley-floor estimate than a
                // single hillside DEM return. Fine streams retain downhill fall.
                auto p=pts[n];
                float center=grades().height(p.x,p.z);
                y[n]=std::min({center,grades().height(p.x+nx*width,p.z+nz*width),
                                     grades().height(p.x-nx*width,p.z-nz*width)})-.16f;
            }
            auto elevation=y;
            for(size_t n=1;n+1<y.size();++n)y[n]=.22f*elevation[n-1]+.56f*elevation[n]+.22f*elevation[n+1];
            // OSM waterway vertices are ordered downstream. Pool uphill DEM
            // noise into level reaches, keeping the current direction stable.
            struct Pool {float sum;size_t count;};
            std::vector<Pool> pools;
            for(float level:y){
                pools.push_back({level,1});
                while(pools.size()>1){
                    auto& left=pools[pools.size()-2];const auto right=pools.back();
                    if(left.sum/left.count>=right.sum/right.count)break;
                    left.sum+=right.sum;left.count+=right.count;pools.pop_back();
                }
            }
            size_t k=0;
            for(auto pool:pools)for(size_t n=0;n<pool.count;++n)y[k++]=pool.sum/pool.count;
            for(size_t i=1;i<pts.size();++i){
                auto a=pts[i-1],b=pts[i];float len=distance(a,b);if(len<.1f)continue;
                auto id=unsigned(reaches.size());
                reaches.push_back({a,b,width,y[i-1],y[i],1.f/len});
                for(int j=row(std::min(a.z,b.z)-bankWidth);j<=row(std::max(a.z,b.z)+bankWidth);++j)
                    for(int k=col(std::min(a.x,b.x)-bankWidth);k<=col(std::max(a.x,b.x)+bankWidth);++k)
                        index[j*columns+k].push_back(id);
            }
        }
    }
    HydroSample sample(float x,float z)const{
        HydroSample out; float scores=0,levels=0;
        for(auto id:index[row(z)*columns+col(x)]){
            auto& seg=reaches[id];float dx=(seg.b.x-seg.a.x)*seg.invLength,dz=(seg.b.z-seg.a.z)*seg.invLength;
            float t=std::clamp(((x-seg.a.x)*dx+(z-seg.a.z)*dz)*seg.invLength,0.f,1.f);
            float d=std::hypot(x-lerp(seg.a.x,seg.b.x,t),z-lerp(seg.a.z,seg.b.z,t));
            float width=seg.width*channelScale({lerp(seg.a.x,seg.b.x,t),lerp(seg.a.z,seg.b.z,t)});
            float falloff=std::clamp((width+7.f-d)/7.f,0.f,1.f);
            if(falloff<=0)continue;
            float w=std::max(.001f,1.f-d/(width+7.f));w=w*w*w;
            levels+=w*lerp(seg.yA,seg.yB,t);scores+=w;
            out.bank=std::max(out.bank,falloff*falloff*(3-2*falloff));

        }
        if(scores>0)out.surface=levels/scores;
        return out;
    }
    bool affects(float l,float b,float r,float t)const{
        const float cx=(l+r)*.5f,cz=(b+t)*.5f,rad=.5f*std::hypot(r-l,t-b);
        for(int j=row(b);j<=row(t);++j)for(int k=col(l);k<=col(r);++k)for(auto id:index[j*columns+k]){
            auto& q=reaches[id];float dx=q.b.x-q.a.x,dz=q.b.z-q.a.z;
            float f=std::clamp(((cx-q.a.x)*dx+(cz-q.a.z)*dz)*q.invLength*q.invLength,0.f,1.f);
            if(std::hypot(cx-q.a.x-dx*f,cz-q.a.z-dz*f)<=q.width*1.2f+7.f+rad)return true;
        }
        return false;
    }
};
const Hydrology& hydro(){static const Hydrology h;return h;}
// The inner floodplain has a common road and building grade. Sample that
// continuous sheet directly to avoid thousands of redundant 4 m terrain faces.
constexpr WorldBox cityBed{8704,-768,10624,1248};
bool cityBlock(float x,float z){
    if(x<cityLeft || z<cityBottom || x>=cityLeft+32*cityCols || z>=cityBottom+32*cityRows)return false;
    const int bit=(int(z-cityBottom)/32)*cityCols+int(x-cityLeft)/32;
    return (cityBlocks[bit/8]>>(bit%8))&1;
}
float landOrWater(float x,float z){
    if(cityBed.contains(x,z))return relief().height(x,z);
    float cover=0,y=grades().height(x,z,&cover);
    if(cover>=.9999f||std::max(std::abs(x),std::abs(z))<=oldEdge)return y;
    const float sea=seaCover(x,z);
    if(sea>0.f){
        static const float seaLevel=8.f-srtm(336.7f,140.f);
        return lerp(y,seaLevel,sea*(1-cover));
    }
    auto h=hydro().sample(x,z);
    return lerp(y,h.surface,h.bank*(1-cover));
}
bool detailed(float l,float b,float r,float t){
    if(cityBed.contains(l,b) && cityBed.contains(r,t))return false;
    return grades().affects(l,b,r,t)||hydro().affects(l,b,r,t)||coastalTransition(l,b,r,t);}

enum class Layer { Paint,Asphalt,Sidewalk,Rut,Gravel,Shoulder,Water,Shore,StandingWater };
struct Patch {Polygon points;paving::Bounds bounds;Layer kind;RoadPoint axis,origin;float station;int channel;};
struct Prop {float x,z,yaw;bool tent;};
struct Tree {float x,z,height,radius;};
struct BankFeature {float x,z,r,spin;bool reeds;};
struct BridgeEdge {RoadPoint a,b;bool timber;};
struct ShoreEdge {RoadPoint a,b;};
struct Chunk {bool hasWater{};std::vector<ShoreEdge> shoreEdges;std::vector<BankFeature> bank;std::vector<BridgeEdge> bridgeEdges;std::vector<Tree> trees;std::vector<Gate> lamps;std::vector<size_t> patches;std::vector<RegionBuilding> buildings;std::vector<WorldBox> colliders;std::vector<Prop> props;};

template<class F> void visitChunks(float xmin,float zmin,float xmax,float zmax,F f) {
    for(int z=chunkAt(zmin);z<=chunkAt(zmax);++z)for(int x=chunkAt(xmin);x<=chunkAt(xmax);++x)f(x,z);
}
bool in(const Patch& p,float x,float z) {
    return paving::contains(p.points,p.bounds,{x,z});
}
P offset(RoadPoint a,float nx,float nz,float w){return {a.x+nx*w,a.z+nz*w};}

// A bend is drawn as a mitered ribbon. Its two bank edges also define the
// physical cross section, including wedges outside a centreline capsule.
struct RiverSection {
    P leftA,leftB,rightA,rightB;
    float maxDepth;
};
double edgeDistance(P point,P a,P b) {
    double dx=b.x-a.x,dz=b.z-a.z;
    double t=std::clamp(((point.x-a.x)*dx+(point.z-a.z)*dz)/std::max(1.e-12,dx*dx+dz*dz),0.,1.);
    return std::hypot(point.x-a.x-t*dx,point.z-a.z-t*dz);
}

struct Region {
    std::vector<Road> roads;
    std::vector<RegionRoute> routes;
    std::vector<RegionScoreSite> scoreSites;
    std::vector<RegionGarage> garages{{"Cinder Vale Foundry",{-3,-11,0}}};
    std::vector<RegionSettlement> settlements;
    std::vector<Patch> patches;
    std::vector<RiverSection> channels;
    std::map<std::pair<int,int>,Chunk> chunks;

    void patch(Polygon p,Layer kind,RoadPoint axis={},RoadPoint origin={},float station=0,int channel=-1) {
        if(p.size()==4)p=paving::hull(std::move(p));
        if(!paving::hasArea(p))return;
        auto bounds=paving::bounds(p);size_t index=patches.size();
        patches.push_back({std::move(p),bounds,kind,axis,origin,station,channel});
        visitChunks(float(bounds.left),float(bounds.bottom),float(bounds.right),float(bounds.top),
                    [&](int x,int z){
                        auto& c=chunks[{x,z}];
                        c.patches.push_back(index);
                        if(kind==Layer::Water || kind==Layer::StandingWater)c.hasWater=true;
                    });
    }
    void disc(RoadPoint p,float w,Layer kind,RoadPoint axis={}) {
        Polygon q;
        for(int i=0;i<10;++i){double a=i*6.283185307179586/10;q.push_back({p.x+w*std::cos(a),p.z+w*std::sin(a)});}
        patch(std::move(q),kind,axis,p);
    }
    void run(const std::vector<RoadPoint>& points,float width,Layer kind,bool line,float lateral=0) {
        std::vector<RoadPoint> normals;
        for(size_t j=1;j<points.size();++j){
            auto a=points[j-1],b=points[j];float length=std::max(.01f,distance(a,b));
            normals.push_back({(b.z-a.z)/length,(a.x-b.x)/length});
        }
        auto corner=[&](size_t i,float w){
            auto a=normals[i?i-1:0],b=normals[std::min(i,normals.size()-1)];
            float scale=1.f/std::max(.62f,1.f+a.x*b.x+a.z*b.z);
            if(kind==Layer::Water||kind==Layer::Shore){
                float side=w<0?-1.f:1.f;
                w*=channelScale(points[i]);
                if(kind==Layer::Shore)w+=side*shingleWidth(points[i],side)*(width>4.f?1.f:.35f);
            }
            return offset(points[i],a.x+b.x,a.z+b.z,w*scale);
        };
        float travelled=0;
        for(size_t i=0;i<normals.size();++i) {
            Polygon quad{corner(i,lateral-width),corner(i,lateral+width),corner(i+1,lateral+width),corner(i+1,lateral-width)};
            int channel=-1;
            if(kind==Layer::Water) {
                channel=int(channels.size());
                channels.push_back({quad[0],quad[3],quad[1],quad[2],width>4.f?2.45f:.50f});
            }
            if(!line)patch(std::move(quad),kind,{-normals[i].z,normals[i].x},points[i],travelled,channel);
            auto a=points[i],b=points[i+1];float length=distance(a,b);
            if(line&&length>7) {
                auto p=[&](float t,float side){return offset({lerp(a.x,b.x,t/length),lerp(a.z,b.z,t/length)},normals[i].x,normals[i].z,side);};
                // Leave the intersection clear at the ends of each OSM graph link.
                float begin=i==0?width+1.f:0.f,end=i+2==points.size()?length-width-1.f:length;
                for(float s=std::ceil((travelled+begin)/22.f)*22.f-travelled;s+4<end;s+=22.f)
                    patch({p(s,-.105f),p(s,.105f),p(s+4,.105f),p(s+4,-.105f)},Layer::Paint);
            }
            travelled+=length;
        }
    }
    void addRoad(Road road,bool city=false) {
        road.hasSidewalk=city;
        auto layer=road.surface==Surface::Asphalt?Layer::Asphalt:Layer::Gravel;
        // The narrow edge variation is a second area class. The visible mesh
        // partitions both into the DEM triangles, so junctions have one owner.
        auto line=roundedRoad(road.points);
        auto samples=gradeSamples(line);

        if(city)run(line,road.halfWidth+2.6f,Layer::Sidewalk,false);
        else run(samples,road.halfWidth+(layer==Layer::Asphalt?.30f:.50f),Layer::Shoulder,false);
        run(samples,road.halfWidth,layer,false);
        if(layer==Layer::Gravel)for(float side:{-.96f,.96f})run(samples,.35f,Layer::Rut,false,side);
        if(road.halfWidth>=3.55f&&layer==Layer::Asphalt)run(line,road.halfWidth,Layer::Paint,true);
        for(auto p:{road.points.front(),road.points.back()}) {
            if(p.x==oldEdge&&p.z==140.f)continue;
            if(city)disc(p,road.halfWidth+2.6f,Layer::Sidewalk);
            else disc(p,road.halfWidth+(layer==Layer::Asphalt?.30f:.50f),Layer::Shoulder);
            disc(p,road.halfWidth,layer);
        }
        roads.push_back(std::move(road));
    }
    const Chunk& chunk(int x,int z) const {
        auto it=chunks.find({x,z});static const Chunk empty;
        return it==chunks.end()?empty:it->second;
    }
    const Patch* topPatch(float x,float z) const {
        for(auto id:chunk(chunkAt(x),chunkAt(z)).patches)
            if(in(patches[id],x,z)) return &patches[id];
        return nullptr;
    }
    Surface surface(float x,float z) const {
        const auto* p=topPatch(x,z);
        if(!p) return cityBlock(x,z)?Surface::Asphalt:Surface::Grass;
        if(p->kind<=Layer::Sidewalk) return Surface::Asphalt;
        if(p->kind<=Layer::Shoulder || p->kind==Layer::Shore) return Surface::Gravel;
        return Surface::Grass;
    }
    struct ChannelProfile {float depth,speed;};
    ChannelProfile riverProfile(const Patch& patch,float x,float z) const {
        float fraction,maxDepth;
        if(patch.channel>=0) {
            const auto& section=channels[patch.channel];
            const auto left=edgeDistance({x,z},section.leftA,section.leftB);
            const auto right=edgeDistance({x,z},section.rightA,section.rightB);
            fraction=float(2*std::min(left,right)/std::max(1.e-12,left+right));
            maxDepth=section.maxDepth;
        } else {
            // At the round end of a waterway, the water shoals towards its rim.
            const float radius=std::hypot(patch.points.front().x-patch.origin.x,patch.points.front().z-patch.origin.z);
            double shore=radius;
            for(size_t i=0;i<patch.points.size();++i)
                shore=std::min(shore,edgeDistance({x,z},patch.points[i],patch.points[(i+1)%patch.points.size()]));
            fraction=float(shore)/radius;
            maxDepth=radius>4.f?2.45f:.50f;
        }
        const float speed=maxDepth>1.f?.95f:.54f;
        return {maxDepth*fraction*(2-fraction),speed};
    }
    void solid(WorldBox b) {
        visitChunks(b.minX,b.minZ,b.maxX,b.maxZ,[&](int cx,int cz){chunks[{cx,cz}].colliders.push_back(b);});
    }
    bool clear(WorldBox b) const {
        bool ok=true;
        visitChunks(b.minX,b.minZ,b.maxX,b.maxZ,[&](int cx,int cz){
            for(auto& other:chunk(cx,cz).colliders) if(hit(other,b))ok=false;
            for(auto id:chunk(cx,cz).patches){
                const auto& p=patches[id];
                if(p.kind==Layer::Paint || p.kind==Layer::Sidewalk)continue;
                if(!paving::overlaps(p.bounds,{b.minX,b.maxX,b.minZ,b.maxZ}))continue;
                Polygon rect=paving::rectangle(b.minX,b.minZ,b.maxX,b.maxZ);
                std::vector<Polygon> off;
                if(!paving::partition(rect,p.points,off).empty()){ok=false;break;}
            }
        });
        return ok;
    }
    void bridge(const Road& road){
        // The extracted way starts and ends at the surveyed abutments.
        // Leave the entire shoulder clear and keep the vehicle barrier outside.
        for(size_t i=1;i<road.points.size();++i){
            auto a=road.points[i-1],b=road.points[i];float len=distance(a,b);
            if(len<1.f)continue;
            float dx=(b.x-a.x)/len,dz=(b.z-a.z)/len;
            for(float side:{-1.f,1.f}){
                float shift=side*(road.halfWidth+.68f);
                RoadPoint p{a.x+shift*dz,a.z-shift*dx},q{b.x+shift*dz,b.z-shift*dx};
                // Short connected solid sections follow the geometry even on a diagonal.
                const float ya=regionHeight(p.x,p.z),yb=regionHeight(q.x,q.z);
                int count=int(std::ceil(len));
                for(int n=0;n<count;++n){
                    float t=(n+.5f)/count,x=lerp(p.x,q.x,t),z=lerp(p.z,q.z,t);
                    float hx=.16f+std::abs(dx)*len/(2*count),hz=.16f+std::abs(dz)*len/(2*count);
                    solid({x-hx,z-hz,x+hx,z+hz,lerp(ya,yb,t)+.81f});
                }
                chunks[{chunkAt(.5f*(p.x+q.x)),chunkAt(.5f*(p.z+q.z))}].bridgeEdges.push_back({p,q,road.surface==Surface::Gravel});
            }
        }
    }
    void roadside(Gate at,bool tent) {
        const float radius=tent?5.8f:.85f;
        for(float distance:{10.f,14.f,19.f,24.f,30.f})for(float sign:{1.f,-1.f})for(float advance:{0.f,7.f,-7.f}) {
            float x=at.x+std::cos(at.yaw)*distance*sign+std::sin(at.yaw)*advance;
            float z=at.z-std::sin(at.yaw)*distance*sign+std::cos(at.yaw)*advance;
            if(!clear({x-radius,z-radius,x+radius,z+radius}))continue;
            chunks[{chunkAt(x),chunkAt(z)}].props.push_back({x,z,at.yaw,tent});
            if(tent){
                for(float a:{-3.65f,3.65f})for(float b:{-3.65f,3.65f}){
                    float px=x+a*std::cos(at.yaw)+b*std::sin(at.yaw),pz=z-a*std::sin(at.yaw)+b*std::cos(at.yaw);
                    solid({px-.12f,pz-.12f,px+.12f,pz+.12f});
                }
            }else solid({x-.14f,z-.14f,x+.14f,z+.14f});
            return;
        }
    }
    static void trimCourseStart(std::vector<RoadPoint>& path,float metres) {
        if (metres<=0) return;
        size_t next=1;
        float length=distance(path[0],path[1]);
        while (metres>=length) {
            metres-=length;
            ++next;
            length=distance(path[next-1],path[next]);
        }
        const float fraction=metres/length;
        auto& start=path[next-1];
        const auto end=path[next];
        start={lerp(start.x,end.x,fraction),lerp(start.z,end.z,fraction)};
        path.erase(path.begin(),path.begin()+next-1);
    }
    void events() {
        auto addEvent=[&](const RawEvent& r){
            RegionRoute out{r.name,r.kind,{},{},{},0};
            for(unsigned k=0;k<r.count;++k){
                int edge=eventLinks[r.offset+k];auto& ps=roads[size_t(std::abs(edge)-1)].points;
                for(size_t j=out.path.empty()?0:1;j<ps.size();++j)out.path.push_back(ps[edge<0?ps.size()-1-j:j]);
            }
            if(r.kind==RegionEvent::Urban || r.kind==RegionEvent::Drift){
                // Place each starting grid on its longest straight, with room for a pack.
                size_t straight=0;
                for(size_t j=1;j+1<out.path.size();++j)
                    if(distance(out.path[j],out.path[j+1])>distance(out.path[straight],out.path[straight+1]))straight=j;
                const auto a=out.path[straight],b=out.path[straight+1];
                const RoadPoint grid{(a.x+b.x)*.5f,(a.z+b.z)*.5f};
                out.path.pop_back();
                std::rotate(out.path.begin(),out.path.begin()+straight+1,out.path.end());
                out.path.insert(out.path.begin(),grid);
                out.path.push_back(grid);
            }
            trimCourseStart(out.path,float(r.trimStart));
            if (r.trimFinish) {
                std::reverse(out.path.begin(),out.path.end());
                trimCourseStart(out.path,float(r.trimFinish));
                std::reverse(out.path.begin(),out.path.end());
            }
            out.start={out.path[0].x,out.path[0].z,heading(out.path[0],out.path[1])};
            float next=155;
            for(size_t i=1;i<out.path.size();++i){
                auto a=out.path[i-1],b=out.path[i];float len=distance(a,b);
                while(r.kind!=RegionEvent::Drag && next<out.length+len){
                    float f=(next-out.length)/len;
                    if(f>=0)out.gates.push_back({lerp(a.x,b.x,f),lerp(a.z,b.z,f),heading(a,b)});
                    next+=155;
                }
                out.length+=len;
            }
            auto b=out.path.back();
            if(!out.gates.empty()&&std::hypot(b.x-out.gates.back().x,b.z-out.gates.back().z)<45)out.gates.pop_back();
            out.gates.push_back({b.x,b.z,heading(out.path[out.path.size()-2],b)});
            roadside(out.start,false);routes.push_back(std::move(out));
        };
        for(auto r:mapEvents)addEvent(r);
        const auto& ramp=stuntRamp();
        const float stage=ramp.z-57.f,finish=ramp.z+ramp.length+58.f;
        routes.push_back({"Foundry Ramp Trial",RegionEvent::Stunt,{ramp.x,stage,0},{{ramp.x,finish,0}},
            {{ramp.x,stage},{ramp.x,finish}},finish-stage});
        for(auto r:cityEvents)addEvent(r);
        for (auto raw:mapScoreSites) {
            const auto& road=roads[raw.road];
            const auto a=road.points[raw.segment],b=road.points[raw.segment+1];
            Gate start{(a.x+b.x)*.5f,(a.z+b.z)*.5f,heading(a,b)};
            scoreSites.push_back({raw.name,start});
            roadside(start,false);
        }
    }
    void riverMargins(){
        unsigned seed=57791;
        auto random=[&](){seed=1664525u*seed+1013904223u;return (seed>>8)/16777216.f;};
        for(auto raw:mapStreams){
            auto line=streamLine(raw);float width=channelWidth(raw),next=3+random()*11;
            for(size_t i=1;i<line.size();++i){
                auto a=line[i-1],b=line[i];float len=distance(a,b);
                while(next<len){
                    float t=next/len,side=random()<.5f?-1.f:1.f;bool reeds=random()<.56f;
                    RoadPoint p{lerp(a.x,b.x,t),lerp(a.z,b.z,t)};
                    float off=side*(width*channelScale(p)+(reeds?.8f:lerp(-.85f,.65f,random())));
                    p.x+=off*(b.z-a.z)/len;p.z-=off*(b.x-a.x)/len;
                    const auto* finish=topPatch(p.x,p.z);
                    if((!finish || finish->kind>Layer::Shoulder)&&std::max(std::abs(p.x),std::abs(p.z))>oldEdge+2){
                        float radius=(reeds?.48f:.28f)+.53f*random();
                        chunks[{chunkAt(p.x),chunkAt(p.z)}].bank.push_back({p.x,p.z,radius,6.28318f*random(),reeds});
                        if(!reeds&&radius>.62f)solid({p.x-radius*.51f,p.z-radius*.45f,p.x+radius*.51f,p.z+radius*.45f});
                    }
                    next+=(width>4?5.f:19.f)+random()*(width>4?10.f:25.f);
                }
                next-=len;
            }
        }
    }
    void forest() {
        // Extend planted stands along the forest tracks. Keep farmland and town
        // streets open, and reserve the carriageway, banks and service canopies.
        struct TrackEdge { RoadPoint a,b; };
        std::map<std::pair<int,int>,std::vector<TrackEdge>> trackEdges;
        for (const auto& road:roads) if (road.surface==Surface::Gravel) {
            for (size_t i=1;i<road.points.size();++i) {
                auto a=road.points[i-1],b=road.points[i];
                visitChunks(std::min(a.x,b.x)-70,std::min(a.z,b.z)-70,std::max(a.x,b.x)+70,std::max(a.z,b.z)+70,
                    [&](int cx,int cz){trackEdges[{cx,cz}].push_back({a,b});});
            }
        }
        constexpr int perSide=14;
        for (int z=demBottom;z<demTop;z+=regionChunkSize) for (int x=demLeft;x<demRight;x+=regionChunkSize) {
            unsigned seed=unsigned(x)*1376312589u+unsigned(z)*197753u+617u;
            auto random=[&](){seed=1664525u*seed+1013904223u;return (seed>>8)/16777216.f;};
            const auto group=trackEdges.find({chunkAt(x),chunkAt(z)});
            for (int n=0;n<perSide*perSide;++n) {
                float px=x+(n%perSide+random())*(256.f/perSide),pz=z+(n/perSide+random())*(256.f/perSide);
                if (std::abs(px)<oldEdge+12 && std::abs(pz)<oldEdge+12) continue;
                if(cityBlock(px,pz))continue;
                const bool mapped=hasVenueCover(px,pz);
                float coverage=woods(px,pz)?.90f:(mapped?0.f:.019f);
                if(mapped && coverage==0.f) continue;
                if (group!=trackEdges.end() && coverage<.1f) {
                    const float band=42.f+22.f*std::sin(px*.018f+pz*.011f);
                    for (auto [a,b]:group->second) {
                        float dx=b.x-a.x,dz=b.z-a.z;
                        float t=std::clamp(((px-a.x)*dx+(pz-a.z)*dz)/std::max(.01f,dx*dx+dz*dz),0.f,1.f);
                        float ox=px-(a.x+t*dx),oz=pz-(a.z+t*dz);
                        if (ox*ox+oz*oz<band*band) {coverage=.71f;break;}
                    }
                }
                if (random()>coverage) continue;
                float h=8.f+random()*11.f,r=h*(.23f+.10f*random());
                if (!clear({px-r-1,pz-r-1,px+r+1,pz+r+1})) continue;
                chunks[{chunkAt(px),chunkAt(pz)}].trees.push_back({px,pz,h,r});
                solid({px-.22f,pz-.22f,px+.22f,pz+.22f});
            }
        }
    }
    Region() {
        for(auto raw:mapRoads){
            Road r{{},raw.gravel?Surface::Gravel:Surface::Asphalt,roadWidth(raw)};
            for(unsigned j=0;j<raw.count;++j)r.points.push_back(decode(mapPoints[raw.offset+j]));
            if(std::binary_search(std::begin(bridgeWays),std::end(bridgeWays),raw.osmWay) ||
               std::binary_search(std::begin(mappedDeckRoads),std::end(mappedDeckRoads),roads.size()))bridge(r);
            addRoad(std::move(r),roads.size()>=firstCityRoad && roads.size()<endCityRoad);
        }
        addRoad({{{252,140},{278,140},{302,149},decode(connectorEnd)},Surface::Asphalt,5.5f});
        for(auto w:mapStreams){
            auto pts=streamLine(w);float width=channelWidth(w);
            run(pts,width,Layer::Shore,false);run(pts,width,Layer::Water,false);
            for(size_t endpoint:{size_t(0),pts.size()-1}){
                const auto p=pts[endpoint];
                const size_t j=endpoint?endpoint:1;
                const auto a=pts[j-1],b=pts[j];
                const float length=std::max(.01f,distance(a,b));
                const float w=width*channelScale(p);
                disc(p,w+.5f,Layer::Shore);
                disc(p,w,Layer::Water,{(b.x-a.x)/length,(b.z-a.z)/length});
            }
        }
        for(const auto& face:raceWaterFaces) {
            Polygon tri;
            for(auto raw:{face.a,face.b,face.c}) {
                const auto p=decode(raw);
                tri.push_back({p.x,p.z});
            }
            patch(std::move(tri),Layer::StandingWater);
        }
        for(const auto& edge:raceShoreEdges) {
            const auto a=decode(edge.a),b=decode(edge.b);
            visitChunks(std::min(a.x,b.x)-16,std::min(a.z,b.z)-16,std::max(a.x,b.x)+16,std::max(a.z,b.z)+16,
                [&](int cx,int cz){chunks[{cx,cz}].shoreEdges.push_back({a,b});});
        }
        for(auto& [key,chunk]:chunks)std::stable_sort(chunk.patches.begin(),chunk.patches.end(),
            [&](size_t a,size_t b){return patches[a].kind<patches[b].kind;});
        for(auto raw:mapBuildings){
            auto p=decode(raw.point);float w=raw.width*.05f,d=raw.depth*.05f;
            WorldBox b{p.x-w,p.z-d,p.x+w,p.z+d};
            if(!clear(b))continue;
            const RegionBuilding house{b,buildingFoundation(b),raw.height*.1f,raw.style<0};
            chunks[{chunkAt(p.x),chunkAt(p.z)}].buildings.push_back(house);
            solid(villageRoof(house));
        }
        for(unsigned i=firstCityRoad;i<endCityRoad;++i){
            const auto& road=roads[i];
            float next=19.f,station=0.f;
            for(size_t j=1;j<road.points.size();++j){
                const auto a=road.points[j-1],b=road.points[j];
                const float len=distance(a,b),yaw=heading(a,b);
                for(;next<station+len;next+=44.f){
                    const float t=(next-station)/len;
                    const float x=lerp(a.x,b.x,t)+std::cos(yaw)*(road.halfWidth+1.6f);
                    const float z=lerp(a.z,b.z,t)-std::sin(yaw)*(road.halfWidth+1.6f);
                    WorldBox post{x-.12f,z-.12f,x+.12f,z+.12f,regionHeight(x,z)+6.f};
                    if(clear(post)){
                        chunks[{chunkAt(x),chunkAt(z)}].lamps.push_back({x,z,yaw});
                        solid(post);
                    }
                }
                station+=len;
            }
        }
        for(auto p:mapPlaces){
            settlements.push_back({p.name,decode(p.point)});
            auto& r=roads[p.road].points;auto a=r[p.segment],b=r[p.segment+1];
            Gate spawn{(a.x+b.x)/2,(a.z+b.z)/2,heading(a,b)};
            garages.push_back({std::string(p.name)+" Service",spawn});roadside(spawn,true);
        }
        // Sited in the clear yard beside the old starting grid.
        chunks[{-1,-1}].props.push_back({-12,-12,0,true});
        for(float x:{-15.65f,-8.35f})for(float z:{-15.65f,-8.35f})solid({x-.12f,z-.12f,x+.12f,z+.12f});
        events();
        riverMargins();
        forest();
    }
};
const Region& region(){static const Region data;return data;}
const RawVenue* venueAt(RoadPoint p){
    for(const auto& venue:stageVenues){
        const auto& b=venue.bounds;
        if(p.x>=b.minX && p.x<=b.maxX && p.z>=b.minZ && p.z<=b.maxZ)return &venue;
    }
    return nullptr;
}
}
const char* rallyVenueAt(RoadPoint p){
    const auto* venue=venueAt(p);
    return venue?venue->name:nullptr;
}
RadioRegion radioRegionAt(float x,float z){
    if(std::abs(x)<oldEdge && std::abs(z)<oldEdge)return RadioRegion::CinderVale;
    const auto* venue=venueAt({x,z});
    return venue?venue->station:RadioRegion::Dyfi;
}
size_t starterRallyRoute(){return starterRallyIndex;}
const std::vector<RegionRoute>& regionRoutes(){return region().routes;}
const std::vector<RegionScoreSite>& regionScoreSites(){return region().scoreSites;}
const std::vector<RegionGarage>& regionGarages(){return region().garages;}
const std::vector<RegionSettlement>& regionSettlements(){return region().settlements;}
const std::vector<Road>& regionRoads(){return region().roads;}
const WorldBox& regionBounds(){return boundaries;}
const std::vector<RegionBuilding>& regionBuildings(int cx,int cz){return region().chunk(cx,cz).buildings;}
const std::vector<WorldBox>& regionColliders(int cx,int cz){return region().chunk(cx,cz).colliders;}
bool regionSidewalk(float x,float z){
    const auto* patch=region().topPatch(x,z);
    return patch && patch->kind==Layer::Sidewalk;
}
bool regionPedestrianVerge(float x,float z){
    const auto* patch=region().topPatch(x,z);
    return !patch || (patch->kind!=Layer::Asphalt && patch->kind!=Layer::Paint);
}
Surface regionSurface(float x,float z){return region().surface(x,z);}
float regionLandscapeHeight(float x,float z){return landOrWater(x,z);}
RegionWater regionWater(float x,float z){
    if(std::max(std::abs(x),std::abs(z))<=oldEdge||x<demLeft||z<demBottom||x>=demRight||z>=demTop)return {};
    const auto& d=region();
    const auto& chunk=d.chunk(chunkAt(x),chunkAt(z));
    if(!chunk.hasWater) return {};
    const auto* patch=d.topPatch(x,z);
    if(!patch) return {};
    if(patch->kind==Layer::Water) {
        const auto channel=d.riverProfile(*patch,x,z);
        return {channel.depth,regionHeight(x,z),patch->axis.x*channel.speed,patch->axis.z*channel.speed};
    }
    if(patch->kind!=Layer::StandingWater) return {};
    double shore=16.;
    for(auto edge:chunk.shoreEdges)
        shore=std::min(shore,edgeDistance({x,z},{edge.a.x,edge.a.z},{edge.b.x,edge.b.z}));
    return {float(shore)*.15f,regionHeight(x,z),0,0};
}
namespace {
struct Finish {Material tile; Vec3 tint; float span;};
Finish finish(Layer layer){
    switch(layer){
    case Layer::Sidewalk: return {Material::Paving,rgb(0xdacdb8),2.65f};
    case Layer::Paint: return {Material::Concrete,rgb(0xf0f0dc),.9f};
    case Layer::Asphalt: return {Material::Asphalt,rgb(0xf7f5ef),1.25f};
    case Layer::Rut: return {Material::Gravel,rgb(0xc5c3b3),1.1f};
    case Layer::Gravel: return {Material::Gravel,rgb(0xdad7c3),1.15f};
    case Layer::Shoulder: return {Material::Verge,rgb(0xcdbfa4),1.1f};
    case Layer::StandingWater:
    case Layer::Water: return {Material::Water,rgb(0xe4f0e9),5.2f};
    case Layer::Shore: return {Material::Shingle,rgb(0xaaa79a),1.05f};
    }
    return {Material::Moor,rgb(0x97a16b),5};
}
// Adaptively sample a single graded, piecewise-linear ground sheet. Every
// paint stripe, water edge, tyre and grass polygon uses the same triangle
// planes. Coarse/fine edges touch only outside the influence of a roadbed.
struct Cell {float l,b,r,t;};
Cell cellAt(Cell c,float x,float z,int step){
    float l=std::floor(x/step)*step,b=std::floor(z/step)*step;
    return {std::max(c.l,l),std::max(c.b,b),std::min(c.r,l+step),std::min(c.t,b+step)};
}
struct PlanePair {
    Cell box;float sw,se,ne,nw;
    explicit PlanePair(Cell c):box(c),sw(landOrWater(c.l,c.b)),se(landOrWater(c.r,c.b)),
        ne(landOrWater(c.r,c.t)),nw(landOrWater(c.l,c.t)){}
    float height(float x,float z)const{
        double u=(double(x)-box.l)/(box.r-box.l),v=(double(z)-box.b)/(box.t-box.b);
        return float(v>u?sw+(nw-sw)*v+(ne-nw)*u:sw+(se-sw)*u+(ne-se)*v);
    }
};
void groundPolygon(WorldMesh& m,const PlanePair& plane,const Polygon& polygon,Finish f,bool grass,const Patch* patch=nullptr){
    if(polygon.size()<3)return;
    const auto vertex=[&](P v){
        float x=float(v.x),z=float(v.z),y=plane.height(x,z);
        float u=x/f.span,vv=z/f.span;
        Vec3 tint=f.tint;
        if(grass) {
            // These broad grass and heather colors interpolate on the existing
            // road/terrain sheet without a second layer over the mesh.
            const float drift=.50f+.24f*std::sin(x*.008f+z*.012f)+.25f*std::cos(z*.014f-x*.007f);
            const bool wooded=woods(x,z);
            const Vec3 lo=rgb(wooded?0x72875f:0x879a68),hi=rgb(wooded?0xa4a079:0xbbaf76);
            tint=lo+(hi-lo)*drift;
            u=(x*.96f+z*.28f)/f.span;
            vv=(z*.96f-x*.28f)/f.span;
        }
        if(patch&&(patch->axis.x!=0||patch->axis.z!=0)){
            float dx=x-patch->origin.x,dz=z-patch->origin.z;
            u=(dx*patch->axis.z-dz*patch->axis.x)/f.span;
            vv=(patch->station+dx*patch->axis.x+dz*patch->axis.z)/f.span;
        }
        if(f.tile==Material::Water){
            const float deep=patch->kind==Layer::StandingWater ? 1.f :
                             std::min(1.f,region().riverProfile(*patch,x,z).depth/2.f);
            tint=(rgb(0x7d9282)*(1-deep)+rgb(0x497678)*deep)*
                 (.97f+.025f*std::sin(x*.14f+z*.29f)+.02f*std::cos(z*.16f-x*.071f));
            // An unbroken world-space field crosses adjacent river segments.
            u=(x*.93f+z*.37f)/4.3f;vv=(-x*.37f+z*.93f)/3.7f;
        }
        return iron::WorldVertex{{x,y,z},tint,u,vv,3,float(f.tile)};
    };
    auto a=vertex(polygon[0]),b=vertex(polygon[1]);
    for(size_t k=2;k<polygon.size();++k){
        auto c=vertex(polygon[k]);
        // Measure the actual float positions submitted to XR64, after clipping.
        double area=(double(b.position.x)-a.position.x)*(double(c.position.z)-a.position.z)-
                    (double(b.position.z)-a.position.z)*(double(c.position.x)-a.position.x);
        if(area>1.e-9)m.insert(m.end(),{a,c,b});
        b=c;
    }
}
void drawCell(WorldMesh& mesh,const std::vector<const Patch*>& candidates,Cell c){
    PlanePair plane(c);const auto [l,b,r,t]=c;
    for(Polygon triangle:{Polygon{{l,b},{r,b},{r,t}},Polygon{{l,b},{r,t},{l,t}}}){
        std::vector<Polygon> rest{std::move(triangle)};
        for(auto patch:candidates){
            if(!paving::overlaps(patch->bounds,{l,r,b,t}))continue;
            std::vector<Polygon> outside;
            for(auto& piece:rest){
                if(!paving::overlaps(paving::bounds(piece),patch->bounds)){outside.push_back(std::move(piece));continue;}
                auto cut=paving::partition(piece,patch->points,outside);
                groundPolygon(mesh,plane,cut,finish(patch->kind),false,patch);
            }
            rest.swap(outside);
            if(rest.empty())break;
        }
        const bool block=cityBlock((c.l+c.r)*.5f,(c.b+c.t)*.5f);
        const Finish base=block?Finish{Material::Paving,rgb(0xb9ac9c),5.5f}:Finish{Material::Moor,rgb(0x929968),5.5f};
        for(const auto& p:rest)groundPolygon(mesh,plane,p,base,!block);
    }
}
template<class F> void subdivide(Cell c,int step,F fn){
    for(float z=c.b;z<c.t;){float Z=std::min(c.t,(std::floor(z/step)+1)*step);
        for(float x=c.l;x<c.r;){float X=std::min(c.r,(std::floor(x/step)+1)*step);fn(Cell{x,z,X,Z});x=X;}
        z=Z;
    }
}
template<class F> void terrainCells(Cell c,F visit){
    if(!detailed(c.l,c.b,c.r,c.t)){visit(c);return;}
    subdivide(c,8,[&](Cell sub){
        if(!detailed(sub.l,sub.b,sub.r,sub.t)){visit(sub);return;}
        subdivide(sub,4,visit);
    });
}
template<class F> void tileCells(int cx,int cz,F visit){
    if(cx<demLeft/regionChunkSize||cx>=demRight/regionChunkSize||cz<demBottom/regionChunkSize||cz>=demTop/regionChunkSize)return;
    const auto& r=relief();
    float l=float(cx*regionChunkSize),b=float(cz*regionChunkSize);
    size_t i0=Relief::cell(r.xs,l),j0=Relief::cell(r.zs,b);
    for(size_t j=j0;j+1<r.zs.size()&&r.zs[j]<b+regionChunkSize;++j)
        for(size_t i=i0;i+1<r.xs.size()&&r.xs[i]<l+regionChunkSize;++i){
            Cell c{r.xs[i],r.zs[j],r.xs[i+1],r.zs[j+1]};
            if(c.l>=-oldEdge&&c.r<=oldEdge&&c.b>=-oldEdge&&c.t<=oldEdge)continue;
            visit(c);
        }
}
void groundCell(WorldMesh& mesh,const Region& d,const Chunk& chunk,Cell c){
    std::vector<const Patch*> candidates;
    for(size_t id:chunk.patches)if(paving::overlaps(d.patches[id].bounds,{c.l,c.r,c.b,c.t}))candidates.push_back(&d.patches[id]);
    terrainCells(c,[&](Cell sub){drawCell(mesh,candidates,sub);});
}
void face(WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Material tile,Vec3 tint,float span=3.f){
    const auto n=iron::cross(b-a,c-a);
    const bool floor=std::abs(n.y)>=std::max(std::abs(n.z),std::abs(n.x));
    for(auto p:{a,b,c})m.push_back({p,tint,(floor||std::abs(n.z)>std::abs(n.x)?p.x:p.z)/span,(floor?p.z:p.y)/span,3,float(tile)});
}
void quad(WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Material tile,Vec3 tint,float span=3.f){
    face(m,a,b,c,tile,tint,span);face(m,a,c,d,tile,tint,span);
}
void riverMargin(WorldMesh& m,const BankFeature& bank){
    float x=bank.x,z=bank.z,r=bank.r,y=regionHeight(x,z);
    if(bank.reeds){
        for(int i=0;i<8;++i){
            float a=bank.spin+2.39f*i,dx=std::cos(a),dz=std::sin(a),offset=r*(i%3)*.16f;
            Vec3 foot{x+dx*offset,y-.06f,z+dz*offset};
            Vec3 wing{-dz*r*.065f,0,dx*r*.065f},tip=foot+Vec3{dx*r*.37f,r*(.66f+.18f*(i%3)),dz*r*.37f};
            face(m,foot-wing,foot+wing,tip,Material::Leaves,rgb(i%2?0x84925c:0x9d9a64),1);
        }
        return;
    }
    auto ring=[&](int i,float scale,float dy){
        float a=bank.spin+i*1.256637f,rx=r*(.88f+.12f*std::sin(3*a));
        return Vec3{x+std::sin(a)*scale*rx,y+dy*r,z+std::cos(a)*scale*rx*.75f};
    };
    for(int i=0;i<5;++i){
        auto a=ring(i,1,-.12f),b=ring(i+1,1,-.12f),A=ring(i,.67f,.22f),B=ring(i+1,.67f,.22f);
        quad(m,a,b,B,A,Material::Stone,rgb(0x8c9185),.72f);
        face(m,A,B,{x+r*.08f,y+r*.40f,z},Material::Stone,rgb(0xa6a89b),.72f);
    }
}
void bridgeParapet(WorldMesh& m,const BridgeEdge& edge){
    auto a=edge.a,b=edge.b;float len=distance(a,b),nx=(b.z-a.z)/len,nz=(a.x-b.x)/len;
    float ya=regionHeight(a.x,a.z),yb=regionHeight(b.x,b.z);
    const auto point=[&](float t,float side,float up){
        return Vec3{lerp(a.x,b.x,t)+nx*side,lerp(ya,yb,t)+up,lerp(a.z,b.z,t)+nz*side};
    };
    float thickness=edge.timber?.11f:.17f;float foot=edge.timber?.54f:.03f,top=.81f;
    auto tile=edge.timber?Material::Bark:Material::Masonry;
    auto tint=rgb(edge.timber?0x9d8a66:0xa9a7a0);
    for(float side:{-thickness,thickness}){
        auto A=point(0,side,foot),B=point(1,side,foot),C=point(1,side,top),D=point(0,side,top);
        if(side<0)quad(m,A,B,C,D,tile,tint,1.35f);else quad(m,D,C,B,A,tile,tint,1.35f);
    }
    quad(m,point(0,-thickness,top),point(1,-thickness,top),point(1,thickness,top),point(0,thickness,top),tile,tint*1.08f,1.2f);
    for(float t:{0.f,1.f}){
        float w=t>0?thickness:-thickness;
        quad(m,point(t,-w,foot),point(t,w,foot),point(t,w,top),point(t,-w,top),tile,tint,1.25f);
    }
    int posts=std::max(1,int(std::round(len/(edge.timber?2.4f:7.f))));
    for(int i=0;i<=posts;++i){
        float t=float(i)/posts,p=.105f/len;
        for(float side:{-.20f,.20f}){
            float along=side>0?-p:p;
            quad(m,point(t-along,side,-.08f),point(t+along,side,-.08f),point(t+along,side,.88f),point(t-along,side,.88f),
                 edge.timber?Material::Bark:Material::Concrete,tint*.94f,1.f);
        }
        quad(m,point(t+p,-.20f,.88f),point(t+p,.20f,.88f),point(t-p,.20f,.88f),point(t-p,-.20f,.88f),tile,tint,1.f);
    }
}
void treeMesh(WorldMesh& m,const Tree& tree){
    const float x=tree.x,z=tree.z;
    const float spin=std::fmod(x*.27f+z*.54f,2*iron::pi);
    const float seed=.5f+.5f*std::sin(x*3.3f+z*1.94f);
    const bool broadleaf=seed>(woods(x,z)?.80f:.44f);
    appendTree(m,{x,regionHeight(x,z)-.23f,z},tree.height,tree.radius,spin,seed,broadleaf);
}
}
namespace {
const PlanePair& terrainPlane(float x,float z) {
    struct Cached {bool valid{};PlanePair plane{Cell{0,0,1,1}};};
    static thread_local std::array<Cached,32> cache;
    auto& hit=cache[(unsigned(int(std::floor(x*.25f)))*17u+unsigned(int(std::floor(z*.25f))))%cache.size()];
    auto inside=[&](Cell c){return x>=c.l&&x<c.r&&z>=c.b&&z<c.t;};
    if(hit.valid&&inside(hit.plane.box))return hit.plane;
    auto& r=relief();size_t i=Relief::cell(r.xs,x),j=Relief::cell(r.zs,z);
    Cell c{r.xs[i],r.zs[j],r.xs[i+1],r.zs[j+1]};
    if(detailed(c.l,c.b,c.r,c.t)){
        c=cellAt(c,x,z,8);
        if(detailed(c.l,c.b,c.r,c.t))c=cellAt(c,x,z,4);
    }
    hit.valid=true;hit.plane=PlanePair(c);return hit.plane;
}
}

float regionHeight(float x,float z){
    if(std::abs(x)<=oldEdge&&std::abs(z)<=oldEdge)return groundHeight(x,z);
    if(x<demLeft||z<demBottom||x>=demRight||z>=demTop)return relief().height(x,z);
    return terrainPlane(x,z).height(x,z);
}

float buildingFoundation(const WorldBox& footprint) {
    // On each triangle the height along a wall is linear. Check both ends
    // and the diagonal crossing in every terrain cell the wall passes.
    float lowest=std::numeric_limits<float>::max();
    auto wall=[&](bool alongX,float fixed,float start,float end) {
        // All near-terrain cell edges, including the 12 m foundry grid,
        // lie on this lattice. Integer iteration handles negative coordinates
        // and walls ending exactly on a cell edge without a precision nudge.
        constexpr int step=4;
        for(int i=int(std::floor(start/step));i<int(std::ceil(end/step));++i) {
            const float t=std::max(start,float(i*step));
            const float next=std::min(end,float((i+1)*step));
            const float mid=(t+next)*.5f;
            const float x=alongX?mid:fixed,z=alongX?fixed:mid;
            Cell c;
            const PlanePair* plane=nullptr;
            if(std::max(std::abs(x),std::abs(z))<=oldEdge) {
                const float l=std::floor(x/foundryTerrainGrid)*foundryTerrainGrid;
                const float b=std::floor(z/foundryTerrainGrid)*foundryTerrainGrid;
                c={l,b,l+foundryTerrainGrid,b+foundryTerrainGrid};
            } else if(x>=demLeft && x<demRight && z>=demBottom && z<demTop) {
                plane=&terrainPlane(x,z);
                c=plane->box;
            } else {
                // Relief beyond the map clamps to its boundary and is linear
                // along this axis-aligned interval.
                for(float u:{t,next})
                    lowest=std::min(lowest,regionHeight(alongX?u:fixed,alongX?fixed:u));
                continue;
            }
            const float a=alongX?c.l:c.b,b=alongX?c.r:c.t;
            const float lo=alongX?c.b:c.l,hi=alongX?c.t:c.r;
            const float crossing=std::clamp(a+(fixed-lo)/(hi-lo)*(b-a),t,next);
            for(float u:{t,crossing,next}) {
                const float px=alongX?u:fixed,pz=alongX?fixed:u;
                lowest=std::min(lowest,plane?plane->height(px,pz):groundHeight(px,pz));
            }
        }
    };
    for(float z:{footprint.minZ,footprint.maxZ})wall(true,z,footprint.minX,footprint.maxX);
    for(float x:{footprint.minX,footprint.maxX})wall(false,x,footprint.minZ,footprint.maxZ);
    return lowest-.03f;
}

std::vector<std::array<iron::Vec3,3>> regionTerrainFacets(int cx,int cz){
    std::vector<std::array<iron::Vec3,3>> faces;
    tileCells(cx,cz,[&](Cell box){
        terrainCells(box,[&](Cell c){
            const PlanePair h(c);
            const Vec3 sw{c.l,h.sw,c.b},se{c.r,h.se,c.b},ne{c.r,h.ne,c.t},nw{c.l,h.nw,c.t};
            faces.push_back({sw,nw,ne});faces.push_back({sw,ne,se});
        });
    });
    return faces;
}
iron::WorldMesh regionGeometry(int cx,int cz,size_t& terrainVertices){
    terrainVertices=0;
    WorldMesh out;
    if(cx<demLeft/regionChunkSize||cx>=demRight/regionChunkSize||cz<demBottom/regionChunkSize||cz>=demTop/regionChunkSize)return out;
    const auto& d=region();const auto& c=d.chunk(cx,cz);
    out.reserve(3000);
    tileCells(cx,cz,[&](Cell cell){groundCell(out,d,c,cell);});
    terrainVertices=out.size();
    for(const auto& building:c.buildings)appendVillageBuilding(out,building);
    for(const auto& f:c.bank)riverMargin(out,f);
    for(const auto& edge:c.bridgeEdges)bridgeParapet(out,edge);
    for(const auto& tree:c.trees)treeMesh(out,tree);
    for(const auto lamp:c.lamps){
        const float y=regionHeight(lamp.x,lamp.z);
        const Vec3 base{lamp.x,y,lamp.z},head{lamp.x,y+6.f,lamp.z};
        const Vec3 side{std::cos(lamp.yaw),0,-std::sin(lamp.yaw)};
        const Vec3 forward{std::sin(lamp.yaw),0,std::cos(lamp.yaw)};
        const auto steel=rgb(0x69757c);
        const std::array<Vec3,4> sides{{side*.10f,forward*.10f,side*-.10f,forward*-.10f}};
        for(size_t k=0;k<4;++k){
            const auto a=sides[k],b=sides[(k+1)%4];
            quad(out,base+a,base+b,head+b,head+a,Material::Steel,steel);
        }
        const Vec3 end=head-side*1.65f;
        quad(out,head,end,end+Vec3{0,.14f,0},head+Vec3{0,.14f,0},Material::Steel,steel);
        quad(out,end-forward*.24f,end+forward*.24f,end+forward*.24f+side*.8f,end-forward*.24f+side*.8f,
             Material::Lamp,rgb(0xffe6bb));
    }
    for(auto p:c.props){
        auto append=p.tent?appendServiceTent:appendRaceFlag;
        append(out,p.x,groundHeight(p.x,p.z),p.z,p.yaw);
    }
    return out;
}
iron::WorldMesh regionGeometry(int cx,int cz){size_t count;return regionGeometry(cx,cz,count);}
} // namespace fz
