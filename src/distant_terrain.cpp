#include "distant_terrain.hpp"
#include "arms.hpp"
#include "materials.hpp"
#include "region.hpp"
#include "rtin_format.hpp"
#include <algorithm>
#include <bit>
#include <bitset>
#include <cmath>
#include <cstring>
#include <fstream>
#include <string_view>

namespace fz {
namespace {
#include "distant_terrain_stamp.inc"

unsigned u16(const std::uint8_t* p) {return unsigned(p[0])|(unsigned(p[1])<<8);}
std::uint32_t u32(const std::uint8_t* p) {return u16(p)|(std::uint32_t(u16(p+2))<<16);}
struct Grid {
    int x,z,width,rows;
    bool contains(ChunkKey c) const {return c.x>=x && c.x<x+width && c.z>=z && c.z<z+rows;}
};
Grid grid(){
    const auto& b=regionBounds();
    return {int(b.minX)/chunkSize,int(b.minZ)/chunkSize,int(b.maxX-b.minX)/chunkSize,int(b.maxZ-b.minZ)/chunkSize};
}
bool validMesh(const std::uint8_t* p,unsigned nv,unsigned nt,ChunkKey key){
    std::array<unsigned,rtin::maxVertices> nodes;
    std::bitset<rtin::maxVertices> used;
    for(unsigned i=0;i<nv;++i,p+=8){
        const unsigned n=u16(p);
        if(n>=nodes.size() || used[n] || !std::isfinite(std::bit_cast<float>(u32(p+2))))return false;
        nodes[i]=n;used.set(n);
        int nx=std::bit_cast<std::int8_t>(p[6]),nz=std::bit_cast<std::int8_t>(p[7]);
        if(nx==-128 || nz==-128 || nx*nx+nz*nz>128*128)return false;
    }
    const bool foundry=(key.x==-1||key.x==0)&&(key.z==-1||key.z==0);
    int area=0;
    for(unsigned i=0;i<nt;++i,p+=6){
        const unsigned a=u16(p),b=u16(p+2),c=u16(p+4);
        if(a>=nv||b>=nv||c>=nv)return false;
        const int ax=nodes[a]%65,az=nodes[a]/65,bx=nodes[b]%65,bz=nodes[b]/65,cx=nodes[c]%65,cz=nodes[c]/65;
        const int face=(bz-az)*(cx-ax)-(bx-ax)*(cz-az);
        if(face<=0)return false;
        area+=face;
        if(foundry){
            // The four source tiles each omit 63 grid intervals in both axes.
            bool west=key.x==-1&&std::max({ax,bx,cx})<=1,east=key.x==0&&std::min({ax,bx,cx})>=63;
            bool south=key.z==-1&&std::max({az,bz,cz})<=1,north=key.z==0&&std::min({az,bz,cz})>=63;
            if(!(west||east||south||north))return false;
        }
    }
    return area==2*(64*64-(foundry?63*63:0));
}

ChunkGeometry nativeTile(ChunkKey key){
    // Decode failures still use the same physical sheet. A tile has at most
    // 8,192 native faces. Do not generate any of the nearby scenery or decals.
    const auto faces=regionTerrainFacets(key.x,key.z);
    ChunkGeometry mesh;
    mesh.triangles.reserve(faces.size()*3);mesh.normals.reserve(faces.size()*3);
    for(const auto& face:faces){
        const auto n=iron::cross(face[1]-face[0],face[2]-face[0]);
        const auto normal=n*(1.f/iron::length(n));
        for(auto p:face){
            mesh.triangles.push_back({p,{.67f,.75f,.63f},p.x/4.f,p.z/4.f,3,float(Material::Moor)});
            mesh.normals.push_back(normal);
        }
    }
    if(!faces.empty())mesh.ranges.push_back({{0,int(mesh.triangles.size()),drawBounds(mesh.triangles)},{}});
    return mesh;
}

}

DistantTerrain::DistantTerrain(const std::filesystem::path& file) {
    if(std::string_view(FZ_TERRAIN_SOURCE_HASH)!=expectedTerrainSource)return;
    std::ifstream input(file,std::ios::binary|std::ios::ate);
    if(!input)return;
    const auto size=input.tellg();
    if(size<rtin::headerBytes || size>std::streamoff(rtin::maxFileBytes))return;
    std::vector<std::uint8_t> bytes(static_cast<size_t>(size));
    input.seekg(0);
    if(!input.read(reinterpret_cast<char*>(bytes.data()),size))return;
    const auto g=grid();
    const auto* p=bytes.data();
    if(std::memcmp(p,rtin::magic,8)!=0 || std::bit_cast<std::int32_t>(u32(p+8))!=g.x ||
       std::bit_cast<std::int32_t>(u32(p+12))!=g.z || u32(p+16)!=unsigned(g.width) || u32(p+20)!=unsigned(g.rows))return;
    const size_t count=size_t(g.width)*g.rows,dirLength=count*rtin::recordBytes;
    const size_t body=rtin::headerBytes+dirLength;
    if(body>bytes.size() || rtin::checksum({p+rtin::headerBytes,dirLength})!=expectedTerrainDirectory)return;
    records.resize(count);
    for(size_t i=0;i<count;++i) {
        const auto* index=p+rtin::headerBytes+i*rtin::recordBytes;
        const auto offset=u32(index),length=u32(index+4);
        if(offset<body || offset>bytes.size() || length<5 || length>bytes.size()-offset)continue;
        const auto* record=p+offset;
        const unsigned nv=u16(record+1),nt=u16(record+3);
        if(record[0]>1 || !nv || nv>rtin::maxVertices || !nt || nt>rtin::maxTriangles ||
           length!=5+nv*8+nt*6 || rtin::checksum({record,length})!=u32(index+8))continue;
        if(!validMesh(record+5,nv,nt,{g.x+int(i%g.width),g.z+int(i/g.width)}))continue;
        // The build's directory checksum pins every checked record to a certified mesh.
        records[i]={offset,length,record[0]?DistantTileKind::Exact:DistantTileKind::RTIN};
    }
    if(std::none_of(records.begin(),records.end(),[](const Record& r){return r.kind!=DistantTileKind::Fallback;})){
        records.clear();return;
    }
    data=std::move(bytes);
}
const DistantTerrain::Record* DistantTerrain::get(ChunkKey key) const {
    const auto g=grid();
    if(records.empty() || !g.contains(key))return nullptr;
    return &records[size_t(key.z-g.z)*g.width+key.x-g.x];
}
DistantTileKind DistantTerrain::kind(ChunkKey key) const {
    if(!grid().contains(key))return DistantTileKind::Empty;
    const auto* r=get(key);
    return r?r->kind:DistantTileKind::Fallback;
}
ChunkGeometry DistantTerrain::tile(ChunkKey key) const {
    if(!grid().contains(key))return {};
    const auto* record=get(key);
    if(!record || record->kind==DistantTileKind::Fallback)return nativeTile(key);
    const auto* p=data.data()+record->offset;
    const unsigned nv=u16(p+1),nt=u16(p+3);
    std::vector<iron::WorldVertex> vertices(nv);
    std::vector<iron::Vec3> normals(nv);
    p+=5;
    for(unsigned i=0;i<nv;++i,p+=8) {
        const auto node=u16(p);
        const float x=float(key.x*chunkSize+int(node%rtin::grid)*4);
        const float z=float(key.z*chunkSize+int(node/rtin::grid)*4);
        const float y=std::bit_cast<float>(u32(p+2));
        vertices[i]={{x,y,z},{.67f,.75f,.63f},x/4.f,z/4.f,3,float(Material::Moor)};
        const float nx=std::bit_cast<std::int8_t>(p[6])/127.f,nz=std::bit_cast<std::int8_t>(p[7])/127.f;
        const float horizontal=nx*nx+nz*nz;
        const float scale=1.f/std::sqrt(std::max(1.f,horizontal));
        normals[i]={nx*scale,std::sqrt(std::max(0.f,1.f-horizontal)),nz*scale};
    }
    ChunkGeometry mesh;
    mesh.triangles.reserve(nt*3);mesh.normals.reserve(nt*3);
    for(unsigned i=0;i<nt*3;++i,p+=2) {
        const auto v=u16(p);
        if(v>=nv)return nativeTile(key);
        mesh.triangles.push_back(vertices[v]);mesh.normals.push_back(normals[v]);
    }
    mesh.ranges.push_back({{0,int(mesh.triangles.size()),drawBounds(mesh.triangles)},{}});
    return mesh;
}
}
