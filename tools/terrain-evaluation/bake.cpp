// Offline right-triangulated irregular network. Shared-midpoint selection and
// diamond dependency propagation follow Mapbox MARTINI (ISC, see assets/licenses).
#include "region.hpp"
#include "rtin_format.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace fz;
namespace {
constexpr int grid=rtin::grid,side=grid-1;
constexpr double errorBudget=1.999,edgeBudget=.00095;
using Node=std::uint16_t;
using Face=std::array<Node,3>;
struct Point {double x,z;};
Point point(Node n){return {double(n%grid),double(n/grid)};}
int id(int x,int z){return z*grid+x;}
double cross(Point a,Point b,Point c){return (b.x-a.x)*(c.z-a.z)-(b.z-a.z)*(c.x-a.x);}
struct Plane {
    Point origin;
    double y,dx,dz;
    Plane(Face f,const std::array<float,grid*grid>& heights){
        origin=point(f[0]);const Point b=point(f[1]),c=point(f[2]);
        y=heights[f[0]];
        const double hb=heights[f[1]]-y,hc=heights[f[2]]-y,det=cross(origin,b,c);
        dx=(hb*(c.z-origin.z)-hc*(b.z-origin.z))/det;
        dz=((b.x-origin.x)*hc-(c.x-origin.x)*hb)/det;
    }
    double at(Point p)const{return y+dx*(p.x-origin.x)+dz*(p.z-origin.z);}
};
struct Bbox {int left,bottom,right,top;};
Bbox bounds(Face f){
    const auto [a,b,c]=f;
    return {std::min({a%grid,b%grid,c%grid}),std::min({a/grid,b/grid,c/grid}),
            std::max({a%grid,b%grid,c%grid}),std::max({a/grid,b/grid,c/grid})};
}

// The difference of two triangle planes reaches its extremum at a vertex of
// their planar intersection. Clipping also checks crossings between grid nodes.
double overlayError(Face candidate,const Plane& a,Face reference,const Plane& b){
    std::array<Point,9> polygon{},next{};
    unsigned count=3;
    for(int i=0;i<3;++i)polygon[i]=point(candidate[i]);
    for(int k=0;k<3 && count;++k){
        const Point start=point(reference[k]),end=point(reference[(k+1)%3]);
        unsigned size=0;
        Point prev=polygon[count-1];double before=cross(start,end,prev);
        for(unsigned j=0;j<count;++j){
            Point p=polygon[j];double after=cross(start,end,p);
            if((before<0 && after>0)||(before>0 && after<0)){
                const double t=before/(before-after);
                next[size++]={std::lerp(prev.x,p.x,t),std::lerp(prev.z,p.z,t)};
            }
            if(after<=0)next[size++]=p;
            prev=p;before=after;
        }
        polygon.swap(next);count=size;
    }
    double error=0;
    for(unsigned i=0;i<count;++i)error=std::max(error,std::abs(a.at(polygon[i])-b.at(polygon[i])));
    return error;
}

struct TreeFace {Face face; int middle=-1,children=-1;};
const std::vector<TreeFace>& tree(){
    static const std::vector<TreeFace> data=[]{
        Node sw=id(0,0),se=id(side,0),ne=id(side,side),nw=id(0,side);
        std::vector<TreeFace> list{{{sw,ne,se}},{{ne,sw,nw}}};list.reserve(4*side*side);
        for(size_t i=0;i<list.size();++i){
            const auto [a,b,c]=list[i].face;
            if(std::abs(a%grid-c%grid)+std::abs(a/grid-c/grid)<=1)continue;
            Node mid=(a+b)/2;
            list[i].middle=mid;list[i].children=int(list.size());
            list.push_back({{c,a,mid}});list.push_back({{b,c,mid}});
        }
        return list;
    }();
    return data;
}

struct Leaf {Face f;int index;};
struct Tile {
    const int left,bottom;
    std::array<float,grid*grid> heights{};
    std::array<bool,grid*grid> split{};
    std::array<int,side*side> referenceCell{};
    std::vector<Face> reference;
    std::vector<Plane> planes;
    std::vector<unsigned> seen;
    unsigned stamp=0;
    bool clipped=false;
    double maximum=0;

    Tile(int cx,int cz):left(cx*256),bottom(cz*256){
        for(int z=0;z<grid;++z)for(int x=0;x<grid;++x)
            heights[id(x,z)]=regionHeight(left+4*x,bottom+4*z);
        for(const auto& tri:regionTerrainFacets(cx,cz)){
            Face f{};
            for(int i=0;i<3;++i){
                const auto p=tri[i];int x=int(p.x-left)/4,z=int(p.z-bottom)/4;
                if(left+4*x!=p.x || bottom+4*z!=p.z || x<0 || x>side || z<0 || z>side)
                    throw std::runtime_error("native terrain vertex outside the RTIN lattice");
                f[i]=id(x,z);
                // At a shared source vertex, the emitted geometry and native tyre
                // interpolator should agree before submillimetre float roundoff.
                if(std::abs(heights[f[i]]-p.y)>.0015f)throw std::runtime_error("native ground/height disagreement");
            }
            if(reference.size()%2==0){
                auto box=bounds(f);
                for(int z=box.bottom;z<box.top;++z)for(int x=box.left;x<box.right;++x)
                    referenceCell[z*side+x]=int(reference.size());
            }
            reference.push_back(f);
            Plane exact(f,heights); // retain the actual source heights in this certificate
            const Point a=point(f[0]),b=point(f[1]),c=point(f[2]);const double det=cross(a,b,c);
            const double hb=double(tri[1].y)-tri[0].y,hc=double(tri[2].y)-tri[0].y;
            exact.y=tri[0].y;exact.dx=(hb*(c.z-a.z)-hc*(b.z-a.z))/det;
            exact.dz=((b.x-a.x)*hc-(c.x-a.x)*hb)/det;
            planes.push_back(exact);
        }
        seen.resize(reference.size());
        clipped=(cx==-1||cx==0)&&(cz==-1||cz==0);
    }
    double edgeError(Face f)const{
        double error=0;
        for(int j=0;j<3;++j){
            auto a=point(f[j]),b=point(f[(j+1)%3]);
            if(!(a.x==b.x && (a.x==0||a.x==side)) && !(a.z==b.z && (a.z==0||a.z==side)))continue;
            const int n=int(std::max(std::abs(b.x-a.x),std::abs(b.z-a.z)));
            const int ix=int(b.x-a.x)/n,iz=int(b.z-a.z)/n;
            for(int k=1;k<n;++k){
                double h=std::lerp(double(heights[f[j]]),double(heights[f[(j+1)%3]]),double(k)/n);
                error=std::max(error,std::abs(h-heights[id(int(a.x)+ix*k,int(a.z)+iz*k)]));
            }
        }
        return error;
    }
    double error(Face f){
        ++stamp;const Plane plane(f,heights);const auto box=bounds(f);
        double worst=0;
        for(int z=box.bottom;z<box.top;++z)for(int x=box.left;x<box.right;++x){
            int i=referenceCell[z*side+x];
            if(seen[i]==stamp)continue;
            seen[i]=stamp;
            worst=std::max({worst,overlayError(f,plane,reference[i],planes[i]),
                                  overlayError(f,plane,reference[i+1],planes[i+1])});
        }
        return worst;
    }
    void leaves(int i,std::vector<Leaf>& out)const{
        const auto& node=tree()[i];
        if(node.middle<0 || !split[node.middle]){out.push_back({node.face,i});return;}
        leaves(node.children,out);leaves(node.children+1,out);
    }
    void orient(std::vector<Leaf>& mesh)const{
        std::array<int,side*side> first;first.fill(-1);
        for(int i=0;i<int(mesh.size());++i){
            if(tree()[mesh[i].index].middle>=0)continue;
            const auto box=bounds(mesh[i].f);int x=box.left,z=box.bottom;
            int& other=first[z*side+x];
            if(other<0){other=i;continue;}
            const Node sw=id(x,z),se=sw+1,nw=sw+grid,ne=nw+1;
            const double h=regionHeight(left+4*x+2,bottom+4*z+2);
            if(std::abs(.5*(heights[sw]+heights[ne])-h)<=std::abs(.5*(heights[nw]+heights[se])-h)){
                mesh[i].f={sw,nw,ne};mesh[other].f={sw,ne,se};
            }else{
                mesh[i].f={sw,nw,se};mesh[other].f={se,nw,ne};
            }
        }
    }
    std::vector<Face> simplify(bool& exact){
        exact=true;
        if(clipped)return reference;
        const auto& nodes=tree();
        for(const auto& node:nodes){
            if(node.middle<0)continue;
            const auto [a,b,c]=node.face;(void)c;
            if(std::abs(heights[node.middle]-.5f*(heights[a]+heights[b]))>1.55f)split[node.middle]=true;
        }
        for(int pass=0;pass<15;++pass){
            // A split must reach the midpoint from both incident triangles.
            for(auto it=nodes.rbegin();it!=nodes.rend();++it){
                if(it->children<0)continue;
                int a=nodes[it->children].middle,b=nodes[it->children+1].middle;
                if(a>=0 && (split[a]||split[b]))split[it->middle]=true;
            }
            std::vector<Leaf> out;leaves(0,out);leaves(1,out);orient(out);
            if(out.size()>=reference.size())return reference;
            bool failed=false,progressed=false;double peak=0;
            for(const auto& leaf:out){
                const double residual=error(leaf.f);peak=std::max(peak,residual);
                if(residual<=errorBudget && edgeError(leaf.f)<=edgeBudget)continue;
                int middle=nodes[leaf.index].middle;
                if(middle<0){
                    // The other half of a 4 m square may still belong to a larger
                    // leaf. Expose both halves before selecting its native crease.
                    const auto box=bounds(leaf.f);
                    for(int z:{box.bottom,box.top})for(int x:{box.left,box.right}){
                        const auto corner=id(x,z);
                        if(!split[corner]){split[corner]=true;progressed=true;}
                    }
                }else if(!split[middle]){split[middle]=true;progressed=true;}
                failed=true;
            }
            if(!failed){
                maximum=peak;exact=false;
                std::vector<Face> faces;faces.reserve(out.size());
                for(const auto& leaf:out)faces.push_back(leaf.f);
                return faces;
            }
            if(!progressed)return reference;
        }
        return reference;
    }
};

using Bytes=std::vector<std::uint8_t>;
void put16(Bytes& b,unsigned v){b.push_back(v&255);b.push_back((v>>8)&255);}
void put32(Bytes& b,std::uint32_t v){put16(b,v);put16(b,v>>16);}
struct Result {Bytes bytes;unsigned triangles{},native{};bool exact{};double maxError{};};
Result bake(int x,int z){
    Tile tile(x,z);Result r;
    auto faces=tile.simplify(r.exact);
    r.triangles=unsigned(faces.size());r.native=unsigned(tile.reference.size());r.maxError=tile.maximum;
    if(faces.empty() || faces.size()>rtin::maxTriangles)throw std::runtime_error("invalid terrain budget");
    std::array<int,grid*grid> indices;indices.fill(-1);std::vector<Node> used;
    for(const auto& f:faces)for(Node v:f)if(indices[v]<0){indices[v]=int(used.size());used.push_back(v);}
    r.bytes.push_back(r.exact);put16(r.bytes,used.size());put16(r.bytes,faces.size());
    auto h=[&](int i,int j){
        if(i>=0 && i<grid && j>=0 && j<grid)return tile.heights[id(i,j)];
        return regionHeight(tile.left+i*4,tile.bottom+j*4);
    };
    for(Node v:used){
        put16(r.bytes,v);put32(r.bytes,std::bit_cast<std::uint32_t>(tile.heights[v]));
        const int i=v%grid,j=v/grid;
        const double nx=h(i-1,j)-h(i+1,j),nz=h(i,j-1)-h(i,j+1);
        const double length=std::sqrt(nx*nx+nz*nz+64.);
        for(double component:{nx,nz})r.bytes.push_back(static_cast<std::uint8_t>(std::lround(127*component/length)));
    }
    for(const auto& f:faces)for(Node v:f)put16(r.bytes,indices[v]);
    return r;
}
}
int main(int argc,char** argv){
    if(argc!=3){std::cerr<<"usage: forza_bake_terrain OUTPUT.rtin OUTPUT-stamp.inc\n";return 2;}
    try{
        const auto bounds=regionBounds();
        const int left=int(bounds.minX)/256,bottom=int(bounds.minZ)/256;
        const int width=int(bounds.maxX-bounds.minX)/256,rows=int(bounds.maxZ-bounds.minZ)/256;
        std::vector<Result> results(size_t(width)*rows);
        std::atomic<int> next{0};std::atomic<bool> failed{false};
        std::vector<std::jthread> workers;
        for(unsigned n=0;n<std::clamp(std::thread::hardware_concurrency(),1u,8u);++n)workers.emplace_back([&]{
            while(!failed){
                int i=next.fetch_add(1);if(i>=int(results.size()))break;
                try{results[i]=bake(left+i%width,bottom+i/width);}
                catch(const std::exception& e){failed=true;std::cerr<<"Tile "<<left+i%width<<','<<bottom+i/width<<": "<<e.what()<<'\n';}
            }
        });
        workers.clear();
        if(failed)return 1;
        Bytes header(rtin::magic,rtin::magic+8),directory;
        for(int v:{left,bottom,width,rows})put32(header,v);
        std::uint32_t offset=rtin::headerBytes+results.size()*rtin::recordBytes;
        size_t count=0,total=0,native=0,maxTile=0,rtinTris=0,nativeReplaced=0;double worst=0;
        for(const auto& r:results){
            put32(directory,offset);put32(directory,r.bytes.size());put32(directory,rtin::checksum(r.bytes));
            offset+=r.bytes.size();total+=r.triangles;native+=r.native;maxTile=std::max(maxTile,size_t(r.triangles));
            if(!r.exact){++count;rtinTris+=r.triangles;nativeReplaced+=r.native;}
            worst=std::max(worst,r.maxError);
        }
        if(offset>rtin::maxFileBytes)throw std::runtime_error("distant terrain asset exceeds runtime memory limit");
        size_t maxRing=0,maxNativeRing=0,maxMixedRing=0,maxNativeTile=0;
        for(int z=0;z<rows;++z)for(int x=0;x<width;++x){
            size_t tris=0,nativeTris=0,largestChange=0;
            for(int dz=-4;dz<=4;++dz)for(int dx=-4;dx<=4;++dx){
                if(std::max(std::abs(dx),std::abs(dz))<=2 || x+dx<0 || x+dx>=width || z+dz<0 || z+dz>=rows)continue;
                const auto& r=results[(z+dz)*width+x+dx];
                tris+=r.triangles;nativeTris+=r.native;
                largestChange=std::max(largestChange,size_t(r.native-r.triangles));
                maxNativeTile=std::max(maxNativeTile,size_t(r.native));
            }
            maxRing=std::max(maxRing,tris);maxNativeRing=std::max(maxNativeRing,nativeTris);
            maxMixedRing=std::max(maxMixedRing,tris+largestChange);
        }
        const auto digest=rtin::checksum(directory);
        std::ofstream out(argv[1],std::ios::binary);
        auto write=[&](const Bytes& bytes){out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());};
        write(header);write(directory);for(const auto& r:results)write(r.bytes);out.close();
        std::ofstream stamp(argv[2]);
        stamp<<"// Generated with the terrain asset. Pins the directory and its per-tile checksums.\n"
             <<"inline constexpr std::uint32_t expectedTerrainDirectory="<<digest<<"u;\n"
             <<"inline constexpr char expectedTerrainSource[]=\""<<FZ_TERRAIN_SOURCE_HASH<<"\";\n";stamp.close();
        if(!out || !stamp)throw std::runtime_error("could not write baked terrain or stamp");
        std::cout<<count<<" RTIN, "<<results.size()-count<<" exact; "<<total<<" triangles of "<<native<<" native; "
                 <<rtinTris<<" RTIN triangles of "<<nativeReplaced<<" native in simplified tiles; "
                 <<maxTile<<" max tile, "<<maxRing<<" max ring; "<<maxNativeTile<<" max native tile, "
                 <<maxNativeRing<<" max all-native ring, "<<maxMixedRing<<" max ring with one fallback; "<<offset<<" bytes; "
                 <<worst<<" m max certified RTIN error\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
