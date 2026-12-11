#include "region.hpp"
#include "streaming.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
using namespace fz;
int main(){
    auto bounds=regionBounds();
    auto check=[&](ChunkKey key,bool distant,float& maximum,size_t& probes){
        auto mesh=streamedLandscape(key,distant);
        int rad=distant?chunkRadius:0;
        float l=(key.x-rad)*256.f,b=(key.z-rad)*256.f,r=(key.x+rad+1)*256.f,t=(key.z+rad+1)*256.f;
        for(size_t i=0;i<mesh.triangles.size();i+=3)for(int k=0;k<3;++k){
            auto p=mesh.triangles[i+k].position,q=mesh.triangles[i+(k+1)%3].position;
            bool vertical=p.x==q.x&&(p.x==l||p.x==r)&&std::min(p.z,q.z)>=b&&std::max(p.z,q.z)<=t;
            bool horizontal=p.z==q.z&&(p.z==b||p.z==t)&&std::min(p.x,q.x)>=l&&std::max(p.x,q.x)<=r;
            if(!vertical&&!horizontal)continue;
            int n=int(std::max(std::abs(q.x-p.x),std::abs(q.z-p.z)));
            for(int j=0;j<n;j+=2){
                float alpha=(j+1.f)/n,x=std::lerp(p.x,q.x,alpha),z=std::lerp(p.z,q.z,alpha);
                maximum=std::max(maximum,std::abs(std::lerp(p.y,q.y,alpha)-regionHeight(x,z)));++probes;
            }
        }
    };
    float maxResident=0,maxRing=0;size_t resident=0,ring=0;
    for(int z=int(bounds.minZ)/256;z<int(bounds.maxZ)/256;++z)for(int x=int(bounds.minX)/256;x<int(bounds.maxX)/256;++x){
        check({x,z},false,maxResident,resident);
        if((x+z)%8==0)check({x,z},true,maxRing,ring);
    }
    std::cout<<"resident "<<resident<<" max "<<maxResident<<"; distant "<<ring<<" max "<<maxRing<<" m\n";
    for(auto here:{ChunkKey{-6,3},ChunkKey{20,0},ChunkKey{40,-19}}){
        auto t0=std::chrono::steady_clock::now();size_t triangles=0;
        for(int i=0;i<15;++i){
            for(auto key:chunkWindow(here.x*256.f,here.z*256.f))
                triangles+=streamedLandscape(key).triangles.size()/3;
            triangles+=streamedLandscape(here,true).triangles.size()/3;
        }
        double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count()/15;
        std::cout<<here.x<<','<<here.z<<" CPU ms/25 tiles and ring "<<ms<<" triangles "<<triangles/15<<"\n";
    }
}
