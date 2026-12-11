#include "streaming.hpp"
#include "region.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string_view>
#include <iostream>
#include <set>

using namespace fz;
void distantLandscapeAudit(const std::filesystem::path&,bool);
int main(int argc,char** argv) {
    int failures=0;
    auto check=[&](bool ok,const char* text){if(!ok){std::cerr<<text<<'\n';++failures;}};
    check(chunkAt(-.01f,-256.01f)==ChunkKey{-1,-2} && chunkAt(256.f,0.f)==ChunkKey{1,0},"signed chunks use half-open ownership");
    auto previous=chunkWindow(255.f,-1.f), next=chunkWindow(256.f,-1.f);
    check(next.front()==ChunkKey{1,-1} && std::set<ChunkKey>(next.begin(),next.end()).size()==residentLimit,
          "window has a fixed unique residency budget and requests the camera cell first");
    int retained=0;
    for(auto k:next) retained+=std::find(previous.begin(),previous.end(),k)!=previous.end();
    check(retained==20,"crossing a cell replaces one strip in the five-by-five window");

    // Before the coastal edge was sampled at full resolution, the fallback
    // terrain separated from Great Orme's loaded neighbour by almost 50 m.
    for(bool distant:{false,true}){
        auto tile=streamedLandscape(distant?ChunkKey{-8,3}:ChunkKey{-6,3},distant);
        int metres=0;
        float maxError=0;
        for(size_t i=0;i<tile.triangles.size();i+=3)for(int k=0;k<3;++k){
            auto a=tile.triangles[i+k].position,b=tile.triangles[i+(k+1)%3].position;
            if(a.x!=-1280||b.x!=-1280||a.z==b.z)continue;
            if(a.z>b.z)std::swap(a,b);
            for(float z=std::max(960.f,a.z);z<std::min(992.f,b.z);z+=1){
                maxError=std::max(maxError,std::abs(std::lerp(a.y,b.y,(z-a.z)/(b.z-a.z))-regionHeight(a.x,z)));
                ++metres;
            }
        }
        check(metres==32&&maxError<.005f,"resident and distant Great Orme terrain join the detail border");
    }

    iron::WorldMesh mesh;
    for(int i=0;i<32;++i) {
        float x=i*12.f;
        mesh.push_back({{x,0,0},{.4f,.5f,.5f}});
        mesh.push_back({{x+7,0,20},{.4f,.5f,.5f}});
        mesh.push_back({{x,0,20},{.4f,.5f,.5f}});
    }
    const auto prepared=prepareChunk(mesh);
    check(prepared.ranges.size()>3 && prepared.triangles.size()==mesh.size() && prepared.normals.size()==mesh.size(),
          "spatial triangle batches preserve every vertex and its Gouraud normal");
    int end=0;
    for(const auto& part:prepared.ranges) {
        check(part.draw.first==end && part.draw.count%3==0 && part.occluders.size()<=6,"bounded occluder list and contiguous triangles");
        end+=part.draw.count;
        for(int i=part.draw.first;i<end;++i) {
            const auto v=prepared.triangles[i].position;
            check(v.x>=part.draw.bounds.low.x && v.x<=part.draw.bounds.high.x
                  && v.z>=part.draw.bounds.low.z && v.z<=part.draw.bounds.high.z,"batch bounds enclose every edge");
        }
    }
    check(end==int(mesh.size()),"all triangles belong to exactly one draw range");

    // Positive Z forward, near plane one metre. The distant box projects fully
    // inside one foreground triangle, even after expanding to screen-cell edges.
    avp::Matrix p{}; p[0]=p[5]=p[11]=1; p[10]=101.f/99;p[14]=-200.f/99;
    Visibility view(p);
    DrawBounds behind{{-1,-1,12},{1,1,14}}, edge{{-8,-2,10},{2,2,12}};
    check(view.inFrustum(behind) && !view.hidden(behind),"unoccluded forward box is visible");
    check(!view.inFrustum({{-1,-1,-11},{1,1,-6}}) && !view.inFrustum({{20,-1,5},{22,1,6}}),
          "behind-eye and lateral boxes fail their frustum planes");
    view.add({{-6,-5,4},{6,-5,4},{0,6,4}});
    check(view.hidden(behind) && !view.hidden(edge),"near wall hides a covered box, with partial edge overlap still visible");
    check(!view.hidden({{-.5f,-.5f,2},{.5f,.5f,3}}),"geometry ahead of the occluder stays visible");
    check(!view.hidden({{-1,-1,.3f},{1,1,12}}),"near-plane crossing boxes are retained");
    Visibility building(p);
    building.addSolid({{-3,-2,4},{3,2,6}});
    check(building.hidden(behind) && !building.hidden({{-7,-2,8},{7,2,10}}),
          "opaque building silhouettes occlude a smaller box while preserving visible sides");
    Visibility crossing(p);
    crossing.add({{-20,-20,-2},{20,-20,4},{0,20,4}});
    check(!crossing.hidden(behind),"an occluder crossing the eye cannot invent screen coverage");
    auto rightEye=p;
    rightEye[12]=-8.f;
    Visibility other(rightEye);
    other.add({{-6,-5,4},{6,-5,4},{0,6,4}});
    check(!other.hidden(behind),"a separate eye projection can reveal a hidden object");
    try {
        const bool audit=argc>1 && std::string_view(argv[argc-1])=="--landscape-audit";
        const int paths=argc-1-int(audit);
        if(paths>1)throw std::runtime_error("Usage: forza_test_streaming [dyfi.rtin] [--landscape-audit]");
        distantLandscapeAudit(paths?argv[1]:"assets/terrain/dyfi.rtin",audit);
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';++failures;}
    return failures?1:0;
}
