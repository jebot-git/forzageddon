#include "region.hpp"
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
struct RawRoad {unsigned offset,count; int halfCm,gravel; std::uint64_t osmWay;};
struct RawEvent {const char* name; bool circuit;unsigned offset,count;};
struct RawPlace {const char* name;RawPoint point;unsigned road,segment;};
struct RawBuilding {RawPoint point;int width,depth,height,style;};
struct RawStream {unsigned offset,count;int widthDm;};
#include "region_data.inc"

constexpr float oldEdge=252.f;
const WorldBox boundaries{demLeft,demBottom,demRight,demTop};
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
bool woods(float x,float z){
    if(x<demLeft||z<demBottom||x>=demRight||z>=demTop)return false;
    int bit=(int(z-demBottom)/32)*((demRight-demLeft)/32)+int(x-demLeft)/32;
    return (woodland[bit/8]&(1<<(bit%8)))!=0;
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
struct GradeSegment {unsigned a,b;float width;};
struct RoadGrades {
    static constexpr int step=32,columns=(demRight-demLeft)/step,rows=(demTop-demBottom)/step;
    struct Node {RoadPoint p;float y;};
    std::vector<Node> nodes;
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
        auto add=[&](const std::vector<RoadPoint>& line,float w,bool gravel){
            auto samples=gradeSamples(line);unsigned a=node(samples[0]);
            for(size_t j=1;j<samples.size();++j){
                unsigned b=node(samples[j]);auto p=nodes[a].p,q=nodes[b].p;
                float rise=distance(p,q)*(gravel?.205f:.125f);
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
            add(line,raw.halfCm*.01f,raw.gravel);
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
    float height(float x,float z)const{
        float terrain=relief().height(x,z);
        float seam=std::max(std::abs(x),std::abs(z))-oldEdge;
        if(seam<=0)return terrain;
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
        if(weights<=1.e-10f)return terrain;
        return lerp(terrain,sum/weights,coverage*std::min(1.f,seam/24));
    }
};
const RoadGrades& grades(){static const RoadGrades value;return value;}

enum class Layer { Paint,Asphalt,Gravel,Shoulder,Water };
struct Patch {Polygon points;paving::Bounds bounds;Layer kind;};
struct Prop {float x,z,yaw;bool tent;};
struct Tree {float x,z,height,radius;};
struct Chunk {std::vector<Tree> trees;std::vector<size_t> patches;std::vector<RegionBuilding> buildings;std::vector<WorldBox> colliders;std::vector<Prop> props;};

template<class F> void visitChunks(float xmin,float zmin,float xmax,float zmax,F f) {
    for(int z=chunkAt(zmin);z<=chunkAt(zmax);++z)for(int x=chunkAt(xmin);x<=chunkAt(xmax);++x)f(x,z);
}
bool in(const Patch& p,float x,float z) {
    if(x<p.bounds.left||x>p.bounds.right||z<p.bounds.bottom||z>p.bounds.top)return false;
    for(size_t i=0;i<p.points.size();++i)
        if(paving::cross(p.points[i],p.points[(i+1)%p.points.size()],{x,z})<-.00001)return false;
    return true;
}
P offset(RoadPoint a,float nx,float nz,float w){return {a.x+nx*w,a.z+nz*w};}

struct Region {
    std::vector<Road> roads;
    std::vector<RegionRoute> routes;
    std::vector<RegionGarage> garages{{"Cinder Vale Foundry",{-3,-11,0}}};
    std::vector<RegionSettlement> settlements;
    std::vector<Patch> patches;
    std::map<std::pair<int,int>,Chunk> chunks;

    void patch(Polygon p,Layer kind) {
        if(p.size()==4)p=paving::hull(std::move(p));
        if(!paving::hasArea(p))return;
        auto bounds=paving::bounds(p);size_t index=patches.size();
        patches.push_back({std::move(p),bounds,kind});
        visitChunks(float(bounds.left),float(bounds.bottom),float(bounds.right),float(bounds.top),
                    [&](int x,int z){chunks[{x,z}].patches.push_back(index);});
    }
    void disc(RoadPoint p,float w,Layer kind) {
        Polygon q;
        for(int i=0;i<10;++i){double a=i*6.283185307179586/10;q.push_back({p.x+w*std::cos(a),p.z+w*std::sin(a)});}
        patch(std::move(q),kind);
    }
    void run(const std::vector<RoadPoint>& points,float width,Layer kind,bool line) {
        std::vector<RoadPoint> normals;
        for(size_t j=1;j<points.size();++j){
            auto a=points[j-1],b=points[j];float length=std::max(.01f,distance(a,b));
            normals.push_back({(b.z-a.z)/length,(a.x-b.x)/length});
        }
        auto corner=[&](size_t i,float w){
            auto a=normals[i?i-1:0],b=normals[std::min(i,normals.size()-1)];
            float scale=1.f/std::max(.62f,1.f+a.x*b.x+a.z*b.z);
            return offset(points[i],a.x+b.x,a.z+b.z,w*scale);
        };
        float travelled=0;
        for(size_t i=0;i<normals.size();++i) {
            Polygon quad{corner(i,-width),corner(i,width),corner(i+1,width),corner(i+1,-width)};
            if(!line)patch(std::move(quad),kind);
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
    void addRoad(Road road) {
        auto layer=road.surface==Surface::Asphalt?Layer::Asphalt:Layer::Gravel;
        // The narrow edge variation is a second area class. The visible mesh
        // partitions both into the DEM triangles, so junctions have one owner.
        auto samples=gradeSamples(road.points);

        run(samples,road.halfWidth+.68f,Layer::Shoulder,false);
        run(samples,road.halfWidth,layer,false);
        if(road.halfWidth>=4.f&&layer==Layer::Asphalt)run(road.points,road.halfWidth,Layer::Paint,true);
        for(auto p:{road.points.front(),road.points.back()}) {
            if(p.x==oldEdge&&p.z==140.f)continue;
            disc(p,road.halfWidth+.68f,Layer::Shoulder);disc(p,road.halfWidth,layer);
        }
        roads.push_back(std::move(road));
    }
    const Chunk& chunk(int x,int z) const {
        auto it=chunks.find({x,z});static const Chunk empty;
        return it==chunks.end()?empty:it->second;
    }
    Surface surface(float x,float z) const {
        for(auto id:chunk(chunkAt(x),chunkAt(z)).patches){
            auto& p=patches[id];
            if(p.kind<=Layer::Shoulder&&in(p,x,z))return p.kind<=Layer::Asphalt?Surface::Asphalt:Surface::Gravel;
        }
        return Surface::Grass;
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
                if(p.kind==Layer::Paint)continue;
                if(!paving::overlaps(p.bounds,{b.minX,b.maxX,b.minZ,b.maxZ}))continue;
                Polygon rect=paving::rectangle(b.minX,b.minZ,b.maxX,b.maxZ);
                std::vector<Polygon> off;
                if(!paving::partition(rect,p.points,off).empty()){ok=false;break;}
            }
        });
        return ok;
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
    void events() {
        for(auto r:mapEvents){
            RegionRoute out{r.name,r.circuit,{},{},{},0};
            for(unsigned k=0;k<r.count;++k){
                int edge=eventLinks[r.offset+k];auto& ps=roads[size_t(std::abs(edge)-1)].points;
                for(size_t j=out.path.empty()?0:1;j<ps.size();++j)out.path.push_back(ps[edge<0?ps.size()-1-j:j]);
            }
            out.start={out.path[0].x,out.path[0].z,heading(out.path[0],out.path[1])};
            float next=155;
            for(size_t i=1;i<out.path.size();++i){
                auto a=out.path[i-1],b=out.path[i];float len=distance(a,b);
                while(next<out.length+len){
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
                float coverage=woods(px,pz)?.90f:.019f;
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
            Road r{{},raw.gravel?Surface::Gravel:Surface::Asphalt,raw.halfCm*.01f};
            for(unsigned j=0;j<raw.count;++j)r.points.push_back(decode(mapPoints[raw.offset+j]));
            addRoad(std::move(r));
        }
        addRoad({{{252,140},{278,140},{302,149},decode(connectorEnd)},Surface::Asphalt,5.5f});
        for(auto w:mapStreams){
            std::vector<RoadPoint> pts;
            for(unsigned j=0;j<w.count;++j)pts.push_back(decode(waterPoints[w.offset+j]));
            run(pts,w.widthDm*.1f,Layer::Water,false);
        }
        for(auto& [key,chunk]:chunks)std::stable_sort(chunk.patches.begin(),chunk.patches.end(),
            [&](size_t a,size_t b){return patches[a].kind<patches[b].kind;});
        for(auto raw:mapBuildings){
            auto p=decode(raw.point);float w=raw.width*.05f,d=raw.depth*.05f;
            WorldBox b{p.x-w,p.z-d,p.x+w,p.z+d};
            if(!clear(b))continue;
            float y=grades().height(p.x,p.z);
            for(float x:{b.minX,b.maxX})for(float z:{b.minZ,b.maxZ})y=std::min(y,grades().height(x,z));
            chunks[{chunkAt(p.x),chunkAt(p.z)}].buildings.push_back({b,y-.15f,raw.height*.1f});
            solid(b);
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
        forest();
    }
};
const Region& region(){static const Region data;return data;}
}
const std::vector<RegionRoute>& regionRoutes(){return region().routes;}
const std::vector<RegionGarage>& regionGarages(){return region().garages;}
const std::vector<RegionSettlement>& regionSettlements(){return region().settlements;}
const std::vector<Road>& regionRoads(){return region().roads;}
const WorldBox& regionBounds(){return boundaries;}
const std::vector<RegionBuilding>& regionBuildings(int cx,int cz){return region().chunk(cx,cz).buildings;}
const std::vector<WorldBox>& regionColliders(int cx,int cz){return region().chunk(cx,cz).colliders;}
Surface regionSurface(float x,float z){return region().surface(x,z);}
float regionLandscapeHeight(float x,float z){return grades().height(x,z);}
namespace {
struct Finish {Material tile; Vec3 tint; float span;};
Finish finish(Layer layer){
    switch(layer){
    case Layer::Paint: return {Material::Concrete,rgb(0xf6e4ae),1};
    case Layer::Asphalt: return {Material::Asphalt,rgb(0xf0f0ef),2.3f};
    case Layer::Gravel: return {Material::Gravel,rgb(0xffefd7),2.5f};
    case Layer::Shoulder: return {Material::Gravel,rgb(0xaa9b78),3};
    case Layer::Water: return {Material::Steel,rgb(0x63939f),8};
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
    explicit PlanePair(Cell c):box(c),sw(grades().height(c.l,c.b)),se(grades().height(c.r,c.b)),
        ne(grades().height(c.r,c.t)),nw(grades().height(c.l,c.t)){}
    float height(float x,float z)const{
        double u=(double(x)-box.l)/(box.r-box.l),v=(double(z)-box.b)/(box.t-box.b);
        return float(v>u?sw+(nw-sw)*v+(ne-nw)*u:sw+(se-sw)*u+(ne-se)*v);
    }
};
void groundPolygon(WorldMesh& m,const PlanePair& plane,const Polygon& polygon,Finish f,bool grass){
    if(polygon.size()<3)return;
    const auto vertex=[&](P v){
        float x=float(v.x),z=float(v.z),y=plane.height(x,z);
        float shade=grass?(woods(x,z)?.78f:.94f)+.10f*std::sin(x*.004f+z*.007f)+.055f*std::cos(z*.011f):1.f;
        return iron::WorldVertex{{x,y,z},f.tint*shade,x/f.span,z/f.span,3,float(f.tile)};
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
                groundPolygon(mesh,plane,cut,finish(patch->kind),false);
            }
            rest.swap(outside);
            if(rest.empty())break;
        }
        for(const auto& p:rest)groundPolygon(mesh,plane,p,{Material::Moor,rgb(0x929968),5.5f},true);
    }
}
template<class F> void subdivide(Cell c,int step,F fn){
    for(float z=c.b;z<c.t;){float Z=std::min(c.t,(std::floor(z/step)+1)*step);
        for(float x=c.l;x<c.r;){float X=std::min(c.r,(std::floor(x/step)+1)*step);fn(Cell{x,z,X,Z});x=X;}
        z=Z;
    }
}
void groundCell(WorldMesh& mesh,const Region& d,const Chunk& chunk,float l,float b,float r,float t){
    std::vector<const Patch*> candidates;
    for(size_t id:chunk.patches)if(paving::overlaps(d.patches[id].bounds,{l,r,b,t}))candidates.push_back(&d.patches[id]);
    Cell c{l,b,r,t};
    if(!grades().affects(l,b,r,t)){drawCell(mesh,candidates,c);return;}
    subdivide(c,8,[&](Cell sub){
        if(!grades().affects(sub.l,sub.b,sub.r,sub.t)){drawCell(mesh,candidates,sub);return;}
        subdivide(sub,4,[&](Cell fine){drawCell(mesh,candidates,fine);});
    });
}
void face(WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Material tile,Vec3 tint,float span=3.f){
    const auto n=iron::cross(b-a,c-a);
    const bool floor=std::abs(n.y)>=std::max(std::abs(n.z),std::abs(n.x));
    for(auto p:{a,b,c})m.push_back({p,tint,(floor||std::abs(n.z)>std::abs(n.x)?p.x:p.z)/span,(floor?p.z:p.y)/span,3,float(tile)});
}
void quad(WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Material tile,Vec3 tint,float span=3.f){
    face(m,a,b,c,tile,tint,span);face(m,a,c,d,tile,tint,span);
}
void conifer(WorldMesh& m,const Tree& tree){
    float x=tree.x,z=tree.z,h=tree.height,y=regionHeight(x,z)-.2f;
    constexpr int sides=4;
    const float rotation=std::fmod(x*.27f+z*.54f,6.2831853f);
    const float value=.93f+.13f*std::sin(rotation);
    for(int i=0;i<sides;++i){
        auto pos=[&](int side,float radius,float dy){float angle=rotation+side*6.2831853f/sides;return Vec3{x+radius*std::sin(angle),y+dy,z+radius*std::cos(angle)};};
        quad(m,pos(i,.23f,0),pos(i+1,.23f,0),pos(i+1,.16f,h*.39f),pos(i,.16f,h*.39f),Material::Bark,rgb(0x826957));
        for(int level=0;level<2;level++){
            float base=level?.51f:.24f,tip=level?1.f:.82f,r=tree.radius*(level?.70f:1.f);
            face(m,pos(i,r,base*h),pos(i+1,r,base*h),{x,y+tip*h,z},Material::Needles,rgb(level?0x739167:0x486958)*value);
        }
    }
}
}
float regionHeight(float x,float z){
    if(std::abs(x)<=oldEdge&&std::abs(z)<=oldEdge)return groundHeight(x,z);
    if(x<demLeft||z<demBottom||x>=demRight||z>=demTop)return relief().height(x,z);
    struct Cached {bool valid{};PlanePair plane{Cell{0,0,1,1}};};
    static thread_local std::array<Cached,32> cache;
    auto& hit=cache[(unsigned(int(std::floor(x*.25f)))*17u+unsigned(int(std::floor(z*.25f))))%cache.size()];
    auto inside=[&](Cell c){return x>=c.l&&x<c.r&&z>=c.b&&z<c.t;};
    if(hit.valid&&inside(hit.plane.box))return hit.plane.height(x,z);
    auto& r=relief();size_t i=Relief::cell(r.xs,x),j=Relief::cell(r.zs,z);
    Cell c{r.xs[i],r.zs[j],r.xs[i+1],r.zs[j+1]};
    if(grades().affects(c.l,c.b,c.r,c.t)){
        c=cellAt(c,x,z,8);
        if(grades().affects(c.l,c.b,c.r,c.t))c=cellAt(c,x,z,4);
    }
    hit.valid=true;hit.plane=PlanePair(c);return hit.plane.height(x,z);
}
iron::WorldMesh regionGeometry(int cx,int cz,size_t& terrainVertices){
    terrainVertices=0;
    WorldMesh out;
    if(cx<demLeft/regionChunkSize||cx>=demRight/regionChunkSize||cz<demBottom/regionChunkSize||cz>=demTop/regionChunkSize)return out;
    const auto& d=region();const auto& r=relief();const auto& c=d.chunk(cx,cz);
    float l=float(cx*regionChunkSize),b=float(cz*regionChunkSize);
    size_t i0=Relief::cell(r.xs,l),j0=Relief::cell(r.zs,b);
    out.reserve(3000);
    for(size_t j=j0;j+1<r.zs.size()&&r.zs[j]<b+regionChunkSize;++j)
        for(size_t i=i0;i+1<r.xs.size()&&r.xs[i]<l+regionChunkSize;++i){
            float x=r.xs[i],X=r.xs[i+1],z=r.zs[j],Z=r.zs[j+1];
            if(x>=-oldEdge&&X<=oldEdge&&z>=-oldEdge&&Z<=oldEdge)continue;
            groundCell(out,d,c,x,z,X,Z);
        }
    terrainVertices=out.size();
    for(const auto& building:c.buildings)appendVillageBuilding(out,building);
    for(const auto& tree:c.trees)conifer(out,tree);
    for(auto p:c.props){
        auto append=p.tent?appendServiceTent:appendRaceFlag;
        append(out,p.x,groundHeight(p.x,p.z),p.z,p.yaw);
    }
    return out;
}
iron::WorldMesh regionGeometry(int cx,int cz){size_t count;return regionGeometry(cx,cz,count);}
} // namespace fz
