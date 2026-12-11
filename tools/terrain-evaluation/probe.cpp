// CPU-only measurement. Link against the same forza_game library as the region tests.
#include "region.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <string_view>
#include <vector>

using namespace fz;
namespace {
struct Difference {
    double worst=0;
    float x=0,z=0;
    size_t probes=0,over=0;
    void add(double amount,float px,float pz) {
        ++probes;
        if(amount>.035)++over;
        if(amount>worst){worst=amount;x=px;z=pz;}
    }
    void report(const char* label)const{
        std::cout<<label<<" probes="<<probes<<" above_35mm="<<over<<" max_m="<<worst<<" x="<<x<<" z="<<z<<"\n";
    }
};
void writeTile(std::ostream& out,int cx,int cz){
    out<<"{\"x\":"<<cx<<",\"z\":"<<cz<<",\"heights\":[";
    const auto emit=[&](int side,float dx,float dz){
        for(int z=0;z<side;++z)for(int x=0;x<side;++x){
            if(x||z)out<<',';
            out<<regionHeight(cx*256+(x+dx)*4,cz*256+(z+dz)*4);
        }
    };
    emit(65,0,0);out<<"],\"reference\":[";
    emit(64,.375f,.625f);out<<"],\"centers\":[";
    emit(64,.5f,.5f);out<<"],\"holdout\":[";
    emit(64,.8125f,.1875f);out<<"]}\n";
}
}
int main(int argc,char** argv){
    if(argc==2&&std::string_view(argv[1])=="--route-profiles"){
        std::cout<<std::setprecision(9);
        for(const auto& route:regionRoutes()){
            float station=0;
            for(size_t i=1;i<route.path.size();++i){
                auto a=route.path[i-1],b=route.path[i];
                float len=std::hypot(b.x-a.x,b.z-a.z);
                for(float s=0;s<len;s+=4.f){
                    float x=std::lerp(a.x,b.x,s/len),z=std::lerp(a.z,b.z,s/len);
                    std::cout<<route.name<<'\t'<<station+s<<'\t'<<x<<'\t'<<z<<'\t'<<regionHeight(x,z)<<'\n';
                }
                station+=len;
            }
        }
        return 0;
    }
    bool tilesOnly=argc==3&&std::string_view(argv[2])=="--tiles-only";
    if(argc!=2&&!tilesOnly){std::cerr<<"usage: probe tiles.jsonl [--tiles-only] | --route-profiles\n";return 2;}
    std::ofstream out(argv[1]);out<<std::setprecision(9);
    std::set<std::pair<int,int>> sample;
    auto group=[&](float x,float z){
        int l=int(std::floor(x/256)),b=int(std::floor(z/256));
        for(int j=b;j<b+2;++j)for(int i=l;i<l+2;++i)sample.emplace(i,j);
    };
    for(auto& r:regionRoutes())if(r.kind==RegionEvent::Rally)group(r.start.x,r.start.z);
    group(10339,-4919);group(5169,5);group(252,140);
    if(tilesOnly){
        for(auto [x,z]:sample)writeTile(out,x,z);
        return out?0:1;
    }
    auto bounds=regionBounds();
    Difference center,edges,overview;size_t chunks=0,triangles=0,areaErrors=0;
    double worstArea=0;
    for(int cz=int(bounds.minZ)/256;cz<int(bounds.maxZ)/256;++cz)for(int cx=int(bounds.minX)/256;cx<int(bounds.maxX)/256;++cx){
        size_t terrain=0;auto m=regionGeometry(cx,cz,terrain);
        ++chunks;triangles+=terrain/3;
        double area=0;
        for(size_t i=0;i<terrain;i+=3){
            auto a=m[i].position,b=m[i+1].position,c=m[i+2].position;
            double twice=(double(b.z)-a.z)*(c.x-a.x)-(double(b.x)-a.x)*(c.z-a.z);
            area+=twice*.5;
            if((i/3)%7!=0)continue;
            double width=std::max({std::hypot(a.x-b.x,a.z-b.z),std::hypot(b.x-c.x,b.z-c.z),std::hypot(c.x-a.x,c.z-a.z)});
            if(twice<.012*width)continue;
            float x=(a.x+b.x+c.x)/3,z=(a.z+b.z+c.z)/3;
            center.add(std::abs(regionHeight(x,z)-(a.y+b.y+c.y)/3),x,z);
            for(auto [p,q]:{std::pair{a,b},std::pair{b,c},std::pair{c,a}}){
                x=(p.x+q.x)/2;z=(p.z+q.z)/2;
                edges.add(std::abs(regionHeight(x,z)-(p.y+q.y)/2),x,z);
            }
        }
        const float l=cx*256.f,b=cz*256.f;
        double oldX=std::max(0.f,std::min(l+256,252.f)-std::max(l,-252.f));
        double oldZ=std::max(0.f,std::min(b+256,252.f)-std::max(b,-252.f));
        double error=std::abs(area-(65536-oldX*oldZ));worstArea=std::max(worstArea,error);
        if(error>1.6)++areaErrors;
        if(sample.contains({cx,cz}))writeTile(out,cx,cz);
        // North and east detailed borders against the renderer's 32 m
        // fallback edge. The Foundry has additional 12 m cuts; skip its band.
        if(l>=256||l+256<=-256)if(b>=256||b+256<=-256){
            for(int d=1;d<256;d+=2)for(bool north:{false,true}){
                float x=l+(north?d:256),z=b+(north?256:d);
                float left=std::floor(d/32.f)*32,weight=(d-left)/32;
                float lo=regionLandscapeHeight(l+(north?left:256),b+(north?256:left));
                float hi=regionLandscapeHeight(l+(north?left+32:256),b+(north?256:left+32));
                overview.add(std::abs((lo+(hi-lo)*weight)-regionHeight(x,z)),x,z);
            }
        }
    }
    std::cout<<"chunks="<<chunks<<" ground_triangles="<<triangles<<" area_errors="<<areaErrors<<" max_area_m2="<<worstArea<<"\n";
    center.report("triangle centers");edges.report("triangle edges");overview.report("legacy 32 m fallback edges");
    return out?0:1;
}
