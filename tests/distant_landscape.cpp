#include "distant_terrain.hpp"
#include "region.hpp"
#include "streaming.hpp"
#include "rtin_format.hpp"
#include "materials.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <stdexcept>
#include <vector>

namespace {
using namespace fz;
constexpr float edgeTolerance=.002f;
struct Rect { double x0,z0,x1,z1; };
double area(Rect r) {return std::max(0.,r.x1-r.x0)*std::max(0.,r.z1-r.z0);}
Rect intersect(Rect a,Rect b) {return {std::max(a.x0,b.x0),std::max(a.z0,b.z0),std::min(a.x1,b.x1),std::min(a.z1,b.z1)};}
bool interior(Rect r,double x,double z) {return x>r.x0 && x<r.x1 && z>r.z0 && z<r.z1;}
constexpr Rect foundry{-252,-252,252,252};
Rect cell(ChunkKey k,int radius=0) {return {double(k.x-radius)*256,double(k.z-radius)*256,double(k.x+radius+1)*256,double(k.z+radius+1)*256};}
Rect extents() {const auto b=regionBounds();return {b.minX,b.minZ,b.maxX,b.maxZ};}
struct AuditStats {
    double area{},sumSquares{},peak{};int hits{},holes{},overlaps{},unwanted{},invalidDraws{};
    size_t triangles{};
    double rms() const {return std::sqrt(sumSquares/std::max(1,hits));}
};

// Scan a uniformly spaced grid against triangles just as the renderer receives
// them. Two different fractional offsets avoid triangulation and tile seams.
struct Scan {
    Rect bounds;
    int nx,nz;
    double step;
    std::vector<float> heights;
    std::vector<unsigned char> owners;
    AuditStats stats;
    Scan(Rect b,double pitch):bounds(b),nx(int(std::ceil((b.x1-b.x0)/pitch))),nz(int(std::ceil((b.z1-b.z0)/pitch))),step(pitch),
        heights(size_t(nx)*nz),owners(size_t(nx)*nz) {}
    double x(int i) const{return bounds.x0+(i+.319)*step;}
    double z(int i) const{return bounds.z0+(i+.703)*step;}
    void add(const ChunkGeometry& mesh) {
        size_t next=0;
        for(const auto& part:mesh.ranges){
            if(part.draw.first<0 || size_t(part.draw.first)!=next || part.draw.count<=0 || part.draw.count%3) ++stats.invalidDraws;
            if(part.draw.first>=0 && part.draw.count>=0 && size_t(part.draw.first)+part.draw.count<=mesh.triangles.size())
                for(int j=0;j<part.draw.count;++j) {
                    const auto& v=mesh.triangles[part.draw.first+j];const auto b=part.draw.bounds;
                    if(v.position.x<b.low.x || v.position.x>b.high.x || v.position.y<b.low.y || v.position.y>b.high.y ||
                       v.position.z<b.low.z || v.position.z>b.high.z || v.oneSided!=float(Material::Moor)) ++stats.invalidDraws;
                }
            next+=part.draw.count;
        }
        if(next!=mesh.triangles.size() || next!=mesh.normals.size() || next%3) ++stats.invalidDraws;
        for(const auto& n:mesh.normals) {
            const float length=n.x*n.x+n.y*n.y+n.z*n.z;
            if(!std::isfinite(length) || std::abs(length-1.f)>.015f || n.y<0)++stats.invalidDraws;
        }
        for(size_t i=0;i+2<mesh.triangles.size();i+=3){
            ++stats.triangles;
            const auto a=mesh.triangles[i].position,b=mesh.triangles[i+1].position,c=mesh.triangles[i+2].position;
            const double ux=b.x-a.x,uz=b.z-a.z,vx=c.x-a.x,vz=c.z-a.z;
            const double det=ux*vz-uz*vx;
            if(det>=0 || !std::isfinite(a.y+b.y+c.y+det)){++stats.invalidDraws;continue;}
            stats.area-=det*.5;
            const int left=std::max(0,int(std::floor((std::min({a.x,b.x,c.x})-bounds.x0)/step)));
            const int right=std::min(nx-1,int(std::floor((std::max({a.x,b.x,c.x})-bounds.x0)/step)));
            const int bottom=std::max(0,int(std::floor((std::min({a.z,b.z,c.z})-bounds.z0)/step)));
            const int top=std::min(nz-1,int(std::floor((std::max({a.z,b.z,c.z})-bounds.z0)/step)));
            for(int j=bottom;j<=top;++j)for(int k=left;k<=right;++k){
                const double dx=x(k)-a.x,dz=z(j)-a.z,s=(dx*vz-dz*vx)/det,t=(ux*dz-uz*dx)/det;
                if(s<0 || t<0 || s+t>1)continue;
                const size_t n=size_t(j)*nx+k;
                ++owners[n];heights[n]=float(a.y+s*(b.y-a.y)+t*(c.y-a.y));
            }
        }
    }
    void finish(Rect outer,Rect omitted) {
        const auto valid=intersect(extents(),outer);
        for(int j=0;j<nz;++j)for(int i=0;i<nx;++i){
            const auto n=size_t(j)*nx+i;const auto px=x(i),pz=z(j);
            const bool wanted=interior(valid,px,pz)&&!interior(omitted,px,pz)&&!interior(foundry,px,pz);
            if(!wanted){stats.unwanted+=owners[n]>0;continue;}
            if(!owners[n]){++stats.holes;continue;}
            stats.overlaps+=owners[n]>1;
            const double dy=std::abs(heights[n]-double(regionHeight(float(px),float(pz))));
            stats.sumSquares+=dy*dy;stats.peak=std::max(stats.peak,dy);++stats.hits;
        }
    }
};
double expectedArea(Rect outer,Rect hole){
    const auto valid=intersect(outer,extents());
    return area(valid)-area(intersect(valid,hole))-area(intersect(valid,foundry))+area(intersect(intersect(valid,hole),foundry));
}
}

namespace {
using Clock=std::chrono::steady_clock;
void need(bool good,const std::string& reason) {if(!good)throw std::runtime_error(reason);}
std::string at(ChunkKey k) {return std::to_string(k.x)+","+std::to_string(k.z);}
bool samePositions(const ChunkGeometry& a,const ChunkGeometry& b) {
    if(a.triangles.size()!=b.triangles.size()) return false;
    for(size_t i=0;i<a.triangles.size();++i) {
        const auto p=a.triangles[i].position,q=b.triangles[i].position;
        if(p.x!=q.x || p.y!=q.y || p.z!=q.z)return false;
    }
    return true;
}
void validateScan(const Scan& scan,Rect outer,Rect omitted,double tolerance,const std::string& name){
    const auto& s=scan.stats;
    need(!s.invalidDraws,name+" invalid vertex range, normal buffer or triangle winding");
    need(std::abs(s.area-expectedArea(outer,omitted))<.08,name+" wrong horizontal triangle area");
    need(!s.holes && !s.overlaps && !s.unwanted,name+" has a hole, duplicate mesh or spill outside its area");
    need(s.peak<=tolerance,name+" surface error "+std::to_string(s.peak)+" m");
}

struct Point {double x,z;};
struct Plane {
    Point origin;
    double y,dx,dz;
    explicit Plane(const std::array<iron::Vec3,3>& v):origin{v[0].x,v[0].z},y(v[0].y) {
        const double ux=v[1].x-v[0].x,uz=v[1].z-v[0].z,vx=v[2].x-v[0].x,vz=v[2].z-v[0].z;
        const double uy=v[1].y-v[0].y,vy=v[2].y-v[0].y,det=ux*vz-uz*vx;
        dx=(uy*vz-vy*uz)/det;dz=(ux*vy-vx*uy)/det;
    }
    double height(Point p)const{return y+dx*(p.x-origin.x)+dz*(p.z-origin.z);}
};
// Two linear height functions have their largest difference at a corner
// of their common polygon. Clip the rendered face against every physical
// face it overlaps, independently of the baker's error samples.
double continuousPeak(const std::array<iron::Vec3,3>& rendered,const Plane& roof,
                      const std::array<iron::Vec3,3>& native) {
    std::array<Point,10> polygon{},next{};
    for(int i=0;i<3;++i)polygon[i]={rendered[i].x,rendered[i].z};
    int count=3;
    for(int k=0;k<3 && count;++k) {
        const auto a=native[k],b=native[(k+1)%3];
        auto inside=[&](Point p){return (b.z-a.z)*(p.x-a.x)-(b.x-a.x)*(p.z-a.z);};
        int output=0;
        for(int i=0;i<count;++i) {
            const Point p=polygon[i],q=polygon[(i+1)%count];
            const double u=inside(p),v=inside(q);
            if(u>=0)next[output++]=p;
            if((u<0 && v>0) || (v<0 && u>0)){
                const double t=u/(u-v);next[output++]={std::lerp(p.x,q.x,t),std::lerp(p.z,q.z,t)};
            }
        }
        polygon.swap(next);count=output;
    }
    if(!count)return 0;
    const Plane ground(native);double peak=0;
    for(int i=0;i<count;++i)peak=std::max(peak,std::abs(roof.height(polygon[i])-ground.height(polygon[i])));
    return peak;
}
double tilePeak(ChunkKey key,const ChunkGeometry& mesh) {
    const auto physical=regionTerrainFacets(key.x,key.z);
    const auto box=cell(key);constexpr int bins=16;
    std::array<std::vector<size_t>,bins*bins> index;
    auto visit=[&](const std::array<iron::Vec3,3>& tri,const auto& fn) {
        auto slot=[](double metres){return std::clamp(int(metres/16),0,bins-1);};
        const auto [a,b,c]=tri;
        const int left=slot(std::min({a.x,b.x,c.x})-box.x0),right=slot(std::max({a.x,b.x,c.x})-box.x0);
        const int bottom=slot(std::min({a.z,b.z,c.z})-box.z0),top=slot(std::max({a.z,b.z,c.z})-box.z0);
        for(int z=bottom;z<=top;++z)for(int x=left;x<=right;++x)fn(bins*z+x);
    };
    for(size_t i=0;i<physical.size();++i)visit(physical[i],[&](int bucket){index[bucket].push_back(i);});
    std::vector<size_t> seen(physical.size(),mesh.triangles.size());
    double peak=0;
    for(size_t i=0;i<mesh.triangles.size();i+=3){
        const std::array tri{mesh.triangles[i].position,mesh.triangles[i+1].position,mesh.triangles[i+2].position};
        const Plane plane(tri);
        visit(tri,[&](int bucket){for(size_t n:index[bucket]) if(seen[n]!=i) {
            seen[n]=i;peak=std::max(peak,continuousPeak(tri,plane,physical[n]));
        }});
    }
    return peak;
}

struct Edge {float lo,hi,a,b;};
std::vector<Edge> line(const ChunkGeometry& mesh,bool vertical,float level) {
    std::vector<Edge> edges;
    for(size_t i=0;i+2<mesh.triangles.size();i+=3) for(int j=0;j<3;++j) {
        auto p=mesh.triangles[i+j].position,q=mesh.triangles[i+(j+1)%3].position;
        if((vertical?p.x:p.z)!=level || (vertical?q.x:q.z)!=level)continue;
        float a=vertical?p.z:p.x,b=vertical?q.z:q.x;
        if(a==b)continue;
        if(a>b){std::swap(a,b);std::swap(p,q);}
        edges.push_back({a,b,p.y,q.y});
    }
    std::sort(edges.begin(),edges.end(),[](auto a,auto b){return a.lo<b.lo;});
    return edges;
}
float lineHeight(const std::vector<Edge>& edges,float loc) {
    auto it=std::upper_bound(edges.begin(),edges.end(),loc,[](auto x,const auto& e){return x<e.lo;});
    if(it==edges.begin())return std::numeric_limits<float>::quiet_NaN();
    --it;
    if(loc>=it->hi)return std::numeric_limits<float>::quiet_NaN();
    return std::lerp(it->a,it->b,(loc-it->lo)/(it->hi-it->lo));
}

struct Seams {int samples{};double maxPhysical{},maxNeighbor{},maxNear{};};
void sharedEdge(const DistantTerrain& terrain,ChunkKey k,ChunkKey neighbor,Seams& seams) {
    const bool vertical=k.x!=neighbor.x;
    const float fixed=float(vertical?std::max(k.x,neighbor.x):std::max(k.z,neighbor.z))*chunkSize;
    const float start=float(vertical?k.z:k.x)*chunkSize;
    auto first=line(terrain.tile(k),vertical,fixed);
    auto next=line(terrain.tile(neighbor),vertical,fixed);
    auto near=line(streamedLandscape(neighbor),vertical,fixed);
    const auto bounds=extents();
    for(float t=start+.813f;t<start+chunkSize;t+=2) {
        const float x=vertical?fixed:t,z=vertical?t:fixed;
        if(!interior(bounds,x,z) || interior(foundry,x,z))continue;
        const double a=lineHeight(first,t),b=lineHeight(next,t),c=lineHeight(near,t);
        need(std::isfinite(a+b+c),"Missing shared edge "+at(k)+" / "+at(neighbor));
        seams.maxPhysical=std::max(seams.maxPhysical,std::abs(a-regionHeight(x,z)));
        seams.maxNeighbor=std::max(seams.maxNeighbor,std::abs(a-b));
        seams.maxNear=std::max(seams.maxNear,std::abs(a-c));
        ++seams.samples;
    }
}
void checkFoundry(const DistantTerrain& terrain){
    for(int z:{-1,0})for(int x:{-1,0}) {
        const ChunkKey k{x,z};const auto b=cell(k);
        const auto mesh=terrain.tile(k);
        Scan s(b,2);s.add(mesh);s.finish(b,{});
        validateScan(s,b,{},.003,"Foundry cutout "+at(k));
        for(bool vertical:{false,true}) {
            float level=(vertical?x:z)<0?-252.f:252.f;
            const auto edges=line(mesh,vertical,level);
            const float lo=std::max(-252.,vertical?b.z0:b.x0),hi=std::min(252.,vertical?b.z1:b.x1);
            for(float q=lo+.53f;q<hi;q+=2.f){
                const float y=lineHeight(edges,q),height=vertical?regionHeight(level,q):regionHeight(q,level);
                need(std::isfinite(y) && std::abs(y-height)<edgeTolerance,"Foundry seam "+at(k));
            }
        }
    }
}
void checkFallback(const std::filesystem::path& asset,const DistantTerrain& original,bool report) {
    auto exactFallback=[&](const DistantTerrain& terrain,ChunkKey k) {
        need(terrain.kind(k)==DistantTileKind::Fallback,"Failed to select fallback at "+at(k));
        const auto bounds=cell(k);const auto mesh=terrain.tile(k);
        Scan scan(bounds,4);scan.add(mesh);scan.finish(bounds,{});
        validateScan(scan,bounds,{},.003,"Native fallback "+at(k));
        need(tilePeak(k,mesh)<.002,"Fallback differs from native sheet at "+at(k));
    };
    const auto token=std::to_string(Clock::now().time_since_epoch().count());
    auto file=std::filesystem::temp_directory_path()/("forzageddon-terrain-"+token+".rtin");
    struct Cleanup {std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove(p,e);}} cleanup{file};
    for(bool truncated:{false,true}) {
        if(truncated) {
            std::ifstream input(asset,std::ios::binary);
            std::array<char,24> head{};
            input.read(head.data(),head.size());
            std::ofstream out(file,std::ios::binary);
            out.write(head.data(),head.size());
        }
        DistantTerrain terrain(file);
        need(!terrain.available(),"Accepted missing or truncated terrain asset");
        for(auto k:{ChunkKey{-4,2},ChunkKey{0,-1},ChunkKey{20,0}})exactFallback(terrain,k);
        if(report && !truncated) {
            const auto time=std::clock();size_t count=0;
            for(int i=0;i<5;++i)for(auto k:distantWindow({-5,3}))count+=terrain.tile(k).triangles.size()/3;
            std::cout<<"Great Orme full fallback ring: "<<count/5<<" native triangles, "
                     <<1000.*(std::clock()-time)/(5.*CLOCKS_PER_SEC)<<" ms warm CPU per build\n";
        }
    }
    // Damage a single tile payload, leaving the pinned directory and
    // adjacent tile intact. The game must still draw the other baked tiles.
    std::filesystem::copy_file(asset,file,std::filesystem::copy_options::overwrite_existing);
    const ChunkKey k{-4,2},good{-3,2};
    const auto b=extents();
    const int width=int(b.x1-b.x0)/256;
    const int record=(k.z-int(b.z0)/256)*width+k.x-int(b.x0)/256;
    {
        std::fstream bytes(file,std::ios::binary|std::ios::in|std::ios::out);
        bytes.seekg(rtin::headerBytes+record*rtin::recordBytes);
        std::array<unsigned char,4> offset{};
        bytes.read(reinterpret_cast<char*>(offset.data()),offset.size());
        const auto start=std::uint32_t(offset[0])+(std::uint32_t(offset[1])<<8)+
                         (std::uint32_t(offset[2])<<16)+(std::uint32_t(offset[3])<<24);
        bytes.seekg(start+5);char v{};bytes.get(v);
        bytes.seekp(start+5);bytes.put(char(v^1));
        need(bool(bytes),"Could not create damaged tile fixture");
    }
    DistantTerrain damaged(file);
    need(damaged.available(),"A failed record disabled the archive");
    exactFallback(damaged,k);
    need((damaged.kind(good)==DistantTileKind::Exact || damaged.kind(good)==DistantTileKind::RTIN) &&
         samePositions(damaged.tile(good),original.tile(good)),"Damaged tile disabled a neighboring valid record");
    Seams seams;sharedEdge(damaged,k,good,seams);
    need(seams.samples==128 && std::max({seams.maxPhysical,seams.maxNeighbor,seams.maxNear})<edgeTolerance,
         "Native coastal fallback disagrees with certified neighbor or near placeholder");
    {
        std::fstream bytes(file,std::ios::binary|std::ios::in|std::ios::out);
        bytes.seekg(rtin::headerBytes);char v{};bytes.get(v);
        bytes.seekp(rtin::headerBytes);bytes.put(char(v^1));
    }
    DistantTerrain stale(file);
    need(!stale.available(),"Accepted a mismatched directory checksum");
    exactFallback(stale,k);
}
void checkRing(const DistantTerrain& terrain,ChunkKey center,bool report) {
    const auto outer=cell(center,4),inner=cell(center,chunkRadius);
    const auto window=distantWindow(center);
    std::set<ChunkKey> keys;
    Scan scan(outer,8);
    int exact=0,rtin=0;
    for(auto k:window) {
        keys.insert(k);
        const int distance=std::max(std::abs(k.x-center.x),std::abs(k.z-center.z));
        need(distance==3 || distance==4,"Distant terrain overlaps a resident or outlying chunk");
        auto mesh=terrain.tile(k);const auto kind=terrain.kind(k);
        if(!area(intersect(cell(k),extents()))) {
            need(kind==DistantTileKind::Empty && mesh.triangles.empty(),"Out-of-bounds terrain at "+at(k));
        } else {
            exact+=kind==DistantTileKind::Exact;rtin+=kind==DistantTileKind::RTIN;
            need(kind==DistantTileKind::RTIN || kind==DistantTileKind::Exact,"Unexpected asset fallback at "+at(k));
        }
        scan.add(mesh);
    }
    need(keys.size()==56 && window.size()==56,"Distant ring does not own exactly 56 keys");
    scan.finish(outer,inner);
    validateScan(scan,outer,inner,2.01,"Distant ring "+at(center));
    if(report) {
        std::set<ChunkKey> previous;
        for(auto k:distantWindow({center.x-1,center.z}))previous.insert(k);
        auto benchmark=[&](bool entering) {
            const auto begin=std::clock();
            size_t vertices=0;
            for(int i=0;i<7;++i)for(auto k:window)if(!entering || !previous.contains(k))vertices+=terrain.tile(k).triangles.size();
            const double ms=1000.*(std::clock()-begin)/(7.*CLOCKS_PER_SEC);
            return std::pair{ms,vertices/7};
        };
        auto [full,vertices]=benchmark(false);auto [cross,added]=benchmark(true);
        std::cout<<"ring "<<at(center)<<" RTIN/exact "<<rtin<<'/'<<exact<<", "<<scan.stats.triangles<<" triangles, "
                 <<scan.stats.hits<<" off-grid samples, RMS "<<scan.stats.rms()<<" m, peak "<<scan.stats.peak
                 <<" m, CPU generation "<<full<<" ms full / "<<cross<<" ms entering, vertex upload bytes "
                 <<vertices*(sizeof(iron::WorldVertex)+sizeof(iron::Vec3))<<" / "<<added*(sizeof(iron::WorldVertex)+sizeof(iron::Vec3))<<'\n';
    }
}
}
void distantLandscapeAudit(const std::filesystem::path& asset,bool extended){
    const auto start=Clock::now();
    DistantTerrain terrain(asset);
    need(terrain.available(),"Cannot open packaged landscape "+asset.string());
    if(extended)std::cout<<"Terrain file open "<<std::chrono::duration<double,std::milli>(Clock::now()-start).count()<<" ms\n";
    checkFallback(asset,terrain,extended);
    checkFoundry(terrain);
    for(auto center:{ChunkKey{-5,3},ChunkKey{20,0},ChunkKey{40,-19},ChunkKey{3,0},ChunkKey{-4,-1}})checkRing(terrain,center,extended);
    Seams seams;
    for(auto k:{ChunkKey{-6,3},ChunkKey{0,0},ChunkKey{20,0},ChunkKey{39,-19},ChunkKey{8,-3}}){
        sharedEdge(terrain,k,{k.x+1,k.z},seams);
        sharedEdge(terrain,k,{k.x,k.z+1},seams);
    }
    need(seams.samples>600 && std::max({seams.maxPhysical,seams.maxNeighbor,seams.maxNear})<edgeTolerance,
         "Shared edges deviate by "+std::to_string(std::max({seams.maxPhysical,seams.maxNeighbor,seams.maxNear}))+" m");
    if(extended){
        const auto map=extents();size_t tiles=0,triangles=0,samples=0;double worst=0,exactWorst=0,continuous=0;
        for(int z=int(map.z0)/256;z<int(map.z1)/256;++z) for(int x=int(map.x0)/256;x<int(map.x1)/256;++x){
            ChunkKey k{x,z};const auto bounds=cell(k);const auto kind=terrain.kind(k);
            need(kind==DistantTileKind::RTIN || kind==DistantTileKind::Exact,"Missing full-region tile "+at(k));
            const auto mesh=terrain.tile(k);
            Scan scan(bounds,4);scan.add(mesh);scan.finish(bounds,{});
            const double peak=tilePeak(k,mesh);continuous=std::max(continuous,peak);
            need(peak<=(kind==DistantTileKind::Exact?.003:2.001),"Continuous terrain error "+std::to_string(peak)+" at "+at(k));
            validateScan(scan,bounds,{},kind==DistantTileKind::Exact?.003:2.01,at(k));
            if(kind==DistantTileKind::Exact)exactWorst=std::max(exactWorst,scan.stats.peak);
            if(x+1<int(map.x1)/256)sharedEdge(terrain,k,{x+1,z},seams);
            if(z+1<int(map.z1)/256)sharedEdge(terrain,k,{x,z+1},seams);
            worst=std::max(worst,scan.stats.peak);++tiles;triangles+=scan.stats.triangles;samples+=scan.stats.hits;
        }
        std::cout<<tiles<<" complete tiles / "<<triangles<<" triangles / "<<samples<<" off-grid heights; peak "
                 <<worst<<" m; continuous peak "<<continuous<<" m; exact peak "<<exactWorst<<" m; "<<seams.samples<<" seam samples, worst native / neighbor / placeholder "
                 <<seams.maxPhysical<<" / "<<seams.maxNeighbor<<" / "<<seams.maxNear<<" m\n";
        need(std::max({seams.maxPhysical,seams.maxNeighbor,seams.maxNear})<edgeTolerance,"Full-map shared edge mismatch");
    }
}
