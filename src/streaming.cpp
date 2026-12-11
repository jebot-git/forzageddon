#include "streaming.hpp"
#include "region.hpp"
#include "materials.hpp"
#include "gouraud.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace fz {
namespace {
std::vector<float> groundCuts(float lo,float hi,float detailLo,float detailHi) {
    std::vector<float> cuts{lo,hi};
    for(float c=std::ceil(lo/128.f)*128.f;c<hi;c+=128.f) if(c>lo) cuts.push_back(c);
    // Match the exact DEM lattice along every edge shared with a detailed tile.
    for(float c=std::ceil(std::max(lo,detailLo)/32.f)*32.f;c<=detailHi && c<hi;c+=32.f)
        if(c>lo) cuts.push_back(c);
    for(float c=-252.f;c<=252.f;c+=12.f)
        if(c>lo && c<hi && c>=detailLo && c<=detailHi) cuts.push_back(c);
    for(float c:{-252.f,252.f})if(c>lo&&c<hi)cuts.push_back(c);
    std::sort(cuts.begin(),cuts.end());
    cuts.erase(std::unique(cuts.begin(),cuts.end()),cuts.end());
    return cuts;
}
}
ChunkGeometry streamedLandscape(ChunkKey key,bool distant) {
    // The distant ring and residency window have disjoint footprints. A detailed
    // cell atomically replaces its ground-only fallback, preserving road depth.
    const int radius=distant?4:0;
    const auto& limits=regionBounds();
    auto bounds=[&](int r) {
        return WorldBox{float((key.x-r)*chunkSize),float((key.z-r)*chunkSize),
                        float((key.x+r+1)*chunkSize),float((key.z+r+1)*chunkSize)};
    };
    const auto outer=bounds(radius),inner=bounds(distant?chunkRadius:0);
    const float x0=std::max(limits.minX,outer.minX),z0=std::max(limits.minZ,outer.minZ);
    const float x1=std::min(limits.maxX,outer.maxX),z1=std::min(limits.maxZ,outer.maxZ);
    if(x1<=x0 || z1<=z0) return {};
    auto xs=groundCuts(x0,x1,inner.minX,inner.maxX),zs=groundCuts(z0,z1,inner.minZ,inner.maxZ);
    ChunkGeometry mesh;
    const auto boundary=[&](float x,float z){
        const auto on=[](float x,float z,const WorldBox& b){
            return ((x==b.minX||x==b.maxX)&&z>=b.minZ&&z<=b.maxZ)||
                   ((z==b.minZ||z==b.maxZ)&&x>=b.minX&&x<=b.maxX);
        };
        return on(x,z,inner)||on(x,z,{-252,-252,252,252});
    };
    auto vertex=[&](float x,float z){
        float y=boundary(x,z)?regionHeight(x,z):regionLandscapeHeight(x,z);
        return iron::WorldVertex{{x,y,z},{.67f,.75f,.63f},x/4.f,z/4.f,3,float(Material::Moor)};
    };
    std::vector<iron::WorldVertex> grid(xs.size()*zs.size());
    std::vector<bool> used(grid.size());
    auto at=[&](size_t ix,size_t iz){
        const size_t i=iz*xs.size()+ix;
        if(!used[i]){grid[i]=vertex(xs[ix],zs[iz]);used[i]=true;}
        return grid[i];
    };
    // Only shared perimeters need the detailed height profile. Preserve the
    // coarse interior by joining added boundary vertices to an interior hub.
    std::vector<iron::WorldVertex> contour;
    auto triangle=[&](iron::WorldVertex a,iron::WorldVertex b,iron::WorldVertex c){
        contour.clear();
        for(auto [p,q]:{std::pair{a,b},std::pair{b,c},std::pair{c,a}}){
            const auto v=p.position,w=q.position;
            contour.push_back(p);
            if((v.x!=w.x&&v.z!=w.z)||!boundary(v.x,v.z)||!boundary(w.x,w.z)||
               !boundary((v.x+w.x)*.5f,(v.z+w.z)*.5f))continue;
            int steps=int(std::max(std::abs(w.x-v.x),std::abs(w.z-v.z))/4.f);
            size_t start=contour.size();bool bent=false;
            for(int i=1;i<steps;++i){
                float t=float(i)/steps;
                auto corner=vertex(v.x+t*(w.x-v.x),v.z+t*(w.z-v.z));
                bent|=std::abs(corner.position.y-(v.y+t*(w.y-v.y)))>.001f;
                contour.push_back(corner);
            }
            if(!bent)contour.resize(start);
        }
        if(contour.size()==3){mesh.triangles.insert(mesh.triangles.end(),{a,b,c});return;}
        auto hub=a;hub.position=(a.position+b.position+c.position)*(1.f/3);
        hub.u=hub.position.x/4;hub.v=hub.position.z/4;
        for(size_t i=0;i<contour.size();++i)
            mesh.triangles.insert(mesh.triangles.end(),{hub,contour[i],contour[(i+1)%contour.size()]});
    };
    for(size_t iz=1;iz<zs.size();++iz)for(size_t ix=1;ix<xs.size();++ix){
        const float x=(xs[ix]+xs[ix-1])*.5f,z=(zs[iz]+zs[iz-1])*.5f;
        if(std::abs(x)<252.f && std::abs(z)<252.f)continue;
        if(distant && x>inner.minX && x<inner.maxX && z>inner.minZ && z<inner.maxZ)continue;
        auto a=at(ix-1,iz-1),b=at(ix,iz-1),c=at(ix,iz),d=at(ix-1,iz);
        triangle(a,d,c);triangle(a,c,b);
    }
    if(!mesh.triangles.empty()) {
        mesh.normals.assign(mesh.triangles.size(),{0,1,0});
        mesh.ranges.push_back({{0,int(mesh.triangles.size()),drawBounds(mesh.triangles)},{}});
    }
    return mesh;
}

ChunkKey chunkAt(float x,float z) {
    return {int(std::floor(x/chunkSize)),int(std::floor(z/chunkSize))};
}
std::array<ChunkKey,residentLimit> chunkWindow(float x,float z) {
    const auto center=chunkAt(x,z);
    std::array<ChunkKey,residentLimit> cells{};
    size_t i=0;
    for(int z0=-chunkRadius;z0<=chunkRadius;++z0)
        for(int x0=-chunkRadius;x0<=chunkRadius;++x0) cells[i++]={center.x+x0,center.z+z0};
    auto cost=[&](ChunkKey k) {
        const float dx=(k.x+.5f)*chunkSize-x,dz=(k.z+.5f)*chunkSize-z;
        return dx*dx+dz*dz;
    };
    std::stable_sort(cells.begin(),cells.end(),[&](auto a,auto b){return cost(a)<cost(b);});
    // A coordinate exactly on an edge belongs to the greater cell.
    auto first=std::find(cells.begin(),cells.end(),center);
    std::rotate(cells.begin(),first,std::next(first));
    return cells;
}
std::array<ChunkKey,distantLimit> distantWindow(ChunkKey center) {
    std::array<ChunkKey,distantLimit> cells{};
    size_t i=0;
    for(int z=-distantRadius;z<=distantRadius;++z)
        for(int x=-distantRadius;x<=distantRadius;++x)
            if(std::max(std::abs(x),std::abs(z))>chunkRadius)
                cells[i++]={center.x+x,center.z+z};
    return cells;
}
DrawBounds drawBounds(std::span<const iron::WorldVertex> vertices) {
    DrawBounds b{};
    if(vertices.empty()) return b;
    b.low=b.high=vertices.front().position;
    for(const auto& v:vertices) {
        const auto p=v.position;
        b.low={std::min(b.low.x,p.x),std::min(b.low.y,p.y),std::min(b.low.z,p.z)};
        b.high={std::max(b.high.x,p.x),std::max(b.high.y,p.y),std::max(b.high.z,p.z)};
    }
    return b;
}
ChunkGeometry prepareChunk(iron::WorldMesh source) {
    ChunkGeometry result;
    if(source.empty()) return result;
    vesper::vr::GouraudNormals smoothing;
    const auto& normals=smoothing.build(source,true);
    // Each original triangle has exactly one owner. Bounds include all three
    // corners even when a long facade spans more than one 48 m spatial batch.
    std::map<std::tuple<int,int,int>,std::vector<size_t>> groups;
    for(size_t t=0;t+2<source.size();t+=3) {
        const auto p=(source[t].position+source[t+1].position+source[t+2].position)*(1.f/3);
        groups[{int(std::floor(p.x/48)),int(std::floor(p.z/48)),int(std::floor(p.y/20))}].push_back(t);
    }
    result.triangles.reserve(source.size()); result.normals.reserve(source.size());
    for(const auto& [key,indices]:groups) {
        StaticRange range; range.draw.first=int(result.triangles.size());
        std::vector<std::pair<float,Triangle>> candidates;
        for(auto t:indices) {
            for(size_t k=t;k<t+3;++k) {
                result.triangles.push_back(source[k]);
                result.normals.push_back(normals[k]*(1.f/std::max(.0001f,iron::length(normals[k]))));
            }
            const auto& v=source[t];
            if(v.textured<2.5f && v.oneSided>.5f) continue;
            Triangle tri{v.position,source[t+1].position,source[t+2].position};
            const auto n=iron::cross(tri.b-tri.a,tri.c-tri.a);
            // Facades and hillsides tend to cover more screen than horizontal pavement.
            const float size=std::abs(n.x)+std::abs(n.z)+.24f*std::abs(n.y);
            if(size>24.f) candidates.emplace_back(size,tri);
        }
        const size_t count=std::min<size_t>(6,candidates.size());
        std::partial_sort(candidates.begin(),candidates.begin()+count,candidates.end(),
                          [](const auto& a,const auto& b){return a.first>b.first;});
        for(size_t n=0;n<count;++n) range.occluders.push_back(candidates[n].second);
        range.draw.count=int(result.triangles.size())-range.draw.first;
        range.draw.bounds=drawBounds(std::span(result.triangles).subspan(range.draw.first,range.draw.count));
        result.ranges.push_back(std::move(range));
    }
    return result;
}
Visibility::Visibility(const avp::Matrix& m):matrix(m) {depth.fill(2.f);}
Visibility::Point Visibility::project(iron::Vec3 p) const {
    auto row=[&](int i){return matrix[i]*p.x+matrix[4+i]*p.y+matrix[8+i]*p.z+matrix[12+i];};
    return {row(0),row(1),row(2),row(3)};
}
bool Visibility::projectBounds(DrawBounds b,ProjectedBounds& out) const {
    int rejected=63;
    float x0=1,y0=1,x1=-1,y1=-1,z0=1;
    bool near=false;
    for(int i=0;i<8;++i) {
        auto p=project({(i&1)?b.high.x:b.low.x,(i&2)?b.high.y:b.low.y,(i&4)?b.high.z:b.low.z});
        const int flags=(p.x < -p.w) | ((p.x>p.w)<<1) | ((p.y < -p.w)<<2) | ((p.y>p.w)<<3)
                       | ((p.z < -p.w)<<4) | ((p.z>p.w)<<5);
        rejected&=flags;
        if(p.w<=1e-5f || p.z<=-p.w) {near=true; continue;}
        x0=std::min(x0,p.x/p.w); x1=std::max(x1,p.x/p.w);
        y0=std::min(y0,p.y/p.w); y1=std::max(y1,p.y/p.w); z0=std::min(z0,p.z/p.w);
    }
    if(rejected) return false;
    auto cell=[](float v,int size){return std::clamp(int((std::clamp(v,-1.f,1.f)*.5f+.5f)*size),0,size-1);};
    out.x0=cell(x0,cols); out.y0=cell(y0,rows);
    out.x1=cell(x1,cols); out.y1=cell(y1,rows);
    out.nearDepth=z0; out.crossesNear=near;
    return true;
}
bool Visibility::inFrustum(DrawBounds b) const {ProjectedBounds r;return projectBounds(b,r);}
bool Visibility::hidden(DrawBounds b) const {
    ProjectedBounds r;
    return !projectBounds(b,r) || hidden(r);
}
bool Visibility::hidden(const ProjectedBounds& r) const {
    if(r.crossesNear) return false;
    for(int y=r.y0;y<=r.y1;++y) for(int x=r.x0;x<=r.x1;++x)
        if(depth[y*cols+x]+.000002f>=r.nearDepth) return false;
    return true;
}
void Visibility::add(const Triangle& tri) {
    std::array<Point,3> p{project(tri.a),project(tri.b),project(tri.c)};
    for(auto& v:p) {
        if(v.w<=1e-5f || v.z<=-v.w) return; // A clipped triangle cannot overstate coverage.
        v.x=(v.x/v.w*.5f+.5f)*cols; v.y=(v.y/v.w*.5f+.5f)*rows; v.z/=v.w;
    }
    auto edge=[](Point a,Point b,float x,float y){return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x);};
    float area=edge(p[0],p[1],p[2].x,p[2].y);
    if(std::abs(area)<1.f) return;
    if(area<0) std::swap(p[1],p[2]);
    cover(p,std::max({p[0].z,p[1].z,p[2].z}));
}
void Visibility::addSolid(DrawBounds b) {
    // All corners of a sealed convex building project inside its silhouette.
    // Using the hull also covers cells crossing the diagonal between wall triangles.
    std::array<Point,8> p{};
    float far=-1;
    for(int i=0;i<8;++i) {
        auto q=project({(i&1)?b.high.x:b.low.x,(i&2)?b.high.y:b.low.y,(i&4)?b.high.z:b.low.z});
        if(q.w<=1e-5f || q.z<=-q.w) return;
        p[i]={(q.x/q.w*.5f+.5f)*cols,(q.y/q.w*.5f+.5f)*rows,q.z/q.w,q.w};
        far=std::max(far,p[i].z);
    }
    std::sort(p.begin(),p.end(),[](Point a,Point b){return std::tie(a.x,a.y)<std::tie(b.x,b.y);});
    auto turn=[](Point a,Point b,Point c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
    std::array<Point,16> hull{};
    int n=0;
    for(const auto q:p) {
        while(n>=2 && turn(hull[n-2],hull[n-1],q)<=0) --n;
        hull[n++]=q;
    }
    const int lower=n;
    for(int i=6;i>=0;--i) {
        while(n>lower && turn(hull[n-2],hull[n-1],p[i])<=0) --n;
        hull[n++]=p[i];
    }
    if(n>=4) cover(std::span(hull).first(n-1),far);
}
void Visibility::cover(std::span<const Point> p,float far) {
    struct Edge {float dx,dy,offset;};
    std::array<Edge,16> edges{};
    float minX=cols,minY=rows,maxX=0,maxY=0;
    for(size_t i=0;i<p.size();++i) {
        auto a=p[i],b=p[(i+1)%p.size()];
        const float dx=a.y-b.y,dy=b.x-a.x;
        // Minimum of a linear edge over the cell occurs at one specific corner.
        edges[i]={dx,dy,-dx*a.x-dy*a.y+std::min(dx,0.f)+std::min(dy,0.f)};
        minX=std::min(minX,a.x); minY=std::min(minY,a.y); maxX=std::max(maxX,a.x); maxY=std::max(maxY,a.y);
    }
    auto extent=[](float v,int size){return int(std::clamp(v,0.f,float(size)));};
    const int x0=extent(minX,cols),x1=extent(maxX,cols),y0=extent(minY,rows),y1=extent(maxY,rows);
    for(int y=y0;y<y1;++y) for(int x=x0;x<x1;++x) {
        if(depth[y*cols+x]<=far) continue;
        bool inside=true;
        for(size_t i=0;i<p.size();++i) {
            const auto e=edges[i];
            if(e.dx*x+e.dy*y+e.offset<=.0001f) {inside=false; break;}
        }
        if(inside) depth[y*cols+x]=far;
    }
}
}
